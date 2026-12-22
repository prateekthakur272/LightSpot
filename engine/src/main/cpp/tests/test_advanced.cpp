#include <cmath>

#include "color/color.h"
#include "filters/advanced.h"
#include "filters/blur.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

namespace {

float noiseAt(int x, int y, uint32_t seed) {   // deterministic, roughly Gaussian (sum of uniforms), std ~1
  float s = 0;
  for (uint32_t k = 0; k < 4; ++k) {
    uint32_t h = uint32_t(x) * 0x9E3779B1u ^ uint32_t(y) * 0x85EBCA77u ^ (seed + k) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    s += (h >> 8) * (1.0f / 16777216.0f) - 0.5f;
  }
  return s * 1.7320508f;   // 4 uniforms of variance 1/12: std = sqrt(1/3)
}

float encOf(float v) { return linearToSrgb(v); }
ImagePtr fromEncoded(int w, int h, const std::function<void(int, int, float*)>& fn) {
  return makeWorking(w, h, [&](int x, int y, float* p) {
    float e[3];
    fn(x, y, e);
    for (int c = 0; c < 3; ++c) p[c] = srgbToLinear(std::clamp(e[c], 0.0f, 1.0f));
  });
}

double stdDev(const Image& im, int x0, int y0, int x1, int y1, int channel, double* meanOut = nullptr) {
  double s = 0, s2 = 0; long n = 0;
  for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x, ++n) { const double v = encOf(px(im, x, y)[channel]); s += v; s2 += v * v; }
  const double m = s / n;
  if (meanOut) *meanOut = m;
  return std::sqrt(std::max(0.0, s2 / n - m * m));
}

}  // namespace

TEST(nlm_removes_noise_but_keeps_edges) {
  const int W = 160, H = 100;
  auto clean = [&](int x, int y, float* e) { const float v = x < 80 ? 0.30f : 0.70f; e[0] = v; e[1] = v * 0.9f; e[2] = v * 0.8f + 0.05f * y / H; };
  ImagePtr noisy = fromEncoded(W, H, [&](int x, int y, float* e) {
    clean(x, y, e);
    const float n = 0.04f * noiseAt(x, y, 1);
    for (int c = 0; c < 3; ++c) e[c] += n * (c == 1 ? 1.0f : 0.8f) + 0.02f * noiseAt(x, y, 7 + c);   // luma noise plus some colour noise
  });
  const double before = stdDev(*noisy, 10, 10, 70, 90, 1);
  NlmParams p; p.luminance = 70; p.color = 60; p.detail = 30;
  auto out = applyNlmDenoise(*noisy, p);
  EXPECT(out.ok());
  const double after = stdDev(*out.value(), 10, 10, 70, 90, 1);
  std::printf("    flat-area noise %.4f -> %.4f\n", before, after);
  EXPECT(after < before * 0.45);
  // The edge between the halves keeps (almost) its full step.
  double lo, hi;
  stdDev(*out.value(), 55, 20, 70, 80, 1, &lo); stdDev(*out.value(), 90, 20, 105, 80, 1, &hi);
  EXPECT(hi - lo > 0.36);   // true step is 0.36 (0.9 * 0.4)
  // Right next to the edge, it is not smeared: the pixel just left of it is still dark, just right of it still bright.
  EXPECT(encOf(px(*out.value(), 77, 50)[1]) < 0.40);
  EXPECT(encOf(px(*out.value(), 82, 50)[1]) > 0.55);
  // It does better than a plain Gaussian blur of the same smoothing (which smears the edge): compare edge sharpness 4 px apart.
  EXPECT(encOf(px(*out.value(), 83, 50)[1]) - encOf(px(*out.value(), 76, 50)[1]) > 0.28);
  // Zero strength is exactly a copy.
  NlmParams off;
  auto same = applyNlmDenoise(*noisy, off);
  EXPECT(same.ok());
  EXPECT_EQ(std::memcmp(same.value()->row<float>(5), noisy->row<float>(5), size_t(W) * 16), 0);
}

TEST(deblur_recovers_a_blurred_picture) {
  const int W = 600, H = 200;
  ImagePtr sharp = fromEncoded(W, H, [&](int x, int y, float* e) {
    const float v = (((x / 37) + (y / 29)) & 1) ? 0.78f : 0.22f;
    e[0] = v; e[1] = v * 0.95f; e[2] = v * 0.9f;
  });
  // Blur it with a known Gaussian (sigma 1.5 px) in linear light, as a lens would.
  auto blurredM = sharp->clone().take();
  for (int c = 0; c < 3; ++c) {
    std::vector<float> plane(size_t(W) * H);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) plane[size_t(y) * W + x] = blurredM->row<float>(y)[x * 4 + c];
    gaussianBlurPlane(plane, W, H, 1.5f);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) blurredM->row<float>(y)[x * 4 + c] = plane[size_t(y) * W + x];
  }
  ImagePtr blurred = blurredM;
  auto err = [&](const Image& a) { double s = 0; for (int y = 10; y < H - 10; ++y) for (int x = 10; x < W - 10; ++x) s += std::fabs(px(a, x, y)[1] - px(*sharp, x, y)[1]); return s / (double(W - 20) * (H - 20)); };
  DeblurParams p; p.amount = 100; p.radius = 2.5f; p.iterations = 12; p.noise = 0;   // sigma = 2.5 * 600/1000 = 1.5 px
  auto out = applyDeblur(*blurred, p);
  EXPECT(out.ok());
  std::printf("    error vs sharp: blurred %.4f, deblurred %.4f\n", err(*blurred), err(*out.value()));
  EXPECT(err(*out.value()) < err(*blurred) * 0.9);
  // The point of deblurring is steeper edges, without ringing: compare the steepest step along a row crossing a block edge.
  auto steepest = [&](const Image& a) { float best = 0; for (int x = 20; x < W - 20; ++x) best = std::max(best, std::fabs(px(a, x + 1, 100)[1] - px(a, x - 1, 100)[1])); return best; };
  std::printf("    steepest edge: blurred %.4f, deblurred %.4f, sharp %.4f\n", steepest(*blurred), steepest(*out.value()), steepest(*sharp));
  EXPECT(steepest(*out.value()) > steepest(*blurred) * 1.4f);
  float maxV = 0, minV = 1;
  for (int x = 20; x < W - 20; ++x) { maxV = std::max(maxV, px(*out.value(), x, 100)[1]); minV = std::min(minV, px(*out.value(), x, 100)[1]); }
  float sMax = 0, sMin = 1;
  for (int x = 20; x < W - 20; ++x) { sMax = std::max(sMax, px(*sharp, x, 100)[1]); sMin = std::min(sMin, px(*sharp, x, 100)[1]); }
  EXPECT(maxV < sMax * 1.15f);   // ringing stays small
  EXPECT(minV > sMin - 0.03f);
  for (int y = 0; y < H; ++y) for (int x = 0; x < W * 4; ++x) if (!std::isfinite(out.value()->row<float>(y)[x])) { EXPECT(false); return; }
  // Hue is preserved (same gain on all channels): the R:G ratio of a pixel is unchanged.
  const float* a = px(*blurred, 300, 100); const float* b = px(*out.value(), 300, 100);
  EXPECT_NEAR(a[0] / a[1], b[0] / b[1], 1e-3);
  // Noise damping: on a noisy picture, a high damping amplifies the grain less.
  ImagePtr grainy = fromEncoded(W, H, [&](int x, int y, float* e) { const float v = 0.5f + 0.03f * noiseAt(x, y, 3); e[0] = e[1] = e[2] = v; });
  DeblurParams loud = p, quiet = p; loud.noise = 0; quiet.noise = 100;
  const double nLoud = stdDev(*applyDeblur(*grainy, loud).take(), 50, 20, 500, 180, 1), nQuiet = stdDev(*applyDeblur(*grainy, quiet).take(), 50, 20, 500, 180, 1);
  std::printf("    grain std: undamped %.4f, damped %.4f (input %.4f)\n", nLoud, nQuiet, stdDev(*grainy, 50, 20, 500, 180, 1));
  EXPECT(nQuiet < nLoud);
}

TEST(soften_skin_smooths_skin_but_not_edges_or_other_colours) {
  const int W = 240, H = 120;
  // Left half skin tone with fine texture, right half blue with the same texture, a sharp dark bar across the skin.
  ImagePtr src = fromEncoded(W, H, [&](int x, int y, float* e) {
    const float t = 0.03f * noiseAt(x, y, 5);
    if (x < 120) { e[0] = 0.80f + t; e[1] = 0.60f + t; e[2] = 0.50f + t; } else { e[0] = 0.20f + t; e[1] = 0.35f + t; e[2] = 0.75f + t; }
    if (x > 50 && x < 70) { e[0] = 0.25f; e[1] = 0.15f; e[2] = 0.12f; }
  });
  SoftenSkinParams p; p.amount = 100; p.radius = 10; p.smoothness = 60; p.keepDetail = 0;
  auto out = applySoftenSkin(*src, p);
  EXPECT(out.ok());
  const double skinBefore = stdDev(*src, 85, 10, 115, 110, 0), skinAfter = stdDev(*out.value(), 85, 10, 115, 110, 0);
  const double blueBefore = stdDev(*src, 140, 10, 220, 110, 2), blueAfter = stdDev(*out.value(), 140, 10, 220, 110, 2);
  std::printf("    skin texture %.4f -> %.4f, blue texture %.4f -> %.4f\n", skinBefore, skinAfter, blueBefore, blueAfter);
  EXPECT(skinAfter < skinBefore * 0.5);
  EXPECT(blueAfter > blueBefore * 0.95);   // not skin: left alone
  EXPECT(encOf(px(*out.value(), 60, 60)[0]) < 0.35f);     // the dark bar stays dark
  EXPECT(encOf(px(*out.value(), 90, 60)[0]) > 0.70f);     // and its surroundings stay bright
  // keepDetail puts texture back; skinOnly = 0 smooths the blue too.
  SoftenSkinParams keep = p; keep.keepDetail = 100;
  EXPECT_NEAR(stdDev(*applySoftenSkin(*src, keep).take(), 85, 10, 115, 110, 0), skinBefore, 1e-4);
  SoftenSkinParams all = p; all.skinOnly = 0;
  EXPECT(stdDev(*applySoftenSkin(*src, all).take(), 140, 10, 220, 110, 2) < blueBefore * 0.5);
  SoftenSkinParams off;
  EXPECT_EQ(std::memcmp(applySoftenSkin(*src, off).take()->row<float>(3), src->row<float>(3), size_t(W) * 16), 0);
}

TEST(red_eye_turns_red_pupils_dark_and_leaves_the_rest) {
  const int W = 200, H = 150;
  ImagePtr src = fromEncoded(W, H, [&](int x, int y, float* e) {
    const float d1 = std::hypot(x - 70.f, y - 70.f), d2 = std::hypot(x - 130.f, y - 70.f);
    if (d1 < 8 || d2 < 8) { e[0] = 0.85f; e[1] = 0.12f; e[2] = 0.10f; }       // red pupils
    else if (std::hypot(x - 100.f, y - 120.f) < 10) { e[0] = 0.85f; e[1] = 0.12f; e[2] = 0.10f; }   // a red object elsewhere
    else { e[0] = 0.55f; e[1] = 0.45f; e[2] = 0.40f; }                        // skin
  });
  RedEyeParams p;
  p.spots = {{70.f / W, 70.f / H, 14.f / W}, {130.f / W, 70.f / H, 14.f / W}};
  auto out = applyRedEye(*src, p);
  EXPECT(out.ok());
  for (int cx : {70, 130}) {
    const float* a = px(*src, cx, 70); const float* b = px(*out.value(), cx, 70);
    EXPECT(encOf(b[0]) < 0.45f);             // no longer red
    EXPECT(encOf(b[0]) - encOf(b[1]) < 0.12f);
    EXPECT(luma(b) < luma(a));               // and darker
  }
  EXPECT_EQ(std::memcmp(px(*out.value(), 100, 120), px(*src, 100, 120), 16), 0);   // the red object is outside any spot
  EXPECT_EQ(std::memcmp(px(*out.value(), 20, 20), px(*src, 20, 20), 16), 0);
  EXPECT_NEAR(encOf(px(*out.value(), 70, 50)[1]), encOf(px(*src, 70, 50)[1]), 1e-6);   // skin inside the spot circle is not red enough to change
  RedEyeParams none;
  EXPECT_EQ(std::memcmp(applyRedEye(*src, none).take()->row<float>(70), src->row<float>(70), size_t(W) * 16), 0);
}

TEST(advanced_ops_are_registered_with_valid_defaults) {
  for (const char* type : {"denoise-nlm", "deblur", "soften-skin", "red-eye"}) {
    const OperationDef* d = OperationRegistry::builtin().find(type);
    EXPECT(d != nullptr);
    if (!d) continue;
    auto n = d->normalize(Json::object());
    EXPECT(n.ok());
    EXPECT(d->isIdentity(n.value()));   // defaults do nothing
    EXPECT(d->tileable);
  }
  EXPECT(isImageSpecificOp("red-eye"));
  EXPECT(!OperationRegistry::builtin().find("red-eye")->normalize(Json::parse(R"({"spots":5})").take()).ok());
}

#include "filters/fusion.h"

namespace {
// A scene whose brightness spans about 12 stops: a dark shadowy left, a very bright right, texture everywhere.
float radianceAt(int x, int y, int w, int dx = 0, int dy = 0) {
  x -= dx; y -= dy;
  const float base = 0.002f * std::pow(1500.0f, float(x) / w);               // 0.002 .. 3
  const float tex = 1.0f + 0.3f * noiseAt(x / 4, y / 4, 9);   // random blocky texture (a periodic one would make alignment ambiguous)
  return base * tex;
}

ImagePtr exposureOf(int w, int h, float gain, int dx = 0, int dy = 0) {
  return makeWorking(w, h, [&](int x, int y, float* p) {
    const float v = std::min(1.0f, radianceAt(x, y, w, dx, dy) * gain);
    p[0] = v; p[1] = v * 0.95f; p[2] = v * 0.9f;
  });
}
}  // namespace

TEST(fusion_keeps_detail_in_shadows_and_highlights) {
  const int W = 320, H = 160;
  std::vector<ImagePtr> bracket = {exposureOf(W, H, 0.12f), exposureOf(W, H, 1.0f), exposureOf(W, H, 8.0f)};
  auto fused = fuseExposures(bracket);
  EXPECT(fused.ok());
  const Image& f = *fused.value();
  // Texture contrast (local standard deviation) in a dark and in a bright region, for the mid exposure and for the fusion.
  auto cellContrast = [&](const Image& im, int cx, int cy) { return stdDev(im, cx, cy, cx + 24, cy + 24, 1); };
  const double darkMid = cellContrast(*bracket[1], 20, 60), darkFused = cellContrast(f, 20, 60);
  const double brightMid = cellContrast(*bracket[1], 280, 60), brightFused = cellContrast(f, 280, 60);
  std::printf("    dark detail %.3f -> %.3f, bright detail %.3f -> %.3f\n", darkMid, darkFused, brightMid, brightFused);
  EXPECT(darkFused > darkMid * 1.5);       // shadows opened up, the mid exposure had crushed them
  EXPECT(brightFused > brightMid * 1.2);   // the highlights the mid exposure clipped are back
  // Everything is finite and inside the range; the result lies between the darkest and the brightest input.
  for (int y = 0; y < H; ++y) for (int x = 0; x < W * 4; ++x) { const float v = f.row<float>(y)[x]; EXPECT(std::isfinite(v) && v >= 0 && v <= 1.0001f); }
  // Two images of the same exposure fuse to (almost) that image.
  auto same = fuseExposures({bracket[1], bracket[1]});
  EXPECT(same.ok());
  double worst = 0;
  for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) worst = std::max(worst, double(std::fabs(encOf(px(*same.value(), x, y)[1]) - encOf(px(*bracket[1], x, y)[1]))));
  EXPECT(worst < 0.01);
  // Order of the inputs does not matter.
  auto shuffled = fuseExposures({bracket[2], bracket[0], bracket[1]});
  EXPECT(shuffled.ok());
  EXPECT_NEAR(encOf(px(*shuffled.value(), 100, 50)[1]), encOf(px(f, 100, 50)[1]), 0.01);
  // Bad input.
  EXPECT(!fuseExposures({bracket[0]}).ok());
  EXPECT(!fuseExposures({bracket[0], exposureOf(100, 50, 1.0f)}).ok());
}

TEST(fusion_aligns_hand_held_frames) {
  const int W = 320, H = 160;
  // A bracket whose frames drifted by a few pixels, as a hand-held burst does.
  std::vector<ImagePtr> still = {exposureOf(W, H, 0.12f), exposureOf(W, H, 1.0f), exposureOf(W, H, 8.0f)};
  std::vector<ImagePtr> shaken = {exposureOf(W, H, 0.12f, 5, -3), exposureOf(W, H, 1.0f), exposureOf(W, H, 8.0f, -4, 2)};
  const auto s0 = estimateShift(*shaken[1], *shaken[0]), s2 = estimateShift(*shaken[1], *shaken[2]);
  std::printf("    estimated shifts (%d,%d) and (%d,%d); true (-5,3) and (4,-2)\n", s0.first, s0.second, s2.first, s2.second);
  EXPECT_EQ(s0.first, -5); EXPECT_EQ(s0.second, 3);
  EXPECT_EQ(s2.first, 4); EXPECT_EQ(s2.second, -2);
  auto ref = fuseExposures(still);
  FuseParams noAlign; noAlign.align = false;
  auto aligned = fuseExposures(shaken), misaligned = fuseExposures(shaken, noAlign);
  EXPECT(ref.ok() && aligned.ok() && misaligned.ok());
  auto diff = [&](const Image& a) { double s = 0; for (int y = 12; y < H - 12; ++y) for (int x = 12; x < W - 12; ++x) s += std::fabs(encOf(px(a, x, y)[1]) - encOf(px(*ref.value(), x, y)[1])); return s / ((W - 24) * (H - 24)); };
  std::printf("    difference to the still bracket: aligned %.4f, not aligned %.4f\n", diff(*aligned.value()), diff(*misaligned.value()));
  EXPECT(diff(*aligned.value()) < diff(*misaligned.value()) * 0.4);
}
