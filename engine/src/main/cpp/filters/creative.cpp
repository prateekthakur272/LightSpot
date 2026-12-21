#include "filters/creative.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "base/parallel.h"
#include "color/color.h"
#include "filters/blur.h"
#include "filters/detail.h"

namespace lightspot {

namespace {

Status requireWorking(const Image& in) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "operation requires linear RGBA32F input");
  return Status::Ok();
}

inline float enc(float v) { return linearToSrgb(v); }
inline float dec(float v) { return srgbToLinear(std::max(v, 0.0f)); }
inline float smoothstep(float a, float b, float x) {
  if (b == a) return x < a ? 0.0f : 1.0f;
  const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float lumaOf(const float* e) { return kLumaR * e[0] + kLumaG * e[1] + kLumaB * e[2]; }
float longEdge(const Frame& f) { return static_cast<float>(std::max(f.fullW, f.fullH)); }
float shortEdge(const Frame& f) { return static_cast<float>(std::min(f.fullW, f.fullH)); }

inline uint32_t hash2(int x, int y, uint32_t seed) {
  uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u ^ seed * 0xC2B2AE3Du;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  return h;
}
inline float noise2(int x, int y, uint32_t seed) { return (hash2(x, y, seed) >> 8) * (2.0f / 16777215.0f) - 1.0f; }
inline float unit2(int x, int y, uint32_t seed) { return (hash2(x, y, seed) >> 8) * (1.0f / 16777215.0f); }

float valueNoise(float x, float y, uint32_t seed) {
  const int xi = static_cast<int>(std::floor(x)), yi = static_cast<int>(std::floor(y));
  const float fx = x - xi, fy = y - yi;
  const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
  const float a = noise2(xi, yi, seed), b = noise2(xi + 1, yi, seed);
  const float c = noise2(xi, yi + 1, seed), d = noise2(xi + 1, yi + 1, seed);
  return lerp(lerp(a, b, sx), lerp(c, d, sx), sy);
}
float fbm(float x, float y, uint32_t seed) {
  float s = 0, amp = 0.5f;
  for (int o = 0; o < 4; ++o, amp *= 0.5f, x *= 2.03f, y *= 2.03f) s += amp * valueNoise(x, y, seed + o * 977u);
  return s / 0.9375f;
}

std::vector<float> lumaPlane(const Image& in) {
  std::vector<float> L(static_cast<size_t>(in.width()) * in.height());
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* p = in.row<float>(y);
      float* d = &L[static_cast<size_t>(y) * in.width()];
      for (int x = 0; x < in.width(); ++x, p += 4) d[x] = kLumaR * enc(p[0]) + kLumaG * enc(p[1]) + kLumaB * enc(p[2]);
    }
  });
  return L;
}

// Encoded channel planes (R,G,B) of the image, optionally blurred.
std::array<std::vector<float>, 3> channelPlanes(const Image& in, float sigma) {
  const size_t n = static_cast<size_t>(in.width()) * in.height();
  std::array<std::vector<float>, 3> pl{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n)};
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* p = in.row<float>(y);
      for (int x = 0; x < in.width(); ++x, p += 4) {
        const size_t i = static_cast<size_t>(y) * in.width() + x;
        for (int c = 0; c < 3; ++c) pl[c][i] = enc(p[c]);
      }
    }
  });
  if (sigma >= 0.5f)
    for (auto& plane : pl) gaussianBlurPlane(plane, in.width(), in.height(), sigma);
  return pl;
}

// out = dec(fn(x, y, encodedRgb)) over a copy of the image. fn edits the encoded RGB in place.
// (x, y) are tile-local; add the frame offset for position-dependent effects.
template <class F>
Result<MutableImagePtr> mapEncoded(const Image& in, F&& fn) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, p += 4) {
        float e[3] = {enc(p[0]), enc(p[1]), enc(p[2])};
        fn(x, y, e);
        p[0] = dec(e[0]); p[1] = dec(e[1]); p[2] = dec(e[2]);
      }
    }
  });
  return out;
}

inline void setSaturation(float* e, float s) {
  const float m = lumaOf(e);
  for (int c = 0; c < 3; ++c) e[c] = m + (e[c] - m) * s;
}
inline float contrastCurve(float v, float c) {  // c -1..1 on encoded 0..1
  v = std::clamp(v, 0.0f, 1.0f);
  return c >= 0 ? lerp(v, smoothstep(0, 1, v), c) : 0.5f + (v - 0.5f) * (1.0f + c * 0.7f);
}
inline float gammaBrightness(float v, float amount) {  // amount -1..1
  return std::pow(std::max(v, 0.0f), std::pow(2.0f, -amount * 0.9f));
}


}  // namespace

// ---------------------------------------------------------------------------------------------
// Tune Image extras

Result<MutableImagePtr> applyBrightness(const Image& in, float amount) {
  const float a = amount / 100.0f;
  return mapEncoded(in, [&](int, int, float* e) { for (int c = 0; c < 3; ++c) e[c] = gammaBrightness(e[c], a); });
}

namespace {
float ambianceSigma(float le) { return 0.03f * le; }
float structureSigma(float le) { return 0.004f * le; }
float tonalSigma(float le) { return 0.012f * le; }
float glowSigma(float le) { return 0.012f * le; }
float hdrSigma1(float le) { return 0.006f * le; }
float hdrSigma2(float le) { return 0.035f * le; }
float dramaSigma(float le) { return 0.02f * le; }
float lensSigma1(const LensBlurParams& p, float le) { return p.strength / 100.0f * 0.012f * le; }
float lensSigma2(const LensBlurParams& p, float le) { return lensSigma1(p, le) * 2.4f; }
int fullLong(int W, int H) { return std::max(W, H); }
}  // namespace

Result<MutableImagePtr> applyAmbiance(const Image& in, float amount, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width();
  std::vector<float> L = lumaPlane(in);
  std::optional<LowPassPlane> own;
  const LowPassPlane& low = acquirePlane(frame, 0, in, ambiancePlanes(frame.fullW, frame.fullH)[0], own);
  const float k = amount / 100.0f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float B = low.at(frame.x0 + x, frame.y0 + y, 0);
    const float shadowW = 1.0f - smoothstep(0.0f, 0.7f, B);
    const float d = k * (0.8f * (L[i] - B) + 0.12f * shadowW * std::fabs(k) + (k > 0 ? 0.06f : -0.06f) * shadowW);
    for (int c = 0; c < 3; ++c) e[c] += d;
    setSaturation(e, 1.0f + k * 0.45f * (0.4f + shadowW));
  });
}
int ambianceHalo(int, int) { return 0; }
std::vector<PlaneRequest> ambiancePlanes(int W, int H) { return {{PlaneSource::Luma, ambianceSigma(static_cast<float>(fullLong(W, H)))}}; }

Result<MutableImagePtr> applyStructure(const Image& in, float amount, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width();
  std::vector<float> L = lumaPlane(in), B = L;
  gaussianBlurPlane(B, w, in.height(), structureSigma(longEdge(frame)));
  const float k = amount / 100.0f * 1.5f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float mid = 1.0f - std::pow(2.0f * std::clamp(L[i], 0.0f, 1.0f) - 1.0f, 2.0f);
    const float d = k * (L[i] - B[i]) * (0.35f + 0.65f * mid);
    for (int c = 0; c < 3; ++c) e[c] += d;
  });
}
int structureHalo(int W, int H) { return gaussianBlurHalo(structureSigma(static_cast<float>(fullLong(W, H)))); }

// ---------------------------------------------------------------------------------------------
// Black & white, Noir

namespace {
struct Mix { float r, g, b; };
Mix mixFor(const std::string& f) {
  if (f == "red") return {1.0f, 0.4f, -0.4f};
  if (f == "orange") return {0.7f, 0.5f, -0.2f};
  if (f == "yellow") return {0.6f, 0.6f, -0.2f};
  if (f == "green") return {0.1f, 0.9f, 0.0f};
  if (f == "blue") return {-0.3f, 0.3f, 1.0f};
  return {0.30f, 0.59f, 0.11f};
}
}  // namespace

std::array<float, 3> blackWhiteMix(const std::string& filter) {
  const Mix m = mixFor(filter);
  return {m.r, m.g, m.b};
}

Result<MutableImagePtr> applyBlackWhite(const Image& in, const BlackWhiteParams& p) {
  const Mix m = mixFor(p.filter);
  const float con = p.contrast / 100.0f, br = p.brightness / 100.0f, t = p.toning / 100.0f, k = std::clamp(p.mix / 100.0f, 0.0f, 1.0f);
  return mapEncoded(in, [&](int, int, float* e) {
    float g = std::clamp(m.r * e[0] + m.g * e[1] + m.b * e[2], 0.0f, 1.0f);
    g = contrastCurve(gammaBrightness(g, br), con);
    const float bw[3] = {std::clamp(g * (1 + 0.22f * t), 0.0f, 1.0f), g, std::clamp(g * (1 - 0.35f * t), 0.0f, 1.0f)};
    for (int c = 0; c < 3; ++c) e[c] = lerp(e[c], bw[c], k);
  });
}

Result<MutableImagePtr> applyNoir(const Image& in, const NoirParams& p, const Frame& fr) {
  const float s = p.strength / 100.0f, wash = p.wash / 100.0f;
  auto bw = mapEncoded(in, [&](int, int, float* e) {
    float g = std::clamp(0.30f * e[0] + 0.59f * e[1] + 0.11f * e[2], 0.0f, 1.0f);
    g = contrastCurve(gammaBrightness(g, -0.25f * s), 0.4f + 0.6f * s);
    g = wash * 0.16f + g * (1.0f - wash * 0.22f);
    e[0] = e[1] = e[2] = g;
  });
  if (!bw) return bw;
  MutableImagePtr cur = bw.take();
  if (p.vignette > 0) {
    auto v = applyVignette(*cur, {-p.vignette * 0.9f, 45, 55, 0}, fr);
    if (!v) return v;
    cur = v.take();
  }
  if (p.grain > 0) {
    auto g = applyGrain(*cur, {p.grain, 30, p.seed}, fr);
    if (!g) return g;
    cur = g.take();
  }
  return cur;
}

// ---------------------------------------------------------------------------------------------
// Glamour glow, tonal contrast, HDR scape, drama

Result<MutableImagePtr> applyGlamourGlow(const Image& in, const GlamourParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  std::optional<LowPassPlane> own;
  const LowPassPlane& low = acquirePlane(frame, 0, in, glamourPlanes(frame.fullW, frame.fullH)[0], own);
  const float glow = p.glow / 100.0f * 0.85f, sat = 1.0f + p.saturation / 100.0f, warm = p.warmth / 100.0f;
  auto out = mapEncoded(in, [&](int x, int y, float* e) {
    for (int c = 0; c < 3; ++c) {
      const float b = std::clamp(low.at(frame.x0 + x, frame.y0 + y, c), 0.0f, 1.0f);
      const float screen = 1.0f - (1.0f - std::clamp(e[c], 0.0f, 1.0f)) * (1.0f - b);
      e[c] = lerp(e[c], screen, glow);
    }
    setSaturation(e, sat);
    e[0] *= 1.0f + warm * 0.12f;
    e[2] *= 1.0f - warm * 0.12f;
  });
  return out;
}
int glamourHalo(int, int) { return 0; }
std::vector<PlaneRequest> glamourPlanes(int W, int H) { return {{PlaneSource::Rgb, glowSigma(static_cast<float>(fullLong(W, H)))}}; }

Result<MutableImagePtr> applyTonalContrast(const Image& in, const TonalContrastParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width();
  std::vector<float> L = lumaPlane(in);
  std::optional<LowPassPlane> own;
  const LowPassPlane& low = acquirePlane(frame, 0, in, tonalContrastPlanes(frame.fullW, frame.fullH)[0], own);
  const float kh = p.high / 100.0f * 1.6f, km = p.mid / 100.0f * 1.6f, kl = p.low / 100.0f * 1.6f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float B = low.at(frame.x0 + x, frame.y0 + y, 0);
    const float wh = smoothstep(0.5f, 0.95f, B), wl = 1.0f - smoothstep(0.05f, 0.5f, B);
    const float wm = std::max(0.0f, 1.0f - wh - wl);
    const float d = (L[i] - B) * (kh * wh + km * wm + kl * wl);
    for (int c = 0; c < 3; ++c) e[c] += d;
  });
}
int tonalContrastHalo(int, int) { return 0; }
std::vector<PlaneRequest> tonalContrastPlanes(int W, int H) { return {{PlaneSource::Luma, tonalSigma(static_cast<float>(fullLong(W, H)))}}; }

Result<MutableImagePtr> applyHdrScape(const Image& in, const HdrParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height();
  std::vector<float> L = lumaPlane(in), B1 = L;
  gaussianBlurPlane(B1, w, h, hdrSigma1(longEdge(frame)));   // fine scale: local, needs a small margin
  std::optional<LowPassPlane> own;
  const LowPassPlane& low2 = acquirePlane(frame, 0, in, hdrPlanes(frame.fullW, frame.fullH)[0], own);   // coarse scale: plane
  const float k = p.strength / 100.0f, sh = p.shadows / 100.0f, sat = 1.0f + p.saturation / 100.0f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float B2 = low2.at(frame.x0 + x, frame.y0 + y, 0);
    const float lift = (1.0f - smoothstep(0.0f, 0.6f, B2)) * sh * 0.22f;
    const float d = k * (0.9f * (L[i] - B1[i]) + 1.1f * (L[i] - B2) * 0.6f) + lift;
    for (int c = 0; c < 3; ++c) e[c] += d;
    setSaturation(e, sat * (1.0f + k * 0.25f));
  });
}
int hdrHalo(int W, int H) { return gaussianBlurHalo(hdrSigma1(static_cast<float>(fullLong(W, H)))); }
std::vector<PlaneRequest> hdrPlanes(int W, int H) { return {{PlaneSource::Luma, hdrSigma2(static_cast<float>(fullLong(W, H)))}}; }

Result<MutableImagePtr> applyDrama(const Image& in, const DramaParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width();
  std::vector<float> L = lumaPlane(in);
  std::optional<LowPassPlane> own;
  const LowPassPlane& low = acquirePlane(frame, 0, in, dramaPlanes(frame.fullW, frame.fullH)[0], own);
  const float k = p.amount / 100.0f, sat = 1.0f + p.saturation / 100.0f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float d = k * 1.3f * (L[i] - low.at(frame.x0 + x, frame.y0 + y, 0));
    for (int c = 0; c < 3; ++c) e[c] = contrastCurve(e[c] + d, k * 0.45f);
    setSaturation(e, sat * (1.0f - 0.3f * k));
  });
}
int dramaHalo(int, int) { return 0; }
std::vector<PlaneRequest> dramaPlanes(int W, int H) { return {{PlaneSource::Luma, dramaSigma(static_cast<float>(fullLong(W, H)))}}; }

// ---------------------------------------------------------------------------------------------
// Lens blur

Result<MutableImagePtr> applyLensBlur(const Image& in, const LensBlurParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float le = longEdge(frame);
  (void)le;
  std::optional<LowPassPlane> own1, own2;
  const auto req = lensBlurPlanes(p, frame.fullW, frame.fullH);
  const LowPassPlane& b1 = acquirePlane(frame, 0, in, req[0], own1);
  const LowPassPlane& b2 = acquirePlane(frame, 1, in, req[1], own2);
  const float ca = std::cos(p.angle * 3.14159265f / 180.0f), sa = std::sin(p.angle * 3.14159265f / 180.0f);
  const float soft = 0.08f + p.transition / 100.0f * 0.9f;
  const float rx = std::max(p.rx, 1e-3f), ry = std::max(p.ry, 1e-3f);
  const float vig = p.vignette / 100.0f * 0.55f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const float dx = (frame.x0 + x + 0.5f - p.cx * frame.fullW) / le;
    const float dy = (frame.y0 + y + 0.5f - p.cy * frame.fullH) / le;
    const float u = dx * ca + dy * sa, v = -dx * sa + dy * ca;
    const float d = p.linear ? std::fabs(v) / rx : std::sqrt((u / rx) * (u / rx) + (v / ry) * (v / ry));
    const float m = smoothstep(1.0f - soft * 0.5f, 1.0f + soft, d);  // 0 = sharp, 1 = fully blurred
    const float t = m * 2.0f;
    for (int c = 0; c < 3; ++c) {
      const float o = e[c];
      const float s1 = b1.at(frame.x0 + x, frame.y0 + y, c);
      e[c] = t < 1.0f ? lerp(o, s1, t) : lerp(s1, b2.at(frame.x0 + x, frame.y0 + y, c), t - 1.0f);
      e[c] *= 1.0f - vig * m;
    }
  });
}
int lensBlurHalo(const LensBlurParams&, int, int) { return 0; }
std::vector<PlaneRequest> lensBlurPlanes(const LensBlurParams& p, int W, int H) {
  const float le = static_cast<float>(fullLong(W, H));
  return {{PlaneSource::Rgb, lensSigma1(p, le)}, {PlaneSource::Rgb, lensSigma2(p, le)}};
}

// ---------------------------------------------------------------------------------------------
// Grunge, grainy film, vintage, retrolux

Result<MutableImagePtr> applyGrunge(const Image& in, const GrungeParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float le = longEdge(frame), t = p.texture / 100.0f, con = p.contrast / 100.0f;
  const float sat = 1.0f + p.saturation / 100.0f;
  const uint32_t seed = static_cast<uint32_t>(p.seed);
  auto out = mapEncoded(in, [&](int x, int y, float* e) {
    const float gx = (frame.x0 + x) / le, gy = (frame.y0 + y) / le;
    const float big = fbm(gx * 6.0f, gy * 6.0f, seed), fine = fbm(gx * 40.0f, gy * 40.0f, seed + 31u);
    const float stain = std::max(0.0f, big - 0.1f);
    const float cx = (frame.x0 + x) / float(frame.fullW) - 0.5f, cy = (frame.y0 + y) / float(frame.fullH) - 0.5f;
    const float edge = smoothstep(0.25f, 0.75f, std::sqrt(cx * cx + cy * cy));
    for (int c = 0; c < 3; ++c) {
      float v = contrastCurve(e[c], con * 0.8f + t * 0.3f);
      v += t * (0.22f * fine + 0.16f * big);        // overlay-ish texture
      v *= 1.0f - t * (0.45f * stain + 0.35f * edge);  // stains and burnt edges
      e[c] = v;
    }
    setSaturation(e, sat * (1.0f - 0.25f * t));
  });
  return out;
}

Result<MutableImagePtr> applyGrainyFilm(const Image& in, const GrainyFilmParams& p, const Frame& fr) {
  const float fade = p.fade / 100.0f, con = p.contrast / 100.0f;
  auto base = mapEncoded(in, [&](int, int, float* e) {
    for (int c = 0; c < 3; ++c) e[c] = contrastCurve(e[c], con) * (1.0f - fade * 0.14f) + fade * 0.1f;
    setSaturation(e, 1.0f - fade * 0.15f);
  });
  if (!base || p.grain <= 0) return base;
  return applyGrain(*base.value(), {p.grain, p.size, p.seed}, fr);
}

Result<MutableImagePtr> applyVintage(const Image& in, const VintageParams& p, const Frame& fr) {
  const float fade = p.fade / 100.0f, warm = p.warmth / 100.0f, sat = 1.0f + p.saturation / 100.0f;
  auto base = mapEncoded(in, [&](int, int, float* e) {
    const float L = std::clamp(lumaOf(e), 0.0f, 1.0f);
    for (int c = 0; c < 3; ++c) e[c] = e[c] * (1.0f - fade * 0.2f) + fade * 0.12f;
    e[0] += warm * 0.07f * L + warm * 0.02f;           // warm highlights
    e[2] -= warm * 0.08f * L;
    e[1] += warm * 0.03f * (1.0f - L);                 // slightly green-teal shadows
    e[2] += warm * 0.03f * (1.0f - L);
    setSaturation(e, sat);
  });
  if (!base || p.vignette <= 0) return base;
  return applyVignette(*base.value(), {-p.vignette * 0.85f, 40, 60, 0}, fr);
}

Result<MutableImagePtr> applyRetrolux(const Image& in, const RetroluxParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float le = longEdge(frame), con = p.contrast / 100.0f, sat = 1.0f + p.saturation / 100.0f;
  const float leak = p.leak / 100.0f, scr = p.scratches / 100.0f;
  const float ang = p.leakAngle * 3.14159265f / 180.0f, ca = std::cos(ang), sa = std::sin(ang);
  const float hd = 0.5f * std::sqrt(float(frame.fullW) * frame.fullW + float(frame.fullH) * frame.fullH);
  const uint32_t seed = static_cast<uint32_t>(p.seed);
  const int cell = std::max(1, static_cast<int>(le / 700.0f));
  auto base = mapEncoded(in, [&](int x, int y, float* e) {
    const int gx = frame.x0 + x, gy = frame.y0 + y;
    const float L = std::clamp(lumaOf(e), 0.0f, 1.0f);
    for (int c = 0; c < 3; ++c) e[c] = contrastCurve(e[c], con) * 0.92f + 0.03f;
    e[0] += 0.05f * L; e[2] -= 0.06f * L;  // warm cast
    setSaturation(e, sat * 1.1f);
    if (leak > 0) {
      const float proj = ((gx - frame.fullW * 0.5f) * ca + (gy - frame.fullH * 0.5f) * sa) / hd;
      const float m = smoothstep(0.35f, 1.1f, proj) * leak;
      const float wob = 0.85f + 0.15f * valueNoise(gx / le * 5.0f, gy / le * 5.0f, seed);
      const float add = m * wob;
      e[0] = 1.0f - (1.0f - e[0]) * (1.0f - 0.95f * add);
      e[1] = 1.0f - (1.0f - e[1]) * (1.0f - 0.42f * add);
      e[2] = 1.0f - (1.0f - e[2]) * (1.0f - 0.12f * add);
    }
    if (scr > 0) {
      const int col = gx / cell;
      if (unit2(col, 7, seed) < scr * 0.012f) {
        const int seg = gy / (cell * 40);
        if (unit2(col, seg, seed + 5u) < 0.5f) for (int c = 0; c < 3; ++c) e[c] += 0.32f;
      }
    }
  });
  if (!base || p.grain <= 0) return base;
  return applyGrain(*base.value(), {p.grain, 25, p.seed}, fr);
}

// ---------------------------------------------------------------------------------------------
// Channel mixer

Result<MutableImagePtr> applyChannelMixer(const Image& in, const ChannelMixerParams& p) {
  float m[3][3];
  for (int o = 0; o < 3; ++o) for (int i = 0; i < 3; ++i) m[o][i] = p.m[o][i] / 100.0f;
  return mapEncoded(in, [&](int, int, float* e) {
    const float r = e[0], g = e[1], b = e[2];
    for (int o = 0; o < 3; ++o) e[o] = std::max(0.0f, m[o][0] * r + m[o][1] * g + m[o][2] * b);
  });
}

// ---------------------------------------------------------------------------------------------
// Halation

std::vector<PlaneRequest> halationPlanes(const HalationParams& p, int W, int H) {
  const float le = static_cast<float>(fullLong(W, H));
  return {{PlaneSource::Highlight, (0.004f + 0.03f * p.radius / 100.0f) * le, p.threshold / 100.0f}};
}
int halationHalo(const HalationParams&, int, int) { return 0; }

Result<MutableImagePtr> applyHalation(const Image& in, const HalationParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  std::optional<LowPassPlane> own;
  const LowPassPlane& glow = acquirePlane(frame, 0, in, halationPlanes(p, frame.fullW, frame.fullH)[0], own);
  // The glow colour: a saturated hue, in linear light.
  const float h = std::fmod(p.hue, 360.0f) / 60.0f;
  const int hi = static_cast<int>(h) % 6;
  const float f = h - std::floor(h), s = p.saturation / 100.0f;
  float c[3];
  switch (hi) {
    case 0: c[0] = 1; c[1] = f; c[2] = 0; break;
    case 1: c[0] = 1 - f; c[1] = 1; c[2] = 0; break;
    case 2: c[0] = 0; c[1] = 1; c[2] = f; break;
    case 3: c[0] = 0; c[1] = 1 - f; c[2] = 1; break;
    case 4: c[0] = f; c[1] = 0; c[2] = 1; break;
    default: c[0] = 1; c[1] = 0; c[2] = 1 - f; break;
  }
  float tint[3];
  for (int k = 0; k < 3; ++k) tint[k] = dec(1.0f + (c[k] - 1.0f) * s);
  const float k = p.amount / 100.0f * 0.45f;
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* q = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, q += 4) {
        const float g = glow.at(frame.x0 + x, frame.y0 + y, 0) * k;
        if (g <= 0.0f) continue;
        for (int ch = 0; ch < 3; ++ch) q[ch] += g * tint[ch];
      }
    }
  });
  return out;
}

// ---------------------------------------------------------------------------------------------
// Frame

Result<MutableImagePtr> applyFrame(const Image& in, const FrameParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float W = static_cast<float>(frame.fullW), H = static_cast<float>(frame.fullH);
  const float bw = p.width / 100.0f * shortEdge(frame);
  const bool polaroid = p.style == "polaroid", rounded = p.style == "rounded", dbl = p.style == "double";
  const float bottom = polaroid ? bw * 3.0f : bw;
  const float rr = rounded ? std::min(bw * 1.6f, 0.5f * std::min(W - 2 * bw, H - bw - bottom)) : 0.0f;
  const float col[3] = {dec(p.r), dec(p.g), dec(p.b)};
  const float lw = std::max(1.0f, bw * 0.1f), gap = bw * 0.55f;
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* px = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, px += 4) {
        const float gx = frame.x0 + x + 0.5f, gy = frame.y0 + y + 0.5f;
        // Signed distance to the rounded window rectangle (negative inside).
        const float cxw = (bw + (W - bw)) * 0.5f, cyw = (bw + (H - bottom)) * 0.5f;
        const float hx = (W - 2 * bw) * 0.5f - rr, hy = (H - bw - bottom) * 0.5f - rr;
        const float qx = std::fabs(gx - cxw) - hx, qy = std::fabs(gy - cyw) - hy;
        const float sd = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) +
                         std::min(std::max(qx, qy), 0.0f) - rr;
        float cover = std::clamp(0.5f - sd, 0.0f, 1.0f);  // 1 = photo visible
        float line = 0;
        if (dbl) {
          const float hx2 = hx - gap, hy2 = hy - gap;
          const float ax = std::fabs(gx - cxw) - hx2, ay = std::fabs(gy - cyw) - hy2;
          const float sd2 = std::sqrt(std::max(ax, 0.0f) * std::max(ax, 0.0f) + std::max(ay, 0.0f) * std::max(ay, 0.0f)) +
                            std::min(std::max(ax, ay), 0.0f);
          line = std::clamp(0.5f - (std::fabs(sd2) - lw * 0.5f), 0.0f, 1.0f) * cover;
        }
        for (int c = 0; c < 3; ++c) {
          float v = lerp(col[c], px[c], cover);
          px[c] = lerp(v, col[c], line);
        }
      }
    }
  });
  return out;
}

// ---------------------------------------------------------------------------------------------
// Perspective

namespace {

inline void sampleBilinear(const Image& in, float fx, float fy, float* dst) {
  const int W = in.width(), H = in.height();
  fx = std::clamp(fx - 0.5f, 0.0f, float(W - 1));
  fy = std::clamp(fy - 0.5f, 0.0f, float(H - 1));
  const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
  const int x1 = std::min(x0 + 1, W - 1), y1 = std::min(y0 + 1, H - 1);
  const float tx = fx - x0, ty = fy - y0;
  const float* a = in.row<float>(y0) + x0 * 4; const float* b = in.row<float>(y0) + x1 * 4;
  const float* c = in.row<float>(y1) + x0 * 4; const float* d = in.row<float>(y1) + x1 * 4;
  for (int k = 0; k < 4; ++k) dst[k] = lerp(lerp(a[k], b[k], tx), lerp(c[k], d[k], tx), ty);
}

struct Persp {
  float m[9];  // row-major rotation
  float f;
  // Output offset from centre (pixels, already divided by zoom) -> source offset from centre.
  bool map(float ox, float oy, float& sx, float& sy) const {
    const float rx = m[0] * ox + m[1] * oy + m[2] * f;
    const float ry = m[3] * ox + m[4] * oy + m[5] * f;
    const float rz = m[6] * ox + m[7] * oy + m[8] * f;
    if (rz <= 1e-4f * f) return false;
    sx = f * rx / rz;
    sy = f * ry / rz;
    return true;
  }
};

Persp makePersp(float vertical, float horizontal, float rotate, float f) {
  const float rad = 3.14159265f / 180.0f;
  const float pitch = vertical / 100.0f * 30.0f * rad, yaw = horizontal / 100.0f * 30.0f * rad, roll = rotate * rad;
  const float cp = std::cos(pitch), sp = std::sin(pitch), cy = std::cos(yaw), sy = std::sin(yaw), cr = std::cos(roll), sr = std::sin(roll);
  const float Rx[9] = {1, 0, 0, 0, cp, -sp, 0, sp, cp};
  const float Ry[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy};
  const float Rz[9] = {cr, -sr, 0, sr, cr, 0, 0, 0, 1};
  auto mul = [](const float* a, const float* b, float* o) {
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) o[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
  };
  float t[9], r[9];
  mul(Ry, Rx, t);
  mul(t, Rz, r);
  Persp p;
  std::copy(r, r + 9, p.m);
  p.f = f;
  return p;
}

}  // namespace

Result<MutableImagePtr> applyPerspective(const Image& in, float vertical, float horizontal, float rotate, float scale) {
  if (Status s = requireWorking(in); !s) return s.error();
  const int W = in.width(), H = in.height();
  const float hw = W * 0.5f, hh = H * 0.5f;
  const Persp P0 = makePersp(vertical, horizontal, rotate, static_cast<float>(std::max(W, H)) * 1.1f);
  // Rotating the view moves the middle of the picture (by f * tan(angle) for a pitch). A perspective correction should
  // keep the picture where it is, so shift the mapping until the centre maps to the centre again.
  float cx0 = 0, cy0 = 0;
  if (!P0.map(0, 0, cx0, cy0)) return makeError(ErrorCode::InvalidArgument, "perspective angle is too large");
  auto mapShifted = [&](float ox, float oy, float& sx, float& sy) {
    if (!P0.map(ox, oy, sx, sy)) return false;
    sx -= cx0; sy -= cy0;
    return true;
  };
  auto fits = [&](float zoom) {  // do the output corners (zoomed out by `zoom`) land inside the source?
    for (int sx = -1; sx <= 1; sx += 2)
      for (int sy = -1; sy <= 1; sy += 2) {
        float mx, my;
        if (!mapShifted(sx * hw / zoom, sy * hh / zoom, mx, my)) return false;
        if (std::fabs(mx) > hw || std::fabs(my) > hh) return false;
      }
    return true;
  };
  float lo = 1.0f, hi = 8.0f;
  if (!fits(lo)) {
    if (!fits(hi)) hi = 64.0f;
    for (int i = 0; i < 40; ++i) { const float mid = 0.5f * (lo + hi); (fits(mid) ? hi : lo) = mid; }
    lo = hi;
  }
  const float zoom = lo * std::clamp(scale, 50.0f, 150.0f) / 100.0f;
  auto outR = Image::create(W, H, in.format(), in.colorSpace(), in.alphaMode());
  if (!outR) return outR.error();
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());
  parallelRows(H, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = out->row<float>(y);
      for (int x = 0; x < W; ++x, d += 4) {
        float sx, sy;
        if (!mapShifted((x + 0.5f - hw) / zoom, (y + 0.5f - hh) / zoom, sx, sy)) { d[0] = d[1] = d[2] = 0; d[3] = 1; continue; }
        sampleBilinear(in, sx + hw, sy + hh, d);
      }
    }
  });
  return out;
}

// ---------------------------------------------------------------------------------------------
// Expand

void expandedSize(const ExpandParams& p, int W, int H, int& outW, int& outH) {
  auto px = [](float f, int n) { return static_cast<int>(std::lround(std::clamp(f, 0.0f, 1.0f) * n)); };
  outW = W + px(p.left, W) + px(p.right, W);
  outH = H + px(p.top, H) + px(p.bottom, H);
}

Result<MutableImagePtr> applyExpand(const Image& in, const ExpandParams& p) {
  if (Status s = requireWorking(in); !s) return s.error();
  const int W = in.width(), H = in.height();
  int oW, oH;
  expandedSize(p, W, H, oW, oH);
  if (static_cast<int64_t>(oW) * oH > kMaxPixels) return makeError(ErrorCode::InvalidArgument, "expanded image is too large");
  const int offX = static_cast<int>(std::lround(std::clamp(p.left, 0.0f, 1.0f) * W));
  const int offY = static_cast<int>(std::lround(std::clamp(p.top, 0.0f, 1.0f) * H));
  auto outR = Image::create(oW, oH, in.format(), in.colorSpace(), in.alphaMode());
  if (!outR) return outR.error();
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());
  const bool solid = p.fill == "color";
  const float col[3] = {dec(p.r), dec(p.g), dec(p.b)};
  auto reflect = [](int v, int n) {  // mirror about the edges, repeating
    if (n == 1) return 0;
    const int period = 2 * (n - 1);
    v %= period;
    if (v < 0) v += period;
    return v < n ? v : period - v;
  };
  parallelRows(oH, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = out->row<float>(y);
      const int sy = y - offY;
      for (int x = 0; x < oW; ++x, d += 4) {
        const int sx = x - offX;
        const bool inside = sx >= 0 && sx < W && sy >= 0 && sy < H;
        if (!inside && solid) { d[0] = col[0]; d[1] = col[1]; d[2] = col[2]; d[3] = 1; continue; }
        const float* s = in.row<float>(reflect(sy, H)) + reflect(sx, W) * 4;
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
      }
    }
  });
  if (p.fill == "smart") {
    // Progressively blur the synthetic area: close to the photo it stays recognisable, far away it is smooth.
    const float le = static_cast<float>(std::max(oW, oH));
    auto bl = channelPlanes(*out, 0.02f * le);
    parallelRows(oH, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        float* d = out->row<float>(y);
        const int sy = y - offY;
        for (int x = 0; x < oW; ++x, d += 4) {
          const int sx = x - offX;
          const float dx = sx < 0 ? -sx : (sx >= W ? sx - W + 1 : 0);
          const float dy = sy < 0 ? -sy : (sy >= H ? sy - H + 1 : 0);
          const float dist = std::sqrt(dx * dx + dy * dy);
          if (dist <= 0) continue;
          const float t = smoothstep(0.0f, 0.06f * le, dist) * 0.9f + 0.1f;
          const size_t i = static_cast<size_t>(y) * oW + x;
          for (int c = 0; c < 3; ++c) d[c] = lerp(d[c], dec(bl[c][i]), t);
        }
      }
    });
  }
  return out;
}

// ---------------------------------------------------------------------------------------------
// Heal

namespace {

struct Pix { float c[3]; };

// Mean encoded colour and variance of an annulus [r0, r1] around (cx, cy); false if it leaves the image.
bool ringStats(const Image& img, float cx, float cy, float r0, float r1, float mean[3], float* energy) {
  const int W = img.width(), H = img.height();
  if (cx - r1 < 0 || cy - r1 < 0 || cx + r1 >= W || cy + r1 >= H) return false;
  double acc[3] = {0, 0, 0}, sq = 0;
  int n = 0;
  const int x0 = int(cx - r1), x1 = int(cx + r1), y0 = int(cy - r1), y1 = int(cy + r1);
  for (int y = y0; y <= y1; ++y) {
    const float* row = img.row<float>(y);
    for (int x = x0; x <= x1; ++x) {
      const float d = std::hypot(x - cx, y - cy);
      if (d < r0 || d > r1) continue;
      const float* p = row + x * 4;
      const float e[3] = {enc(p[0]), enc(p[1]), enc(p[2])};
      for (int c = 0; c < 3; ++c) acc[c] += e[c];
      sq += double(lumaOf(e)) * lumaOf(e);
      ++n;
    }
  }
  if (n == 0) return false;
  for (int c = 0; c < 3; ++c) mean[c] = static_cast<float>(acc[c] / n);
  const float ml = lumaOf(mean);
  if (energy) *energy = static_cast<float>(sq / n) - ml * ml;
  return true;
}

}  // namespace

Result<MutableImagePtr> applyHeal(const Image& in, const std::vector<HealSpot>& spots) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  const int W = in.width(), H = in.height();
  const float le = static_cast<float>(std::max(W, H));
  for (const HealSpot& sp : spots) {
    const float cx = sp.x * W, cy = sp.y * H;
    const float r = std::max(2.0f, sp.radius * le);
    const float outerR = r * 1.35f;
    float tMean[3];
    // Ring around the spot (what the patch has to match).
    float tEnergy = 0;
    if (!ringStats(*out, cx, cy, r * 1.05f, outerR * 1.25f, tMean, &tEnergy)) {
      // Spot touches the border: compare against whatever is inside by using a smaller ring.
      if (!ringStats(*out, std::clamp(cx, outerR, W - 1 - outerR), std::clamp(cy, outerR, H - 1 - outerR), r * 1.05f, outerR, tMean, &tEnergy)) continue;
    }
    float sxc = sp.sx * W, syc = sp.sy * H;
    if (sp.autoSource) {
      float best = 1e30f;
      sxc = cx; syc = cy;
      for (float dist : {2.4f, 3.4f, 4.6f})
        for (int a = 0; a < 16; ++a) {
          const float ang = a * 3.14159265f / 8.0f;
          const float qx = cx + std::cos(ang) * dist * r, qy = cy + std::sin(ang) * dist * r;
          float m[3], en = 0;
          if (!ringStats(*out, qx, qy, 0.0f, outerR, m, &en)) continue;
          float dm = 0;
          for (int c = 0; c < 3; ++c) dm += std::fabs(m[c] - tMean[c]);
          const float cost = dm + 2.0f * std::sqrt(std::max(en, 0.0f)) + 0.01f * dist;
          if (cost < best) { best = cost; sxc = qx; syc = qy; }
        }
      if (sxc == cx && syc == cy) continue;
    }
    // Colour correction: match the source ring mean to the target ring mean.
    float sMean[3];
    if (!ringStats(*out, std::clamp(sxc, outerR, W - 1 - outerR), std::clamp(syc, outerR, H - 1 - outerR), r * 1.05f, outerR * 1.25f, sMean, nullptr))
      continue;
    const float off[3] = {tMean[0] - sMean[0], tMean[1] - sMean[1], tMean[2] - sMean[2]};
    const int x0 = std::max(0, int(cx - outerR)), x1 = std::min(W - 1, int(cx + outerR) + 1);
    const int y0 = std::max(0, int(cy - outerR)), y1 = std::min(H - 1, int(cy + outerR) + 1);
    std::vector<float> patch(static_cast<size_t>(x1 - x0 + 1) * (y1 - y0 + 1) * 4);
    const size_t pw = static_cast<size_t>(x1 - x0 + 1);
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) {
        float s[4];
        sampleBilinear(*out, x + 0.5f + (sxc - cx), y + 0.5f + (syc - cy), s);
        float* d = &patch[((y - y0) * pw + (x - x0)) * 4];
        for (int c = 0; c < 3; ++c) d[c] = enc(s[c]) + off[c];
      }
    for (int y = y0; y <= y1; ++y) {
      float* row = out->row<float>(y);
      for (int x = x0; x <= x1; ++x) {
        const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
        const float w = 1.0f - smoothstep(r * 0.75f, outerR, d);
        if (w <= 0) continue;
        float* px = row + x * 4;
        const float* s = &patch[((y - y0) * pw + (x - x0)) * 4];
        for (int c = 0; c < 3; ++c) px[c] = lerp(px[c], dec(s[c]), w);
      }
    }
  }
  return out;
}

}  // namespace lightspot
