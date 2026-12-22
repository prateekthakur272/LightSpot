#include "filters/advanced.h"

#include <algorithm>
#include <cmath>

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

inline float enc(float v) { return linearToSrgb(v); }
inline float dec(float v) { return srgbToLinear(std::max(v, 0.0f)); }
inline float smoothstep(float a, float b, float x) {
  const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
float longEdge(const Frame& f) { return static_cast<float>(std::max(f.fullW, f.fullH)); }

// Separable box mean with clamped edges, radius r (window 2r+1), in place. O(1) per pixel.
void boxMean(std::vector<float>& a, int w, int h, int r, std::vector<float>& tmp) {
  if (r < 1) return;
  tmp.resize(a.size());
  const float inv = 1.0f / float(2 * r + 1);
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* s = &a[size_t(y) * w];
      float* d = &tmp[size_t(y) * w];
      double sum = 0;
      for (int k = -r; k <= r; ++k) sum += s[std::clamp(k, 0, w - 1)];
      for (int x = 0; x < w; ++x) {
        d[x] = float(sum) * inv;
        sum += s[std::min(x + r + 1, w - 1)] - s[std::max(x - r, 0)];
      }
    }
  });
  // Vertical pass, parallel over column blocks.
  parallelRows(w, [&](int x0, int x1) {
    for (int x = x0; x < x1; ++x) {
      double sum = 0;
      for (int k = -r; k <= r; ++k) sum += tmp[size_t(std::clamp(k, 0, h - 1)) * w + x];
      for (int y = 0; y < h; ++y) {
        a[size_t(y) * w + x] = float(sum) * inv;
        sum += tmp[size_t(std::min(y + r + 1, h - 1)) * w + x] - tmp[size_t(std::max(y - r, 0)) * w + x];
      }
    }
  }, 16);
}

constexpr int kNlmPatch = 1;   // 3x3 patches

float nlmSigma(float lum) { return 0.0015f + 0.07f * lum; }   // noise level in encoded units that the strength aims at

}  // namespace

// ============================================================================ non-local means

int nlmHalo(const NlmParams& p) { return std::clamp(p.search, 1, 5) + kNlmPatch + 1; }

Result<MutableImagePtr> applyNlmDenoise(const Image& in, const NlmParams& p, const Frame&) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  const float sl = std::clamp(p.luminance / 100.0f, 0.0f, 1.0f), sc = std::clamp(p.color / 100.0f, 0.0f, 1.0f);
  if (sl <= 0 && sc <= 0) return out;
  const int w = in.width(), h = in.height(), R = std::clamp(p.search, 1, 5);
  const size_t n = size_t(w) * h;
  const float detail = std::clamp(p.detail / 100.0f, 0.0f, 1.0f);

  // Opponent space on encoded values: Y, Cr = R-Y, Cb = B-Y.
  std::vector<float> Y(n), Cr(n), Cb(n);
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* px = in.row<float>(y);
      for (int x = 0; x < w; ++x, px += 4) {
        const size_t i = size_t(y) * w + x;
        const float r = enc(px[0]), g = enc(px[1]), b = enc(px[2]);
        Y[i] = kLumaR * r + kLumaG * g + kLumaB * b;
        Cr[i] = r - Y[i]; Cb[i] = b - Y[i];
      }
    }
  });

  // Two filtering strengths from the same patch distances: luma uses hL, chroma a wider hC.
  const float sigL = nlmSigma(std::max(sl, 0.02f)), sigC = nlmSigma(std::max(sc, sl) * 1.6f + 0.1f);
  const float hL2 = std::pow(sigL * (1.3f - 0.9f * detail), 2.0f), hC2 = std::pow(sigC * 1.4f, 2.0f);
  const float offL = 2 * sigL * sigL * 0.5f, offC = 2 * sigC * sigC * 0.5f;   // expected distance of two noisy copies of one patch

  std::vector<float> accY(n, 0.f), accCr(n, 0.f), accCb(n, 0.f), wY(n, 0.f), wC(n, 0.f), D(n), T;
  for (int dy = -R; dy <= R; ++dy) for (int dx = -R; dx <= R; ++dx) {
    if (dx == 0 && dy == 0) continue;
    parallelRows(h, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        const int yy = std::clamp(y + dy, 0, h - 1);
        for (int x = 0; x < w; ++x) {
          const float d = Y[size_t(y) * w + x] - Y[size_t(yy) * w + std::clamp(x + dx, 0, w - 1)];
          D[size_t(y) * w + x] = d * d;
        }
      }
    });
    boxMean(D, w, h, kNlmPatch, T);
    parallelRows(h, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        const int yy = std::clamp(y + dy, 0, h - 1);
        for (int x = 0; x < w; ++x) {
          const size_t i = size_t(y) * w + x, j = size_t(yy) * w + std::clamp(x + dx, 0, w - 1);
          const float d = D[i];
          const float a = sl > 0 ? std::exp(-std::max(d - offL, 0.0f) / hL2) : 0.f;
          const float c = std::exp(-std::max(d - offC, 0.0f) / hC2);
          wY[i] += a; accY[i] += a * Y[j];
          wC[i] += c; accCr[i] += c * Cr[j]; accCb[i] += c * Cb[j];
        }
      }
    });
  }

  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* px = out->row<float>(y);
      for (int x = 0; x < w; ++x, px += 4) {
        const size_t i = size_t(y) * w + x;
        float yy = Y[i], cr = Cr[i], cb = Cb[i];
        if (sl > 0) yy = (Y[i] + accY[i]) / (1.0f + wY[i]) * 1.0f;
        if (sc > 0) {
          const float m = std::min(1.0f, sc * 1.5f);
          cr += ((Cr[i] + accCr[i]) / (1.0f + wC[i]) - cr) * m;
          cb += ((Cb[i] + accCb[i]) / (1.0f + wC[i]) - cb) * m;
        }
        const float r = yy + cr, b = yy + cb, g = (yy - kLumaR * r - kLumaB * b) / kLumaG;
        px[0] = dec(r); px[1] = dec(g); px[2] = dec(b);
      }
    }
  });
  return out;
}

// ============================================================================ deblur (Richardson-Lucy)

namespace {
float deblurSigma(const DeblurParams& p, float le) { return std::clamp(p.radius, 0.3f, 3.0f) * le / 1000.0f; }
int deblurIterations(const DeblurParams& p) { return std::clamp(p.iterations, 1, 12); }
}  // namespace

int deblurHalo(const DeblurParams& p, int W, int H) {
  if (p.amount <= 0) return 0;
  const int one = gaussianBlurHalo(deblurSigma(p, float(std::max(W, H))));
  return 2 * deblurIterations(p) * one + 2;
}

Result<MutableImagePtr> applyDeblur(const Image& in, const DeblurParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  if (p.amount <= 0) return out;
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height();
  const size_t n = size_t(w) * h;
  const float sigma = deblurSigma(p, longEdge(frame));
  const float damp = std::clamp(p.noise / 100.0f, 0.0f, 1.0f) * 0.03f;   // differences below this look like noise

  std::vector<float> d(n);   // observed linear luminance
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* px = in.row<float>(y);
      for (int x = 0; x < w; ++x, px += 4) d[size_t(y) * w + x] = kLumaR * px[0] + kLumaG * px[1] + kLumaB * px[2];
    }
  });
  std::vector<float> u = d, est(n), ratio(n);
  constexpr float eps = 1e-4f;
  for (int it = 0, iters = deblurIterations(p); it < iters; ++it) {
    est = u;
    gaussianBlurPlane(est, w, h, sigma);
    parallelRows(h, [&](int y0, int y1) {
      for (size_t i = size_t(y0) * w; i < size_t(y1) * w; ++i) {
        const float diff = d[i] - est[i];
        const float r = d[i] / (est[i] + eps);
        const float gate = std::fabs(diff) / (std::fabs(diff) + damp + 1e-9f);   // tiny differences are mostly noise
        ratio[i] = 1.0f + std::clamp(r - 1.0f, -0.5f, 1.0f) * gate;
      }
    });
    gaussianBlurPlane(ratio, w, h, sigma);
    parallelRows(h, [&](int y0, int y1) {
      // Accelerated Richardson-Lucy: raising the correction to a power > 1 converges in far fewer iterations.
      for (size_t i = size_t(y0) * w; i < size_t(y1) * w; ++i) u[i] = std::max(0.0f, u[i] * std::pow(std::max(ratio[i], 0.0f), 1.8f));
    });
  }
  const float k = std::clamp(p.amount / 100.0f, 0.0f, 1.0f);
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* px = out->row<float>(y);
      for (int x = 0; x < w; ++x, px += 4) {
        const size_t i = size_t(y) * w + x;
        const float gain = std::pow(std::clamp((u[i] + eps) / (d[i] + eps), 0.25f, 4.0f), k);   // same gain on all channels keeps hue
        px[0] *= gain; px[1] *= gain; px[2] *= gain;
      }
    }
  });
  return out;
}

// ============================================================================ skin smoothing

namespace {
int skinRadiusPx(const SoftenSkinParams& p, float le) {
  return std::max(1, int(std::lround((0.0005f + std::clamp(p.radius, 1.0f, 100.0f) / 100.0f * 0.0145f) * le)));
}

// How skin-like an encoded colour is, 0..1 (classic YCbCr skin region, softened; `tol` widens it).
float skinness(float r, float g, float b, float tol) {
  const float Y = 0.299f * r + 0.587f * g + 0.114f * b;
  const float cb = 0.5f + (-0.168736f * r - 0.331264f * g + 0.5f * b);
  const float cr = 0.5f + (0.5f * r - 0.418688f * g - 0.081312f * b);
  const float soft = 0.02f + 0.07f * tol;
  const float mCb = smoothstep(0.29f - soft, 0.29f + soft * 0.3f, cb) * (1.0f - smoothstep(0.50f - soft * 0.3f, 0.50f + soft, cb));
  const float mCr = smoothstep(0.52f - soft, 0.52f + soft * 0.3f, cr) * (1.0f - smoothstep(0.68f - soft * 0.3f, 0.68f + soft, cr));
  const float order = smoothstep(-0.02f - tol * 0.05f, 0.03f, r - g) * smoothstep(-0.03f, 0.02f + tol * 0.04f, g - b + 0.08f);
  const float bright = smoothstep(0.08f, 0.25f, Y);
  return mCb * mCr * order * bright;
}
}  // namespace

int softenSkinHalo(const SoftenSkinParams& p, int W, int H) {
  if (p.amount <= 0) return 0;
  return 2 * skinRadiusPx(p, float(std::max(W, H))) + 1;
}

Result<MutableImagePtr> applySoftenSkin(const Image& in, const SoftenSkinParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  if (p.amount <= 0) return out;
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height(), r = skinRadiusPx(p, longEdge(frame));
  const size_t n = size_t(w) * h;
  const float eps = std::pow(0.01f + 0.14f * std::clamp(p.smoothness / 100.0f, 0.0f, 1.0f), 2.0f);

  // Guided filter, guide = encoded luminance, filtering each encoded channel (He et al.).
  std::vector<float> I(n), II(n), P[3], IP[3], T;
  for (int c = 0; c < 3; ++c) { P[c].resize(n); IP[c].resize(n); }
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* px = in.row<float>(y);
      for (int x = 0; x < w; ++x, px += 4) {
        const size_t i = size_t(y) * w + x;
        const float v[3] = {enc(px[0]), enc(px[1]), enc(px[2])};
        I[i] = kLumaR * v[0] + kLumaG * v[1] + kLumaB * v[2];
        II[i] = I[i] * I[i];
        for (int c = 0; c < 3; ++c) { P[c][i] = v[c]; IP[c][i] = I[i] * v[c]; }
      }
    }
  });
  std::vector<float> meanI = I, meanII = II, meanP[3] = {P[0], P[1], P[2]}, meanIP[3] = {IP[0], IP[1], IP[2]};
  boxMean(meanI, w, h, r, T); boxMean(meanII, w, h, r, T);
  for (int c = 0; c < 3; ++c) { boxMean(meanP[c], w, h, r, T); boxMean(meanIP[c], w, h, r, T); }
  std::vector<float> A[3], B[3];
  for (int c = 0; c < 3; ++c) {
    A[c].resize(n); B[c].resize(n);
    parallelRows(h, [&](int y0, int y1) {
      for (size_t i = size_t(y0) * w; i < size_t(y1) * w; ++i) {
        const float var = meanII[i] - meanI[i] * meanI[i], cov = meanIP[c][i] - meanI[i] * meanP[c][i];
        A[c][i] = cov / (var + eps);
        B[c][i] = meanP[c][i] - A[c][i] * meanI[i];
      }
    });
    boxMean(A[c], w, h, r, T); boxMean(B[c], w, h, r, T);
  }

  const float amount = std::clamp(p.amount / 100.0f, 0.0f, 1.0f), keep = std::clamp(p.keepDetail / 100.0f, 0.0f, 1.0f);
  const float skinOnly = std::clamp(p.skinOnly / 100.0f, 0.0f, 1.0f), tol = std::clamp(p.tolerance / 100.0f, 0.0f, 1.0f);
  const float k = amount * (1.0f - keep);
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* px = out->row<float>(y);
      for (int x = 0; x < w; ++x, px += 4) {
        const size_t i = size_t(y) * w + x;
        float q[3];
        for (int c = 0; c < 3; ++c) q[c] = A[c][i] * I[i] + B[c][i];
        // The mask comes from the smoothed colour, so speckles in the picture do not break it up.
        const float mask = 1.0f - skinOnly + skinOnly * skinness(q[0], q[1], q[2], tol);
        const float m = k * mask;
        if (m <= 0) continue;
        for (int c = 0; c < 3; ++c) px[c] = dec(P[c][i] + (q[c] - P[c][i]) * m);
      }
    }
  });
  return out;
}

// ============================================================================ red-eye

Result<MutableImagePtr> applyRedEye(const Image& in, const RedEyeParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  if (p.spots.empty()) return out;
  const Frame frame = resolveFrame(fr, in);
  const float W = float(frame.fullW), H = float(frame.fullH), le = std::max(W, H);
  const float sens = std::clamp(p.sensitivity / 100.0f, 0.0f, 1.0f), dark = std::clamp(p.darken / 100.0f, 0.0f, 1.0f);
  const float minRed = 0.25f - 0.17f * sens;   // encoded: how much red above green/blue still counts
  for (const RedEyeSpot& s : p.spots) {
    const float cx = s.x * W, cy = s.y * H, rad = std::max(2.0f, s.radius * le);
    const int x0 = std::max(0, int(std::floor(cx - rad - frame.x0))), x1 = std::min(in.width() - 1, int(std::ceil(cx + rad - frame.x0)));
    const int y0 = std::max(0, int(std::floor(cy - rad - frame.y0))), y1 = std::min(in.height() - 1, int(std::ceil(cy + rad - frame.y0)));
    for (int y = y0; y <= y1; ++y) {
      float* px = out->row<float>(y) + size_t(x0) * 4;
      for (int x = x0; x <= x1; ++x, px += 4) {
        const float d = std::hypot(frame.x0 + x + 0.5f - cx, frame.y0 + y + 0.5f - cy) / rad;
        if (d >= 1.0f) continue;
        const float falloff = 1.0f - smoothstep(0.7f, 1.0f, d);
        const float r = enc(px[0]), g = enc(px[1]), b = enc(px[2]);
        const float red = r - std::max(g, b);
        const float w = falloff * smoothstep(minRed * 0.5f, minRed + 0.1f, red);
        if (w <= 0) continue;
        const float gb = 0.5f * (g + b);
        const float nr = std::min(r, gb) * (1.0f - dark * 0.5f), ng = g * (1.0f - dark * 0.35f), nb = b * (1.0f - dark * 0.35f);
        px[0] = dec(r + (nr - r) * w); px[1] = dec(g + (ng - g) * w); px[2] = dec(b + (nb - b) * w);
      }
    }
  }
  return out;
}

}  // namespace lightspot
