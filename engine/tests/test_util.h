// Tiny dependency-free test harness (GoogleTest can replace it once vendored).
#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "color/color.h"
#include "image/image.h"

struct TestCase { const char* name; std::function<void()> fn; };
std::vector<TestCase>& testRegistry();
extern int g_failures;

struct TestRegistrar {
  TestRegistrar(const char* n, std::function<void()> f) { testRegistry().push_back({n, std::move(f)}); }
};

#define TEST(name) \
  static void name(); \
  static TestRegistrar registrar_##name(#name, name); \
  static void name()

#define EXPECT(cond) \
  do { if (!(cond)) { std::printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

#define EXPECT_EQ(a, b) \
  do { auto va_ = (a); auto vb_ = (b); if (!(va_ == vb_)) { std::printf("    FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b); ++g_failures; } } while (0)

#define EXPECT_NEAR(a, b, eps) \
  do { double va_ = (a), vb_ = (b); if (!(std::fabs(va_ - vb_) <= (eps))) { \
    std::printf("    FAIL %s:%d: %s ~= %s (%g vs %g)\n", __FILE__, __LINE__, #a, #b, va_, vb_); ++g_failures; } } while (0)

namespace testutil {

using namespace lightspot;

// Working-format (linear RGBA32F) image filled by fn(x, y, rgba[4]).
template <class F>
ImagePtr makeWorking(int w, int h, F&& fn) {
  auto img = Image::create(w, h, PixelFormat::RGBA32F, ColorSpace::LinearSRGB).take();
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) { float* p = img->row<float>(y) + x * 4; p[3] = 1; fn(x, y, p); }
  return img;
}

inline ImagePtr solid(int w, int h, float r, float g, float b) {
  return makeWorking(w, h, [&](int, int, float* p) { p[0] = r; p[1] = g; p[2] = b; });
}

inline const float* px(const Image& img, int x, int y) { return img.row<float>(y) + x * 4; }

inline float luma(const float* p) { return kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2]; }

// RGBA8 gradient with distinct values per pixel (for geometry tests).
inline MutableImagePtr makeRgba8(int w, int h) {
  auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      uint8_t* p = img->row<uint8_t>(y) + x * 4;
      p[0] = static_cast<uint8_t>(x * 7 + 3); p[1] = static_cast<uint8_t>(y * 11 + 5);
      p[2] = static_cast<uint8_t>((x * 13 + y * 17) & 0xFF); p[3] = 255;
    }
  return img;
}

}  // namespace testutil
