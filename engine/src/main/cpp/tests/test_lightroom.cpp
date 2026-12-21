#include <cmath>
#include <numeric>

#include "filters/filters.h"
#include "filters/lightroom.h"
#include "graph/registry.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

namespace {

float smooth01(float t) { return 0.5f + 0.5f * std::tanh(t); }   // a soft edge from 0 to 1

Json J(const std::string& t) { return Json::parse(t).take(); }

ImagePtr run(const char* type, const std::string& params, const ImagePtr& in) {
  const OperationDef* d = OperationRegistry::builtin().find(type);
  EXPECT(d != nullptr);
  auto n = d->normalize(J(params));
  EXPECT(n.ok());
  auto r = d->apply(in, n.value(), Frame{});
  EXPECT(r.ok());
  return r.ok() ? r.value() : in;
}

bool isIdentity(const char* type, const std::string& params) {
  const OperationDef* d = OperationRegistry::builtin().find(type);
  return d->isIdentity(d->normalize(J(params)).take());
}

float enc(float v) { return linearToSrgb(v); }
float lumaE(const float* p) { return kLumaR * enc(p[0]) + kLumaG * enc(p[1]) + kLumaB * enc(p[2]); }

ImagePtr patch(float lumaEncoded) {   // a uniform neutral patch at a given encoded luminance
  const float v = srgbToLinear(lumaEncoded);
  return solid(8, 8, v, v, v);
}

double meanAbsDiff(const Image& a, const Image& b) {
  double s = 0;
  for (int y = 0; y < a.height(); ++y) for (int x = 0; x < a.width() * 4; ++x) s += std::fabs(a.row<float>(y)[x] - b.row<float>(y)[x]);
  return s / (double(a.width()) * a.height() * 4);
}

double lumaStdDev(const Image& img) {
  double s = 0, s2 = 0; int n = 0;
  for (int y = 0; y < img.height(); ++y) for (int x = 0; x < img.width(); ++x) { const double l = lumaE(px(img, x, y)); s += l; s2 += l * l; ++n; }
  return std::sqrt(std::max(0.0, s2 / n - (s / n) * (s / n)));
}

}  // namespace

// ---- colour grading

TEST(grading_tints_each_tonal_range_with_its_own_wheel) {
  const std::string teal = R"({"shadowsHue":200,"shadowsSat":80,"highlightsHue":35,"highlightsSat":80})";   // teal shadows, orange highlights
  EXPECT(isIdentity("color-grading", "{}"));
  EXPECT(!isIdentity("color-grading", teal));
  ImagePtr dark = run("color-grading", teal, patch(0.12f)), bright = run("color-grading", teal, patch(0.9f)), mid = run("color-grading", teal, patch(0.5f));
  const float* d = px(*dark, 3, 3); const float* b = px(*bright, 3, 3);
  EXPECT(d[2] > d[0] + 0.01f);      // shadows lean blue/teal
  EXPECT(b[0] > b[2] + 0.02f);      // highlights lean orange
  const float* m = px(*mid, 3, 3);
  EXPECT(std::fabs(m[0] - m[2]) < std::fabs(b[0] - b[2]) * 0.6f);   // mid-greys are far less affected than the extremes
  // Sat 0 is neutral whatever the hue; luminance shifts move the range without colouring it.
  ImagePtr neutralHue = run("color-grading", R"({"shadowsHue":120,"shadowsSat":0})", patch(0.2f));
  EXPECT_NEAR(px(*neutralHue, 1, 1)[0], px(*patch(0.2f), 1, 1)[0], 1e-6);
  ImagePtr lifted = run("color-grading", R"({"shadowsLum":80})", patch(0.12f));
  const float* l = px(*lifted, 1, 1);
  EXPECT(l[0] > px(*patch(0.12f), 1, 1)[0]);
  EXPECT_NEAR(l[0], l[2], 1e-5);
}

TEST(grading_balance_and_blending_move_and_soften_the_ranges) {
  const std::string hi = R"({"highlightsHue":40,"highlightsSat":100)";
  auto warmth = [&](float L, const std::string& extra) { ImagePtr o = run("color-grading", hi + extra + "}", patch(L)); return px(*o, 1, 1)[0] - px(*o, 1, 1)[2]; };
  // Balance towards highlights lets the tint reach further into the mids; towards shadows retreats from them.
  EXPECT(warmth(0.55f, R"(,"balance":80)") > warmth(0.55f, R"(,"balance":0)"));
  EXPECT(warmth(0.55f, R"(,"balance":-80)") < warmth(0.55f, R"(,"balance":0)"));
  // Wide blending spreads the highlight tint to lower tones than a narrow blend.
  EXPECT(warmth(0.5f, R"(,"blending":100)") > warmth(0.5f, R"(,"blending":0)"));
  // The global wheel colours everything.
  ImagePtr g = run("color-grading", R"({"globalHue":0,"globalSat":60})", patch(0.1f));
  EXPECT(px(*g, 1, 1)[0] > px(*g, 1, 1)[2] + 0.005f);
  ImagePtr g2 = run("color-grading", R"({"globalHue":0,"globalSat":60})", patch(0.95f));
  EXPECT(px(*g2, 1, 1)[0] > px(*g2, 1, 1)[2]);
}

// ---- calibration

TEST(calibration_shifts_primaries_but_keeps_neutrals_neutral) {
  EXPECT(isIdentity("calibration", "{}"));
  const std::string all = R"({"redHue":40,"redSat":30,"greenHue":-25,"greenSat":-20,"blueHue":35,"blueSat":50})";
  for (float v : {0.02f, 0.2f, 0.5f, 0.9f}) {   // neutrals do not drift, however the primaries are moved
    ImagePtr o = run("calibration", all, solid(4, 4, v, v, v));
    const float* p = px(*o, 1, 1);
    EXPECT_NEAR(p[0], v, 1e-4); EXPECT_NEAR(p[1], v, 1e-4); EXPECT_NEAR(p[2], v, 1e-4);
  }
  // A pure red moves in hue (gains some green or blue) when the red primary's hue moves.
  ImagePtr red = solid(4, 4, 0.6f, 0.05f, 0.05f);
  ImagePtr up = run("calibration", R"({"redHue":60})", red), down = run("calibration", R"({"redHue":-60})", red);
  const float* a = px(*up, 1, 1);
  const float* b = px(*down, 1, 1);
  EXPECT(a[1] > 0.05f + 0.01f && b[1] < 0.05f + 0.005f);    // opposite directions
  EXPECT(b[2] > a[2]);
  // Saturation of the blue primary scales how blue a blue is.
  ImagePtr blue = solid(4, 4, 0.1f, 0.15f, 0.6f);
  auto chroma = [](const float* p) { return std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]}); };
  EXPECT(chroma(px(*run("calibration", R"({"blueSat":80})", blue), 1, 1)) > chroma(px(*blue, 1, 1)));
  EXPECT(chroma(px(*run("calibration", R"({"blueSat":-80})", blue), 1, 1)) < chroma(px(*blue, 1, 1)));
  // The shadows tint acts on dark tones only.
  ImagePtr sd = run("calibration", R"({"shadowsTint":100})", patch(0.08f)), hl = run("calibration", R"({"shadowsTint":100})", patch(0.9f));
  EXPECT(px(*sd, 1, 1)[1] < px(*patch(0.08f), 1, 1)[1] * 0.97f);       // magenta: less green in shadows
  EXPECT_NEAR(px(*hl, 1, 1)[1], px(*patch(0.9f), 1, 1)[1], 1e-5);
}

// ---- dehaze

namespace {

// A contrasty scene J and the hazy picture I = J t + A (1 - t).
ImagePtr clearScene(int w, int h) {
  return makeWorking(w, h, [&](int x, int y, float* p) {
    const bool sky = y < h * 0.35f;
    const float block = (((x / 41) + (y / 37)) & 1) ? 1.0f : 0.45f;
    if (sky) { p[0] = 0.25f; p[1] = 0.35f; p[2] = 0.7f; }
    else { p[0] = 0.28f * block; p[1] = 0.22f * block + 0.05f * x / w; p[2] = 0.12f * block; }
  });
}
ImagePtr hazyOf(const Image& J, float t, const float A[3]) {
  return makeWorking(J.width(), J.height(), [&](int x, int y, float* p) { const float* j = px(J, x, y); for (int c = 0; c < 3; ++c) p[c] = j[c] * t + A[c] * (1 - t); });
}

}  // namespace

TEST(dehaze_restores_contrast_and_colour_of_a_hazy_scene) {
  ImagePtr J = clearScene(320, 240);
  const float A[3] = {0.82f, 0.85f, 0.9f};
  ImagePtr I = hazyOf(*J, 0.55f, A);
  EXPECT(isIdentity("dehaze", "{}"));
  ImagePtr D = run("dehaze", R"({"amount":100})", I);
  EXPECT(lumaStdDev(*D) > lumaStdDev(*I) * 1.5);               // contrast comes back
  EXPECT(meanAbsDiff(*D, *J) < meanAbsDiff(*I, *J) * 0.6);     // and the result is much nearer the clear scene
  // The atmospheric light is the colour of the haziest region (here the sky, as the method intends).
  auto plane = buildLowPass(*I, dehazePlanes(320, 240)[0]);
  for (int c = 0; c < 3; ++c) EXPECT_NEAR(plane.aux[c], px(*I, 160, 20)[c], 0.05);
  EXPECT(plane.aux[3] > 0.12f);                                // a hazy picture has a bright dark channel
  EXPECT(buildLowPass(*J, dehazePlanes(320, 240)[0]).aux[3] < plane.aux[3] * 0.6f);
  // Half the slider does about half the job; a clear picture is barely touched.
  const double half = meanAbsDiff(*run("dehaze", R"({"amount":50})", I), *J);
  EXPECT(half < meanAbsDiff(*I, *J) && half > meanAbsDiff(*D, *J));
  EXPECT(meanAbsDiff(*run("dehaze", R"({"amount":60})", J), *J) < 0.06);
  // Negative adds haze: contrast drops, blacks lift.
  ImagePtr H = run("dehaze", R"({"amount":-80})", J);
  EXPECT(lumaStdDev(*H) < lumaStdDev(*J) * 0.7);
  EXPECT(lumaE(px(*H, 5, 200)) > lumaE(px(*J, 5, 200)));
}

TEST(dehaze_declares_planes_only_when_removing_haze) {
  const OperationDef* d = OperationRegistry::builtin().find("dehaze");
  EXPECT_EQ(d->planes(d->normalize(J(R"({"amount":40})")).take(), 800, 600).size(), size_t(1));
  EXPECT_EQ(d->planes(d->normalize(J(R"({"amount":-40})")).take(), 800, 600).size(), size_t(0));
}

// ---- lens correction

namespace {

// A grid of straight lines, as seen through a lens with barrel distortion of strength `a` (a > 0: barrel).
ImagePtr barrelOf(int W, int H, float a) {
  const float hd = 0.5f * std::sqrt(float(W) * W + float(H) * H);
  auto scene = [&](float x, float y) {   // the straight world: vertical lines every 80 px, horizontal every 80 px
    const bool line = std::fmod(std::fabs(x), 80.0f) < 3.0f || std::fmod(std::fabs(y), 80.0f) < 3.0f;
    return line ? 1.0f : 0.1f;
  };
  return makeWorking(W, H, [&](int x, int y, float* p) {
    const float ux = (x + 0.5f - W / 2.0f) / hd, uy = (y + 0.5f - H / 2.0f) / hd, r2 = ux * ux + uy * uy;
    const float s = 1.0f + a * r2;    // barrel image: B(p) = S(p * (1 + a r^2))
    const float v = scene(W / 2.0f + ux * s * hd, H / 2.0f + uy * s * hd);
    p[0] = p[1] = p[2] = v;
  });
}

// Follows a vertical line: finds it near `startX` on the centre row, then row by row (centre outwards) within +-15 px
// of where it was on the previous sampled row. Returns its x position at each of `rows` (any order of rows ok).
std::vector<float> linePositions(const Image& img, int startX, const std::vector<int>& rows) {
  auto peakNear = [&](int y, int x0, int reach) {
    float best = -1, bx = float(x0);
    for (int x = std::max(0, x0 - reach); x < std::min(img.width(), x0 + reach + 1); ++x) {
      const float v = px(img, x, y)[1];
      if (v > best) { best = v; bx = float(x); }
    }
    return bx;
  };
  const int centre = img.height() / 2;
  const float x0 = peakNear(centre + 3, startX, 60);   // a row off the horizontal grid lines
  std::vector<float> out(rows.size());
  for (size_t i = 0; i < rows.size(); ++i) {
    float x = x0;
    const int step = rows[i] < centre ? -1 : 1;
    for (int y = centre + 3; step > 0 ? y < rows[i] : y > rows[i]; y += step * 4) x = peakNear(std::clamp(y, 0, img.height() - 1), int(x), 3);   // 4 rows at a time
    out[i] = peakNear(rows[i], int(x), 3);
  }
  return out;
}

}  // namespace

TEST(lens_correction_straightens_barrel_distortion) {
  const int W = 640, H = 480;
  ImagePtr barrel = barrelOf(W, H, 0.3f);
  const std::vector<int> rows = {40, 120, 200, 280, 360, 440};
  auto spread = [&](const Image& img) { auto xs = linePositions(img, 560, rows); return *std::max_element(xs.begin(), xs.end()) - *std::min_element(xs.begin(), xs.end()); };
  const float before = spread(*barrel);
  EXPECT(before > 8.0f);                                   // the line near the right edge visibly curves
  float best = 1e9f;
  for (int d : {20, 30, 40, 50, 60, 70}) {                       // some strength straightens it
    ImagePtr fixed = run("lens-correction", "{\"distortion\":" + std::to_string(d) + "}", barrel);
    best = std::min(best, spread(*fixed));
  }
  EXPECT(best < before * 0.35f);
  // The opposite sign (pincushion correction) makes it worse.
  EXPECT(spread(*run("lens-correction", R"({"distortion":-40})", barrel)) > before);
  // No correction and scale 100 leave the picture alone (the operation is an identity, so it is skipped).
  EXPECT(isIdentity("lens-correction", "{}"));
}

TEST(lens_correction_aberration_vignette_scale_and_defringe) {
  const int W = 400, H = 300;
  // Chromatic aberration: moving the red channel radially separates red from green on an off-centre line.
  ImagePtr line = makeWorking(W, H, [&](int x, int, float* p) { const float v = std::fabs(x - 340) < 2 ? 1.0f : 0.05f; p[0] = p[1] = p[2] = v; });
  ImagePtr ca = run("lens-correction", R"({"caRed":80})", line);
  auto channelPeak = [&](const Image& img, int c) { float best = -1; int bx = 0; for (int x = 250; x < 395; ++x) { const float v = px(img, x, 150)[c]; if (v > best) { best = v; bx = x; } } return bx; };
  EXPECT_EQ(channelPeak(*line, 0), channelPeak(*line, 1));
  EXPECT(channelPeak(*ca, 0) != channelPeak(*ca, 1));
  EXPECT_EQ(channelPeak(*ca, 1), channelPeak(*line, 1));    // green is the reference channel
  EXPECT(channelPeak(*ca, 2) == channelPeak(*ca, 1));       // blue untouched with caBlue = 0

  // Vignette: positive brightens corners only.
  ImagePtr grey = solid(W, H, 0.2f, 0.2f, 0.2f);
  ImagePtr v = run("lens-correction", R"({"vignette":60})", grey);
  EXPECT_NEAR(px(*v, W / 2, H / 2)[0], 0.2, 0.002);
  EXPECT(px(*v, 2, 2)[0] > 0.2f * 1.4f);

  // Scale: zooming magnifies about the centre (an off-centre feature moves outwards).
  ImagePtr dot = makeWorking(W, H, [&](int x, int y, float* p) { const float d = std::hypot(x - 260.0f, y - 150.0f); p[0] = p[1] = p[2] = d < 6 ? 1.0f : 0.0f; });
  ImagePtr zoomed = run("lens-correction", R"({"scale":150})", dot);
  float cx = 0, mass = 0;
  for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const float val = px(*zoomed, x, y)[1]; cx += x * val; mass += val; }
  EXPECT(mass > 0 && cx / mass > 275.0f);

  // Defringe: a purple halo beside a hard edge is desaturated; the same purple away from edges, and green foliage
  // when only purple is selected, are left alone.
  ImagePtr edge = makeWorking(W, H, [&](int x, int, float* p) {
    if (x < 100) { p[0] = p[1] = p[2] = 0.7f; }
    else if (x < 103) { p[0] = 0.55f; p[1] = 0.25f; p[2] = 0.75f; }     // purple fringe
    else { p[0] = p[1] = p[2] = 0.05f; }
  });
  auto sat = [](const float* p) { const float mx = std::max({p[0], p[1], p[2]}), mn = std::min({p[0], p[1], p[2]}); return mx > 0 ? (mx - mn) / mx : 0.0f; };
  const float before = sat(px(*edge, 101, 150));
  EXPECT(sat(px(*run("lens-correction", R"({"defringePurple":100})", edge), 101, 150)) < before * 0.5f);
  EXPECT_NEAR(sat(px(*run("lens-correction", R"({"defringeGreen":100})", edge), 101, 150)), before, 1e-3);
  ImagePtr flatPurple = solid(W, H, 0.55f, 0.25f, 0.75f);
  EXPECT_NEAR(sat(px(*run("lens-correction", R"({"defringePurple":100})", flatPurple), 150, 150)), sat(px(*flatPurple, 150, 150)), 1e-3);
}

TEST(lens_correction_cannot_be_nested_or_tiled) {
  const OperationDef* d = OperationRegistry::builtin().find("lens-correction");
  EXPECT(!d->tileable);
  EXPECT(!OperationRegistry::builtin().find("local")->normalize(J(R"({"operations":[{"type":"lens-correction","parameters":{"distortion":20}}]})")).ok());
  // As a whole-image operation it still exports (by whole-image rendering) and renders regions.
  ImagePtr src = barrelOf(300, 200, 0.1f);
  EditDocument doc;
  Operation o; o.id = "l"; o.type = "lens-correction"; o.params = J(R"({"distortion":30,"vignette":20})"); doc.operations.push_back(o);
  Renderer r;
  Rgba8ImageSink sink; ExportOptions eo;
  auto st = r.exportTiled(src, doc, sink, eo);
  EXPECT(st.ok());
  if (st) EXPECT(st.value().usedFallback);
}

// ---- detail, texture

namespace {

ImagePtr stepEdge(int W, int H, float lo, float hi) { return makeWorking(W, H, [&](int x, int, float* p) { p[0] = p[1] = p[2] = srgbToLinear(x < W / 2 ? lo : hi); }); }

float overshoot(const Image& img, int W) {   // how far the bright side rises above its original level next to the edge
  float mx = 0;
  for (int x = W / 2; x < W / 2 + 12; ++x) mx = std::max(mx, enc(px(img, x, 5)[1]));
  return mx;
}

}  // namespace

TEST(detail_sharpens_edges_with_radius_detail_and_masking) {
  const int W = 1000, H = 40;   // radii are relative to the long edge, so use a realistic width
  ImagePtr soft = makeWorking(W, H, [&](int x, int, float* p) { p[0] = p[1] = p[2] = srgbToLinear(0.3f + 0.4f * smooth01((x - W / 2) / 3.0f)); });
  EXPECT(isIdentity("detail", "{}"));
  EXPECT(isIdentity("detail", R"({"amount":0,"radius":2,"detail":80})"));
  ImagePtr sharp = run("detail", R"({"amount":100,"radius":1.5,"detail":50})", soft);
  // Edge contrast increases: the dark side gets darker and the bright side brighter beside the edge.
  EXPECT(enc(px(*sharp, W / 2 - 6, 5)[1]) < enc(px(*soft, W / 2 - 6, 5)[1]) - 0.005f);
  EXPECT(enc(px(*sharp, W / 2 + 6, 5)[1]) > enc(px(*soft, W / 2 + 6, 5)[1]) + 0.005f);
  // More amount, more effect.
  EXPECT(meanAbsDiff(*run("detail", R"({"amount":140,"radius":1.5})", soft), *soft) > meanAbsDiff(*run("detail", R"({"amount":40,"radius":1.5})", soft), *soft));
  // Detail limits overshoot (halos): a low setting lets the edge overshoot less than a high one.
  ImagePtr hard = stepEdge(W, H, 0.3f, 0.6f);
  EXPECT(overshoot(*run("detail", R"({"amount":120,"radius":2,"detail":0})", hard), W) < overshoot(*run("detail", R"({"amount":120,"radius":2,"detail":100})", hard), W));
  // Masking confines the sharpening to edges: flat noise elsewhere is left alone.
  ImagePtr mixed = makeWorking(W, H, [&](int x, int y, float* p) {
    const float noise = ((x * 7 + y * 13) % 11 - 5) * 0.002f;
    float v = x < 500 ? 0.35f + noise : (x < 504 ? 0.35f : 0.65f);   // noisy flat left half, a step at 500
    p[0] = p[1] = p[2] = srgbToLinear(v);
  });
  ImagePtr unmasked = run("detail", R"({"amount":120,"radius":1,"masking":0})", mixed), masked = run("detail", R"({"amount":120,"radius":1,"masking":80})", mixed);
  double flatChange = 0, flatChangeMasked = 0;
  for (int x = 100; x < 400; ++x) { flatChange += std::fabs(enc(px(*unmasked, x, 20)[1]) - enc(px(*mixed, x, 20)[1])); flatChangeMasked += std::fabs(enc(px(*masked, x, 20)[1]) - enc(px(*mixed, x, 20)[1])); }
  EXPECT(flatChangeMasked < flatChange * 0.4);
  EXPECT(std::fabs(enc(px(*masked, 506, 20)[1]) - enc(px(*mixed, 506, 20)[1])) > 0.002f);   // edge still sharpened
}

TEST(texture_changes_midscale_detail_and_spares_strong_edges) {
  const int W = 300, H = 120;
  // Fine skin-like texture on a flat tone, plus one hard edge.
  ImagePtr img = makeWorking(W, H, [&](int x, int y, float* p) {
    const float tex = 0.03f * std::sin(x * 1.3f) * std::cos(y * 1.1f);
    const float v = (x < 220 ? 0.45f : 0.8f) + (x < 220 ? tex : 0.0f);
    p[0] = p[1] = p[2] = srgbToLinear(v);
  });
  EXPECT(isIdentity("texture", "{}"));
  auto texVar = [&](const Image& i) { double s = 0, s2 = 0; int n = 0; for (int y = 20; y < 100; ++y) for (int x = 20; x < 200; ++x) { const double l = enc(px(i, x, y)[1]); s += l; s2 += l * l; ++n; } return s2 / n - (s / n) * (s / n); };
  EXPECT(texVar(*run("texture", R"({"amount":80})", img)) > texVar(*img) * 1.5);
  EXPECT(texVar(*run("texture", R"({"amount":-80})", img)) < texVar(*img) * 0.5);
  // The hard edge keeps its step size: texture must not make halos.
  const double step0 = enc(px(*img, 230, 60)[1]) - enc(px(*img, 210, 60)[1]);
  const double stepP = enc(px(*run("texture", R"({"amount":100})", img), 230, 60)[1]) - enc(px(*run("texture", R"({"amount":100})", img), 210, 60)[1]);
  EXPECT(std::fabs(stepP - step0) < 0.06);
}

// ---- parametric curve

TEST(parametric_curve_moves_regions_independently_and_stays_monotone) {
  EXPECT(isIdentity("parametric-curve", "{}"));
  EXPECT(isIdentity("parametric-curve", R"({"shadowSplit":10,"midSplit":60})"));   // splits alone change nothing
  auto lutAt = [](const ParametricCurveParams& p, float x) { const auto lut = buildParametricToneLut(p); return lut[int(x * (kToneLutSize - 1) + 0.5f)]; };
  ParametricCurveParams shadows; shadows.shadows = 100;
  EXPECT(lutAt(shadows, 0.12f) > 0.12f + 0.03f);
  EXPECT_NEAR(lutAt(shadows, 0.9f), 0.9, 0.01);
  ParametricCurveParams hi; hi.highlights = -100;
  EXPECT(lutAt(hi, 0.88f) < 0.88f - 0.03f);
  EXPECT_NEAR(lutAt(hi, 0.15f), 0.15, 0.01);
  ParametricCurveParams lights; lights.lights = 100;
  EXPECT(lutAt(lights, 0.6f) > 0.6f + 0.03f);
  // Every slider combination yields a non-decreasing table within [0, 1].
  for (float a : {-100.0f, 0.0f, 100.0f}) for (float b : {-100.0f, 100.0f}) for (float c : {-100.0f, 100.0f}) {
    ParametricCurveParams p; p.shadows = a; p.darks = b; p.lights = c; p.highlights = -b; p.shadowSplit = 20; p.midSplit = 55; p.highlightSplit = 80;
    const auto lut = buildParametricToneLut(p);
    for (size_t i = 1; i < lut.size(); ++i) EXPECT(lut[i] >= lut[i - 1] - 1e-6f);
    EXPECT(lut.front() >= 0.0f && lut.back() <= 1.0f);
  }
  // Moving a split moves where the region acts.
  ParametricCurveParams a = shadows, b = shadows; a.shadowSplit = 15; b.shadowSplit = 45;
  EXPECT(lutAt(b, 0.3f) - 0.3f > lutAt(a, 0.3f) - 0.3f);
  // Through the registry, on pixels.
  ImagePtr o = run("parametric-curve", R"({"shadows":100})", patch(0.12f));
  EXPECT(lumaE(px(*o, 1, 1)) > 0.12f + 0.02f);
}
