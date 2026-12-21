#include "filters/hsl.h"

#include <algorithm>
#include <cmath>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

constexpr float kCenters[kHslBands] = {0, 30, 60, 120, 180, 240, 270, 320};

void rgbToHsl(float r, float g, float b, float& h, float& s, float& l) {
  const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
  l = (mx + mn) * 0.5f;
  const float d = mx - mn;
  if (d < 1e-7f) { h = 0; s = 0; return; }
  s = d / (1.0f - std::fabs(2.0f * l - 1.0f) + 1e-7f);
  if (mx == r) h = std::fmod((g - b) / d + 6.0f, 6.0f);
  else if (mx == g) h = (b - r) / d + 2.0f;
  else h = (r - g) / d + 4.0f;
  h *= 60.0f;
}

void hslToRgb(float h, float s, float l, float& r, float& g, float& b) {
  const float c = (1.0f - std::fabs(2.0f * l - 1.0f)) * s;
  const float hp = std::fmod(std::fmod(h, 360.0f) + 360.0f, 360.0f) / 60.0f;
  const float x = c * (1.0f - std::fabs(std::fmod(hp, 2.0f) - 1.0f));
  float r1 = 0, g1 = 0, b1 = 0;
  if (hp < 1) { r1 = c; g1 = x; }
  else if (hp < 2) { r1 = x; g1 = c; }
  else if (hp < 3) { g1 = c; b1 = x; }
  else if (hp < 4) { g1 = x; b1 = c; }
  else if (hp < 5) { r1 = x; b1 = c; }
  else { r1 = c; b1 = x; }
  const float m = l - c * 0.5f;
  r = r1 + m; g = g1 + m; b = b1 + m;
}

}  // namespace

Result<MutableImagePtr> applyHsl(const Image& in, const HslParams& hp) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "operation requires linear RGBA32F input");
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, p += 4) {
        const float r = std::clamp(linearToSrgb(p[0]), 0.0f, 1.0f), g = std::clamp(linearToSrgb(p[1]), 0.0f, 1.0f),
                    b = std::clamp(linearToSrgb(p[2]), 0.0f, 1.0f);
        float h, s, l;
        rgbToHsl(r, g, b, h, s, l);
        if (s < 1e-4f) continue;

        // Piecewise-linear blend between the two nearest band centres (circular).
        int hi = 0;
        while (hi < kHslBands && kCenters[hi] <= h) ++hi;
        const int i0 = (hi + kHslBands - 1) % kHslBands, i1 = hi % kHslBands;
        const float c0 = kCenters[i0], c1 = hi == kHslBands ? 360.0f : kCenters[i1];
        const float t = (h - c0) / (c1 - c0);
        const float dh = hp[i0].hue * (1 - t) + hp[i1].hue * t;
        const float ds = hp[i0].sat * (1 - t) + hp[i1].sat * t;
        const float dl = hp[i0].lum * (1 - t) + hp[i1].lum * t;
        if (dh == 0 && ds == 0 && dl == 0) continue;

        const float gate = std::clamp(s / 0.2f, 0.0f, 1.0f);  // neutrals have no meaningful hue
        const float nh = h + dh / 100.0f * 30.0f * gate;
        const float ns = std::clamp(s * (1.0f + ds / 100.0f * gate), 0.0f, 1.0f);
        const float nl = std::clamp(l + dl / 100.0f * 0.25f * gate * s, 0.0f, 1.0f);
        float nr, ng, nb;
        hslToRgb(nh, ns, nl, nr, ng, nb);
        p[0] = srgbToLinear(nr); p[1] = srgbToLinear(ng); p[2] = srgbToLinear(nb);
      }
    }
  });
  return out;
}

}  // namespace lightspot
