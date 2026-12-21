#include "color/histogram.h"

#include <algorithm>

#include "color/color.h"

namespace lightspot {

Histogram computeHistogram(const Image& img) {
  Histogram h;
  auto bin = [](float v) { return static_cast<int>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
  const bool linear = isLinearSpace(img.colorSpace());
  for (int y = 0; y < img.height(); ++y) {
    if (img.format() == PixelFormat::RGBA8) {
      const uint8_t* p = img.row<uint8_t>(y);
      for (int x = 0; x < img.width(); ++x, p += 4) {
        h.r[p[0]]++; h.g[p[1]]++; h.b[p[2]]++;
        h.luma[bin((kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2]) / 255.0f)]++;
      }
    } else {
      const float* p = img.row<float>(y);
      for (int x = 0; x < img.width(); ++x, p += 4) {
        float e[3];
        for (int c = 0; c < 3; ++c) e[c] = linear ? linearToSrgb(p[c]) : p[c];
        h.r[bin(e[0])]++; h.g[bin(e[1])]++; h.b[bin(e[2])]++;
        h.luma[bin(kLumaR * e[0] + kLumaG * e[1] + kLumaB * e[2])]++;
      }
    }
  }
  return h;
}

}  // namespace lightspot
