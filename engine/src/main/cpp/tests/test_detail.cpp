#include "filters/blur.h"
#include "filters/detail.h"
#include "filters/hsl.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static float lin(float v) { return srgbToLinear(v); }
static float encAt(const Image& i, int x, int y, int c = 0) { return linearToSrgb(px(i, x, y)[c]); }

// Vertical step edge: dark left, bright right, at x = w/2.
static ImagePtr stepEdge(int w, int h, float lo = 0.3f, float hi = 0.7f) {
  return makeWorking(w, h, [=](int x, int, float* p) { p[0] = p[1] = p[2] = lin(x < w / 2 ? lo : hi); });
}

TEST(blur_preserves_mean_and_smooths) {
  const int w = 50, h = 40;
  std::vector<float> a(w * h, 0.0f);
  a[20 * w + 25] = 1000.0f;  // impulse
  gaussianBlurPlane(a, w, h, 3.0f);
  double sum = 0; float mx = 0;
  for (float v : a) { sum += v; mx = std::max(mx, v); }
  EXPECT_NEAR(sum, 1000.0, 0.5);          // energy conserved (impulse far from edges)
  EXPECT(mx < 60.0f && mx > 5.0f);          // spread out, but not vanished
  std::vector<float> flat(w * h, 0.7f);
  gaussianBlurPlane(flat, w, h, 8.0f);
  for (float v : flat) EXPECT_NEAR(v, 0.7, 1e-5);
  std::vector<float> same = a;
  gaussianBlurPlane(same, w, h, 0.2f);       // below threshold: untouched
  EXPECT(same == a);
}

TEST(sharpen_identity_flat_and_overshoot) {
  auto flat = solid(32, 32, 0.2f, 0.3f, 0.4f);
  auto s0 = applySharpen(*flat, {80, 1.0f, 0}).take();
  EXPECT_NEAR(px(*s0, 16, 16)[1], 0.3, 1e-4);   // flat areas are untouched

  auto edge = stepEdge(1000, 8);
  auto none = applySharpen(*edge, {0, 1.0f, 0}).take();
  EXPECT_NEAR(px(*none, 499, 5)[0], px(*edge, 499, 5)[0], 1e-6);

  auto sh = applySharpen(*edge, {100, 1.0f, 0}).take();
  EXPECT(encAt(*sh, 499, 5) < 0.3f - 0.01f);     // dark side undershoots
  EXPECT(encAt(*sh, 500, 5) > 0.7f + 0.01f);     // bright side overshoots
  EXPECT_NEAR(encAt(*sh, 50, 5), 0.3, 1e-3);     // far from the edge nothing changes

  // Threshold acts as a noise gate: faint detail is left alone, strong edges are not.
  auto faint = stepEdge(1000, 8, 0.50f, 0.51f);
  auto gated = applySharpen(*faint, {100, 1.0f, 100}).take();
  EXPECT_NEAR(encAt(*gated, 499, 5), 0.50, 2e-3);
}

TEST(spatial_filters_are_resolution_independent) {
  // The same scene at 1000 px and 2000 px wide must get a comparable sharpening halo.
  auto small = stepEdge(1000, 6), large = stepEdge(2000, 6);
  auto a = applySharpen(*small, {100, 1.0f, 0}).take(), b = applySharpen(*large, {100, 1.0f, 0}).take();
  float ovA = 0, ovB = 0;
  for (int x = 500; x < 530; ++x) ovA = std::max(ovA, encAt(*a, x, 3) - 0.7f);
  for (int x = 1000; x < 1060; ++x) ovB = std::max(ovB, encAt(*b, x, 3) - 0.7f);
  EXPECT(ovA > 0.01f && ovB > 0.01f);
  EXPECT_NEAR(ovA / ovB, 1.0, 0.25);
}

TEST(clarity_adds_midtone_contrast_only) {
  auto flat = solid(40, 40, 0.2f, 0.2f, 0.2f);
  EXPECT_NEAR(px(*applyClarity(*flat, 100).take(), 20, 20)[0], 0.2, 1e-4);

  auto mid = stepEdge(200, 10, 0.45f, 0.55f), extreme = stepEdge(200, 10, 0.0f, 0.1f);
  auto m = applyClarity(*mid, 100).take(), e = applyClarity(*extreme, 100).take();
  const float gainMid = (encAt(*m, 105, 5) - encAt(*m, 95, 5)) / 0.10f;
  const float gainDark = (encAt(*e, 105, 5) - encAt(*e, 95, 5)) / 0.10f;
  EXPECT(gainMid > 1.05f);
  EXPECT(gainMid > gainDark);
  auto soft = applyClarity(*mid, -100).take();
  EXPECT((encAt(*soft, 105, 5) - encAt(*soft, 95, 5)) < 0.10f);
  EXPECT_NEAR(px(*m, 3, 3)[3], 1.0, 1e-6);
}

TEST(denoise_reduces_noise_but_keeps_edges_and_colour_blocks) {
  const int w = 120, h = 60;
  auto noisy = makeWorking(w, h, [&](int x, int y, float* p) {
    const float n = (((x * 7919 + y * 104729) % 97) / 96.0f - 0.5f) * 0.04f;  // fixed pseudo-noise
    const float v = lin((x < w / 2 ? 0.30f : 0.70f) + n);
    p[0] = p[1] = p[2] = v;
  });
  auto variance = [&](const Image& i, int x0, int x1) {
    double m = 0, m2 = 0; int n = 0;
    for (int y = 10; y < 50; ++y) for (int x = x0; x < x1; ++x) { const double v = encAt(i, x, y); m += v; m2 += v * v; ++n; }
    m /= n; return m2 / n - m * m;
  };
  auto out = applyDenoise(*noisy, 100, 0).take();
  EXPECT(variance(*out, 10, 40) < variance(*noisy, 10, 40) * 0.5);
  EXPECT(encAt(*out, w / 2 - 3, 30) < 0.40f);   // edge survives
  EXPECT(encAt(*out, w / 2 + 3, 30) > 0.60f);

  auto none = applyDenoise(*noisy, 0, 0).take();
  EXPECT_NEAR(px(*none, 7, 7)[0], px(*noisy, 7, 7)[0], 1e-5);

  // Colour noise: random red/green speckle on grey becomes calmer, luma stays.
  auto chroma = makeWorking(400, 40, [](int x, int y, float* p) {
    const float d = ((x + y) & 1) ? 0.03f : -0.03f;
    p[0] = lin(0.5f + d); p[1] = lin(0.5f - d); p[2] = lin(0.5f);
  });
  auto cd = applyDenoise(*chroma, 0, 100).take();
  const float before = std::fabs(encAt(*chroma, 200, 20, 0) - encAt(*chroma, 200, 20, 1));
  const float after = std::fabs(encAt(*cd, 200, 20, 0) - encAt(*cd, 200, 20, 1));
  EXPECT(after < before * 0.5f);
  EXPECT_NEAR(luma(px(*cd, 200, 20)), luma(px(*chroma, 200, 20)), 0.02);
}

TEST(vignette_darkens_corners_and_spares_centre) {
  auto img = solid(100, 80, 0.5f, 0.5f, 0.5f);
  auto dark = applyVignette(*img, {-100, 50, 50, 0}).take();
  EXPECT_NEAR(px(*dark, 50, 40)[0], 0.5, 1e-5);
  EXPECT(px(*dark, 0, 0)[0] < 0.25f);
  EXPECT(px(*dark, 99, 79)[0] < 0.25f);
  EXPECT_NEAR(px(*dark, 0, 0)[0], px(*dark, 99, 79)[0], 1e-4);  // symmetric
  auto light = applyVignette(*img, {100, 50, 50, 0}).take();
  EXPECT(px(*light, 0, 0)[0] > 0.9f);
  // Lower midpoint reaches further inwards.
  auto wide = applyVignette(*img, {-100, 10, 50, 0}).take();
  EXPECT(px(*wide, 20, 15)[0] < px(*dark, 20, 15)[0]);
  EXPECT(px(*applyVignette(*img, {-100, 50, 50, 100}).take(), 50, 5)[0] <= px(*applyVignette(*img, {-100, 50, 50, -100}).take(), 50, 5)[0] + 1.0f);
}

TEST(grain_is_deterministic_bounded_and_scaled) {
  auto img = solid(64, 64, 0.2140f, 0.2140f, 0.2140f);
  auto a = applyGrain(*img, {60, 25, 7}).take(), b = applyGrain(*img, {60, 25, 7}).take();
  EXPECT(std::memcmp(a->data(), b->data(), a->sizeBytes()) == 0);
  auto c = applyGrain(*img, {60, 25, 8}).take();
  EXPECT(std::memcmp(a->data(), c->data(), a->sizeBytes()) != 0);
  EXPECT(std::memcmp(applyGrain(*img, {0, 25, 7}).take()->data(), img->data(), img->sizeBytes()) == 0);

  double mean = 0, var = 0;
  for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) mean += encAt(*a, x, y);
  mean /= 64 * 64;
  for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) { const double d = encAt(*a, x, y) - mean; var += d * d; }
  var /= 64 * 64;
  EXPECT_NEAR(mean, 0.5, 0.01);       // adds texture, not exposure
  EXPECT(var > 1e-5 && var < 0.01);   // visible but not overwhelming
  // Same grain on every channel (luminance grain).
  EXPECT_NEAR(px(*a, 10, 10)[0], px(*a, 10, 10)[2], 1e-5);
}

TEST(hsl_targets_only_the_chosen_band) {
  auto img = makeWorking(4, 1, [](int x, int, float* p) {
    const float cols[4][3] = {{0.8f, 0.2f, 0.2f}, {0.2f, 0.2f, 0.85f}, {0.5f, 0.5f, 0.5f}, {0.2f, 0.8f, 0.2f}};
    for (int c = 0; c < 3; ++c) p[c] = lin(cols[x][c]);
  });
  HslParams none{};
  auto same = applyHsl(*img, none).take();
  for (int x = 0; x < 4; ++x) for (int c = 0; c < 3; ++c) EXPECT_NEAR(px(*same, x, 0)[c], px(*img, x, 0)[c], 1e-5);

  HslParams bluesGone{};
  bluesGone[5].sat = -100;  // blue band
  auto out = applyHsl(*img, bluesGone).take();
  EXPECT_NEAR(px(*out, 0, 0)[0], px(*img, 0, 0)[0], 1e-4);       // red untouched
  EXPECT_NEAR(px(*out, 3, 0)[1], px(*img, 3, 0)[1], 1e-4);       // green untouched
  const float* b = px(*out, 1, 0);
  EXPECT_NEAR(encAt(*out, 1, 0, 0), encAt(*out, 1, 0, 2), 0.02);  // blue pixel is now grey-ish
  EXPECT(std::fabs(b[0] - b[2]) < std::fabs(px(*img, 1, 0)[0] - px(*img, 1, 0)[2]) * 0.2f);
  EXPECT_NEAR(px(*out, 2, 0)[0], px(*img, 2, 0)[0], 1e-6);       // neutral grey is never touched

  HslParams redToOrange{};
  redToOrange[0].hue = 100;  // +30 degrees
  auto r = applyHsl(*img, redToOrange).take();
  EXPECT(encAt(*r, 0, 0, 1) > encAt(*img, 0, 0, 1) + 0.1f);       // more green => red moves towards orange/yellow

  HslParams greenLum{};
  greenLum[3].lum = 100;
  auto g = applyHsl(*img, greenLum).take();
  EXPECT(luma(px(*g, 3, 0)) > luma(px(*img, 3, 0)));
  EXPECT_NEAR(px(*g, 3, 0)[3], 1.0, 1e-6);
}

TEST(hsl_hue_bands_blend_smoothly) {
  // Sweep the hue wheel: with one band shifted, adjacent hues must change gradually.
  HslParams p{};
  p[3].hue = 100;  // green
  auto wheel = makeWorking(360, 1, [](int x, int, float* c) {
    const float h = x / 60.0f, k = 1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f);
    const float rgb[6][3] = {{1, k, 0}, {k, 1, 0}, {0, 1, k}, {0, k, 1}, {k, 0, 1}, {1, 0, k}};
    for (int i = 0; i < 3; ++i) c[i] = lin(0.1f + 0.8f * rgb[int(h) % 6][i]);
  });
  auto out = applyHsl(*wheel, p).take();
  float maxJump = 0;
  for (int x = 1; x < 360; ++x) maxJump = std::max(maxJump, std::fabs(encAt(*out, x, 0, 1) - encAt(*out, x - 1, 0, 1)));
  EXPECT(maxJump < 0.08f);
}
