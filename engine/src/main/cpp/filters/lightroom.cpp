#include "filters/lightroom.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "base/parallel.h"
#include "color/color.h"
#include "filters/blur.h"
#include "filters/filters.h"

namespace lightspot {

namespace {

constexpr float kPi = 3.14159265f;

Status requireWorking(const Image& in) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "operation requires linear RGBA32F input");
  return Status::Ok();
}

inline float enc(float v) { return linearToSrgb(v); }
inline float dec(float v) { return srgbToLinear(std::max(v, 0.0f)); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstep(float a, float b, float x) {
  if (b == a) return x < a ? 0.0f : 1.0f;
  const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
inline float lumaOf(const float* e) { return kLumaR * e[0] + kLumaG * e[1] + kLumaB * e[2]; }
float longEdge(const Frame& f) { return static_cast<float>(std::max(f.fullW, f.fullH)); }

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

// out = dec(fn(x, y, encodedRgb)) over a copy of the image; fn edits the encoded RGB in place.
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

}  // namespace

// ---------------------------------------------------------------------------------------------
// Colour grading

namespace {

// A luma-neutral chroma direction for a hue, scaled so its largest component is 1.
std::array<float, 3> tintVector(float hueDeg) {
  float h = std::fmod(hueDeg, 360.0f);
  if (h < 0) h += 360.0f;
  h /= 60.0f;
  const int i = static_cast<int>(h) % 6;
  const float f = h - std::floor(h);
  float r = 0, g = 0, b = 0;
  switch (i) {
    case 0: r = 1; g = f; b = 0; break;
    case 1: r = 1 - f; g = 1; b = 0; break;
    case 2: r = 0; g = 1; b = f; break;
    case 3: r = 0; g = 1 - f; b = 1; break;
    case 4: r = f; g = 0; b = 1; break;
    default: r = 1; g = 0; b = 1 - f; break;
  }
  const float Y = kLumaR * r + kLumaG * g + kLumaB * b;
  std::array<float, 3> v = {r - Y, g - Y, b - Y};
  const float m = std::max({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2]), 1e-3f});
  return {v[0] / m, v[1] / m, v[2] / m};
}

// Weights of shadows / midtones / highlights at encoded luma L; they sum to 1.
void rangeWeights(float L, float blending, float balance, float w[3]) {
  const float shift = balance / 100.0f * 0.25f, bw = 0.04f + 0.30f * blending / 100.0f;
  const float p1 = 0.33f - shift, p2 = 0.67f - shift;
  const float ws = 1.0f - smoothstep(p1 - bw, p1 + bw, L), wh = smoothstep(p2 - bw, p2 + bw, L);
  const float wm = std::max(0.0f, 1.0f - ws - wh);
  const float sum = ws + wm + wh;
  w[0] = ws / sum; w[1] = wm / sum; w[2] = wh / sum;
}

}  // namespace

Result<MutableImagePtr> applyColorGrading(const Image& in, const ColorGradingParams& p) {
  const GradingWheel* wheels[4] = {&p.shadows, &p.midtones, &p.highlights, &p.global};
  std::array<float, 3> tint[4];
  for (int k = 0; k < 4; ++k) tint[k] = tintVector(wheels[k]->hue);
  return mapEncoded(in, [&](int, int, float* e) {
    const float L = std::clamp(lumaOf(e), 0.0f, 1.0f);
    float w[4];
    rangeWeights(L, p.blending, p.balance, w);
    w[3] = 1.0f;
    for (int k = 0; k < 4; ++k) {
      const GradingWheel& wh = *wheels[k];
      if (wh.isNeutral()) continue;
      const float sat = wh.sat / 100.0f * (k == 3 ? 0.22f : 0.30f), lum = wh.lum / 100.0f * 0.25f;
      for (int c = 0; c < 3; ++c) e[c] += w[k] * (sat * tint[k][c] + lum);
    }
  });
}

// ---------------------------------------------------------------------------------------------
// Calibration

namespace {

// A primary (a unit RGB vector) with its chroma rotated about the grey axis by `hue` degrees and scaled by `sat`.
std::array<float, 3> adjustPrimary(std::array<float, 3> v, float hueDeg, float satScale) {
  const float mean = (v[0] + v[1] + v[2]) / 3.0f;
  const float c[3] = {v[0] - mean, v[1] - mean, v[2] - mean};
  const float a = hueDeg * kPi / 180.0f, cs = std::cos(a), sn = std::sin(a);   // + moves red towards yellow, green towards cyan, blue towards magenta
  const float k = 1.0f / std::sqrt(3.0f);   // unit grey axis (k, k, k)
  const float cross[3] = {k * (c[2] - c[1]), k * (c[0] - c[2]), k * (c[1] - c[0])};   // axis x c
  std::array<float, 3> out;
  for (int i = 0; i < 3; ++i) out[i] = mean + satScale * (c[i] * cs + cross[i] * sn);
  return out;
}

}  // namespace

Result<MutableImagePtr> applyCalibration(const Image& in, const CalibrationParams& p) {
  const float maxHue = 30.0f;   // degrees at 100
  const auto r = adjustPrimary({1, 0, 0}, p.redHue / 100.0f * maxHue, 1.0f + p.redSat / 100.0f);
  const auto g = adjustPrimary({0, 1, 0}, p.greenHue / 100.0f * maxHue, 1.0f + p.greenSat / 100.0f);
  const auto b = adjustPrimary({0, 0, 1}, p.blueHue / 100.0f * maxHue, 1.0f + p.blueSat / 100.0f);
  // Columns are the new primaries; rows are scaled so white stays white.
  float m[9] = {r[0], g[0], b[0], r[1], g[1], b[1], r[2], g[2], b[2]};
  for (int i = 0; i < 3; ++i) {
    const float w = m[i * 3] + m[i * 3 + 1] + m[i * 3 + 2];
    const float inv = std::fabs(w) > 1e-4f ? 1.0f / w : 1.0f;
    for (int j = 0; j < 3; ++j) m[i * 3 + j] *= inv;
  }
  const float tint = p.shadowsTint / 100.0f * 0.18f;
  auto outR = in.clone();
  if (Status s = requireWorking(in); !s) return s.error();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* q = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, q += 4) {
        const float R = q[0], G = q[1], B = q[2];
        float nr = m[0] * R + m[1] * G + m[2] * B, ng = m[3] * R + m[4] * G + m[5] * B, nb = m[6] * R + m[7] * G + m[8] * B;
        if (tint != 0.0f) {   // green <-> magenta, strongest in the shadows
          const float L = std::clamp(enc(std::max(0.0f, kLumaR * nr + kLumaG * ng + kLumaB * nb)), 0.0f, 1.0f);
          ng *= 1.0f - tint * (1.0f - smoothstep(0.0f, 0.55f, L));
        }
        q[0] = std::max(nr, 0.0f); q[1] = std::max(ng, 0.0f); q[2] = std::max(nb, 0.0f);
      }
    }
  });
  return out;
}

// ---------------------------------------------------------------------------------------------
// Dehaze

std::vector<PlaneRequest> dehazePlanes(int W, int H) {
  return {{PlaneSource::DarkChannel, 0.012f * static_cast<float>(std::max(W, H))}};
}

Result<MutableImagePtr> applyDehaze(const Image& in, float amount, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const float a = amount / 100.0f;
  if (a >= 0.0f) {
    std::optional<LowPassPlane> own;
    const LowPassPlane& dark = acquirePlane(frame, 0, in, dehazePlanes(frame.fullW, frame.fullH)[0], own);
    // Atmospheric light: bright, and never darker than a hazy sky would be.
    float A[3];
    for (int c = 0; c < 3; ++c) A[c] = std::clamp(dark.aux[c], 0.35f, 1.0f);
    const float Alum = kLumaR * A[0] + kLumaG * A[1] + kLumaB * A[2];
    const float omega = 0.92f * a;
    auto outR = in.clone();
    if (!outR) return outR;
    MutableImagePtr out = outR.take();
    parallelRows(in.height(), [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        float* p = out->row<float>(y);
        for (int x = 0; x < in.width(); ++x, p += 4) {
          const float d = dark.at(frame.x0 + x, frame.y0 + y, 0);
          const float t = std::max(0.12f, 1.0f - omega * d / Alum);   // transmission
          float J[3];
          for (int c = 0; c < 3; ++c) J[c] = std::max(0.0f, (p[c] - A[c]) / t + A[c]);
          // Removing the veil also removes colour: put some saturation back, as Lightroom's slider does.
          const float Y = kLumaR * J[0] + kLumaG * J[1] + kLumaB * J[2], boost = 1.0f + 0.25f * a;
          for (int c = 0; c < 3; ++c) p[c] = std::max(0.0f, Y + (J[c] - Y) * boost);
        }
      }
    });
    return out;
  }
  // Adding haze: blend towards a pale veil; no plane is needed, the veil colour is a fixed cool white.
  const float tm = 1.0f + 0.6f * a;   // a < 0
  const float veil[3] = {0.78f, 0.82f, 0.88f};
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, p += 4)
        for (int c = 0; c < 3; ++c) p[c] = p[c] * tm + veil[c] * (1.0f - tm);
    }
  });
  return out;
}

// ---------------------------------------------------------------------------------------------
// Lens correction

namespace {

inline float sampleChannel(const Image& img, float fx, float fy, int c) {
  const int W = img.width(), H = img.height();
  fx = std::clamp(fx - 0.5f, 0.0f, static_cast<float>(W - 1));
  fy = std::clamp(fy - 0.5f, 0.0f, static_cast<float>(H - 1));
  const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
  const int x1 = std::min(x0 + 1, W - 1), y1 = std::min(y0 + 1, H - 1);
  const float tx = fx - x0, ty = fy - y0;
  const float a = img.row<float>(y0)[x0 * 4 + c], b = img.row<float>(y0)[x1 * 4 + c];
  const float cc = img.row<float>(y1)[x0 * 4 + c], d = img.row<float>(y1)[x1 * 4 + c];
  return lerp(lerp(a, b, tx), lerp(cc, d, tx), ty);
}

float hueOf(const float* e, float* sat) {
  const float mx = std::max({e[0], e[1], e[2]}), mn = std::min({e[0], e[1], e[2]});
  *sat = mx > 1e-5f ? (mx - mn) / mx : 0.0f;
  if (mx - mn < 1e-5f) return 0.0f;
  float h;
  if (mx == e[0]) h = std::fmod((e[1] - e[2]) / (mx - mn), 6.0f);
  else if (mx == e[1]) h = (e[2] - e[0]) / (mx - mn) + 2.0f;
  else h = (e[0] - e[1]) / (mx - mn) + 4.0f;
  h *= 60.0f;
  return h < 0 ? h + 360.0f : h;
}

}  // namespace

Result<MutableImagePtr> applyLensCorrection(const Image& in, const LensCorrectionParams& p) {
  if (Status s = requireWorking(in); !s) return s.error();
  const int W = in.width(), H = in.height();
  const float halfDiag = 0.5f * std::sqrt(static_cast<float>(W) * W + static_cast<float>(H) * H);
  const float cx = W * 0.5f, cy = H * 0.5f;
  const float k = p.distortion / 100.0f * 0.35f, zoom = std::max(0.25f, p.scale / 100.0f);
  const float caScale[3] = {1.0f + p.caRed * 0.003f, 1.0f, 1.0f + p.caBlue * 0.003f};
  const float vig = p.vignette / 100.0f * 2.0f;
  auto outR = Image::create(W, H, in.format(), in.colorSpace(), in.alphaMode());
  if (!outR) return outR.error();
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());
  parallelRows(H, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = out->row<float>(y);
      for (int x = 0; x < W; ++x, d += 4) {
        const float ux = (x + 0.5f - cx) / halfDiag / zoom, uy = (y + 0.5f - cy) / halfDiag / zoom;
        const float r2 = ux * ux + uy * uy;
        const float base = 1.0f - k * r2;   // radial remap of the source position
        for (int c = 0; c < 3; ++c) {
          const float f = base * caScale[c];
          d[c] = sampleChannel(in, cx + ux * f * halfDiag, cy + uy * f * halfDiag, c);
        }
        d[3] = sampleChannel(in, cx + ux * base * halfDiag, cy + uy * base * halfDiag, 3);
        if (vig != 0.0f) {
          const float g = std::exp2(vig * r2);
          d[0] *= g; d[1] *= g; d[2] *= g;
        }
      }
    }
  });
  if (p.defringePurple <= 0 && p.defringeGreen <= 0) return out;

  // Defringe: along strong luminance edges, pull purple and green towards grey.
  const std::vector<float> L = lumaPlane(*out);
  auto fixedR = out->clone();
  if (!fixedR) return fixedR;
  MutableImagePtr fixed = fixedR.take();
  const float sp = p.defringePurple / 100.0f, sg = p.defringeGreen / 100.0f;
  parallelRows(H, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = fixed->row<float>(y);
      for (int x = 0; x < W; ++x, d += 4) {
        auto at = [&](int dx, int dy) { return L[static_cast<size_t>(std::clamp(y + dy, 0, H - 1)) * W + std::clamp(x + dx, 0, W - 1)]; };
        // The fringe sits beside the edge, so look for the strongest gradient within two pixels.
        float grad = 0;
        for (int dy = -2; dy <= 2; dy += 2)
          for (int dx = -2; dx <= 2; dx += 2) {
            const float gx = at(dx + 1, dy) - at(dx - 1, dy), gy = at(dx, dy + 1) - at(dx, dy - 1);
            grad = std::max(grad, std::sqrt(gx * gx + gy * gy));
          }
        const float edge = smoothstep(0.05f, 0.18f, grad);
        if (edge <= 0.0f) continue;
        const float e[3] = {enc(d[0]), enc(d[1]), enc(d[2])};
        float sat;
        const float hue = hueOf(e, &sat);
        const float satGate = smoothstep(0.10f, 0.30f, sat);
        const float purple = smoothstep(240.0f, 262.0f, hue) * (1.0f - smoothstep(318.0f, 340.0f, hue));
        const float green = smoothstep(62.0f, 82.0f, hue) * (1.0f - smoothstep(158.0f, 180.0f, hue));
        const float s = std::clamp((sp * purple + sg * green) * edge * satGate, 0.0f, 1.0f);
        if (s <= 0.0f) continue;
        const float Y = lumaOf(e);
        for (int c = 0; c < 3; ++c) d[c] = dec(lerp(e[c], Y, s));
      }
    }
  });
  return fixed;
}

// ---------------------------------------------------------------------------------------------
// Detail (sharpening) and texture

namespace {
float detailSigma(const DetailParams& p, float le) { return std::max(0.4f, p.radius * le / 1000.0f); }
float textureSigma(float le) { return std::max(0.8f, 0.0025f * le); }
}  // namespace

int detailHalo(const DetailParams& p, int W, int H) {
  const float sigma = detailSigma(p, static_cast<float>(std::max(W, H)));
  return gaussianBlurHalo(sigma) + (p.masking > 0 ? gaussianBlurHalo(sigma * 1.5f) + 2 : 0) + 2;   // the edge mask is a blurred gradient
}
int textureHalo(int W, int H) { return gaussianBlurHalo(textureSigma(static_cast<float>(std::max(W, H)))); }

Result<MutableImagePtr> applyDetail(const Image& in, const DetailParams& p, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height();
  const float sigma = detailSigma(p, longEdge(frame));
  const std::vector<float> L = lumaPlane(in);
  std::vector<float> coarse = L, fine = L;
  gaussianBlurPlane(coarse, w, h, sigma);
  gaussianBlurPlane(fine, w, h, sigma * 0.5f);
  const float detail = p.detail / 100.0f, k = p.amount / 100.0f * 1.4f, mask = p.masking / 100.0f;
  // Overshoot limiter: a low Detail setting caps how far a pixel may be pushed, which suppresses halos.
  const float limit = 0.04f + 0.30f * detail;
  const float edgeLo = 0.004f + mask * 0.03f, edgeHi = 0.012f + mask * 0.12f;
  // Edge mask: the gradient magnitude, spread over the neighbourhood of the edge (sharpening halos are several pixels wide).
  std::vector<float> edges;
  if (mask > 0.0f) {
    edges.assign(L.size(), 0.0f);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        auto at = [&](int dx, int dy) { return L[static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * w + std::clamp(x + dx, 0, w - 1)]; };
        const float gx = at(1, 0) - at(-1, 0), gy = at(0, 1) - at(0, -1);
        edges[static_cast<size_t>(y) * w + x] = std::sqrt(gx * gx + gy * gy);
      }
    gaussianBlurPlane(edges, w, h, sigma * 1.5f);
    for (float& v : edges) v *= 3.0f;   // blurring spreads the edge energy: restore the scale
  }
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float d1 = L[i] - coarse[i], d2 = L[i] - fine[i];
    float d = lerp(d1, d1 * 0.4f + d2 * 1.3f, detail);
    d = limit * std::tanh(d / limit);
    const float m = mask > 0.0f ? smoothstep(edgeLo, edgeHi, edges[i]) : 1.0f;   // sharpen edges only
    const float delta = k * d * m;
    for (int c = 0; c < 3; ++c) e[c] += delta;
  });
}

Result<MutableImagePtr> applyTexture(const Image& in, float amount, const Frame& fr) {
  if (Status s = requireWorking(in); !s) return s.error();
  const Frame frame = resolveFrame(fr, in);
  const int w = in.width(), h = in.height();
  const std::vector<float> L = lumaPlane(in);
  std::vector<float> B = L;
  gaussianBlurPlane(B, w, h, textureSigma(longEdge(frame)));
  const float k = amount / 100.0f * 1.5f;
  return mapEncoded(in, [&](int x, int y, float* e) {
    const size_t i = static_cast<size_t>(y) * w + x;
    const float d = L[i] - B[i];
    const float spare = 1.0f - 0.85f * smoothstep(0.04f, 0.14f, std::fabs(d));   // strong edges are left alone
    const float delta = k * d * spare;
    for (int c = 0; c < 3; ++c) e[c] += delta;
  });
}

// ---------------------------------------------------------------------------------------------
// Parametric tone curve

std::vector<float> buildParametricToneLut(const ParametricCurveParams& p) {
  constexpr int kN = kToneLutSize;
  // Keep the splits ordered with a minimum gap.
  float s1 = std::clamp(p.shadowSplit / 100.0f, 0.05f, 0.80f);
  float s2 = std::clamp(p.midSplit / 100.0f, s1 + 0.05f, 0.90f);
  float s3 = std::clamp(p.highlightSplit / 100.0f, s2 + 0.05f, 0.95f);
  const float c[4] = {s1 * 0.5f, (s1 + s2) * 0.5f, (s2 + s3) * 0.5f, (s3 + 1.0f) * 0.5f};   // shadows, darks, lights, highlights
  const float s[4] = {p.shadows / 100.0f, p.darks / 100.0f, p.lights / 100.0f, p.highlights / 100.0f};
  // Half width of each region's bump: the distance to the neighbouring centres; the outer regions reach the ends.
  const float left[4] = {c[0] * 2.0f, c[1] - c[0], c[2] - c[1], c[3] - c[2]};
  const float right[4] = {c[1] - c[0], c[2] - c[1], c[3] - c[2], (1.0f - c[3]) * 2.0f};
  std::vector<float> lut(kN);
  float prev = -1e9f;
  for (int i = 0; i < kN; ++i) {
    const float x = static_cast<float>(i) / (kN - 1);
    float y = x;
    for (int r = 0; r < 4; ++r) {
      const float width = x < c[r] ? left[r] : right[r];
      const float t = std::clamp((x - c[r]) / std::max(width, 1e-3f), -1.0f, 1.0f);
      const float bump = std::cos(0.5f * kPi * t);
      y += 0.14f * s[r] * bump * bump;
    }
    y = std::clamp(y, 0.0f, 1.0f);
    prev = std::max(prev, y);   // a tone curve must never invert tones
    lut[i] = prev;
  }
  return lut;
}

}  // namespace lightspot
