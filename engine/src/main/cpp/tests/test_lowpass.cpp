#include <cmath>
#include <algorithm>
#include <random>

#include "filters/blur.h"
#include "filters/creative.h"
#include "filters/detail.h"
#include "geometry/transform.h"
#include "graph/renderer.h"
#include "image-io/row_sink.h"
#include "image/lowpass.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

namespace {

ImagePtr texturedSourceLike(int w, int h) {
  auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      uint8_t* p = img->row<uint8_t>(y) + x * 4;
      const int block = ((x / 37) + (y / 29)) & 1;
      const int noise = ((x * 7919 + y * 104729) % 41) - 20;
      p[0] = static_cast<uint8_t>(std::clamp(40 + x * 180 / w + block * 40 + noise, 0, 255));
      p[1] = static_cast<uint8_t>(std::clamp(30 + y * 190 / h + noise, 0, 255));
      p[2] = static_cast<uint8_t>(std::clamp(200 - x * 120 / w + (x / 5 % 2) * 30 + noise, 0, 255));
      p[3] = 255;
    }
  return img;
}

EditDocument docOfLike(std::initializer_list<std::pair<const char*, const char*>> ops) {
  EditDocument d;
  int n = 0;
  for (auto& [type, params] : ops) {
    Operation o; o.id = std::string(type) + "-" + std::to_string(++n); o.type = type; o.params = Json::parse(params).take();
    d.operations.push_back(std::move(o));
  }
  return d;
}

ImagePtr scene(int w, int h) {   // smooth gradients plus blobs plus a little texture
  return makeWorking(w, h, [&](int x, int y, float* p) {
    const float u = float(x) / w, v = float(y) / h;
    const float blob = std::exp(-((u - 0.3f) * (u - 0.3f) + (v - 0.6f) * (v - 0.6f)) * 18.0f);
    const float tex = 0.04f * std::sin(x * 0.9f) * std::cos(y * 0.7f);
    p[0] = srgbToLinear(std::clamp(0.2f + 0.5f * u + 0.3f * blob + tex, 0.0f, 1.0f));
    p[1] = srgbToLinear(std::clamp(0.3f + 0.4f * v + 0.2f * blob, 0.0f, 1.0f));
    p[2] = srgbToLinear(std::clamp(0.6f - 0.3f * u * v + tex, 0.0f, 1.0f));
  });
}

std::vector<float> encodedLuma(const Image& img) {
  std::vector<float> L(size_t(img.width()) * img.height());
  for (int y = 0; y < img.height(); ++y) for (int x = 0; x < img.width(); ++x) {
    const float* p = px(img, x, y);
    L[size_t(y) * img.width() + x] = kLumaR * linearToSrgb(p[0]) + kLumaG * linearToSrgb(p[1]) + kLumaB * linearToSrgb(p[2]);
  }
  return L;
}

}  // namespace

TEST(lowpass_small_sigma_is_the_ordinary_full_resolution_blur) {
  ImagePtr img = scene(160, 120);
  for (float sigma : {1.0f, 2.5f, 3.9f}) {   // factor 1: no downsampling
    auto plane = buildLowPass(*img, {PlaneSource::Luma, sigma});
    EXPECT_EQ(plane.factor, 1);
    auto L = encodedLuma(*img);
    gaussianBlurPlane(L, 160, 120, sigma);
    for (int y = 0; y < 120; y += 7) for (int x = 0; x < 160; x += 5) EXPECT_NEAR(plane.at(x, y, 0), L[size_t(y) * 160 + x], 1e-5);
  }
}

TEST(lowpass_large_sigma_approximates_the_true_blur_closely) {
  ImagePtr img = scene(600, 400);
  // The radii the operations really use on a 600 px image: clarity 1.5%, drama 2%, ambiance 3%, HDR coarse 3.5%
  // of the long edge; the last (10%) is far beyond any operation and only bounds the worst case.
  for (float sigma : {9.0f, 12.0f, 18.0f, 21.0f, 60.0f}) {
    const bool extreme = sigma > 30;
    auto plane = buildLowPass(*img, {PlaneSource::Luma, sigma});
    EXPECT(plane.factor >= 4);
    auto L = encodedLuma(*img);
    gaussianBlurPlane(L, 600, 400, sigma);
    double worst = 0, mean = 0; int n = 0;
    for (int y = 0; y < 400; y += 3) for (int x = 0; x < 600; x += 3) {
      const double e = std::fabs(plane.at(x, y, 0) - L[size_t(y) * 600 + x]);
      worst = std::max(worst, e); mean += e; ++n;
    }
    std::printf("    sigma %.0f factor %d: max error %.4f mean %.5f\n", sigma, plane.factor, worst, mean / n);
    EXPECT(worst < (extreme ? 0.03 : 0.008));   // under 1% of the tonal range for every real radius
    EXPECT(mean / n < (extreme ? 0.008 : 0.0015));
  }
  // Three channels are independent planes of the encoded colour.
  auto rgb = buildLowPass(*img, {PlaneSource::Rgb, 30.0f});
  EXPECT_EQ(rgb.channels, 3);
  EXPECT(rgb.at(300, 200, 0) != rgb.at(300, 200, 2));
}

TEST(lowpass_builder_is_independent_of_how_the_image_is_cut_up) {
  ImagePtr img = scene(331, 217);   // odd sizes: partial cells at the right and bottom edges
  const PlaneRequest req{PlaneSource::Rgb, 40.0f};
  auto whole = buildLowPass(*img, req);
  LowPassBuilder pieces(req, 331, 217);
  struct Cut { int x, y, w, h; };
  std::vector<Cut> cuts = {{0, 0, 100, 217}, {100, 0, 231, 50}, {100, 50, 120, 167}, {220, 50, 111, 167}};
  std::mt19937 rng(7);
  std::shuffle(cuts.begin(), cuts.end(), rng);   // arrival order must not matter
  for (const Cut& c : cuts) pieces.add(*cropPixels(*img, c.x, c.y, c.w, c.h).take(), c.x, c.y);
  auto cut = pieces.finish();
  EXPECT_EQ(whole.data.size(), cut.data.size());
  double worst = 0;
  for (size_t i = 0; i < whole.data.size(); ++i) worst = std::max(worst, double(std::fabs(whole.data[i] - cut.data[i])));
  EXPECT(worst < 1e-5);
}

TEST(lowpass_uses_the_frames_plane_and_falls_back_safely) {
  ImagePtr img = scene(120, 80);
  Frame frame = img->frame();
  std::optional<LowPassPlane> own;
  const PlaneRequest req{PlaneSource::Luma, 20.0f};
  // No planes supplied: built from the image.
  const LowPassPlane& a = acquirePlane(frame, 0, *img, req, own);
  EXPECT(own.has_value());
  EXPECT_EQ(&a, &*own);
  // A supplied plane is used as is (and nothing is built).
  LowPassSet set; set.planes.push_back(buildLowPass(*img, req));
  frame.lowPass = &set;
  std::optional<LowPassPlane> own2;
  const LowPassPlane& b = acquirePlane(frame, 0, *img, req, own2);
  EXPECT(!own2.has_value());
  EXPECT_EQ(&b, &set.planes[0]);
  // A slot out of range, or a plane of the wrong shape, is not trusted.
  std::optional<LowPassPlane> own3;
  acquirePlane(frame, 3, *img, req, own3);
  EXPECT(own3.has_value());
  frame.fullW = 999;
  std::optional<LowPassPlane> own4;
  acquirePlane(frame, 0, *img, req, own4);
  EXPECT(own4.has_value());
}

TEST(planes_are_counted_per_operation_and_nested_operations_are_ordered) {
  const OperationDef* local = OperationRegistry::builtin().find("local");
  auto n = local->normalize(Json::parse(R"({"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.3,"ry":0.3}],
      "operations":[{"type":"exposure","parameters":{"ev":0.5}},{"type":"clarity","parameters":{"amount":40}},
                    {"type":"lens-blur","parameters":{"strength":50}},{"type":"drama","parameters":{"amount":30}}]})").take()).take();
  auto reqs = local->planes(n, 1000, 800);
  EXPECT_EQ(reqs.size(), size_t(1 + 2 + 1));   // clarity 1, lens blur 2 (two scales), drama 1; exposure none
  EXPECT(reqs[0].source == PlaneSource::Luma);
  EXPECT(reqs[1].source == PlaneSource::Rgb && reqs[2].source == PlaneSource::Rgb);
  EXPECT(reqs[2].sigma > reqs[1].sigma);
  const OperationDef* exposure = OperationRegistry::builtin().find("exposure");
  EXPECT(!exposure->planes);
}

TEST(large_radius_edits_export_in_tiles_exactly_with_planes_and_small_memory) {
  ImagePtr src = texturedSourceLike(1500, 400);
  Renderer r;
  struct Case { const char* name; EditDocument doc; int planeJobs; };
  const Case cases[] = {
      {"clarity+ambiance", docOfLike({{"exposure", R"({"ev":0.3})"}, {"clarity", R"({"amount":60})"}, {"ambiance", R"({"amount":50})"}}), 2},
      {"glow+tonal+drama", docOfLike({{"glamour-glow", R"({"glow":50})"}, {"tonal-contrast", R"({"high":40,"low":50})"}, {"drama", R"({"amount":50})"}}), 3},
      {"hdr (fine local + coarse plane)", docOfLike({{"hdr-scape", R"({"strength":60,"shadows":30})"}}), 1},
      {"lens blur", docOfLike({{"lens-blur", R"({"strength":70,"rx":0.15,"ry":0.1,"angle":10,"vignette":30})"}}), 1},
      {"after geometry", docOfLike({{"straighten", R"({"angle":4})"}, {"crop", R"({"x":0.1,"y":0.1,"width":0.7,"height":0.8})"}, {"clarity", R"({"amount":50})"}}), 1},
      {"nested", docOfLike({{"local", R"({"mask":[{"type":"radial","cx":0.4,"cy":0.5,"rx":0.35,"ry":0.3}],"operations":[{"type":"exposure","parameters":{"ev":0.4}},
                          {"type":"clarity","parameters":{"amount":60}},{"type":"glamour-glow","parameters":{"glow":40}}]})"}}), 2},
  };
  for (const Case& c : cases) {
    RenderOptions ro; ro.useCache = false;
    auto whole = toRgba8(*r.render(src, c.doc, ro).take().image).take();
    for (auto [rows, cols] : {std::pair{37, 211}, std::pair{400, 128}, std::pair{64, 1500}}) {
      Rgba8ImageSink sink; ExportOptions eo; eo.tileRows = rows; eo.tileCols = cols;
      auto st = r.exportTiled(src, c.doc, sink, eo);
      EXPECT(st.ok());
      if (!st) continue;
      EXPECT_EQ(st.value().planePasses, c.planeJobs);
      int worst = 0;
      for (int y = 0; y < whole->height(); ++y) for (int i = 0; i < whole->width() * 4; ++i)
        worst = std::max(worst, std::abs(int(whole->row<uint8_t>(y)[i]) - int(sink.image()->row<uint8_t>(y)[i])));
      if (worst > 1) std::printf("    %s tile %dx%d: max diff %d\n", c.name, cols, rows, worst);
      EXPECT(worst <= 1);
    }
  }
}

TEST(region_render_builds_planes_once_and_reuses_them) {
  ImagePtr src = texturedSourceLike(900, 500);
  Renderer r;
  EditDocument d = docOfLike({{"clarity", R"({"amount":60})"}, {"drama", R"({"amount":40})"}});
  SourcePtr source = makeImageSource(src);
  EXPECT_EQ(r.cachedPlaneSets(), size_t(0));
  RenderOptions ro; ro.useCache = false;
  ImagePtr full = r.render(source, d, ro).take().image;
  auto a = r.renderRegion(source, d, Rect{100, 50, 120, 90});
  EXPECT(a.ok());
  EXPECT_EQ(r.cachedPlaneSets(), size_t(2));
  auto b = r.renderRegion(source, d, Rect{500, 300, 200, 150});   // a different window: no new planes
  EXPECT(b.ok());
  EXPECT_EQ(r.cachedPlaneSets(), size_t(2));
  for (auto [reg, rect] : {std::pair{a.take(), Rect{100, 50, 120, 90}}, std::pair{b.take(), Rect{500, 300, 200, 150}}}) {
    double worst = 0;
    for (int y = 0; y < rect.h; ++y) for (int x = 0; x < rect.w * 4; ++x)
      worst = std::max(worst, double(std::fabs(reg->row<float>(y)[x] - full->row<float>(rect.y + y)[rect.x * 4 + x])));
    EXPECT(worst < 2e-3);
  }
  // Editing a later operation reuses the first stage's planes; editing the first one does not.
  EditDocument d2 = docOfLike({{"clarity", R"({"amount":60})"}, {"drama", R"({"amount":10})"}});
  EXPECT(r.renderRegion(source, d2, Rect{0, 0, 50, 50}).ok());
  EXPECT_EQ(r.cachedPlaneSets(), size_t(3));   // only drama's planes are new
  EditDocument d3 = docOfLike({{"clarity", R"({"amount":10})"}});
  EXPECT(r.renderRegion(source, d3, Rect{0, 0, 50, 50}).ok());
  EXPECT_EQ(r.cachedPlaneSets(), size_t(4));
}

TEST(large_edit_on_a_wide_image_uses_little_memory_and_no_margin) {
  ImagePtr src = texturedSourceLike(6000, 480);
  EditDocument d = docOfLike({{"clarity", R"({"amount":50})"}, {"glamour-glow", R"({"glow":30})"}, {"vignette", R"({"amount":-30})"}});
  Renderer r(0);
  Rgba8ImageSink sink;
  ExportOptions eo; eo.memoryBudgetBytes = 24u << 20;
  const size_t before = Image::liveBytes();
  Image::resetPeakLiveBytes();
  auto st = r.exportTiled(src, d, sink, eo);
  EXPECT(st.ok());
  if (!st) return;
  const size_t peak = Image::peakLiveBytes() - before - sink.image()->sizeBytes();
  std::printf("    tile %dx%d, %d plane passes, estimate %zu MB, measured peak %zu MB, recompute x%.2f\n", st.value().tileCols, st.value().tileRows,
              st.value().planePasses, st.value().estimatedPeakBytes >> 20, peak >> 20, st.value().recomputeFactor);
  EXPECT(!st.value().overBudget);
  EXPECT(peak <= st.value().estimatedPeakBytes);
  EXPECT(st.value().estimatedPeakBytes <= eo.memoryBudgetBytes);
  EXPECT(st.value().recomputeFactor < 1.01);   // no margins at all: nothing is processed twice
  RenderOptions ro; ro.useCache = false;
  auto whole = toRgba8(*r.render(src, d, ro).take().image).take();
  int worst = 0;
  for (int y = 0; y < 480; ++y) for (int i = 0; i < 6000 * 4; ++i) worst = std::max(worst, std::abs(int(whole->row<uint8_t>(y)[i]) - int(sink.image()->row<uint8_t>(y)[i])));
  EXPECT(worst <= 1);
}
