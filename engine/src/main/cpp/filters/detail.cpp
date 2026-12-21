#include "filters/detail.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "base/parallel.h"
#include "color/color.h"
#include "filters/blur.h"

namespace lightspot {

namespace {

Status requireWorking(const Image& in) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "operation requires linear RGBA32F input");
  return Status::Ok();
}

Result<MutableImagePtr> copyOf(const Image& in) { return in.clone(); }

inline float enc(float v) { return linearToSrgb(v); }
inline float dec(float v) { return srgbToLinear(std::max(v, 0.0f)); }
inline float smoothstep(float a, float b, float x) {
  const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

float longEdge(const Frame& f) { return static_cast<float>(std::max(f.fullW, f.fullH)); }

// Blur scales shared by the filters and their halo calculations, so the two cannot drift apart.
float sharpenSigma(const SharpenParams& p, float le) { return std::max(0.3f, p.radius) * le / 1000.0f; }
float claritySigma(float le) { return 0.015f * le; }
float denoiseLumaSigma(float le) { return std::max(0.8f, 0.0012f * le); }
float denoiseChromaSigma(float color, float le) { return color / 100.0f * 0.006f * le; }

// Encoded luma plane.
std::vector<float> lumaPlane(const Image& in) {
  std::vector<float> L(static_cast<size_t>(in.width()) * in.height());
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* p = in.row<float>(y);
      float* d = &L[static_cast<size_t>(y) * in.width()];
      for (int x = 0; x < in.width(); ++x, p += 4)
        d[x] = kLumaR * enc(p[0]) + kLumaG * enc(p[1]) + kLumaB * enc(p[2]);
    }
  });
  return L;
}

// out = dec(enc(in) + delta(x,y)) on every channel, where delta comes from fn.
template <class F>
Result<MutableImagePtr> addEncodedDelta(const Image& in, F&& fn) {
  auto outR = copyOf(in);
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, p += 4) {
        const float d = fn(x, y, p);
        if (d == 0.0f) continue;
        for (int c = 0; c < 3; ++c) p[c] = dec(enc(p[c]) + d);
      }
    }
  });
  return out;
}

inline uint32_t hash2(int x, int y, uint32_t seed) {
  uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u ^ seed * 0xC2B2AE3Du;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  return h;
}
inline float noise2(int x, int y, uint32_t seed) { return (hash2(x, y, seed) >> 8) * (2.0f / 16777215.0f) - 1.0f; }

}  // namespace

int sharpenHalo(const SharpenParams& p, int W, int H) {
  return gaussianBlurHalo(sharpenSigma(p, static_cast<float>(std::max(W, H))));
}
int clarityHalo(int, int) { return 0; }  // the low-frequency layer comes as a whole-image plane
std::vector<PlaneRequest> clarityPlanes(int W, int H) {
  return {{PlaneSource::Luma, claritySigma(static_cast<float>(std::max(W, H)))}};
}
int denoiseHalo(float luminance, float color, int W, int H) {
  const float le = static_cast<float>(std::max(W, H));
  int halo = luminance > 0 ? gaussianBlurHalo(denoiseLumaSigma(le)) : 0;
  if (color > 0) halo = std::max(halo, gaussianBlurHalo(denoiseChromaSigma(color, le)));
  return halo;
}

Result<MutableImagePtr> applySharpen(const Image& in, const SharpenParams& sp, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height();
  std::vector<float> L = lumaPlane(in), B = L;
  gaussianBlurPlane(B, w, h, sharpenSigma(sp, longEdge(frame)));
  const float k = sp.amount / 100.0f * 1.5f;
  const float thr = sp.threshold / 100.0f * 0.1f;
  return addEncodedDelta(in, [&](int x, int y, float*) {
    const size_t i = static_cast<size_t>(y) * w + x;
    float d = L[i] - B[i];
    if (thr > 0) d *= smoothstep(0.0f, thr, std::fabs(d));
    return k * d;
  });
}

Result<MutableImagePtr> applyClarity(const Image& in, float amount, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width();
  std::vector<float> L = lumaPlane(in);
  std::optional<LowPassPlane> own;
  const LowPassPlane& low = acquirePlane(frame, 0, in, clarityPlanes(frame.fullW, frame.fullH)[0], own);
  const float k = amount / 100.0f * 0.8f;
  return addEncodedDelta(in, [&](int x, int y, float*) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float mid = 1.0f - std::pow(2.0f * std::clamp(L[i], 0.0f, 1.0f) - 1.0f, 2.0f);  // midtone weight
    return k * (L[i] - low.at(frame.x0 + x, frame.y0 + y, 0)) * mid;
  });
}

Result<MutableImagePtr> applyDenoise(const Image& in, float luminance, float color, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height();
  const size_t n = static_cast<size_t>(w) * h;
  const float le = longEdge(frame);
  const float sl = luminance / 100.0f, sc = color / 100.0f;

  // Opponent space in encoded values: Y, Cr = R-Y, Cb = B-Y.
  std::vector<float> Y(n), Cr(n), Cb(n);
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* p = in.row<float>(y);
      for (int x = 0; x < w; ++x, p += 4) {
        const size_t i = static_cast<size_t>(y) * w + x;
        const float r = enc(p[0]), g = enc(p[1]), b = enc(p[2]);
        Y[i] = kLumaR * r + kLumaG * g + kLumaB * b;
        Cr[i] = r - Y[i]; Cb[i] = b - Y[i];
      }
    }
  });

  std::vector<float> Yb = Y;
  gaussianBlurPlane(Yb, w, h, denoiseLumaSigma(le));  // fine-grain smoothing scale
  std::vector<float> Cr2 = Cr, Cb2 = Cb, Yc = Y;
  if (sc > 0) {
    const float sigma = denoiseChromaSigma(color, le);
    gaussianBlurPlane(Cr2, w, h, sigma);
    gaussianBlurPlane(Cb2, w, h, sigma);
    gaussianBlurPlane(Yc, w, h, sigma);
  }

  auto outR = copyOf(in);
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  const float tl = 0.01f + 0.05f * sl;
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      for (int x = 0; x < w; ++x, p += 4) {
        const size_t i = static_cast<size_t>(y) * w + x;
        float yy = Y[i], cr = Cr[i], cb = Cb[i];
        if (sl > 0) {
          const float wgt = std::clamp(1.0f - std::fabs(Y[i] - Yb[i]) / tl, 0.0f, 1.0f) * sl;
          yy += (Yb[i] - Y[i]) * wgt;
        }
        if (sc > 0) {  // blur chroma only where luma is locally flat, so colour doesn't bleed over edges
          const float wgt = std::clamp(1.0f - std::fabs(Y[i] - Yc[i]) / 0.08f, 0.0f, 1.0f) * std::min(1.0f, sc * 1.5f);
          cr += (Cr2[i] - cr) * wgt;
          cb += (Cb2[i] - cb) * wgt;
        }
        const float r = yy + cr, b = yy + cb;
        const float g = (yy - kLumaR * r - kLumaB * b) / kLumaG;
        p[0] = dec(r); p[1] = dec(g); p[2] = dec(b);
      }
    }
  });
  return out;
}

Result<MutableImagePtr> applyVignette(const Image& in, const VignetteParams& vp, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float W = static_cast<float>(frame.fullW), H = static_cast<float>(frame.fullH), L = std::max(W, H);
  const float cornerCirc = std::sqrt(W * W + H * H) / L;
  const float mid = vp.midpoint / 100.0f, fe = std::max(0.05f, vp.feather / 100.0f);
  const float round = (vp.roundness + 100.0f) / 200.0f;
  const float stops = vp.amount / 100.0f * 2.0f;
  auto outR = copyOf(in);
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      const float v = (frame.y0 + y + 0.5f) / H * 2 - 1;
      for (int x = 0; x < in.width(); ++x, p += 4) {
        const float u = (frame.x0 + x + 0.5f) / W * 2 - 1;
        const float rFrame = std::sqrt(u * u + v * v) / 1.41421356f;
        const float rCirc = std::sqrt((u * W / L) * (u * W / L) + (v * H / L) * (v * H / L)) / cornerCirc;
        const float r = rFrame + (rCirc - rFrame) * round;
        const float g = std::exp2(stops * smoothstep(mid, mid + fe, r));
        p[0] *= g; p[1] *= g; p[2] *= g;
      }
    }
  });
  return out;
}

Result<MutableImagePtr> applyGrain(const Image& in, const GrainParams& gp, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float cell = std::max(1.0f, (0.6f + gp.size / 100.0f * 3.0f) * longEdge(frame) / 1500.0f);
  const float k = gp.amount / 100.0f * 0.12f;
  const uint32_t seed = static_cast<uint32_t>(gp.seed);
  return addEncodedDelta(in, [&](int x, int y, float* p) {
    const float fx = (frame.x0 + x + 0.5f) / cell, fy = (frame.y0 + y + 0.5f) / cell;
    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
    const float tx = fx - ix, ty = fy - iy;
    const float sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    const float a = noise2(ix, iy, seed), b = noise2(ix + 1, iy, seed);
    const float c = noise2(ix, iy + 1, seed), d = noise2(ix + 1, iy + 1, seed);
    const float n = (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
    const float Y = std::clamp(enc(kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2]), 0.0f, 1.0f);
    return k * n * (0.15f + 4.0f * Y * (1.0f - Y));  // strongest in midtones
  });
}

}  // namespace lightspot
