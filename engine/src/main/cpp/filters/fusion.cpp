#include "filters/fusion.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

// A float image with `c` interleaved channels.
struct Plane {
  int w = 0, h = 0, c = 1;
  std::vector<float> d;
  Plane() = default;
  Plane(int w_, int h_, int c_) : w(w_), h(h_), c(c_), d(size_t(w_) * h_ * c_, 0.0f) {}
  float* at(int x, int y) { return &d[(size_t(y) * w + x) * c]; }
  const float* at(int x, int y) const { return &d[(size_t(y) * w + x) * c]; }
};

// Smooths with [1 4 6 4 1]/16 and keeps every second pixel.
Plane downsample(const Plane& s) {
  const int w = std::max(1, (s.w + 1) / 2), h = std::max(1, (s.h + 1) / 2);
  static const float k[5] = {1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f};
  Plane tmp(w, s.h, s.c), out(w, h, s.c);
  parallelRows(s.h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) for (int x = 0; x < w; ++x) for (int ch = 0; ch < s.c; ++ch) {
      float a = 0;
      for (int t = -2; t <= 2; ++t) a += k[t + 2] * s.at(std::clamp(2 * x + t, 0, s.w - 1), y)[ch];
      tmp.at(x, y)[ch] = a;
    }
  });
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) for (int x = 0; x < w; ++x) for (int ch = 0; ch < s.c; ++ch) {
      float a = 0;
      for (int t = -2; t <= 2; ++t) a += k[t + 2] * tmp.at(x, std::clamp(2 * y + t, 0, s.h - 1))[ch];
      out.at(x, y)[ch] = a;
    }
  });
  return out;
}

// Bilinear resize to w*h (used both ways of the pyramid, so collapsing it reproduces the original exactly).
Plane resizeTo(const Plane& s, int w, int h) {
  Plane out(w, h, s.c);
  const float sx = float(s.w) / w, sy = float(s.h) / h;
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float fy = std::clamp((y + 0.5f) * sy - 0.5f, 0.0f, float(s.h - 1));
      const int y0i = int(fy), y1i = std::min(y0i + 1, s.h - 1);
      const float ty = fy - y0i;
      for (int x = 0; x < w; ++x) {
        const float fx = std::clamp((x + 0.5f) * sx - 0.5f, 0.0f, float(s.w - 1));
        const int x0i = int(fx), x1i = std::min(x0i + 1, s.w - 1);
        const float tx = fx - x0i;
        for (int ch = 0; ch < s.c; ++ch) {
          const float top = s.at(x0i, y0i)[ch] * (1 - tx) + s.at(x1i, y0i)[ch] * tx;
          const float bot = s.at(x0i, y1i)[ch] * (1 - tx) + s.at(x1i, y1i)[ch] * tx;
          out.at(x, y)[ch] = top * (1 - ty) + bot * ty;
        }
      }
    }
  });
  return out;
}

std::vector<Plane> gaussianPyramid(Plane base, int levels) {
  std::vector<Plane> p;
  p.push_back(std::move(base));
  for (int i = 1; i < levels; ++i) p.push_back(downsample(p.back()));
  return p;
}

// Band-pass levels: L_i = G_i - up(G_{i+1}); the last level is the low-pass residual.
std::vector<Plane> laplacianPyramid(const Plane& base, int levels) {
  std::vector<Plane> g = gaussianPyramid(base, levels), l;
  for (int i = 0; i + 1 < levels; ++i) {
    Plane up = resizeTo(g[i + 1], g[i].w, g[i].h);
    for (size_t k = 0; k < up.d.size(); ++k) up.d[k] = g[i].d[k] - up.d[k];
    l.push_back(std::move(up));
  }
  l.push_back(std::move(g.back()));
  return l;
}

inline float enc(float v) { return linearToSrgb(std::clamp(v, 0.0f, 1.0f)); }

Plane encodedRgb(const Image& im) {
  Plane p(im.width(), im.height(), 3);
  parallelRows(im.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* s = im.row<float>(y);
      float* d = p.at(0, y);
      for (int x = 0; x < im.width(); ++x, s += 4, d += 3) { d[0] = enc(s[0]); d[1] = enc(s[1]); d[2] = enc(s[2]); }
    }
  });
  return p;
}

// ---- Alignment: median threshold bitmaps (Ward 2003)

struct Gray8 { int w = 0, h = 0; std::vector<uint8_t> d; };

Gray8 grayOf(const Plane& rgb) {
  Gray8 g{rgb.w, rgb.h, std::vector<uint8_t>(size_t(rgb.w) * rgb.h)};
  for (size_t i = 0; i < g.d.size(); ++i) {
    const float* p = &rgb.d[i * 3];
    g.d[i] = uint8_t(std::clamp(kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2], 0.0f, 1.0f) * 255.0f + 0.5f);
  }
  return g;
}

Gray8 halve(const Gray8& s) {
  Gray8 o{std::max(1, s.w / 2), std::max(1, s.h / 2), {}};
  o.d.resize(size_t(o.w) * o.h);
  for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x) {
    int a = 0;
    for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) a += s.d[size_t(std::min(2 * y + dy, s.h - 1)) * s.w + std::min(2 * x + dx, s.w - 1)];
    o.d[size_t(y) * o.w + x] = uint8_t(a / 4);
  }
  return o;
}

struct Mtb { int w, h; std::vector<uint8_t> bits, mask; };

Mtb makeMtb(const Gray8& g) {
  int hist[256] = {};
  for (uint8_t v : g.d) ++hist[v];
  int acc = 0, median = 127;
  const size_t half = g.d.size() / 2;
  for (int v = 0; v < 256; ++v) { acc += hist[v]; if (size_t(acc) > half) { median = v; break; } }
  Mtb m{g.w, g.h, std::vector<uint8_t>(g.d.size()), std::vector<uint8_t>(g.d.size())};
  for (size_t i = 0; i < g.d.size(); ++i) { m.bits[i] = g.d[i] > median; m.mask[i] = std::abs(int(g.d[i]) - median) > 4; }   // ignore pixels too close to the threshold
  return m;
}

long mismatches(const Mtb& a, const Mtb& b, int dx, int dy) {   // b shifted by (dx, dy) against a
  long err = 0;
  const int x0 = std::max(0, dx), x1 = std::min(a.w, b.w + dx), y0 = std::max(0, dy), y1 = std::min(a.h, b.h + dy);
  for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
    const size_t i = size_t(y) * a.w + x, j = size_t(y - dy) * b.w + (x - dx);
    if (a.mask[i] && b.mask[j]) err += a.bits[i] != b.bits[j];
  }
  return err;
}

std::pair<int, int> shiftBetween(const Plane& ref, const Plane& img) {
  std::vector<Gray8> pa, pb;
  pa.push_back(grayOf(ref)); pb.push_back(grayOf(img));
  int levels = 1;
  while (levels < 6 && std::min(pa.back().w, pa.back().h) >= 64) { pa.push_back(halve(pa.back())); pb.push_back(halve(pb.back())); ++levels; }
  int sx = 0, sy = 0;
  for (int l = levels - 1; l >= 0; --l) {
    sx *= 2; sy *= 2;
    const Mtb a = makeMtb(pa[l]), b = makeMtb(pb[l]);
    long best = -1; int bx = sx, by = sy;
    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
      const long e = mismatches(a, b, sx + dx, sy + dy);
      if (best < 0 || e < best) { best = e; bx = sx + dx; by = sy + dy; }
    }
    sx = bx; sy = by;
  }
  return {sx, sy};
}

Plane translated(const Plane& s, int dx, int dy) {
  if (!dx && !dy) return s;
  Plane o(s.w, s.h, s.c);
  parallelRows(s.h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) for (int x = 0; x < s.w; ++x) {
      const float* src = s.at(std::clamp(x - dx, 0, s.w - 1), std::clamp(y - dy, 0, s.h - 1));
      std::copy(src, src + s.c, o.at(x, y));
    }
  });
  return o;
}

}  // namespace

std::pair<int, int> estimateShift(const Image& reference, const Image& image) {
  return shiftBetween(encodedRgb(reference), encodedRgb(image));
}

Result<MutableImagePtr> fuseExposures(const std::vector<ImagePtr>& images, const FuseParams& p) {
  const size_t N = images.size();
  if (N < 2 || N > 9) return makeError(ErrorCode::InvalidArgument, "fusion needs 2 to 9 images");
  const int w = images[0]->width(), h = images[0]->height();
  for (const ImagePtr& im : images) {
    if (!im) return makeError(ErrorCode::InvalidArgument, "null image");
    if (im->format() != PixelFormat::RGBA32F || im->colorSpace() != ColorSpace::LinearSRGB)
      return makeError(ErrorCode::UnsupportedFormat, "fusion requires linear RGBA32F images");
    if (im->width() != w || im->height() != h) return makeError(ErrorCode::InvalidArgument, "all images must have the same size");
  }

  std::vector<Plane> E;
  for (const ImagePtr& im : images) E.push_back(encodedRgb(*im));

  if (p.align) {   // align to the middle exposure: the one whose mean brightness is the median
    std::vector<double> mean(N, 0.0);
    for (size_t k = 0; k < N; ++k) { for (size_t i = 0; i < E[k].d.size(); i += 3) mean[k] += E[k].d[i + 1]; }
    std::vector<size_t> order(N);
    std::iota(order.begin(), order.end(), size_t(0));
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return mean[a] < mean[b]; });
    const size_t ref = order[N / 2];
    for (size_t k = 0; k < N; ++k) {
      if (k == ref) continue;
      const auto [dx, dy] = shiftBetween(E[ref], E[k]);
      E[k] = translated(E[k], dx, dy);
    }
  }

  // Quality weights.
  const float wc = std::max(0.0f, p.contrast), ws = std::max(0.0f, p.saturation), we = std::max(0.0f, p.exposure);
  const float inv2s2 = 1.0f / (2.0f * std::max(0.02f, p.exposureSigma) * std::max(0.02f, p.exposureSigma));
  std::vector<Plane> W(N, Plane(w, h, 1));
  for (size_t k = 0; k < N; ++k) {
    parallelRows(h, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) for (int x = 0; x < w; ++x) {
        const float* c = E[k].at(x, y);
        const float gray = kLumaR * c[0] + kLumaG * c[1] + kLumaB * c[2];
        auto g = [&](int xx, int yy) { const float* q = E[k].at(std::clamp(xx, 0, w - 1), std::clamp(yy, 0, h - 1)); return kLumaR * q[0] + kLumaG * q[1] + kLumaB * q[2]; };
        const float C = std::fabs(g(x - 1, y) + g(x + 1, y) + g(x, y - 1) + g(x, y + 1) - 4 * gray);
        const float mu = (c[0] + c[1] + c[2]) / 3.0f;
        const float S = std::sqrt(((c[0] - mu) * (c[0] - mu) + (c[1] - mu) * (c[1] - mu) + (c[2] - mu) * (c[2] - mu)) / 3.0f);
        float Ew = 1.0f;
        for (int ch = 0; ch < 3; ++ch) Ew *= std::exp(-(c[ch] - 0.5f) * (c[ch] - 0.5f) * inv2s2);
        W[k].at(x, y)[0] = std::pow(C + 1e-4f, wc) * std::pow(S + 1e-4f, ws) * std::pow(Ew + 1e-6f, we) + 1e-12f;
      }
    });
  }
  parallelRows(h, [&](int y0, int y1) {   // normalize across the exposures
    for (int y = y0; y < y1; ++y) for (int x = 0; x < w; ++x) {
      float sum = 0;
      for (size_t k = 0; k < N; ++k) sum += W[k].at(x, y)[0];
      for (size_t k = 0; k < N; ++k) W[k].at(x, y)[0] /= sum;
    }
  });

  // Blend in a pyramid.
  int levels = 1;
  while (levels < 8 && std::min(w, h) >> levels >= 8) ++levels;
  std::vector<Plane> blended;
  for (size_t k = 0; k < N; ++k) {
    std::vector<Plane> lap = laplacianPyramid(E[k], levels);
    std::vector<Plane> gw = gaussianPyramid(std::move(W[k]), levels);
    E[k] = Plane();   // free as we go
    if (k == 0) {
      for (int l = 0; l < levels; ++l) { blended.push_back(Plane(lap[l].w, lap[l].h, 3)); }
    }
    for (int l = 0; l < levels; ++l)
      for (size_t i = 0, n = size_t(lap[l].w) * lap[l].h; i < n; ++i) {
        const float wt = gw[l].d[i];
        for (int ch = 0; ch < 3; ++ch) blended[l].d[i * 3 + ch] += wt * lap[l].d[i * 3 + ch];
      }
  }
  Plane acc = std::move(blended.back());
  for (int l = levels - 2; l >= 0; --l) {
    Plane up = resizeTo(acc, blended[l].w, blended[l].h);
    for (size_t i = 0; i < up.d.size(); ++i) up.d[i] += blended[l].d[i];
    acc = std::move(up);
  }

  auto outR = Image::create(w, h, PixelFormat::RGBA32F, ColorSpace::LinearSRGB);
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* s = acc.at(0, y);
      float* d = out->row<float>(y);
      for (int x = 0; x < w; ++x, s += 3, d += 4) {
        d[0] = srgbToLinear(std::clamp(s[0], 0.0f, 1.0f)); d[1] = srgbToLinear(std::clamp(s[1], 0.0f, 1.0f)); d[2] = srgbToLinear(std::clamp(s[2], 0.0f, 1.0f));
        d[3] = 1.0f;
      }
    }
  });
  return out;
}

}  // namespace lightspot
