#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "capi/lightspot_engine.h"
#include "graph/renderer.h"
#include "raw/color_temperature.h"
#include "raw/raw_decoder.h"
#include "test_util.h"
#include "dng_writer.h"

using namespace lightspot;
using namespace testutil;

// ------------------------------------------------------------------ scene + mosaic helpers

constexpr int kCell = 24, kCols = 4, kRows = 2;
static const float kPatch[8][3] = {{0.90f, 0.90f, 0.90f}, {0.50f, 0.50f, 0.50f}, {0.80f, 0.20f, 0.20f}, {0.20f, 0.70f, 0.20f},
                                   {0.20f, 0.20f, 0.80f}, {0.70f, 0.50f, 0.40f}, {0.05f, 0.05f, 0.05f}, {0.80f, 0.80f, 0.10f}};

// Reflectance of a colour-chart scene at pixel (x, y).
static void sceneAt(int x, int y, float* rgb) {
  const int cell = std::min(y / kCell, kRows - 1) * kCols + std::min(x / kCell, kCols - 1);
  for (int c = 0; c < 3; ++c) rgb[c] = kPatch[cell][c];
}
static void patchCenter(int i, int& x, int& y) { x = (i % kCols) * kCell + kCell / 2; y = (i / kCols) * kCell + kCell / 2; }

// What a sensor with sRGB-like primaries records: reflectance x illuminant x exposure, into raw counts.
// `cam` (row-major, default identity) maps linear sRGB light to the sensor's native RGB.
static const double kIdentityCam[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
static std::vector<uint16_t> makeMosaic(int w, int h, const uint8_t cfa[4], const double illum[3], double exposure, int black, int white,
                                        const double* cam = kIdentityCam) {
  std::vector<uint16_t> m(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      float rgb[3];
      sceneAt(x, y, rgb);
      const int c = cfa[(y & 1) * 2 + (x & 1)];
      double lit = 0;
      for (int k = 0; k < 3; ++k) lit += cam[c * 3 + k] * rgb[k] * illum[k];
      const double v = std::clamp(lit * exposure, 0.0, 1.0);
      m[static_cast<size_t>(y) * w + x] = static_cast<uint16_t>(std::lround(black + v * (white - black)));
    }
  return m;
}

static BayerData makeBayer(const uint8_t cfa[4], const double illum[3], double exposure = 0.8, int w = 96, int h = 48) {
  BayerData b;
  b.width = w; b.height = h;
  std::copy(cfa, cfa + 4, b.cfa);
  for (int i = 0; i < 4; ++i) { b.black[i] = 64; b.white[i] = 4095; }
  b.mosaic = makeMosaic(w, h, cfa, illum, exposure, 64, 4095);
  for (int c = 0; c < 3; ++c) b.asShotMul[c] = static_cast<float>(illum[1] / illum[c]);   // neutralizes the illuminant
  return b;
}

static const uint8_t kRGGB[4] = {0, 1, 1, 2}, kBGGR[4] = {2, 1, 1, 0}, kGRBG[4] = {1, 0, 2, 1}, kGBRG[4] = {1, 2, 0, 1};
static const double kNeutralLight[3] = {1, 1, 1};

static DevelopParams asShot() { return DevelopParams{}; }

static void expectPatches(const Image& img, double scale, double tol, const char* what) {
  for (int i = 0; i < 8; ++i) {
    int x, y;
    patchCenter(i, x, y);
    const float* p = px(img, x, y);
    for (int c = 0; c < 3; ++c)
      if (std::fabs(p[c] - kPatch[i][c] * scale) > tol) {
        std::printf("    %s: patch %d channel %d = %.4f, expected %.4f\n", what, i, c, p[c], kPatch[i][c] * scale);
        ++g_failures;
        return;
      }
  }
}

// ------------------------------------------------------------------ develop math (no LibRaw)

TEST(raw_develop_recovers_scene_for_every_cfa_layout) {
  for (const uint8_t* cfa : {kRGGB, kBGGR, kGRBG, kGBRG}) {
    BayerData b = makeBayer(cfa, kNeutralLight);
    auto img = developRegion(b, asShot(), Rect{0, 0, b.width, b.height});
    EXPECT(img.ok());
    EXPECT(img.value()->colorSpace() == ColorSpace::LinearSRGB);
    expectPatches(*img.value(), 0.8, 0.004, "layout");
  }
}

TEST(raw_develop_neutralizes_the_illuminant_with_as_shot_white_balance) {
  const double warm[3] = {0.55, 1.0, 0.45};   // strongly orange light
  BayerData b = makeBayer(kRGGB, warm);
  auto img = developRegion(b, asShot(), Rect{0, 0, b.width, b.height}).take();
  expectPatches(*img, 0.8, 0.005, "warm");
  const float* white = px(*img, 12, 12);
  EXPECT_NEAR(white[0], white[1], 0.004);
  EXPECT_NEAR(white[2], white[1], 0.004);
}

TEST(raw_develop_regions_equal_crops_of_the_whole_image) {
  // Odd sizes and awkward rectangles, including ones touching every image edge.
  BayerData b = makeBayer(kGRBG, kNeutralLight, 0.8, 97, 51);
  auto whole = developRegion(b, asShot(), Rect{0, 0, 97, 51}).take();
  for (Rect r : {Rect{0, 0, 7, 5}, Rect{90, 46, 7, 5}, Rect{1, 1, 95, 49}, Rect{33, 0, 1, 51}, Rect{0, 25, 97, 1}, Rect{45, 20, 13, 9}}) {
    auto part = developRegion(b, asShot(), r).take();
    float maxDiff = 0;
    for (int y = 0; y < r.h; ++y) for (int x = 0; x < r.w; ++x) for (int c = 0; c < 4; ++c)
      maxDiff = std::max(maxDiff, std::fabs(px(*part, x, y)[c] - px(*whole, r.x + x, r.y + y)[c]));
    if (maxDiff > 0) std::printf("    region %d,%d %dx%d differs by %g\n", r.x, r.y, r.w, r.h, maxDiff);
    EXPECT_EQ(maxDiff, 0.0f);
  }
  EXPECT(!developRegion(b, asShot(), Rect{90, 0, 20, 5}).ok());
  EXPECT(!developRegion(b, asShot(), Rect{0, 0, 0, 5}).ok());
}

TEST(raw_half_size_development) {
  BayerData b = makeBayer(kRGGB, kNeutralLight);
  auto half = developHalf(b, asShot()).take();
  EXPECT_EQ(half->width(), 48);
  EXPECT_EQ(half->height(), 24);
  for (int i = 0; i < 8; ++i) {
    int x, y;
    patchCenter(i, x, y);
    for (int c = 0; c < 3; ++c) EXPECT_NEAR(px(*half, x / 2, y / 2)[c], kPatch[i][c] * 0.8, 0.004);
  }
}

TEST(raw_highlights_clip_without_a_colour_cast) {
  // Overexpose a warm scene: the red channel clips first. Clipping must leave white, not pink.
  const double warm[3] = {0.55, 1.0, 0.45};
  BayerData b = makeBayer(kRGGB, warm, 2.4);   // G and B (after WB) well above saturation
  DevelopParams clip = asShot();
  auto c = developRegion(b, clip, Rect{0, 0, b.width, b.height}).take();
  const float* w = px(*c, 12, 12);                       // the white patch
  EXPECT_NEAR(w[0], w[1], 0.01);
  EXPECT_NEAR(w[2], w[1], 0.01);
  EXPECT(w[0] <= 1.001f);

  DevelopParams keep = asShot();
  keep.clipHighlights = false;
  auto k = developRegion(b, keep, Rect{0, 0, b.width, b.height}).take();
  EXPECT(px(*k, 12, 12)[0] > w[0] * 1.3f);               // unclipped keeps the channels' own headroom, with the cast
}

TEST(raw_exposure_and_baseline_exposure) {
  BayerData b = makeBayer(kRGGB, kNeutralLight);
  b.baselineExposureEv = 0.5f;
  DevelopParams p = asShot();
  p.exposureEv = 1.0f;
  auto img = developRegion(b, p, Rect{0, 0, 96, 48}).take();
  EXPECT_NEAR(px(*img, 36, 12)[0], 0.5 * 0.8 * std::exp2(1.5), 0.006);   // gray patch
  p.baselineExposure = false;
  EXPECT_NEAR(px(*developRegion(b, p, Rect{0, 0, 96, 48}).take(), 36, 12)[0], 0.5 * 0.8 * 2.0, 0.006);
}

TEST(raw_white_balance_from_temperature_and_tint) {
  // A camera with sRGB primaries (the default matrix) lit by a 3200 K black body.
  const auto xy = planckianXy(3200);
  const auto w = linearSrgbOfXy(xy[0], xy[1]);
  const double light[3] = {w[0] / w[1], 1.0, w[2] / w[1]};
  BayerData b = makeBayer(kRGGB, light, 0.5);
  b.asShotMul[0] = b.asShotMul[1] = b.asShotMul[2] = 1;   // pretend the camera knew nothing

  DevelopParams uncorrected = asShot();
  auto orange = developRegion(b, uncorrected, Rect{0, 0, 96, 48}).take();
  const float* g0 = px(*orange, 36, 12);
  EXPECT(g0[0] > g0[2] * 1.5f);                           // gray looks orange

  DevelopParams fix; fix.asShot = false; fix.temperature = 3200;
  auto img = developRegion(b, fix, Rect{0, 0, 96, 48}).take();
  const float* g = px(*img, 36, 12);
  EXPECT_NEAR(g[0], g[1], 0.01 * g[1]);                   // corrected to neutral
  EXPECT_NEAR(g[2], g[1], 0.01 * g[1]);

  fix.temperature = 6500;                                 // claiming daylight leaves it orange
  EXPECT(px(*developRegion(b, fix, Rect{0, 0, 96, 48}).take(), 36, 12)[0] > px(*img, 36, 12)[2] * 1.3f);

  DevelopParams magenta = fix; magenta.temperature = 3200; magenta.tint = 60;
  auto magentaImg = developRegion(b, magenta, Rect{0, 0, 96, 48}).take();
  const float* m = px(*magentaImg, 36, 12);
  EXPECT(m[1] < m[0] && m[1] < m[2]);                     // + tint pushes towards magenta
  DevelopParams green = magenta; green.tint = -60;
  auto greenImg = developRegion(b, green, Rect{0, 0, 96, 48}).take();
  const float* gr = px(*greenImg, 36, 12);
  EXPECT(gr[1] > gr[0] && gr[1] > gr[2]);
}

TEST(raw_as_shot_temperature_estimate_round_trips) {
  BayerData b = makeBayer(kRGGB, kNeutralLight);
  for (float T : {2800.0f, 4100.0f, 5600.0f, 7500.0f, 12000.0f})
    for (float tint : {-40.0f, 0.0f, 25.0f}) {
      DevelopParams p; p.asShot = false; p.temperature = T; p.tint = tint;
      const auto m = whiteBalanceMultipliers(b, p);
      for (int c = 0; c < 3; ++c) b.asShotMul[c] = m[c];
      float T2, tint2;
      estimateAsShot(b, T2, tint2);
      if (std::fabs(T2 - T) > 2 || std::fabs(tint2 - tint) > 0.5) std::printf("    %g/%g -> %g/%g\n", T, tint, T2, tint2);
      EXPECT_NEAR(T2, T, 2);
      EXPECT_NEAR(tint2, tint, 0.5);
    }
}

TEST(raw_color_temperature_helpers) {
  const auto d65 = planckianXy(6504);
  EXPECT_NEAR(d65[0], 0.313, 0.005);        // near D65 (daylight sits slightly off the Planckian locus)
  EXPECT_NEAR(d65[1], 0.329, 0.01);
  for (double T : {2000.0, 3000.0, 5000.0, 6500.0, 10000.0}) {
    const auto xy = planckianXy(T);
    EXPECT_NEAR(kelvinFromXy(xy[0], xy[1]), T, T * 0.02);
  }
  const auto warm = linearSrgbOfXy(planckianXy(2500)[0], planckianXy(2500)[1]);
  EXPECT(warm[0] > warm[2] * 3);
}

TEST(raw_develop_parameters_are_validated_and_canonical) {
  auto n = normalizeDevelopParams(Json::parse(R"({"temperature":99999,"tint":-500,"exposure":9,"whiteBalance":"custom"})").value());
  EXPECT(n.ok());
  EXPECT_EQ(n.value()["temperature"].number(), 25000.0);
  EXPECT_EQ(n.value()["tint"].number(), -150.0);
  EXPECT_EQ(n.value()["exposure"].number(), 5.0);
  EXPECT(!normalizeDevelopParams(Json::parse(R"({"whiteBalance":"magic"})").value()).ok());
  EXPECT(!normalizeDevelopParams(Json::parse(R"({"highlights":"melt"})").value()).ok());
  EXPECT(!normalizeDevelopParams(Json(3.0)).ok());
  EXPECT_EQ(normalizeDevelopParams(Json()).value().dump(), normalizeDevelopParams(Json::object()).value().dump());
}

// ------------------------------------------------------------------ renderer integration (synthetic source)

static std::shared_ptr<const RawSource> syntheticSource(const double illum[3] = kNeutralLight, int orientation = 1) {
  BayerData b = makeBayer(kRGGB, illum);
  RawInfo info; info.width = b.width; info.height = b.height; info.orientation = orientation;
  return makeBayerSource(std::move(b), info);
}

static Operation rawDevelop(Json params) { Operation o; o.id = "raw-develop-1"; o.type = "raw-develop"; o.params = std::move(params); return o; }

TEST(raw_source_renders_and_caches_by_develop_parameters) {
  Renderer r;
  auto src = syntheticSource();
  EXPECT(src->isRaw());
  EditDocument d;
  Operation ex; ex.id = "e"; ex.type = "exposure"; ex.params = Json::parse(R"({"ev":0.5})").value();
  d.operations.push_back(ex);

  auto a = r.render(src, d).take();
  EXPECT_EQ(a.operationsExecuted, 1);
  EXPECT_NEAR(px(*a.image, 36, 12)[0], 0.5 * 0.8 * std::exp2(0.5), 0.006);
  EXPECT_EQ(r.render(src, d).take().operationsExecuted, 0);              // fully cached

  // Changing development re-develops the base and re-runs everything after it.
  d.operations.insert(d.operations.begin(), rawDevelop(Json::parse(R"({"exposure":1})").value()));
  auto b = r.render(src, d).take();
  EXPECT_EQ(b.operationsExecuted, 1);
  EXPECT_EQ(b.operationsFromCache, 0);
  EXPECT_NEAR(px(*b.image, 36, 12)[0], 0.5 * 0.8 * 2.0 * std::exp2(0.5), 0.01);
  EXPECT_EQ(r.render(src, d).take().operationsExecuted, 0);
  d.operations[0].params = Json::parse(R"({"exposure":1})").value();       // same canonical params: still cached
  EXPECT_EQ(r.render(src, d).take().operationsExecuted, 0);
  d.operations[0].enabled = false;                                         // back to defaults
  EXPECT_NEAR(px(*r.render(src, d).take().image, 36, 12)[0], 0.5 * 0.8 * std::exp2(0.5), 0.006);
}

TEST(raw_develop_is_ignored_for_raster_sources_with_a_warning) {
  Renderer r;
  EditDocument d;
  d.operations.push_back(rawDevelop(Json::parse(R"({"exposure":2})").value()));
  auto out = r.render(ImagePtr(makeRgba8(16, 16)), d).take();
  EXPECT_EQ(out.warnings.size(), size_t(1));
  EXPECT_EQ(out.operationsExecuted, 0);
}

TEST(raw_previews_use_binning_and_full_render_uses_demosaic) {
  Renderer r;
  auto src = syntheticSource();
  RenderOptions small; small.maxDimension = 40;
  auto p = r.render(src, EditDocument{}, small).take();
  EXPECT_EQ(p.image->width(), 40);
  EXPECT_EQ(p.image->height(), 20);
  expectPatches(*r.render(src, EditDocument{}, RenderOptions{}).take().image, 0.8, 0.004, "full");
  RenderOptions mid; mid.maxDimension = 70;   // between half and full size
  EXPECT_EQ(r.render(src, EditDocument{}, mid).take().image->width(), 70);
}

TEST(raw_orientation_is_applied_by_the_renderer) {
  const double light[3] = {1, 1, 1};
  auto src = syntheticSource(light, 6);
  EXPECT_EQ(src->width(), 96);
  Renderer r;
  auto out = r.render(src, EditDocument{}).take();
  EXPECT_EQ(out.image->width(), 48);
  EXPECT_EQ(out.image->height(), 96);
}

TEST(raw_tiled_export_matches_whole_render) {
  const double light[3] = {0.7, 1.0, 0.6};
  for (int orientation : {1, 6, 3, 8}) {
    auto src = syntheticSource(light, orientation);
    Renderer r;
    EditDocument d;
    d.operations.push_back(rawDevelop(Json::parse(R"({"whiteBalance":"custom","temperature":4200,"tint":10,"exposure":0.3})").value()));
    Operation t; t.id = "t"; t.type = "tone"; t.params = Json::parse(R"({"contrast":25,"shadows":30})").value(); d.operations.push_back(t);
    Operation s; s.id = "s"; s.type = "sharpen"; s.params = Json::parse(R"({"amount":50,"radius":2})").value(); d.operations.push_back(s);
    Operation g; g.id = "g"; g.type = "straighten"; g.params = Json::parse(R"({"angle":3})").value(); d.operations.push_back(g);

    RenderOptions ro; ro.useCache = false;
    auto whole = toRgba8(*r.render(src, d, ro).take().image).take();
    for (int rows : {5, 16, 1000}) {
      Rgba8ImageSink sink;
      ExportOptions eo; eo.tileRows = rows;
      auto st = r.exportTiled(src, d, sink, eo);
      EXPECT(st.ok());
      if (!st.ok()) continue;
      int diff = 0;
      EXPECT_EQ(sink.image()->width(), whole->width());
      for (int y = 0; y < whole->height() && sink.image()->width() == whole->width(); ++y)
        for (int i = 0; i < whole->width() * 4; ++i) diff = std::max(diff, std::abs(int(whole->row<uint8_t>(y)[i]) - int(sink.image()->row<uint8_t>(y)[i])));
      if (diff > 1) std::printf("    orientation %d rows %d: diff %d\n", orientation, rows, diff);
      EXPECT(diff <= 1);
    }
  }
}

// ------------------------------------------------------------------ real DNG files through LibRaw

static dng::Spec dngSpec(const double illum[3], int orientation = 1, const uint8_t* cfa = kRGGB, double exposure = 0.8,
                         const double* cam = kIdentityCam) {
  dng::Spec s;
  s.width = 96; s.height = 48;
  std::copy(cfa, cfa + 4, s.cfa);
  s.blackLevel = 64; s.whiteLevel = 4095;
  s.mosaic = makeMosaic(s.width, s.height, cfa, illum, exposure, 64, 4095, cam);
  // ColorMatrix1 is XYZ -> camera RGB: the camera matrix times XYZ -> linear sRGB.
  const double xyzToSrgb[9] = {3.2404542, -1.5371385, -0.4985314, -0.9692660, 1.8760108, 0.0415560, 0.0556434, -0.2040259, 1.0572252};
  for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
    s.colorMatrix[i * 3 + j] = 0;
    for (int k = 0; k < 3; ++k) s.colorMatrix[i * 3 + j] += cam[i * 3 + k] * xyzToSrgb[k * 3 + j];
  }
  // The camera's response to the light itself, normalised to green.
  double neutral[3];
  for (int c = 0; c < 3; ++c) { neutral[c] = 0; for (int k = 0; k < 3; ++k) neutral[c] += cam[c * 3 + k] * illum[k]; }
  for (int c = 0; c < 3; ++c) s.asShotNeutral[c] = neutral[c] / neutral[1];
  s.orientation = orientation;
  return s;
}

#define REQUIRE_RAW() if (!isRawDecoderAvailable()) { std::printf("    (RAW decoder not built, skipped)\n"); return; }

TEST(raw_dng_metadata_and_levels) {
  REQUIRE_RAW();
  const double light[3] = {1, 1, 1};
  auto bytes = dng::write(dngSpec(light));
  auto src = openRaw(bytes.data(), bytes.size());
  EXPECT(src.ok());
  if (!src.ok()) { std::printf("    %s\n", src.error().message.c_str()); return; }
  const RawInfo& i = src.value()->info();
  EXPECT_EQ(i.make, std::string("LightSpot"));
  EXPECT_EQ(i.model, std::string("Test Sensor"));
  EXPECT_EQ(i.width, 96);
  EXPECT_EQ(i.height, 48);
  EXPECT_EQ(i.cfa, std::string("RGGB"));
  EXPECT_NEAR(i.blackLevel, 64, 1e-3);
  EXPECT_NEAR(i.whiteLevel, 4095, 1e-3);
  EXPECT(!i.processedByLibRaw);
  EXPECT_EQ(src.value()->orientation(), 1);
  EXPECT(src.value()->isRaw());
  EXPECT_NEAR(i.asShotTemperature, 6500, 400);                 // neutral light on sRGB primaries ~ D65
  EXPECT_EQ(i.toJson()["cfa"].string(), std::string("RGGB"));
}

TEST(raw_dng_all_cfa_layouts_and_orientations) {
  REQUIRE_RAW();
  const double light[3] = {1, 1, 1};
  for (const uint8_t* cfa : {kRGGB, kBGGR, kGRBG, kGBRG}) {
    auto bytes = dng::write(dngSpec(light, 1, cfa));
    auto src = openRaw(bytes.data(), bytes.size());
    EXPECT(src.ok());
    if (!src.ok()) continue;
    std::string want;
    for (int i = 0; i < 4; ++i) want += "RGB"[cfa[i]];
    EXPECT_EQ(src.value()->info().cfa, want);
    Renderer r;
    expectPatches(*r.render(src.value(), EditDocument{}).take().image, 0.8, 0.005, want.c_str());
  }
  struct { int exif; int wantExif; } cases[] = {{1, 1}, {3, 3}, {6, 6}, {8, 8}};
  for (auto c : cases) {
    auto bytes = dng::write(dngSpec(light, c.exif));
    auto src = openRaw(bytes.data(), bytes.size());
    EXPECT(src.ok());
    if (src.ok()) EXPECT_EQ(src.value()->orientation(), c.wantExif);
  }
}

// A camera whose primaries are nothing like sRGB (rows sum to 1, so a D65 neutral stays neutral).
static const double kOddCamera[9] = {0.80, 0.15, 0.05, 0.10, 0.80, 0.10, 0.05, 0.20, 0.75};

TEST(raw_dng_with_strongly_non_srgb_camera_primaries) {
  REQUIRE_RAW();
  const double d65[3] = {1, 1, 1};
  auto bytes = dng::write(dngSpec(d65, 1, kRGGB, 0.8, kOddCamera));
  auto src = openRaw(bytes.data(), bytes.size()).take();
  Renderer r;
  // Under the matrix's own white point every colour must come back exactly; a transposed or
  // un-normalised matrix would shift saturated patches visibly.
  expectPatches(*r.render(src, EditDocument{}).take().image, 0.8, 0.006, "odd camera");
}

TEST(raw_dng_white_balance_and_as_shot_estimate) {
  REQUIRE_RAW();
  const auto xy = planckianXy(4000);
  const auto w = linearSrgbOfXy(xy[0], xy[1]);
  const double light[3] = {w[0] / w[1], 1.0, w[2] / w[1]};
  const double exposure = 0.8 / std::max({light[0], light[1], light[2]});   // keep the sensor out of saturation
  auto bytes = dng::write(dngSpec(light, 1, kRGGB, exposure));
  auto src = openRaw(bytes.data(), bytes.size()).take();
  const RawInfo& i = src->info();
  EXPECT_NEAR(i.asShotTemperature, 4000, 60);                   // recovered from the file's neutral + matrix
  EXPECT_NEAR(i.asShotTint, 0, 2);

  Renderer r;
  auto img = r.render(src, EditDocument{}).take().image;        // as shot
  expectPatches(*img, exposure, 0.006, "as-shot");

  EditDocument d;
  d.operations.push_back(rawDevelop(Json::parse(R"({"whiteBalance":"custom","temperature":4000})").value()));
  auto custom = r.render(src, d).take().image;                  // custom at the same temperature equals as-shot
  float maxDiff = 0;
  for (int y = 0; y < 48; ++y) for (int x = 0; x < 96; ++x) for (int c = 0; c < 3; ++c) maxDiff = std::max(maxDiff, std::fabs(px(*custom, x, y)[c] - px(*img, x, y)[c]));
  EXPECT(maxDiff < 0.01f);

  d.operations[0].params = Json::parse(R"({"whiteBalance":"custom","temperature":7000})").value();
  auto stillOrange = r.render(src, d).take().image;
  const float* g = px(*stillOrange, 36, 12);   // claim daylight under tungsten: stays orange
  EXPECT(g[0] > g[2] * 1.15f);
}

TEST(raw_our_develop_agrees_with_libraw_pipeline) {
  REQUIRE_RAW();
  const double light[3] = {0.85, 1.0, 0.7};
  auto bytes = dng::write(dngSpec(light, 1, kRGGB, 0.6, kOddCamera));   // odd primaries AND a non-daylight illuminant
  RawOpenOptions force; force.forceLibRawPipeline = true;
  auto ours = openRaw(bytes.data(), bytes.size()).take();
  auto theirs = openRaw(bytes.data(), bytes.size(), force).take();
  EXPECT(!ours->info().processedByLibRaw);
  EXPECT(theirs->info().processedByLibRaw);
  EXPECT(!theirs->info().warnings.empty());

  Renderer r;
  auto a = r.render(ours, EditDocument{}).take().image;
  auto b = r.render(theirs, EditDocument{}).take().image;
  EXPECT_EQ(a->width(), b->width());
  // LibRaw scales so its largest multiplier saturates; ours so green does. Compare up to one global gain.
  const float gain = luma(px(*b, 12, 12)) / luma(px(*a, 12, 12));
  float worst = 0;
  for (int i = 0; i < 8; ++i) {
    int x, y;
    patchCenter(i, x, y);
    for (int c = 0; c < 3; ++c) worst = std::max(worst, std::fabs(px(*a, x, y)[c] * gain - px(*b, x, y)[c]) / std::max(0.05f, px(*b, x, y)[c]));
  }
  if (worst > 0.04f) std::printf("    worst relative colour difference %.3f (gain %.3f)\n", worst, gain);
  EXPECT(worst < 0.04f);
  EXPECT(gain > 0.4f && gain < 1.0f);
}

TEST(raw_dng_tiled_export_to_png_file) {
  REQUIRE_RAW();
  if (!isFormatSupported(ImageFormat::Png)) return;
  const double light[3] = {0.9, 1.0, 0.7};
  auto bytes = dng::write(dngSpec(light, 6));
  auto src = openRaw(bytes.data(), bytes.size()).take();
  Renderer r;
  const std::string path = (std::filesystem::temp_directory_path() / ("lightspot_raw_" + std::to_string(::getpid()) + ".png")).string();
  auto sink = createFileSink(path, ImageFormat::Png).take();
  ExportOptions eo; eo.tileRows = 20;
  auto st = r.exportTiled(src, EditDocument{}, *sink, eo);
  EXPECT(st.ok());
  EXPECT_EQ(st.value().width, 48);     // 90 degree orientation swaps the dimensions
  EXPECT_EQ(st.value().height, 96);
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> png((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  EXPECT(decodeImage(png.data(), png.size()).ok());
  std::filesystem::remove(path);
}

TEST(raw_decoder_survives_hostile_input) {
  REQUIRE_RAW();
  const double light[3] = {1, 1, 1};
  auto bytes = dng::write(dngSpec(light));
  // Every prefix of a valid file, and flipped bytes, must fail cleanly or succeed - never crash or hang.
  for (size_t n = 0; n < bytes.size(); n += (n < 600 ? 7 : 997)) openRaw(bytes.data(), n);
  for (size_t i = 8; i < 600; i += 11) {
    auto bad = bytes;
    bad[i] ^= 0xA5;
    openRaw(bad.data(), bad.size());
  }
  const std::string junk = "this is not a raw file, just some text padded out to look like a header....";
  EXPECT(!openRaw(reinterpret_cast<const uint8_t*>(junk.data()), junk.size()).ok());
  EXPECT(!openRaw(nullptr, 0).ok());
  auto png = encodeImage(*makeRgba8(8, 8), ImageFormat::Png);
  if (png.ok()) EXPECT(!openRaw(png.value().data(), png.value().size()).ok());
  EXPECT(!openRawFile("/no/such/file.dng").ok());
  EXPECT(!openRawFile("").ok());
}

TEST(raw_capi_open_info_render_export) {
  REQUIRE_RAW();
  const double light[3] = {0.8, 1.0, 0.7};
  auto bytes = dng::write(dngSpec(light));
  ls_image* raw = nullptr;
  EXPECT_EQ(ls_raw_open_buffer(bytes.data(), bytes.size(), &raw), LS_OK);
  EXPECT_EQ(ls_image_width(raw), 96);
  EXPECT_EQ(ls_image_height(raw), 48);
  char* info = nullptr;
  EXPECT_EQ(ls_image_info_json(raw, &info), LS_OK);
  auto j = Json::parse(info).take();
  EXPECT_EQ(j["raw"].boolean(), true);
  EXPECT_EQ(j["cfa"].string(), std::string("RGGB"));
  EXPECT(j["asShotTemperature"].number() > 2000);
  ls_buffer_free(reinterpret_cast<uint8_t*>(info));

  ls_engine* e = ls_engine_create(0);
  const char* doc = R"({"schemaVersion":1,"operations":[{"id":"d","type":"raw-develop","parameters":{"exposure":0.5}}]})";
  ls_image* out = nullptr;
  EXPECT_EQ(ls_render(e, raw, doc, 48, 1, nullptr, &out, nullptr), LS_OK);
  EXPECT_EQ(ls_image_width(out), 48);
  std::vector<uint8_t> px8(48 * 24 * 4);
  EXPECT_EQ(ls_image_copy_rgba8(out, px8.data(), 48 * 4), LS_OK);
  ls_image_release(out);

  EXPECT_EQ(ls_image_copy_rgba8(raw, px8.data(), 48 * 4), LS_ERR_INVALID_ARGUMENT);   // a RAW handle has no pixels until rendered
  const std::string path = (std::filesystem::temp_directory_path() / ("lightspot_rawapi_" + std::to_string(::getpid()) + ".ppm")).string();
  int w = 0, h = 0;
  EXPECT_EQ(ls_export_file(e, raw, doc, path.c_str(), LS_FORMAT_PPM, 90, 0, nullptr, nullptr, nullptr, &w, &h), LS_OK);
  EXPECT_EQ(w, 96);
  std::filesystem::remove(path);

  uint8_t junk[32] = {1, 2, 3};
  ls_image* none = nullptr;
  EXPECT(ls_raw_open_buffer(junk, sizeof junk, &none) != LS_OK);
  EXPECT(none == nullptr);
  ls_image_release(raw); ls_engine_destroy(e);
}
