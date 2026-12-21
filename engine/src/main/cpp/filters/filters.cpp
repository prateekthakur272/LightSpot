#include "filters/filters.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

Status requireWorking(const Image& in) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "operation requires linear RGBA32F input");
  return Status::Ok();
}

// Allocates the output and runs fn(pixelPtr) over every pixel of a copy.
template <class F>
Result<MutableImagePtr> mapPixels(const Image& in, F&& fn) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = Image::create(in.width(), in.height(), in.format(), in.colorSpace(), in.alphaMode());
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* s = in.row<float>(y);
      float* d = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, s += 4, d += 4) {
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
        fn(d);
      }
    }
  });
  return out;
}

inline float enc(float v) { return linearToSrgb(v); }
inline float dec(float v) { return srgbToLinear(std::max(v, 0.0f)); }

// Approximate black-body colour (Tanner Helland fit), returned as linear RGB.
std::array<float, 3> blackbodyLinear(float kelvin) {
  const double t = std::clamp(kelvin, 1000.0f, 40000.0f) / 100.0;
  double r, g, b;
  r = t <= 66 ? 255 : 329.698727446 * std::pow(t - 60, -0.1332047592);
  g = t <= 66 ? 99.4708025861 * std::log(t) - 161.1195681661 : 288.1221695283 * std::pow(t - 60, -0.0755148492);
  b = t >= 66 ? 255 : (t <= 19 ? 0 : 138.5177312231 * std::log(t - 10) - 305.0447927307);
  auto n = [](double v) { return std::clamp(v, 0.0, 255.0) / 255.0; };
  return {srgbToLinear(static_cast<float>(n(r))), srgbToLinear(static_cast<float>(n(g))),
          srgbToLinear(static_cast<float>(n(b)))};
}

}  // namespace

Result<MutableImagePtr> applyExposure(const Image& in, float ev) {
  const float gain = std::exp2(ev);
  return mapPixels(in, [gain](float* p) { p[0] *= gain; p[1] *= gain; p[2] *= gain; });
}

std::array<float, 3> whiteBalanceGains(float temperatureK, float tint) {
  const auto ref = blackbodyLinear(6500.0f);
  const auto src = blackbodyLinear(temperatureK);
  std::array<float, 3> g;
  for (int i = 0; i < 3; ++i) g[i] = std::clamp(ref[i] / std::max(src[i], 1e-4f), 0.05f, 20.0f);
  g[1] *= std::clamp(1.0f - tint / 300.0f, 0.1f, 3.0f);
  // Keep the luminance of white constant so WB doesn't act as an exposure change.
  const float norm = kLumaR * g[0] + kLumaG * g[1] + kLumaB * g[2];
  for (float& v : g) v /= norm;
  return g;
}

Result<MutableImagePtr> applyWhiteBalance(const Image& in, float temperatureK, float tint) {
  const std::array<float, 3> g = whiteBalanceGains(temperatureK, tint);
  return mapPixels(in, [g](float* p) { p[0] *= g[0]; p[1] *= g[1]; p[2] *= g[2]; });
}

std::vector<float> buildToneLut(const ToneParams& tp) {
  const float c = tp.contrast / 100.0f, hl = tp.highlights / 100.0f, sh = tp.shadows / 100.0f,
              wh = tp.whites / 100.0f, bl = tp.blacks / 100.0f;
  // Tone curve on encoded luma L in [0,1], baked into a LUT. The region weights
  // are smooth bumps: shadows peak near 1/3, highlights near 2/3, blacks/whites
  // hug the extremes. Stacked sliders can make the sum locally decreasing, so
  // the table is forced monotone (a tone control must never invert tones).
  constexpr int kN = kToneLutSize;
  std::vector<float> lut(kN);
  float prev = -1e9f;
  for (int i = 0; i < kN; ++i) {
    const float x = static_cast<float>(i) / (kN - 1), nx = 1.0f - x;
    float y = x;
    y += 0.30f * sh * (6.75f * nx * nx * x);
    y += 0.30f * hl * (6.75f * x * x * nx);
    y += 0.15f * bl * (nx * nx * nx * nx);
    y += 0.15f * wh * (x * x * x * x);
    y = std::clamp(y, 0.0f, 1.0f);
    // Contrast: y + a*y(1-y)(2y-1) is monotone for a in [-1, 1].
    y = y + c * y * (1.0f - y) * (2.0f * y - 1.0f);
    prev = std::max(prev, y);
    lut[i] = prev;
  }
  return lut;
}

Result<MutableImagePtr> applyToneLut(const Image& in, const std::vector<float>& lut) {
  constexpr int kN = kToneLutSize;
  if (static_cast<int>(lut.size()) != kN) return makeError(ErrorCode::InvalidArgument, "tone table has the wrong size");
  auto curve = [&](float L) {
    if (L >= 1.0f) return L + (lut[kN - 1] - 1.0f);  // keep super-whites above the curve's top
    const float f = std::max(L, 0.0f) * (kN - 1);
    const int i = std::min(static_cast<int>(f), kN - 2);
    return lut[i] + (lut[i + 1] - lut[i]) * (f - i);
  };
  return mapPixels(in, [&](float* p) {
    float e[3] = {enc(p[0]), enc(p[1]), enc(p[2])};
    const float L = kLumaR * e[0] + kLumaG * e[1] + kLumaB * e[2];
    const float Ln = curve(L);
    // Ratio scaling preserves hue but cannot lift pure black (0 * k == 0), so
    // blend towards an additive shift below L = 0.1.
    const float ratio = L > 1e-6f ? Ln / L : 1.0f;
    const float t = std::clamp(L * 10.0f, 0.0f, 1.0f);
    for (int i = 0; i < 3; ++i) {
      const float scaled = e[i] * ratio, shifted = e[i] + (Ln - L);
      p[i] = dec(shifted + (scaled - shifted) * t);
    }
  });
}

Result<MutableImagePtr> applyTone(const Image& in, const ToneParams& tp) { return applyToneLut(in, buildToneLut(tp)); }

Result<MutableImagePtr> applyColor(const Image& in, float saturation, float vibrance) {
  const float s = saturation / 100.0f, v = vibrance / 100.0f;
  return mapPixels(in, [=](float* p) {
    float e[3] = {enc(p[0]), enc(p[1]), enc(p[2])};
    const float L = kLumaR * e[0] + kLumaG * e[1] + kLumaB * e[2];
    const float mx = std::max({e[0], e[1], e[2]}), mn = std::min({e[0], e[1], e[2]});
    const float sat = mx > 1e-5f ? (mx - mn) / mx : 0.0f;
    float f = 1.0f + s;
    f *= 1.0f + v * (1.0f - std::clamp(sat, 0.0f, 1.0f));
    f = std::max(f, 0.0f);
    for (int i = 0; i < 3; ++i) p[i] = dec(L + (e[i] - L) * f);
  });
}

std::vector<float> buildCurveLut(const CurvePoints& in, int size) {
  std::vector<float> lut(size);
  CurvePoints pts;
  for (auto p : in) pts.push_back({std::clamp(p[0], 0.0f, 1.0f), std::clamp(p[1], 0.0f, 1.0f)});
  std::sort(pts.begin(), pts.end());
  pts.erase(std::unique(pts.begin(), pts.end(), [](auto& a, auto& b) { return a[0] == b[0]; }), pts.end());
  if (pts.empty()) pts = {{0, 0}, {1, 1}};
  if (pts.size() == 1) pts.push_back({std::min(1.0f, pts[0][0] + 1e-3f), pts[0][1]});

  const size_t n = pts.size();
  std::vector<double> d(n - 1), m(n);
  for (size_t i = 0; i + 1 < n; ++i) d[i] = (pts[i + 1][1] - pts[i][1]) / double(pts[i + 1][0] - pts[i][0]);
  m[0] = d[0];
  m[n - 1] = d[n - 2];
  for (size_t i = 1; i + 1 < n; ++i) m[i] = (d[i - 1] * d[i] <= 0) ? 0.0 : 0.5 * (d[i - 1] + d[i]);
  // Fritsch-Carlson limiter keeps each segment monotone.
  for (size_t i = 0; i + 1 < n; ++i) {
    if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; }
    const double a = m[i] / d[i], b = m[i + 1] / d[i], h = a * a + b * b;
    if (h > 9) {
      const double t = 3.0 / std::sqrt(h);
      m[i] = t * a * d[i];
      m[i + 1] = t * b * d[i];
    }
  }
  size_t seg = 0;
  for (int i = 0; i < size; ++i) {
    const double x = size > 1 ? double(i) / (size - 1) : 0.0;
    double y;
    if (x <= pts.front()[0]) y = pts.front()[1];
    else if (x >= pts.back()[0]) y = pts.back()[1];
    else {
      while (seg + 2 < n && x > pts[seg + 1][0]) ++seg;
      const double x0 = pts[seg][0], x1 = pts[seg + 1][0], h = x1 - x0, t = (x - x0) / h;
      const double t2 = t * t, t3 = t2 * t;
      y = (2 * t3 - 3 * t2 + 1) * pts[seg][1] + (t3 - 2 * t2 + t) * h * m[seg] +
          (-2 * t3 + 3 * t2) * pts[seg + 1][1] + (t3 - t2) * h * m[seg + 1];
    }
    lut[i] = static_cast<float>(std::clamp(y, 0.0, 1.0));
  }
  return lut;
}

Result<MutableImagePtr> applyCurves(const Image& in, const CurveParams& cp) {
  constexpr int kSize = 1024;
  const std::vector<float> lm = buildCurveLut(cp.master, kSize), lr = buildCurveLut(cp.red, kSize),
                           lg = buildCurveLut(cp.green, kSize), lb = buildCurveLut(cp.blue, kSize);
  auto sample = [](const std::vector<float>& lut, float v) {
    const float f = std::clamp(v, 0.0f, 1.0f) * (kSize - 1);
    const int i = std::min(static_cast<int>(f), kSize - 2);
    return lut[i] + (lut[i + 1] - lut[i]) * (f - i);
  };
  return mapPixels(in, [&](float* p) {
    const std::vector<float>* ch[3] = {&lr, &lg, &lb};
    for (int i = 0; i < 3; ++i) p[i] = dec(sample(*ch[i], sample(lm, enc(p[i]))));
  });
}

}  // namespace lightspot
