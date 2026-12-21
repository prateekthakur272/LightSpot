#include "raw/raw_develop.h"

#include <algorithm>
#include <cmath>

#include "base/parallel.h"
#include "raw/color_temperature.h"

namespace lightspot {

namespace {

double clampNum(const Json& p, const char* key, double def, double lo, double hi) {
  const Json& v = p[key];
  if (!v.isNumber() || !std::isfinite(v.number())) return def;
  return std::clamp(v.number(), lo, hi);
}

// 3x3 helpers (row-major).
std::array<double, 9> invert3(const float* m) {
  const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
  const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
  const double s = std::fabs(det) < 1e-12 ? 0.0 : 1.0 / det;
  return {(e * i - f * h) * s, (c * h - b * i) * s, (b * f - c * e) * s,
          (f * g - d * i) * s, (a * i - c * g) * s, (c * d - a * f) * s,
          (d * h - e * g) * s, (b * g - a * h) * s, (a * e - b * d) * s};
}

// Multipliers (G = 1) for a light source with the given linear-sRGB coordinates, before tint.
std::array<double, 3> neutralMultipliers(const BayerData& d, const std::array<double, 3>& whiteSrgb) {
  const auto inv = invert3(d.rgbCam);  // sRGB -> WB'd camera at D65
  double n[3];
  for (int c = 0; c < 3; ++c) {
    const double wb = inv[c * 3] * whiteSrgb[0] + inv[c * 3 + 1] * whiteSrgb[1] + inv[c * 3 + 2] * whiteSrgb[2];
    n[c] = wb / std::max(1e-6, static_cast<double>(d.d65Mul[c]));   // native camera response
  }
  std::array<double, 3> m;
  for (int c = 0; c < 3; ++c) m[c] = (1.0 / std::max(1e-6, n[c])) / (1.0 / std::max(1e-6, n[1]));
  return m;
}

std::array<double, 3> baseMultipliers(const BayerData& d, double kelvin) {
  const auto xy = planckianXy(kelvin);
  return neutralMultipliers(d, linearSrgbOfXy(xy[0], xy[1]));
}

inline int reflect(int i, int n) {
  if (n <= 1) return 0;
  while (i < 0 || i >= n) i = i < 0 ? -i : 2 * (n - 1) - i;  // mirror: keeps the CFA parity
  return i;
}

struct Develop {
  float mul[3];
  float clipLevel;  // upper bound of WB'd samples; huge when highlights are kept
  float gain;       // 2^exposure
};

Develop prepare(const BayerData& d, const DevelopParams& p) {
  Develop v;
  const auto m = whiteBalanceMultipliers(d, p);
  for (int c = 0; c < 3; ++c) v.mul[c] = m[c];
  v.clipLevel = p.clipHighlights ? std::min({m[0], m[1], m[2]}) : 1e9f;
  v.gain = std::exp2(p.exposureEv + (p.baselineExposure ? d.baselineExposureEv : 0.0f));
  return v;
}

// Normalized, white-balanced sample at global mosaic coordinates (mirrored at the edges).
inline float sampleAt(const BayerData& d, const Develop& v, int gx, int gy) {
  gx = reflect(gx, d.width);
  gy = reflect(gy, d.height);
  const int pos = (gy & 1) * 2 + (gx & 1);
  const float range = std::max(1.0f, d.white[pos] - d.black[pos]);
  const float n = (static_cast<float>(d.mosaic[static_cast<size_t>(gy) * d.width + gx]) - d.black[pos]) / range;
  const float w = n * v.mul[d.cfa[pos]];
  return std::min(w, v.clipLevel);
}

inline void toSrgb(const BayerData& d, const Develop& v, float r, float g, float b, float* out) {
  r = std::max(r, 0.0f); g = std::max(g, 0.0f); b = std::max(b, 0.0f);
  if (v.clipLevel < 1e8f) { r = std::min(r, v.clipLevel); g = std::min(g, v.clipLevel); b = std::min(b, v.clipLevel); }
  const float* m = d.rgbCam;
  out[0] = (m[0] * r + m[1] * g + m[2] * b) * v.gain;
  out[1] = (m[3] * r + m[4] * g + m[5] * b) * v.gain;
  out[2] = (m[6] * r + m[7] * g + m[8] * b) * v.gain;
  out[3] = 1.0f;
}

}  // namespace

Result<Json> normalizeDevelopParams(const Json& p) {
  if (!p.isObject() && !p.isNull()) return makeError(ErrorCode::InvalidArgument, "parameters must be an object");
  Json out = Json::object();
  const std::string wb = p["whiteBalance"].string("asShot");
  if (wb != "asShot" && wb != "custom") return makeError(ErrorCode::InvalidArgument, "whiteBalance must be 'asShot' or 'custom'");
  const std::string hi = p["highlights"].string("clip");
  if (hi != "clip" && hi != "keep") return makeError(ErrorCode::InvalidArgument, "highlights must be 'clip' or 'keep'");
  out.set("whiteBalance", wb).set("highlights", hi);
  out.set("temperature", clampNum(p, "temperature", 5500, 2000, 25000));
  out.set("tint", clampNum(p, "tint", 0, -150, 150));
  out.set("exposure", clampNum(p, "exposure", 0, -5, 5));
  out.set("baselineExposure", p["baselineExposure"].boolean(true));
  return out;
}

DevelopParams developParamsFrom(const Json& n) {
  DevelopParams p;
  p.asShot = n["whiteBalance"].string("asShot") == "asShot";
  p.temperature = static_cast<float>(n["temperature"].number(5500));
  p.tint = static_cast<float>(n["tint"].number(0));
  p.exposureEv = static_cast<float>(n["exposure"].number(0));
  p.clipHighlights = n["highlights"].string("clip") == "clip";
  p.baselineExposure = n["baselineExposure"].boolean(true);
  return p;
}

std::array<float, 3> whiteBalanceMultipliers(const BayerData& d, const DevelopParams& p) {
  if (p.asShot) return {d.asShotMul[0], d.asShotMul[1], d.asShotMul[2]};
  auto m = baseMultipliers(d, p.temperature);
  const double f = std::clamp(1.0 - static_cast<double>(p.tint) / 300.0, 0.1, 3.0);
  return {static_cast<float>(m[0] / f), 1.0f, static_cast<float>(m[2] / f)};
}

void estimateAsShot(const BayerData& d, float& kelvin, float& tint) {
  const double r = d.asShotMul[0] / std::max(1e-6f, d.asShotMul[1]);
  const double b = d.asShotMul[2] / std::max(1e-6f, d.asShotMul[1]);
  // r/b rises with temperature (a bluer light needs less blue gain), so bisect on it.
  double lo = 2000, hi = 25000;
  const double target = r / std::max(1e-6, b);
  for (int i = 0; i < 50; ++i) {
    const double mid = 0.5 * (lo + hi);
    const auto m = baseMultipliers(d, mid);
    (m[0] / std::max(1e-6, m[2]) < target ? lo : hi) = mid;
  }
  const double T = 0.5 * (lo + hi);
  const auto m = baseMultipliers(d, T);
  const double f = m[0] / std::max(1e-6, r);
  kelvin = static_cast<float>(T);
  tint = static_cast<float>(std::clamp(300.0 * (1.0 - f), -150.0, 150.0));
}

Result<MutableImagePtr> developRegion(const BayerData& d, const DevelopParams& p, const Rect& r) {
  if (d.width < 2 || d.height < 2 || d.mosaic.size() != static_cast<size_t>(d.width) * d.height)
    return makeError(ErrorCode::InvalidArgument, "invalid mosaic");
  if (r.empty() || r.x < 0 || r.y < 0 || r.right() > d.width || r.bottom() > d.height)
    return makeError(ErrorCode::InvalidArgument, "region outside image");
  auto outR = Image::create(r.w, r.h, PixelFormat::RGBA32F, ColorSpace::LinearSRGB);
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  const Develop v = prepare(d, p);

  // Normalized, white-balanced samples for the region plus a 2 px margin (Malvar-He-Cutler is 5x5).
  constexpr int M = 2;
  const int pw = r.w + 2 * M, ph = r.h + 2 * M;
  std::vector<float> P;
  try { P.resize(static_cast<size_t>(pw) * ph); } catch (const std::bad_alloc&) {
    return makeError(ErrorCode::OutOfMemory, "cannot allocate demosaic buffer");
  }
  parallelRows(ph, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y)
      for (int x = 0; x < pw; ++x) P[static_cast<size_t>(y) * pw + x] = sampleAt(d, v, r.x + x - M, r.y + y - M);
  });

  parallelRows(r.h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* o = out->row<float>(y);
      for (int x = 0; x < r.w; ++x, o += 4) {
        const int gx = r.x + x, gy = r.y + y;
        const int pos = (gy & 1) * 2 + (gx & 1);
        const int c = d.cfa[pos];
        const float* q = &P[static_cast<size_t>(y + M) * pw + (x + M)];
        auto at = [&](int dx, int dy) { return q[dy * pw + dx]; };
        const float p0 = at(0, 0);
        float R, G, B;
        if (c == 1) {
          // Green site: red and blue come from the row/column neighbours of that colour.
          const bool redHorizontal = d.cfa[(gy & 1) * 2 + ((gx + 1) & 1)] == 0;
          const float horiz = (5 * p0 + 4 * (at(-1, 0) + at(1, 0)) - (at(-1, -1) + at(1, -1) + at(-1, 1) + at(1, 1)) -
                               (at(-2, 0) + at(2, 0)) + 0.5f * (at(0, -2) + at(0, 2))) * 0.125f;
          const float vert = (5 * p0 + 4 * (at(0, -1) + at(0, 1)) - (at(-1, -1) + at(1, -1) + at(-1, 1) + at(1, 1)) -
                              (at(0, -2) + at(0, 2)) + 0.5f * (at(-2, 0) + at(2, 0))) * 0.125f;
          G = p0;
          R = redHorizontal ? horiz : vert;
          B = redHorizontal ? vert : horiz;
        } else {
          G = (4 * p0 + 2 * (at(0, -1) + at(0, 1) + at(-1, 0) + at(1, 0)) - (at(0, -2) + at(0, 2) + at(-2, 0) + at(2, 0))) * 0.125f;
          const float other = (6 * p0 + 2 * (at(-1, -1) + at(1, -1) + at(-1, 1) + at(1, 1)) -
                               1.5f * (at(0, -2) + at(0, 2) + at(-2, 0) + at(2, 0))) * 0.125f;
          R = c == 0 ? p0 : other;
          B = c == 2 ? p0 : other;
        }
        toSrgb(d, v, R, G, B, o);
      }
    }
  });
  return out;
}

Result<MutableImagePtr> developHalf(const BayerData& d, const DevelopParams& p) {
  const int w = d.width / 2, h = d.height / 2;
  if (w < 1 || h < 1) return makeError(ErrorCode::InvalidArgument, "image too small");
  auto outR = Image::create(w, h, PixelFormat::RGBA32F, ColorSpace::LinearSRGB);
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  const Develop v = prepare(d, p);
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* o = out->row<float>(y);
      for (int x = 0; x < w; ++x, o += 4) {
        float sum[3] = {0, 0, 0}, cnt[3] = {0, 0, 0};
        for (int k = 0; k < 4; ++k) {
          const int gx = 2 * x + (k & 1), gy = 2 * y + (k >> 1);
          const int c = d.cfa[(gy & 1) * 2 + (gx & 1)];
          sum[c] += sampleAt(d, v, gx, gy);
          cnt[c] += 1;
        }
        toSrgb(d, v, sum[0] / std::max(1.0f, cnt[0]), sum[1] / std::max(1.0f, cnt[1]), sum[2] / std::max(1.0f, cnt[2]), o);
      }
    }
  });
  return out;
}

}  // namespace lightspot
