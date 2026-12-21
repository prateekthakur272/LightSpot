#include "color/color.h"
#include "color/histogram.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

TEST(image_create_validates_size) {
  EXPECT(!Image::create(0, 10, PixelFormat::RGBA8, ColorSpace::SRGB).ok());
  EXPECT(!Image::create(10, -1, PixelFormat::RGBA8, ColorSpace::SRGB).ok());
  EXPECT(!Image::create(1 << 20, 1 << 20, PixelFormat::RGBA8, ColorSpace::SRGB).ok());
  EXPECT(!Image::create(2147483647, 2147483647, PixelFormat::RGBA32F, ColorSpace::SRGB).ok());
  auto ok = Image::create(5, 3, PixelFormat::RGBA32F, ColorSpace::LinearSRGB);
  EXPECT(ok.ok());
  EXPECT_EQ(ok.value()->strideBytes(), size_t(5 * 16));
  EXPECT_EQ(ok.value()->sizeBytes(), size_t(5 * 16 * 3));
}

TEST(image_clone_is_deep_with_new_identity) {
  auto a = makeRgba8(4, 4);
  auto b = a->clone().take();
  EXPECT(a->uid() != b->uid());
  b->row<uint8_t>(0)[0] = 99;
  EXPECT(a->row<uint8_t>(0)[0] != 99);
}

TEST(transfer_functions_roundtrip) {
  for (float v = 0; v <= 1.0f; v += 0.01f) EXPECT_NEAR(srgbToLinear(linearToSrgb(v)), v, 1e-5);
  EXPECT_NEAR(linearToSrgb(0.5f), 0.7354, 1e-3);
  EXPECT_NEAR(srgbToLinear(0.5f), 0.2140, 1e-3);
  EXPECT_EQ(linearToSrgb(-1.0f), 0.0f);
}

TEST(rgba8_to_working_and_back_is_lossless) {
  auto img = Image::create(256, 1, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int i = 0; i < 256; ++i) { uint8_t* p = img->row<uint8_t>(0) + i * 4; p[0] = i; p[1] = 255 - i; p[2] = i / 2; p[3] = i; }
  auto w = toWorking(*img);
  EXPECT(w.ok());
  EXPECT(w.value()->format() == PixelFormat::RGBA32F && w.value()->colorSpace() == ColorSpace::LinearSRGB);
  auto back = toRgba8(*w.value());
  EXPECT(back.ok());
  bool same = true;
  for (int i = 0; i < 256 * 4; ++i) same = same && back.value()->row<uint8_t>(0)[i] == img->row<uint8_t>(0)[i];
  EXPECT(same);
}

TEST(to_rgba8_clamps_out_of_range) {
  auto w = solid(2, 1, 5.0f, -3.0f, 0.5f);
  auto out = toRgba8(*w).take();
  const uint8_t* p = out->row<uint8_t>(0);
  EXPECT_EQ(int(p[0]), 255);
  EXPECT_EQ(int(p[1]), 0);
  EXPECT_NEAR(p[2], 188, 1);
}

TEST(histogram_counts_pixels) {
  const float v = srgbToLinear(128 / 255.0f);
  auto w = solid(10, 10, v, v, v);  // sRGB 128 -> bin 128
  Histogram h = computeHistogram(*w);
  EXPECT_EQ(h.r[128], 100u);
  EXPECT_EQ(h.luma[128], 100u);
  uint32_t total = 0;
  for (auto v : h.g) total += v;
  EXPECT_EQ(total, 100u);
}

TEST(display_p3_conversions) {
  // Pure P3 red is outside sRGB: negative green/blue, red above 1 in linear sRGB.
  auto p3 = Image::create(1, 1, PixelFormat::RGBA8, ColorSpace::DisplayP3).take();
  uint8_t* p = p3->row<uint8_t>(0);
  p[0] = 255; p[1] = 0; p[2] = 0; p[3] = 255;
  auto w = toWorking(*p3).take();
  const float* f = w->row<float>(0);
  EXPECT(f[0] > 1.0f);
  EXPECT(f[1] < 0.0f);

  // Round trip through the working space and back to P3 is lossless for every 8-bit value.
  auto img = Image::create(256, 1, PixelFormat::RGBA8, ColorSpace::DisplayP3).take();
  for (int i = 0; i < 256; ++i) { uint8_t* q = img->row<uint8_t>(0) + i * 4; q[0] = i; q[1] = (i * 7) & 255; q[2] = 255 - i; q[3] = 255; }
  auto work = toWorking(*img).take();
  auto back = toRgba8(*work, ColorSpace::DisplayP3).take();
  EXPECT(back->colorSpace() == ColorSpace::DisplayP3);
  int maxDiff = 0;
  for (int i = 0; i < 256 * 4; ++i) maxDiff = std::max(maxDiff, std::abs(int(back->row<uint8_t>(0)[i]) - int(img->row<uint8_t>(0)[i])));
  EXPECT(maxDiff <= 1);

  // The same linear colour encoded for sRGB clips; mid-grays are identical in both spaces.
  auto gray = solid(1, 1, 0.2140f, 0.2140f, 0.2140f);
  auto a = toRgba8(*gray, ColorSpace::SRGB).take(), b = toRgba8(*gray, ColorSpace::DisplayP3).take();
  for (int i = 0; i < 3; ++i) EXPECT_NEAR(a->row<uint8_t>(0)[i], b->row<uint8_t>(0)[i], 1);
  EXPECT(!toRgba8(*gray, ColorSpace::LinearSRGB).ok());
}
