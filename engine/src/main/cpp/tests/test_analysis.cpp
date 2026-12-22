#include <cmath>

#include "analysis/analysis.h"
#include "filters/lightroom.h"
#include "geometry/transform.h"
#include "graph/preset.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

// A scene with strong axis-aligned structure: blocks, a horizon line, verticals.
static ImagePtr architecture(int w, int h) {
  return makeWorking(w, h, [&](int x, int y, float* p) {
    float v = 0.15f + 0.5f * (y > h * 0.45f);                                 // horizon
    if ((x / 53) % 3 == 0 && y > h * 0.1f && y < h * 0.45f) v = 0.9f;          // buildings
    if (y > h * 0.7f && (y / 17) % 2 == 0) v *= 0.6f;                          // stripes
    p[0] = v; p[1] = v * 0.95f; p[2] = v * 0.9f;
  });
}

static float medianEncoded(const Image& img) {
  std::vector<float> v;
  for (int y = 0; y < img.height(); ++y) for (int x = 0; x < img.width(); ++x) v.push_back(linearToSrgb(luma(px(img, x, y))));
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}

static ImagePtr applyAuto(const ImagePtr& src, const Preset& preset) {
  EditDocument doc = applyPreset(EditDocument{}, preset).take();
  Renderer r;
  RenderOptions ro; ro.useCache = false;
  return r.render(src, doc, ro).take().image;
}

TEST(horizon_detects_tilt_in_both_directions_and_axis_aligned_scenes) {
  ImagePtr level = architecture(480, 320);
  auto base = detectHorizon(*level).take();
  EXPECT(base.found);
  EXPECT_NEAR(base.angleDegrees, 0.0, 0.6);

  for (float tilt : {5.0f, -7.0f, 2.0f, 12.0f, -15.0f}) {
    ImagePtr tilted = straighten(*level, tilt).take();   // rotate by `tilt` degrees clockwise
    auto r = detectHorizon(*tilted).take();
    if (!r.found || std::fabs(r.angleDegrees + tilt) > 0.8f)
      std::printf("    tilt %.1f: found=%d angle=%.2f conf=%.2f\n", tilt, r.found, r.angleDegrees, r.confidence);
    EXPECT(r.found);
    EXPECT_NEAR(r.angleDegrees, -tilt, 0.8);              // the straighten angle that undoes it
    // And applying that angle really levels the picture.
    if (r.found) {
      ImagePtr fixed = straighten(*tilted, r.angleDegrees).take();
      auto again = detectHorizon(*fixed).take();
      EXPECT(std::fabs(again.angleDegrees) < 0.8f);
    }
  }
}

TEST(horizon_tolerates_noise_and_clutter) {
  ImagePtr base = architecture(480, 320);
  ImagePtr noisy = makeWorking(480, 320, [&](int x, int y, float* p) {
    uint32_t h = uint32_t(x) * 2654435761u ^ uint32_t(y) * 40503u; h ^= h >> 13; h *= 0x5bd1e995; h ^= h >> 15;
    const float n = ((h & 255) / 255.0f - 0.5f) * 0.12f;
    const float* s = px(*base, x, y);
    p[0] = s[0] + n; p[1] = s[1] + n; p[2] = s[2] + n;
  });
  auto r = detectHorizon(*straighten(*noisy, 4.0f).take()).take();
  EXPECT(r.found);
  EXPECT_NEAR(r.angleDegrees, -4.0, 1.0);
}

TEST(horizon_refuses_when_there_is_nothing_to_go_on) {
  EXPECT(!detectHorizon(*solid(300, 200, 0.4f, 0.4f, 0.4f)).take().found);              // no edges
  ImagePtr noise = makeWorking(300, 200, [](int x, int y, float* p) {                   // isotropic texture
    uint32_t h = uint32_t(x) * 2654435761u ^ uint32_t(y) * 40503u; h ^= h >> 13; h *= 0x5bd1e995; h ^= h >> 15;
    p[0] = p[1] = p[2] = (h & 255) / 255.0f;
  });
  EXPECT(!detectHorizon(*noise).take().found);
  EXPECT(detectHorizon(*solid(8, 8, 0.5f, 0.5f, 0.5f)).ok());                            // tiny image: not an error
}

TEST(auto_enhance_moves_exposure_and_range_the_right_way) {
  // Dark, bright and flat pictures all end up nearer a mid median than they started.
  auto gradient = [](float lo, float hi) {
    return makeWorking(200, 120, [=](int x, int y, float* p) {
      const float t = (x + 0.37f * y) / 244.0f;
      const float v = srgbToLinear(lo + (hi - lo) * std::clamp(t, 0.0f, 1.0f));
      p[0] = v; p[1] = v * 0.98f; p[2] = v * 0.96f;
    });
  };
  struct Case { const char* name; ImagePtr img; };
  const Case cases[] = {{"dark", gradient(0.01f, 0.35f)}, {"bright", gradient(0.65f, 1.0f)}, {"flat", gradient(0.40f, 0.55f)}};
  for (const Case& c : cases) {
    AutoOptions toneOnly; toneOnly.dehaze = false;   // a flat grey ramp also looks hazy: judge the exposure logic by itself
    auto preset = suggestAutoEnhance(*c.img, toneOnly).take();
    EXPECT(!preset.operations.empty());
    ImagePtr out = applyAuto(c.img, preset);
    const float before = std::fabs(medianEncoded(*c.img) - 0.46f), after = std::fabs(medianEncoded(*out) - 0.46f);
    if (!(after <= before + 1e-3f)) std::printf("    %s: median error %.3f -> %.3f\n", c.name, before, after);
    EXPECT(after <= before + 1e-3f);
    // Never produces an invalid document.
    EXPECT(applyPreset(EditDocument{}, preset, 0.5f).ok());
  }
  // The dark one is brightened, the bright one darkened, the flat one gains contrast.
  auto ev = [&](const ImagePtr& i) { AutoOptions t; t.dehaze = false; for (auto& o : suggestAutoEnhance(*i, t).take().operations) if (o.type == "exposure") return o.params["ev"].number(); return 0.0; };
  EXPECT(ev(cases[0].img) > 0.3);
  EXPECT(ev(cases[1].img) < -0.1);
  double contrast = 0;
  AutoOptions flatOpts; flatOpts.dehaze = false;
  for (auto& o : suggestAutoEnhance(*cases[2].img, flatOpts).take().operations) if (o.type == "tone") contrast = o.params["contrast"].number();
  EXPECT(contrast > 10);
}

TEST(auto_enhance_leaves_a_good_picture_alone_and_flags_strong_casts) {
  // A full-range, mid-median, colourful picture needs (almost) nothing.
  ImagePtr good = makeWorking(256, 128, [](int x, int y, float* p) {
    const float t = x / 255.0f;
    p[0] = srgbToLinear(0.02f + 0.96f * t); p[1] = srgbToLinear(0.02f + 0.96f * (0.5f + 0.5f * std::sin(6.0f * t + y * 0.05f))); p[2] = srgbToLinear(0.98f - 0.96f * t);
  });
  auto preset = suggestAutoEnhance(*good).take();
  for (auto& o : preset.operations) {
    if (o.type == "exposure" || o.type == "white-balance") std::printf("    unexpected %s %s\n", o.type.c_str(), o.params.dump().c_str());
    EXPECT(o.type != "exposure" && o.type != "white-balance");
  }
  // A strongly blue image asks for a warmer (higher "scene illuminant") correction; a warm one for cooler.
  auto wb = [&](float r, float b) {
    ImagePtr cast = makeWorking(64, 64, [=](int x, int, float* p) { const float v = 0.2f + 0.3f * x / 63.0f; p[0] = v * r; p[1] = v; p[2] = v * b; });
    for (auto& o : suggestAutoEnhance(*cast).take().operations) if (o.type == "white-balance") return o.params["temperature"].number();
    return 6500.0;
  };
  EXPECT(wb(0.7f, 1.4f) > 6600);   // cool light: red down, blue up
  EXPECT(wb(1.4f, 0.7f) < 6400);   // warm light
  EXPECT_EQ(wb(1.0f, 1.0f), 6500.0);
}

// ---- haze, white balance, options

namespace {

ImagePtr sceneWithNeutrals(int w, int h, float rGain, float bGain) {   // contrasty scene: grey walls and colourful objects, tinted by an illuminant
  return makeWorking(w, h, [&](int x, int y, float* p) {
    const int cell = (x / 32 + y / 32) % 4;
    float c[3];
    switch (cell) {
      case 0: c[0] = c[1] = c[2] = 0.45f; break;                 // grey wall
      case 1: c[0] = 0.7f; c[1] = c[2] = 0.65f; c[0] = c[1] = c[2] = 0.18f; break;   // dark grey
      case 2: c[0] = 0.55f; c[1] = 0.12f; c[2] = 0.1f; break;    // red object
      default: c[0] = c[1] = c[2] = 0.7f; break;                 // light grey
    }
    p[0] = c[0] * rGain; p[1] = c[1]; p[2] = c[2] * bGain;
  });
}

double neutralCast(const Image& img) {   // log2(R/B) of the grey cells
  double r = 0, b = 0; int n = 0;
  for (int y = 0; y < img.height(); y += 8) for (int x = 0; x < img.width(); x += 8) {
    const int cell = (x / 32 + y / 32) % 4;
    if (cell == 2) continue;
    r += px(img, x, y)[0]; b += px(img, x, y)[2]; ++n;
  }
  return std::log2(r / b);
}

double hazeIndex(const Image& img) { return buildLowPass(img, dehazePlanes(img.width(), img.height())[0]).aux[3]; }

const Operation* find(const Preset& p, const char* type) { for (const Operation& o : p.operations) if (o.type == type) return &o; return nullptr; }

}  // namespace

TEST(auto_white_balance_neutralizes_a_cast_and_ignores_scenes_without_neutrals) {
  for (auto [rg, bg] : {std::pair{1.35f, 0.7f}, std::pair{0.72f, 1.3f}, std::pair{1.2f, 0.85f}}) {   // warm, cool, mildly warm
    ImagePtr tinted = sceneWithNeutrals(256, 192, rg, bg);
    auto preset = suggestAutoEnhance(*tinted).take();
    const Operation* wb = find(preset, "white-balance");
    if (!wb) std::printf("    no white balance proposed for cast %.2f\n", neutralCast(*tinted));
    EXPECT(wb != nullptr);
    if (!wb) continue;
    Preset wbOnly; wbOnly.name = "wb"; wbOnly.operations.push_back(*wb);   // judge the white balance by itself
    ImagePtr fixed = applyAuto(tinted, wbOnly);
    const double before = std::fabs(neutralCast(*tinted)), after = std::fabs(neutralCast(*fixed));
    if (!(after < before * 0.6)) std::printf("    cast %.3f -> %.3f\n", before, after);
    EXPECT(after < before * 0.6);   // most of the cast is gone (70% of it is proposed on purpose)
  }
  // The direction: a warm (orange) picture is balanced as if lit by a low-temperature source, a cool one the opposite.
  auto temp = [&](float rg, float bg) { auto* wb = find(suggestAutoEnhance(*sceneWithNeutrals(256, 192, rg, bg)).take(), "white-balance"); (void)wb; return wb; };
  (void)temp;
  const Operation* warm = nullptr; auto warmPreset = suggestAutoEnhance(*sceneWithNeutrals(256, 192, 1.35f, 0.7f)).take(); warm = find(warmPreset, "white-balance");
  auto coolPreset = suggestAutoEnhance(*sceneWithNeutrals(256, 192, 0.72f, 1.3f)).take(); const Operation* cool = find(coolPreset, "white-balance");
  EXPECT(warm && cool && warm->params["temperature"].number() < 6500 && cool->params["temperature"].number() > 6500);
  // A neutral scene gets none, and neither does a picture that is almost entirely one colour (no neutrals to judge by).
  EXPECT(find(suggestAutoEnhance(*sceneWithNeutrals(256, 192, 1.0f, 1.0f)).take(), "white-balance") == nullptr);
  ImagePtr sunset = makeWorking(256, 192, [](int x, int y, float* p) { p[0] = 0.8f; p[1] = 0.3f + 0.1f * y / 192.0f; p[2] = 0.08f; });
  EXPECT(find(suggestAutoEnhance(*sunset).take(), "white-balance") == nullptr);
}

TEST(auto_dehaze_proposes_only_for_hazy_pictures_and_helps) {
  ImagePtr clear = makeWorking(256, 192, [](int x, int y, float* p) {
    const bool sky = y < 60;
    const float block = (((x / 23) + (y / 19)) & 1) ? 1.0f : 0.3f;
    if (sky) { p[0] = 0.2f; p[1] = 0.35f; p[2] = 0.75f; } else { p[0] = 0.3f * block; p[1] = 0.22f * block; p[2] = 0.1f * block; }
  });
  const float A[3] = {0.8f, 0.83f, 0.88f};
  ImagePtr hazy = makeWorking(256, 192, [&](int x, int y, float* p) { for (int c = 0; c < 3; ++c) p[c] = px(*clear, x, y)[c] * 0.5f + A[c] * 0.5f; });
  EXPECT(find(suggestAutoEnhance(*clear).take(), "dehaze") == nullptr);
  auto preset = suggestAutoEnhance(*hazy).take();
  const Operation* d = find(preset, "dehaze");
  EXPECT(d != nullptr);
  if (d) { EXPECT(d->params["amount"].number() >= 8); EXPECT(d->params["amount"].number() <= 50); }
  ImagePtr fixed = applyAuto(hazy, preset);
  EXPECT(hazeIndex(*fixed) < hazeIndex(*hazy));
  // Dehaze stretches the range, so Auto asks for less extra contrast than it would for the same picture without it.
  AutoOptions noHaze; noHaze.dehaze = false;
  auto contrast = [&](const Preset& p) { auto* t = find(p, "tone"); return t ? t->params["contrast"].number() : 0.0; };
  EXPECT(contrast(preset) <= contrast(suggestAutoEnhance(*hazy, noHaze).take()));
}

TEST(auto_options_select_what_is_proposed) {
  ImagePtr tinted = sceneWithNeutrals(256, 192, 1.35f, 0.7f);
  AutoOptions none; none.tone = none.whiteBalance = none.color = none.dehaze = false;
  EXPECT(suggestAutoEnhance(*tinted, none).take().operations.empty());
  AutoOptions wbOnly = none; wbOnly.whiteBalance = true;
  auto p = suggestAutoEnhance(*tinted, wbOnly).take();
  EXPECT_EQ(p.operations.size(), size_t(1));
  EXPECT(p.operations[0].type == "white-balance");
  AutoOptions noWb; noWb.whiteBalance = false;
  EXPECT(find(suggestAutoEnhance(*tinted, noWb).take(), "white-balance") == nullptr);
  AutoOptions colorOnly = none; colorOnly.color = true;
  for (auto& o : suggestAutoEnhance(*tinted, colorOnly).take().operations) EXPECT(o.type == "color");
  // Everything proposed is a valid, applicable document.
  EXPECT(applyPreset(EditDocument{}, suggestAutoEnhance(*tinted).take()).ok());
}

TEST(auto_white_balance_does_not_treat_foliage_as_neutral) {
  // Found on a real photograph: a frame full of green leaves with a few bright gaps. The leaves are the dominant colour,
  // not a cast, and "correcting" them pushed the tint to +131 (magenta).
  ImagePtr leaves = makeWorking(256, 192, [](int x, int y, float* p) {
    uint32_t h = uint32_t(x) * 2654435761u ^ uint32_t(y) * 40503u; h ^= h >> 13; h *= 0x5bd1e995; h ^= h >> 15;
    const float shade = 0.35f + 0.65f * ((h & 255) / 255.0f);
    const bool gap = (h >> 9) % 23 == 0;                                   // a few bright, near-white gaps
    if (gap) { p[0] = 0.8f; p[1] = 0.82f; p[2] = 0.85f; return; }
    p[0] = 0.07f * shade; p[1] = 0.22f * shade; p[2] = 0.06f * shade;
  });
  auto preset = suggestAutoEnhance(*leaves).take();
  EXPECT(find(preset, "white-balance") == nullptr);
  // And a tint beyond what any light source has is never proposed, even when the colour balance looks off.
  ImagePtr magentaWall = makeWorking(256, 192, [](int, int, float* p) { p[0] = 0.4f; p[1] = 0.2f; p[2] = 0.4f; });
  EXPECT(find(suggestAutoEnhance(*magentaWall).take(), "white-balance") == nullptr);
}

TEST(auto_adjust_works_on_tiny_pictures) {   // found by a sweep over odd sizes: a 1x1 picture crashed the white balance
  for (auto [w, h] : {std::pair{1, 1}, {2, 1}, {1, 7}, {3, 3}, {5, 2}}) {
    ImagePtr img = makeWorking(w, h, [](int x, int y, float* p) { p[0] = 0.2f + 0.1f * x; p[1] = 0.3f; p[2] = 0.1f + 0.05f * y; });
    EXPECT(suggestAutoEnhance(*img).ok());
    EXPECT(detectHorizon(*img).ok());
  }
}

TEST(auto_exposure_does_not_blow_out_a_bright_background) {   // found on a real portrait: Auto clipped 12% of the picture to 30%
  // A dark subject (low median) against a bright, almost white wall.
  ImagePtr portrait = makeWorking(256, 192, [](int x, int y, float* p) {
    const float dx = (x - 128) / 70.0f, dy = (y - 96) / 80.0f;
    if (dx * dx + dy * dy < 1.0f) { p[0] = 0.10f; p[1] = 0.06f; p[2] = 0.045f; }    // dark face
    else { p[0] = 0.90f; p[1] = 0.93f; p[2] = 0.88f; }                              // bright wall, just below white
  });
  auto clipped = [](const Image& img) { long long c = 0; for (int y = 0; y < img.height(); ++y) for (int x = 0; x < img.width(); ++x) { const float* q = px(img, x, y); if (std::max({q[0], q[1], q[2]}) >= 0.995f) ++c; } return double(c) / (double(img.width()) * img.height()); };
  AutoOptions toneOnly; toneOnly.whiteBalance = toneOnly.color = toneOnly.dehaze = false;
  auto preset = suggestAutoEnhance(*portrait, toneOnly).take();
  ImagePtr out = applyAuto(portrait, preset);
  EXPECT(clipped(*out) <= clipped(*portrait) + 0.04);
  // A picture with room at the top is still brightened.
  ImagePtr dim = makeWorking(256, 192, [](int x, int, float* p) { const float v = 0.01f + 0.12f * x / 255.0f; p[0] = p[1] = p[2] = v; });
  const Preset dimPreset = suggestAutoEnhance(*dim, toneOnly).take();
  const Operation* ev = find(dimPreset, "exposure");
  EXPECT(ev != nullptr && ev->params["ev"].number() > 0.3);
}

#include "filters/creative.h"

TEST(blemish_detection_finds_dust_on_a_sky_and_ignores_texture_and_lines) {
  const int W = 900, H = 600;
  struct Dot { int x, y, r; };
  const std::vector<Dot> dust = {{150, 120, 5}, {420, 300, 7}, {700, 180, 4}, {300, 480, 6}, {800, 500, 5}};
  auto sky = [&](int x, int y) { return 0.35f + 0.25f * float(y) / H + 0.05f * float(x) / W; };
  auto noise = [&](int x, int y) { uint32_t h = uint32_t(x) * 2654435761u ^ uint32_t(y) * 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return (h & 1023) / 1023.0f - 0.5f; };
  ImagePtr src = makeWorking(W, H, [&](int x, int y, float* p) {
    float e = sky(x, y) + 0.004f * noise(x, y);
    for (const Dot& d : dust) { const float dist = std::hypot(float(x - d.x), float(y - d.y)); if (dist < d.r) e -= 0.12f * (1.0f - 0.4f * dist / d.r); }
    if (y > 50 && y < 53 && x > 500 && x < 800) e -= 0.15f;                                  // a thin dark line: a hair, not dust
    if (x > 20 && x < 140 && y > 380 && y < 520) e += 0.12f * noise(x / 3, y / 3) * 2;       // foliage-like texture
    p[0] = p[1] = p[2] = srgbToLinear(std::clamp(e, 0.0f, 1.0f));
  });
  auto found = detectBlemishes(*src);
  EXPECT(found.ok());
  int hits = 0;
  for (const Dot& d : dust)
    for (const BlemishSpot& s : found.value())
      if (std::hypot(s.x * W - d.x, s.y * H - d.y) < 4.0 && s.radius * W >= d.r * 0.8) { ++hits; break; }
  int falsePositives = int(found.value().size()) - hits;
  std::printf("    found %zu spots: %d of 5 dust spots, %d other\n", found.value().size(), hits, falsePositives);
  EXPECT(hits >= 5);
  EXPECT(falsePositives <= 1);
  // Healing exactly those spots removes the dust.
  std::vector<HealSpot> heal;
  for (const BlemishSpot& s : found.value()) { HealSpot h; h.x = s.x; h.y = s.y; h.radius = s.radius; heal.push_back(h); }
  auto healed = applyHeal(*src, heal);
  EXPECT(healed.ok());
  for (const Dot& d : dust) {
    const double before = linearToSrgb(px(*src, d.x, d.y)[1]), after = linearToSrgb(px(*healed.value(), d.x, d.y)[1]), want = sky(d.x, d.y);
    EXPECT(std::fabs(after - want) < std::fabs(before - want) * 0.3);
  }
  // A clean, noisy-free image yields nothing; pure texture yields (almost) nothing; the bright option finds bright specks only when asked.
  ImagePtr clean = makeWorking(W, H, [&](int x, int y, float* p) { p[0] = p[1] = p[2] = srgbToLinear(sky(x, y)); });
  EXPECT(detectBlemishes(*clean).value().empty());
  ImagePtr texture = makeWorking(W, H, [&](int x, int y, float* p) { p[0] = p[1] = p[2] = srgbToLinear(std::clamp(0.5f + 0.15f * noise(x / 2, y / 2), 0.0f, 1.0f)); });
  EXPECT(detectBlemishes(*texture).value().size() <= 3);
  ImagePtr bright = makeWorking(W, H, [&](int x, int y, float* p) { const float e = sky(x, y) + (std::hypot(float(x - 450), float(y - 300)) < 5 ? 0.15f : 0.0f); p[0] = p[1] = p[2] = srgbToLinear(std::clamp(e, 0.0f, 1.0f)); });
  EXPECT(detectBlemishes(*bright).value().empty());
  BlemishOptions both; both.bright = true;
  EXPECT_EQ(detectBlemishes(*bright, both).value().size(), size_t(1));
  // Tiny images are fine.
  EXPECT(detectBlemishes(*makeWorking(8, 8, [](int, int, float* p) { p[0] = p[1] = p[2] = 0.5f; })).ok());
}
