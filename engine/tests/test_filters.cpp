#include "base/parallel.h"
#include "filters/filters.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

// Encoded-gray helper: linear value of sRGB-encoded v.
static float lin(float v) { return srgbToLinear(v); }

TEST(exposure_scales_linear_light) {
  auto in = solid(4, 4, 0.1f, 0.2f, 0.4f);
  auto out = applyExposure(*in, 1.0f).take();
  EXPECT_NEAR(px(*out, 2, 2)[0], 0.2, 1e-6);
  EXPECT_NEAR(px(*out, 2, 2)[2], 0.8, 1e-6);
  EXPECT_NEAR(px(*out, 2, 2)[3], 1.0, 1e-6);
  auto dark = applyExposure(*in, -2.0f).take();
  EXPECT_NEAR(px(*dark, 0, 0)[1], 0.05, 1e-6);
  EXPECT_NEAR(px(*in, 0, 0)[0], 0.1, 1e-6);  // input untouched
}

TEST(filters_reject_non_working_input) {
  auto rgba8 = makeRgba8(4, 4);
  EXPECT(!applyExposure(*rgba8, 1).ok());
  EXPECT(!applyTone(*rgba8, {}).ok());
}

TEST(white_balance_neutral_and_direction) {
  auto gray = solid(2, 2, 0.5f, 0.5f, 0.5f);
  auto neutral = applyWhiteBalance(*gray, 6500, 0).take();
  EXPECT_NEAR(px(*neutral, 0, 0)[0], 0.5, 1e-5);
  EXPECT_NEAR(px(*neutral, 0, 0)[2], 0.5, 1e-5);

  // Scene lit by warm 3000 K light: correcting it cools the image.
  auto cool = applyWhiteBalance(*gray, 3000, 0).take();
  const float* c = px(*cool, 0, 0);
  EXPECT(c[2] > c[0]);
  EXPECT_NEAR(luma(c), 0.5, 1e-3);  // exposure is preserved

  auto warm = applyWhiteBalance(*gray, 12000, 0).take();
  EXPECT(px(*warm, 0, 0)[0] > px(*warm, 0, 0)[2]);

  auto magenta = applyWhiteBalance(*gray, 6500, 100).take();
  EXPECT(px(*magenta, 0, 0)[1] < px(*magenta, 0, 0)[0]);
  auto green = applyWhiteBalance(*gray, 6500, -100).take();
  EXPECT(px(*green, 0, 0)[1] > px(*green, 0, 0)[0]);
}

TEST(tone_zero_is_identity) {
  auto img = makeWorking(16, 4, [](int x, int, float* p) { p[0] = x / 15.0f; p[1] = 0.3f; p[2] = 1.0f - x / 15.0f; });
  auto out = applyTone(*img, {}).take();
  bool ok = true;
  for (int x = 0; x < 16; ++x)
    for (int c = 0; c < 3; ++c) ok = ok && std::fabs(px(*out, x, 0)[c] - px(*img, x, 0)[c]) < 1e-4f;
  EXPECT(ok);
}

TEST(tone_regions_affect_the_right_tones) {
  auto ramp = makeWorking(256, 1, [](int x, int, float* p) { p[0] = p[1] = p[2] = lin(x / 255.0f); });
  auto enc = [](const Image& i, int x) { return linearToSrgb(px(i, x, 0)[0]); };

  ToneParams sh; sh.shadows = 100;
  auto a = applyTone(*ramp, sh).take();
  EXPECT(enc(*a, 64) > 64 / 255.0f + 0.05f);          // shadows lifted
  EXPECT_NEAR(enc(*a, 255), 1.0, 0.01);               // white untouched
  EXPECT_NEAR(enc(*a, 224), 224 / 255.0f, 0.04);      // highlights barely moved

  ToneParams hl; hl.highlights = -100;
  auto b = applyTone(*ramp, hl).take();
  EXPECT(enc(*b, 180) < 180 / 255.0f - 0.05f);        // highlights recovered
  EXPECT_NEAR(enc(*b, 20), 20 / 255.0f, 0.03);        // shadows barely moved

  ToneParams bl; bl.blacks = 100;
  auto c = applyTone(*ramp, bl).take();
  EXPECT(enc(*c, 0) > 0.05f);                         // black point lifted

  ToneParams wh; wh.whites = -100;
  auto d = applyTone(*ramp, wh).take();
  EXPECT(enc(*d, 255) < 0.95f);
}

TEST(tone_is_monotonic_for_any_slider_combination) {
  auto ramp = makeWorking(256, 1, [](int x, int, float* p) { p[0] = p[1] = p[2] = lin(x / 255.0f); });
  const float vals[] = {-100, -50, 0, 50, 100};
  int violations = 0;
  for (float c : vals) for (float h : vals) for (float s : {-100.0f, 0.0f, 100.0f}) for (float w : {-100.0f, 100.0f}) {
    ToneParams t; t.contrast = c; t.highlights = h; t.shadows = s; t.whites = w; t.blacks = -w;
    auto out = applyTone(*ramp, t).take();
    for (int x = 1; x < 256; ++x) if (px(*out, x, 0)[0] + 1e-5f < px(*out, x - 1, 0)[0]) ++violations;
  }
  EXPECT_EQ(violations, 0);
}

TEST(contrast_pivots_around_mid_gray) {
  auto ramp = makeWorking(256, 1, [](int x, int, float* p) { p[0] = p[1] = p[2] = lin(x / 255.0f); });
  ToneParams t; t.contrast = 80;
  auto out = applyTone(*ramp, t).take();
  auto enc = [&](int x) { return linearToSrgb(px(*out, x, 0)[0]); };
  EXPECT(enc(64) < 64 / 255.0f);
  EXPECT(enc(192) > 192 / 255.0f);
  EXPECT_NEAR(enc(128), 128 / 255.0f, 0.01);
}

TEST(tone_preserves_hue_ratio_roughly_and_alpha) {
  auto img = makeWorking(1, 1, [](int, int, float* p) { p[0] = lin(0.6f); p[1] = lin(0.3f); p[2] = lin(0.2f); p[3] = 0.25f; });
  ToneParams t; t.shadows = 60;
  auto out = applyTone(*img, t).take();
  const float* p = px(*out, 0, 0);
  EXPECT_NEAR(p[3], 0.25, 1e-6);
  EXPECT(p[0] > p[1] && p[1] > p[2]);
}

TEST(saturation_and_vibrance) {
  auto img = makeWorking(2, 1, [](int x, int, float* p) {
    if (x == 0) { p[0] = lin(0.6f); p[1] = lin(0.5f); p[2] = lin(0.45f); }  // dull
    else { p[0] = lin(0.9f); p[1] = lin(0.3f); p[2] = lin(0.1f); }        // vivid
  });
  auto gray = applyColor(*img, -100, 0).take();
  for (int x = 0; x < 2; ++x) {
    const float* p = px(*gray, x, 0);
    EXPECT_NEAR(p[0], p[1], 1e-4); EXPECT_NEAR(p[1], p[2], 1e-4);
  }
  auto chroma = [](const Image& i, int x) { const float* p = px(i, x, 0); return linearToSrgb(p[0]) - linearToSrgb(p[2]); };
  auto vib = applyColor(*img, 0, 100).take();
  const float dullGain = chroma(*vib, 0) / chroma(*img, 0);
  const float vividGain = chroma(*vib, 1) / chroma(*img, 1);
  EXPECT(dullGain > vividGain + 0.2f);   // vibrance favours muted colours
  EXPECT(vividGain >= 1.0f);
  auto sat = applyColor(*img, 50, 0).take();
  EXPECT(chroma(*sat, 1) > chroma(*img, 1));
}

TEST(curve_lut_is_monotone_and_interpolating) {
  CurvePoints steep = {{0, 0}, {0.1f, 0.8f}, {0.2f, 0.82f}, {1, 1}};  // would overshoot with a plain cubic
  auto lut = buildCurveLut(steep, 1024);
  for (size_t i = 1; i < lut.size(); ++i) EXPECT(lut[i] + 1e-6f >= lut[i - 1]);
  EXPECT(lut.front() >= 0 && lut.back() <= 1.0f);
  EXPECT_NEAR(lut[static_cast<int>(0.1f * 1023 + 0.5f)], 0.8, 0.01);

  auto ident = buildCurveLut({}, 256);
  for (int i = 0; i < 256; ++i) EXPECT_NEAR(ident[i], i / 255.0, 1e-5);
  auto flat = buildCurveLut({{0.5f, 0.5f}}, 16);  // degenerate input must not crash
  EXPECT_EQ(flat.size(), size_t(16));
}

TEST(curves_apply_in_encoded_space) {
  auto img = makeWorking(1, 1, [](int, int, float* p) { p[0] = lin(0.25f); p[1] = lin(0.5f); p[2] = lin(0.75f); });
  CurveParams invert; invert.master = {{0, 1}, {1, 0}};
  auto out = applyCurves(*img, invert).take();
  EXPECT_NEAR(linearToSrgb(px(*out, 0, 0)[0]), 0.75, 2e-3);
  EXPECT_NEAR(linearToSrgb(px(*out, 0, 0)[2]), 0.25, 2e-3);

  CurveParams red; red.red = {{0, 0}, {0.5f, 0.8f}, {1, 1}};
  auto r = applyCurves(*img, red).take();
  EXPECT(linearToSrgb(px(*r, 0, 0)[0]) > 0.25f + 0.1f);
  EXPECT_NEAR(px(*r, 0, 0)[1], px(*img, 0, 0)[1], 1e-3);  // other channels untouched
}

TEST(filters_are_deterministic_across_thread_counts) {
  auto img = makeWorking(97, 61, [](int x, int y, float* p) { p[0] = x / 97.0f; p[1] = y / 61.0f; p[2] = ((x ^ y) & 15) / 15.0f; });
  ToneParams t; t.contrast = 30; t.shadows = 40; t.highlights = -20;
  setMaxThreads(1);
  auto a = applyTone(*img, t).take();
  setMaxThreads(8);
  auto b = applyTone(*img, t).take();
  setMaxThreads(0);
  EXPECT(std::memcmp(a->data(), b->data(), a->sizeBytes()) == 0);
}
