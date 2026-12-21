#include "filters/overlay.h"

#include <algorithm>
#include <cmath>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

enum class Blend { Normal, Multiply, Screen, Overlay, SoftLight, Add, Difference, Lighten, Darken };

Blend blendOf(const std::string& s) {
  if (s == "multiply") return Blend::Multiply;
  if (s == "screen") return Blend::Screen;
  if (s == "overlay") return Blend::Overlay;
  if (s == "soft-light") return Blend::SoftLight;
  if (s == "add") return Blend::Add;
  if (s == "difference") return Blend::Difference;
  if (s == "lighten") return Blend::Lighten;
  if (s == "darken") return Blend::Darken;
  return Blend::Normal;
}

inline float mixBlend(Blend m, float b, float o) {
  switch (m) {
    case Blend::Multiply: return b * o;
    case Blend::Screen: return 1 - (1 - b) * (1 - o);
    case Blend::Overlay: return b < 0.5f ? 2 * b * o : 1 - 2 * (1 - b) * (1 - o);
    case Blend::SoftLight: return (1 - 2 * o) * b * b + 2 * o * b;
    case Blend::Add: return b + o;
    case Blend::Difference: return std::fabs(b - o);
    case Blend::Lighten: return std::max(b, o);
    case Blend::Darken: return std::min(b, o);
    default: return o;
  }
}

// Alpha-weighted bilinear sample at continuous pixel coordinates; returns straight colour + alpha.
void sample(const Image& img, float fx, float fy, float* rgba) {
  const int W = img.width(), H = img.height();
  fx = std::clamp(fx - 0.5f, 0.0f, float(W - 1));
  fy = std::clamp(fy - 0.5f, 0.0f, float(H - 1));
  const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
  const int x1 = std::min(x0 + 1, W - 1), y1 = std::min(y0 + 1, H - 1);
  const float tx = fx - x0, ty = fy - y0;
  const float* px[4] = {img.row<float>(y0) + x0 * 4, img.row<float>(y0) + x1 * 4, img.row<float>(y1) + x0 * 4, img.row<float>(y1) + x1 * 4};
  const float w[4] = {(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty};
  float a = 0, c[3] = {0, 0, 0};
  for (int i = 0; i < 4; ++i) {
    a += w[i] * px[i][3];
    for (int k = 0; k < 3; ++k) c[k] += w[i] * px[i][k] * px[i][3];
  }
  for (int k = 0; k < 3; ++k) rgba[k] = a > 1e-6f ? c[k] / a : 0.0f;
  rgba[3] = a;
}

}  // namespace

Result<MutableImagePtr> applyOverlay(const Image& in, const Image& overlay, const OverlayParams& p, const Frame& fr) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB || overlay.format() != PixelFormat::RGBA32F ||
      overlay.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "overlay requires linear RGBA32F images");
  const Frame frame = resolveFrame(fr, in);
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();

  const float fw = static_cast<float>(frame.fullW), fh = static_cast<float>(frame.fullH);
  const float ow = static_cast<float>(overlay.width()), oh = static_cast<float>(overlay.height());
  // Half-extent of the overlay, in frame-relative units, for each fit mode.
  float sx = 1, sy = 1;  // overlay u/v spans [0.5 - sx/2, 0.5 + sx/2] of the frame
  const float frameAspect = fw / fh, overAspect = ow / oh;
  if (p.fit == "cover") {
    if (overAspect > frameAspect) sx = overAspect / frameAspect; else sy = frameAspect / overAspect;
  } else if (p.fit == "contain") {
    if (overAspect > frameAspect) sy = frameAspect / overAspect; else sx = overAspect / frameAspect;
  }
  sx *= p.scale;
  sy *= p.scale;
  const Blend mode = blendOf(p.blend);
  const float opacity = std::clamp(p.opacity, 0.0f, 1.0f);

  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, d += 4) {
        float u = (frame.x0 + x + 0.5f) / fw - p.offsetX, v = (frame.y0 + y + 0.5f) / fh - p.offsetY;
        u = (u - 0.5f) / sx + 0.5f;
        v = (v - 0.5f) / sy + 0.5f;
        if (u < 0 || u >= 1 || v < 0 || v >= 1) continue;  // outside the overlay (contain / offset / scale < 1)
        if (p.flipH) u = 1 - u;
        float o[4];
        sample(overlay, u * ow, v * oh, o);
        const float a = o[3] * opacity;
        if (a <= 0) continue;
        for (int c = 0; c < 3; ++c) {
          const float b = linearToSrgb(d[c]), oe = linearToSrgb(o[c]);
          const float mixed = mixBlend(mode, std::clamp(b, 0.0f, 1.0f), std::clamp(oe, 0.0f, 1.0f));
          d[c] = srgbToLinear(std::max(0.0f, b + (mixed - b) * a));
        }
      }
    }
  });
  return out;
}

}  // namespace lightspot
