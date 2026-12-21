#include "filters/blur.h"

#include <algorithm>
#include <cmath>

#include "base/parallel.h"

namespace lightspot {

namespace {

void boxH(const float* src, float* dst, int w, int h, int r) {
  parallelRows(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* s = src + static_cast<size_t>(y) * w;
      float* d = dst + static_cast<size_t>(y) * w;
      const float inv = 1.0f / (2 * r + 1);
      double acc = 0;  // double: long rows would otherwise drift
      for (int i = -r; i <= r; ++i) acc += s[std::clamp(i, 0, w - 1)];
      for (int x = 0; x < w; ++x) {
        d[x] = static_cast<float>(acc) * inv;
        acc += s[std::min(x + r + 1, w - 1)] - s[std::max(x - r, 0)];
      }
    }
  });
}

// Vertical pass processed in column strips so memory access stays row-wise.
void boxV(const float* src, float* dst, int w, int h, int r) {
  constexpr int kStrip = 64;
  const int strips = (w + kStrip - 1) / kStrip;
  parallelRows(strips, [&](int s0, int s1) {
    std::vector<double> acc(kStrip);
    for (int s = s0; s < s1; ++s) {
      const int x0 = s * kStrip, x1 = std::min(w, x0 + kStrip), n = x1 - x0;
      std::fill(acc.begin(), acc.begin() + n, 0.0);
      for (int i = -r; i <= r; ++i) {
        const float* row = src + static_cast<size_t>(std::clamp(i, 0, h - 1)) * w + x0;
        for (int k = 0; k < n; ++k) acc[k] += row[k];
      }
      const float inv = 1.0f / (2 * r + 1);
      for (int y = 0; y < h; ++y) {
        float* d = dst + static_cast<size_t>(y) * w + x0;
        const float* add = src + static_cast<size_t>(std::min(y + r + 1, h - 1)) * w + x0;
        const float* sub = src + static_cast<size_t>(std::max(y - r, 0)) * w + x0;
        for (int k = 0; k < n; ++k) {
          d[k] = static_cast<float>(acc[k]) * inv;
          acc[k] += add[k] - sub[k];
        }
      }
    }
  }, 1);
}

}  // namespace

namespace {
// Three boxes of width (2r+1) have variance ((2r+1)^2 - 1)/4.
int boxRadiusFor(float sigma) {
  return std::max(1, static_cast<int>(std::lround((std::sqrt(4.0 * sigma * sigma + 1.0) - 1.0) / 2.0)));
}
}  // namespace

int gaussianBlurHalo(float sigma) { return sigma < 0.5f ? 0 : 3 * boxRadiusFor(sigma); }

void gaussianBlurPlane(std::vector<float>& plane, int w, int h, float sigma) {
  if (sigma < 0.5f || w <= 0 || h <= 0) return;
  const int r = boxRadiusFor(sigma);
  std::vector<float> tmp(plane.size());
  for (int pass = 0; pass < 3; ++pass) {
    boxH(plane.data(), tmp.data(), w, h, r);
    boxV(tmp.data(), plane.data(), w, h, r);
  }
}

}  // namespace lightspot
