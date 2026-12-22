#include <cstdio>
#include <unistd.h>
#include <filesystem>
#include <fstream>

#include "image-io/row_sink.h"
#include "geometry/transform.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;
namespace fs = std::filesystem;

// A source with edges, gradients and texture so spatial operations have something to chew on.
static MutableImagePtr texturedSource(int w, int h, int orientation = 1) {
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
  img->setOrientation(orientation);
  return img;
}

static Json J(const char* text) { return Json::parse(text).take(); }

static EditDocument docOf(std::initializer_list<std::pair<const char*, const char*>> ops) {
  EditDocument d;
  int n = 0;
  for (auto& [type, params] : ops) {
    Operation o; o.id = std::string(type) + "-" + std::to_string(++n); o.type = type; o.params = J(params);
    d.operations.push_back(std::move(o));
  }
  return d;
}

static MutableImagePtr wholeImage(Renderer& r, const ImagePtr& src, const EditDocument& d) {
  RenderOptions ro; ro.useCache = false;
  auto out = r.render(src, d, ro);
  EXPECT(out.ok());
  return toRgba8(*out.value().image).take();
}

static int maxDiff(const Image& a, const Image& b) {
  if (a.width() != b.width() || a.height() != b.height()) return 999;
  int m = 0;
  for (int y = 0; y < a.height(); ++y)
    for (int i = 0; i < a.width() * 4; ++i) m = std::max(m, std::abs(int(a.row<uint8_t>(y)[i]) - int(b.row<uint8_t>(y)[i])));
  return m;
}

static MutableImagePtr tiled(Renderer& r, const ImagePtr& src, const EditDocument& d, int tileRows, ExportStats* stats = nullptr) {
  Rgba8ImageSink sink;
  ExportOptions eo; eo.tileRows = tileRows;
  auto st = r.exportTiled(src, d, sink, eo);
  EXPECT(st.ok());
  if (!st.ok()) { std::printf("    export error: %s\n", st.error().message.c_str()); return nullptr; }
  if (stats) *stats = st.value();
  return sink.image();
}

static void expectTiledMatches(const char* name, const ImagePtr& src, const EditDocument& d) {
  Renderer r;
  auto whole = wholeImage(r, src, d);
  for (int rows : {7, 40, 97, 100000}) {
    auto t = tiled(r, src, d, rows);
    if (!t) continue;
    const int diff = maxDiff(*whole, *t);
    if (diff > 1) std::printf("    %s: tileRows=%d max diff %d\n", name, rows, diff);
    EXPECT(diff <= 1);
  }
}

TEST(tiled_equals_whole_for_pointwise_ops) {
  ImagePtr src = texturedSource(300, 220);
  expectTiledMatches("pointwise", src, docOf({{"white-balance", R"({"temperature":4800,"tint":12})"}, {"exposure", R"({"ev":0.4})"},
                                              {"tone", R"({"contrast":30,"shadows":40,"highlights":-30})"}, {"color", R"({"vibrance":40,"saturation":10})"},
                                              {"curve", R"({"master":[[0,0],[0.4,0.3],[1,1]],"red":[[0,0],[1,0.9]]})"},
                                              {"hsl", R"({"blueSat":-40,"orangeHue":20})"}}));
}

TEST(tiled_equals_whole_for_position_dependent_ops) {
  ImagePtr src = texturedSource(300, 220);
  expectTiledMatches("vignette+grain", src, docOf({{"vignette", R"({"amount":-60,"roundness":30})"}, {"grain", R"({"amount":40,"size":30,"seed":5})"}}));
}

TEST(tiled_equals_whole_for_neighbourhood_ops) {
  ImagePtr src = texturedSource(900, 260);   // wide enough that the blur radii are real
  expectTiledMatches("sharpen", src, docOf({{"sharpen", R"({"amount":90,"radius":1.5,"threshold":10})"}}));
  expectTiledMatches("clarity", src, docOf({{"clarity", R"({"amount":70})"}}));
  expectTiledMatches("denoise", src, docOf({{"denoise", R"({"luminance":60,"color":70})"}}));
  expectTiledMatches("stacked", src, docOf({{"denoise", R"({"luminance":30,"color":30})"}, {"clarity", R"({"amount":30})"}, {"sharpen", R"({"amount":50})"}}));
}

TEST(tiled_equals_whole_for_geometry) {
  ImagePtr src = texturedSource(260, 180);
  expectTiledMatches("crop", src, docOf({{"crop", R"({"x":0.1,"y":0.2,"width":0.6,"height":0.5})"}}));
  expectTiledMatches("straighten", src, docOf({{"straighten", R"({"angle":7.5})"}}));
  expectTiledMatches("straighten neg", src, docOf({{"straighten", R"({"angle":-23})"}}));
  for (int q = 0; q < 4; ++q) {
    std::string p = "{\"quarterTurns\":" + std::to_string(q) + ",\"flipH\":" + (q % 2 ? "true" : "false") + ",\"flipV\":" + (q == 2 ? "true" : "false") + "}";
    EditDocument d; Operation o; o.id = "o"; o.type = "orientation"; o.params = J(p.c_str()); d.operations.push_back(o);
    expectTiledMatches(("orientation " + std::to_string(q)).c_str(), src, d);
  }
  // Order matters and must be honoured: rotate, straighten, crop, then adjust and sharpen.
  expectTiledMatches("chain", src, docOf({{"orientation", R"({"quarterTurns":1})"}, {"straighten", R"({"angle":4})"},
                                          {"crop", R"({"x":0.1,"y":0.1,"width":0.7,"height":0.75})"}, {"exposure", R"({"ev":0.5})"},
                                          {"sharpen", R"({"amount":60,"radius":2})"}, {"vignette", R"({"amount":-40})"}}));
  expectTiledMatches("crop then rotate", src, docOf({{"crop", R"({"x":0.05,"y":0.3,"width":0.9,"height":0.4})"}, {"orientation", R"({"quarterTurns":3,"flipH":true})"},
                                                     {"grain", R"({"amount":30})"}}));
}

TEST(tiled_applies_exif_orientation_like_render) {
  for (int o = 1; o <= 8; ++o) {
    ImagePtr src = texturedSource(150, 100, o);
    expectTiledMatches(("exif " + std::to_string(o)).c_str(), src, docOf({{"clarity", R"({"amount":40})"}, {"vignette", R"({"amount":-30})"}}));
  }
}

TEST(tiled_equals_whole_for_local_adjustments) {
  ImagePtr src = texturedSource(800, 240);
  EditDocument d = docOf({{"local", R"({
      "mask":[{"type":"brush","strokes":[{"points":[[0.1,0.3],[0.5,0.6],[0.9,0.4]],"radius":0.08,"hardness":0.3}]},
              {"type":"radial","cx":0.7,"cy":0.5,"rx":0.2,"ry":0.12,"angle":20,"mode":"add"},
              {"type":"luminance","min":0.2,"max":0.9,"feather":0.1,"mode":"intersect"}],
      "operations":[{"type":"exposure","parameters":{"ev":0.8}},{"type":"clarity","parameters":{"amount":50}},
                    {"type":"sharpen","parameters":{"amount":60}}]})"},
                          {"local", R"({"mask":[{"type":"linear","x0":0.5,"y0":0.2,"x1":0.5,"y1":0.9},{"type":"color","hue":220,"range":60,"mode":"add"}],
                                        "operations":[{"type":"color","parameters":{"saturation":-60}}],"invert":true,"amount":80})"}});
  expectTiledMatches("local", src, d);
}

TEST(tiled_band_height_follows_the_memory_budget) {
  ImagePtr src = texturedSource(600, 400);
  EditDocument d = docOf({{"exposure", R"({"ev":0.2})"}});
  Renderer r;
  Rgba8ImageSink big;
  ExportOptions eo;
  eo.memoryBudgetBytes = 1ull << 30;
  auto a = r.exportTiled(src, d, big, eo).take();
  EXPECT_EQ(a.tiles, 1);
  EXPECT_EQ(a.tileRows, 400);

  Rgba8ImageSink small;
  eo.memoryBudgetBytes = 600 * 100 * 16 * 3;   // room for ~100 rows
  auto b = r.exportTiled(src, d, small, eo).take();
  EXPECT(b.tileRows <= 100 && b.tileRows >= 50);
  EXPECT_EQ(b.tiles, (400 + b.tileRows - 1) / b.tileRows);
  EXPECT(b.estimatedPeakBytes <= eo.memoryBudgetBytes);
  EXPECT(!b.overBudget);
  EXPECT(maxDiff(*big.image(), *small.image()) <= 1);

  Rgba8ImageSink tiny;
  eo.memoryBudgetBytes = 1;
  auto c = r.exportTiled(src, d, tiny, eo).take();
  EXPECT(c.overBudget);                     // reported, not silently ignored
  EXPECT_EQ(c.tileRows, 16);
  EXPECT(maxDiff(*big.image(), *tiny.image()) <= 1);   // ...and still correct
}

TEST(tiled_halo_raises_the_estimate_and_big_blurs_force_bigger_bands) {
  ImagePtr src = texturedSource(1200, 600);
  Renderer r;
  Rgba8ImageSink s1, s2, s3;
  ExportOptions eo; eo.tileRows = 32;
  auto plain = r.exportTiled(src, docOf({{"exposure", R"({"ev":0.2})"}}), s1, eo).take();
  auto sharp = r.exportTiled(src, docOf({{"sharpen", R"({"amount":50,"radius":5})"}}), s2, eo).take();
  EXPECT(sharp.estimatedPeakBytes > plain.estimatedPeakBytes * 1.5);   // a wide-radius sharpen needs a margin around each band
  // Clarity has a far larger radius but needs no margin: its low-frequency layer is a whole-image plane.
  auto clar = r.exportTiled(src, docOf({{"clarity", R"({"amount":50})"}}), s3, eo).take();
  EXPECT_EQ(clar.estimatedPeakBytes, plain.estimatedPeakBytes);
  EXPECT_EQ(clar.planePasses, 1);
  EXPECT_EQ(plain.planePasses, 0);
}

TEST(tiled_progress_and_cancellation) {
  ImagePtr src = texturedSource(200, 300);
  EditDocument d = docOf({{"exposure", R"({"ev":0.2})"}});
  Renderer r;
  std::vector<float> seen;
  Rgba8ImageSink sink;
  ExportOptions eo; eo.tileRows = 50;
  eo.progress = [&](float f) { seen.push_back(f); };
  EXPECT(r.exportTiled(src, d, sink, eo).ok());
  EXPECT_EQ(seen.size(), size_t(6));
  for (size_t i = 1; i < seen.size(); ++i) EXPECT(seen[i] > seen[i - 1]);
  EXPECT_NEAR(seen.back(), 1.0, 1e-6);

  // Cancel after the first band: the sink is aborted and the error says so.
  struct Probe : Rgba8ImageSink { bool aborted = false; bool finished = false; void abort() override { aborted = true; } Status finish() override { finished = true; return Status::Ok(); } } probe;
  ExportOptions c; c.tileRows = 50;
  c.progress = [&](float) { c.cancel.cancel(); };
  auto res = r.exportTiled(src, d, probe, c);
  EXPECT(!res.ok() && res.error().code == ErrorCode::Cancelled);
  EXPECT(probe.aborted && !probe.finished);

  ExportOptions pre; pre.cancel.cancel();
  Rgba8ImageSink s3;
  EXPECT(!r.exportTiled(src, d, s3, pre).ok());
  EXPECT(!r.exportTiled(ImagePtr(), d, s3, {}).ok());
}

TEST(tiled_reports_bad_edits_and_warnings) {
  ImagePtr src = texturedSource(50, 40);
  Renderer r;
  Rgba8ImageSink sink;
  EditDocument d = docOf({{"teleport", "{}"}, {"exposure", R"({"ev":1})"}});
  auto st = r.exportTiled(src, d, sink, {});
  EXPECT(st.ok());
  EXPECT_EQ(st.value().warnings.size(), size_t(1));

  struct Probe : Rgba8ImageSink { bool aborted = false; void abort() override { aborted = true; } } probe;
  EditDocument bad;
  Operation o; o.id = "c"; o.type = "crop"; o.params = Json(5.0); bad.operations.push_back(o);
  EXPECT(!r.exportTiled(src, bad, probe, {}).ok());
  EXPECT(probe.aborted);
}

TEST(tiled_falls_back_for_operations_that_cannot_tile) {
  OperationRegistry reg = OperationRegistry::builtin();
  OperationDef invert;
  invert.type = "invert"; invert.version = 1; invert.tileable = false;
  invert.normalize = [](const Json&) -> Result<Json> { return Json::object(); };
  invert.isIdentity = [](const Json&) { return false; };
  invert.apply = [](const ImagePtr& in, const Json&, const Frame&) -> Result<ImagePtr> {
    auto out = in->clone().take();
    for (int y = 0; y < out->height(); ++y) for (int x = 0; x < out->width(); ++x) for (int c = 0; c < 3; ++c) out->row<float>(y)[x * 4 + c] = 1.0f - out->row<float>(y)[x * 4 + c];
    return ImagePtr(out);
  };
  reg.add(invert);
  Renderer r(64ull << 20, reg);
  ImagePtr src = texturedSource(120, 90);
  EditDocument d = docOf({{"exposure", R"({"ev":0.3})"}, {"invert", "{}"}});
  Rgba8ImageSink sink;
  auto st = r.exportTiled(src, d, sink, {}).take();
  EXPECT(st.usedFallback);
  EXPECT(!st.warnings.empty());
  EXPECT(maxDiff(*wholeImage(r, src, d), *sink.image()) <= 1);
}

TEST(tiled_p3_output_is_tagged_and_differs_from_srgb) {
  ImagePtr src = texturedSource(80, 60);
  Renderer r;
  Rgba8ImageSink s, p;
  ExportOptions eo; eo.tileRows = 20;
  EXPECT(r.exportTiled(src, EditDocument{}, s, eo).ok());
  eo.outputSpace = ColorSpace::DisplayP3;
  EXPECT(r.exportTiled(src, EditDocument{}, p, eo).ok());
  EXPECT(p.image()->colorSpace() == ColorSpace::DisplayP3);
  EXPECT(maxDiff(*s.image(), *p.image()) > 3);
  eo.outputSpace = ColorSpace::LinearSRGB;
  Rgba8ImageSink bad;
  EXPECT(!r.exportTiled(src, EditDocument{}, bad, eo).ok());
}

// ------------------------------------------------------------------ file sinks

static std::string tempPath(const char* name) {
  return (fs::temp_directory_path() / (std::string("lightspot_test_") + std::to_string(::getpid()) + "_" + name)).string();
}

static void exportFileAndCompare(ImageFormat fmt, const char* ext, int tolerance) {
  if (!isFormatSupported(fmt)) { std::printf("    (%s not built, skipped)\n", ext); return; }
  ImagePtr src = texturedSource(240, 170);
  EditDocument d = docOf({{"tone", R"({"contrast":25})"}, {"sharpen", R"({"amount":40})"}});
  Renderer r;
  const std::string path = tempPath(ext);
  auto sink = createFileSink(path, fmt, 95);
  EXPECT(sink.ok());
  ExportOptions eo; eo.tileRows = 33;
  EXPECT(r.exportTiled(src, d, *sink.value(), eo).ok());
  EXPECT(fs::exists(path));
  EXPECT(!fs::exists(path + ".part"));

  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto decoded = decodeImage(bytes.data(), bytes.size());
  EXPECT(decoded.ok());
  if (decoded.ok()) {
    auto whole = wholeImage(r, src, d);
    const int diff = maxDiff(*whole, *decoded.value());
    if (diff > tolerance) std::printf("    %s: diff %d\n", ext, diff);
    EXPECT(diff <= tolerance);
  }
  fs::remove(path);
}

TEST(tiled_streams_to_ppm_file) { exportFileAndCompare(ImageFormat::Ppm, "ppm", 1); }
TEST(tiled_streams_to_png_file) { exportFileAndCompare(ImageFormat::Png, "png", 1); }
TEST(tiled_streams_to_jpeg_file) { exportFileAndCompare(ImageFormat::Jpeg, "jpg", 24); }

TEST(file_export_is_atomic) {
  ImagePtr src = texturedSource(100, 80);
  Renderer r;
  const std::string path = tempPath("atomic.ppm");
  { std::ofstream f(path); f << "ORIGINAL"; }

  // Cancelled export: the previous file survives untouched and no temp file is left.
  {
    auto sink = createFileSink(path, ImageFormat::Ppm).take();
    ExportOptions eo; eo.tileRows = 20;
    eo.progress = [&](float) { eo.cancel.cancel(); };
    EXPECT(!r.exportTiled(src, EditDocument{}, *sink, eo).ok());
  }
  { std::ifstream f(path); std::string s; f >> s; EXPECT_EQ(s, std::string("ORIGINAL")); }
  EXPECT(!fs::exists(path + ".part"));

  // Mid-flight the destination still holds the old content; only finish() replaces it.
  {
    auto sink = createFileSink(path, ImageFormat::Ppm).take();
    EXPECT(sink->begin(4, 2, ColorSpace::SRGB).ok());
    uint8_t row[16] = {};
    EXPECT(sink->rows(0, 1, row, 16).ok());
    EXPECT(fs::exists(path + ".part"));
    { std::ifstream f(path); std::string s; f >> s; EXPECT_EQ(s, std::string("ORIGINAL")); }
    EXPECT(!sink->finish().ok());   // incomplete: refuses to publish a truncated image
    sink->abort();
    EXPECT(!fs::exists(path + ".part"));
  }
  // Successful export replaces it.
  {
    auto sink = createFileSink(path, ImageFormat::Ppm).take();
    EXPECT(r.exportTiled(src, EditDocument{}, *sink, {}).ok());
  }
  { std::ifstream f(path, std::ios::binary); char m[2]; f.read(m, 2); EXPECT(m[0] == 'P' && m[1] == '6'); }
  fs::remove(path);
}

TEST(file_sink_rejects_bad_destinations_and_colour_spaces) {
  EXPECT(!createFileSink("", ImageFormat::Ppm).ok());
  EXPECT(!createFileSink("x", ImageFormat::Unknown).ok());
  auto missing = createFileSink((fs::temp_directory_path() / "no_such_dir_lightspot" / "x.ppm").string(), ImageFormat::Ppm).take();
  EXPECT(!missing->begin(4, 4, ColorSpace::SRGB).ok());
  auto p3 = createFileSink(tempPath("p3.ppm"), ImageFormat::Ppm).take();
  EXPECT(!p3->begin(4, 4, ColorSpace::DisplayP3).ok());   // PPM has nowhere to put a profile
  EXPECT(!p3->begin(4, 4, ColorSpace::LinearSRGB).ok());
  auto order = createFileSink(tempPath("order.ppm"), ImageFormat::Ppm).take();
  EXPECT(order->begin(4, 4, ColorSpace::SRGB).ok());
  uint8_t row[16] = {};
  EXPECT(!order->rows(2, 1, row, 16).ok());   // rows must arrive in order
  order->abort();
}

TEST(tiled_memory_use_matches_the_estimate_and_beats_whole_image) {
  ImagePtr src = texturedSource(1600, 1200);   // 1.9 MP; working float image = 31 MB
  EditDocument d = docOf({{"white-balance", R"({"temperature":5200})"}, {"tone", R"({"contrast":20})"},
                          {"sharpen", R"({"amount":50})"}, {"vignette", R"({"amount":-30})"}});
  Renderer r(0);
  RenderOptions ro; ro.useCache = false;

  const size_t before = Image::liveBytes();
  Image::resetPeakLiveBytes();
  { auto out = r.render(src, d, ro); EXPECT(out.ok()); }
  const size_t wholePeak = Image::peakLiveBytes() - before;

  Rgba8ImageSink sink;
  ExportOptions eo; eo.memoryBudgetBytes = 6ull << 20;
  const size_t before2 = Image::liveBytes();
  Image::resetPeakLiveBytes();
  auto st = r.exportTiled(src, d, sink, eo).take();
  // The sink's own full RGBA8 result (7.7 MB) is part of what stays alive afterwards.
  const size_t tiledPeak = Image::peakLiveBytes() - before2 - sink.image()->sizeBytes();

  EXPECT(st.tiles > 4);
  EXPECT(!st.overBudget);
  EXPECT(tiledPeak <= st.estimatedPeakBytes);           // the estimate is a true upper bound
  EXPECT(tiledPeak < wholePeak / 3);                    // and far below whole-image rendering
  EXPECT(Image::liveBytes() == before2 + sink.image()->sizeBytes());   // nothing leaked
}

TEST(export_file_roundtrip) {
  auto img = Image::create(300, 200, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 200; ++y)
    for (int x = 0; x < 300; ++x) { uint8_t* p = img->row<uint8_t>(y) + x * 4; p[0] = p[1] = p[2] = 90; p[3] = 255; }
  ImagePtr src = img;
  Renderer r;
  const std::string path = tempPath("export.png");
  const char* json = R"({"schemaVersion":1,"operations":[{"id":"o","type":"orientation","parameters":{"quarterTurns":1}},
                         {"id":"e","type":"exposure","parameters":{"ev":1}}]})";
  const ImageFormat fmt = isFormatSupported(ImageFormat::Png) ? ImageFormat::Png : ImageFormat::Ppm;
  auto doc = EditDocument::parse(json).take();

  int calls = 0;
  float last = 0;
  ExportOptions eo;
  eo.memoryBudgetBytes = 64 * 1024;
  eo.progress = [&](float f) { ++calls; last = f; };
  auto sink = createFileSink(path, fmt, 90).take();
  auto st = r.exportTiled(src, doc, *sink, eo);
  EXPECT(st.ok());
  EXPECT_EQ(st.value().width, 200);
  EXPECT_EQ(st.value().height, 300);
  EXPECT(calls > 1);
  EXPECT_NEAR(last, 1.0, 1e-6);

  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto back = decodeImage(bytes.data(), bytes.size());
  EXPECT(back.ok());
  EXPECT_EQ(back.value()->width(), 200);
  EXPECT_NEAR(back.value()->row<uint8_t>(0)[0], 124, 2);   // sRGB 90 + one stop in linear light

  // Failures: a bad destination, and a cancelled export that must not damage the earlier file.
  auto badSink = createFileSink("/no/such/dir/x.png", fmt, 90).take();
  auto badExport = r.exportTiled(src, doc, *badSink, {});
  EXPECT(!badExport.ok());
  if (!badExport) EXPECT(badExport.error().code == ErrorCode::IoError);
  ExportOptions cancelled;
  cancelled.cancel.cancel();
  auto sink2 = createFileSink(path, fmt, 90).take();
  auto st2 = r.exportTiled(src, doc, *sink2, cancelled);
  EXPECT(!st2.ok());
  EXPECT(st2.error().code == ErrorCode::Cancelled);
  EXPECT(fs::exists(path));   // the earlier good export survived
  fs::remove(path);
}

TEST(tiled_equals_whole_for_creative_ops) {
  ImagePtr src = texturedSource(900, 260);
  expectTiledMatches("brightness+frame", src, docOf({{"brightness", R"({"amount":40})"}, {"frame", R"({"style":"rounded","width":6,"r":0.9,"g":0.8,"b":0.7})"}}));
  expectTiledMatches("ambiance", src, docOf({{"ambiance", R"({"amount":60})"}}));
  expectTiledMatches("structure", src, docOf({{"structure", R"({"amount":70})"}}));
  expectTiledMatches("tonal-contrast", src, docOf({{"tonal-contrast", R"({"high":50,"mid":30,"low":60})"}}));
  expectTiledMatches("hdr-scape", src, docOf({{"hdr-scape", R"({"strength":70,"shadows":40,"saturation":10})"}}));
  expectTiledMatches("drama", src, docOf({{"drama", R"({"amount":70})"}}));
  expectTiledMatches("glamour-glow", src, docOf({{"glamour-glow", R"({"glow":70,"warmth":20})"}}));
  expectTiledMatches("lens-blur", src, docOf({{"lens-blur", R"({"strength":70,"rx":0.15,"ry":0.1,"angle":20,"vignette":30})"}}));
  expectTiledMatches("lens-blur linear", src, docOf({{"lens-blur", R"({"mode":"linear","strength":60,"rx":0.05,"angle":90})"}}));
  expectTiledMatches("bw+noir", src, docOf({{"black-white", R"({"filter":"green","toning":30})"}, {"noir", R"({"grain":40,"vignette":40,"seed":2})"}}));
  expectTiledMatches("vintage", src, docOf({{"vintage", R"({"fade":40,"warmth":40,"vignette":50})"}}));
  expectTiledMatches("retrolux", src, docOf({{"retrolux", R"({"leak":60,"scratches":50,"grain":30,"seed":4})"}}));
  expectTiledMatches("grunge", src, docOf({{"grunge", R"({"texture":60,"seed":9})"}}));
  expectTiledMatches("grainy-film", src, docOf({{"grainy-film", R"({"grain":50,"fade":30,"seed":7})"}}));
  expectTiledMatches("in local", src, docOf({{"local", R"({"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.3,"ry":0.2}],
      "operations":[{"type":"structure","parameters":{"amount":60}},{"type":"glamour-glow","parameters":{"glow":50}}]})"}}));
}

TEST(tiled_export_falls_back_for_whole_image_ops) {
  ImagePtr src = texturedSource(200, 140);
  EditDocument d = docOf({{"perspective", R"({"vertical":30})"}, {"expand", R"({"left":0.2,"fill":"mirror"})"},
                          {"heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.04}]})"}, {"vignette", R"({"amount":-30})"}});
  Renderer r;
  auto whole = wholeImage(r, src, d);
  ExportStats stats;
  auto t = tiled(r, src, d, 32, &stats);
  EXPECT(stats.usedFallback);
  if (t) EXPECT(maxDiff(*whole, *t) <= 1);
}

TEST(export_to_a_reduced_size) {
  ImagePtr src = texturedSource(400, 300);
  Renderer r;
  // Crop to 3:2 first: maxDimension limits the *output* edge, not the source's.
  EditDocument d = docOf({{"crop", R"({"x":0,"y":0,"width":0.75,"height":0.5})"}, {"exposure", R"({"ev":0.3})"}, {"sharpen", R"({"amount":60})"}});
  for (int maxDim : {150, 90, 299}) {
    Rgba8ImageSink sink;
    ExportOptions eo; eo.maxDimension = maxDim;
    auto st = r.exportTiled(src, d, sink, eo);
    EXPECT(st.ok());
    if (!st) continue;
    EXPECT(st.value().downscaled);
    EXPECT_EQ(std::max(st.value().width, st.value().height), maxDim);
    EXPECT_EQ(sink.image()->width(), st.value().width);
    // Same aspect as the full-size result (300 x 150 -> 2:1).
    EXPECT_NEAR(double(st.value().width) / st.value().height, 2.0, 0.05);
    // Looks like the full render shrunk: mean colour is close.
    Rgba8ImageSink full;
    EXPECT(r.exportTiled(src, d, full, {}).ok());
    auto mean = [](const Image& im) { double s = 0; for (int y = 0; y < im.height(); ++y) for (int x = 0; x < im.width(); ++x) s += im.row<uint8_t>(y)[x * 4 + 1]; return s / (double(im.width()) * im.height()); };
    EXPECT_NEAR(mean(*sink.image()), mean(*full.image()), 3.0);
  }
  // Larger than the output: untouched, full-size path.
  Rgba8ImageSink big; ExportOptions eo; eo.maxDimension = 5000;
  auto st = r.exportTiled(src, d, big, eo);
  EXPECT(st.ok());
  if (st) { EXPECT(!st.value().downscaled); EXPECT_EQ(st.value().width, 300); }
  // Whole-image-only operations take the fallback and are still resized.
  EditDocument f = docOf({{"perspective", R"({"vertical":20})"}});
  Rgba8ImageSink sf; eo.maxDimension = 100;
  auto stf = r.exportTiled(src, f, sf, eo);
  EXPECT(stf.ok());
  if (stf) EXPECT_EQ(std::max(stf.value().width, stf.value().height), 100);
}

TEST(render_region_equals_the_same_rectangle_of_a_full_render) {
  ImagePtr src = texturedSource(500, 320, 6);   // EXIF rotation too
  Renderer r;
  EditDocument d = docOf({{"straighten", R"({"angle":3})"}, {"crop", R"({"x":0.05,"y":0.1,"width":0.8,"height":0.7})"},
                          {"clarity", R"({"amount":50})"}, {"sharpen", R"({"amount":70})"}, {"vignette", R"({"amount":-40})"},
                          {"glamour-glow", R"({"glow":40})"}});
  SourcePtr source = makeImageSource(src);
  RenderOptions ro; ro.useCache = false;
  ImagePtr full = r.render(source, d, ro).take().image;
  auto size = r.outputSize(source, d);
  EXPECT(size.ok());
  if (!size) return;
  EXPECT_EQ(size.value().first, full->width());
  EXPECT_EQ(size.value().second, full->height());
  for (Rect q : {Rect{0, 0, 60, 50}, Rect{100, 40, 80, 90}, Rect{full->width() - 70, full->height() - 33, 70, 33}, Rect{3, 77, 1, 1}}) {
    auto reg = r.renderRegion(source, d, q);
    EXPECT(reg.ok());
    if (!reg) { std::printf("    region error: %s\n", reg.error().message.c_str()); continue; }
    EXPECT_EQ(reg.value()->width(), q.w);
    EXPECT_EQ(reg.value()->height(), q.h);
    double worst = 0;
    for (int y = 0; y < q.h; ++y)
      for (int x = 0; x < q.w * 4; ++x)
        worst = std::max(worst, double(std::fabs(reg.value()->row<float>(y)[x] - full->row<float>(q.y + y)[q.x * 4 + x])));
    if (worst > 2e-3) std::printf("    region (%d,%d %dx%d) max float diff %g\n", q.x, q.y, q.w, q.h, worst);
    EXPECT(worst <= 2e-3);
  }
  // A region hanging over the edge is clipped; one outside is an error.
  auto over = r.renderRegion(source, d, Rect{full->width() - 10, full->height() - 10, 100, 100});
  EXPECT(over.ok());
  if (over) { EXPECT_EQ(over.value()->width(), 10); EXPECT_EQ(over.value()->height(), 10); }
  EXPECT(!r.renderRegion(source, d, Rect{full->width(), 0, 10, 10}).ok());
  EXPECT(!r.renderRegion(source, d, Rect{-1, 0, 10, 10}).ok());

  // Whole-image-only operations: still correct, with a warning, and expand changes the reported size.
  EditDocument e = docOf({{"expand", R"({"left":0.2,"fill":"mirror"})"}, {"heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.05}]})"}});
  std::vector<std::string> warnings;
  auto reg = r.renderRegion(source, e, Rect{10, 10, 40, 30}, {}, &warnings);
  EXPECT(reg.ok());
  EXPECT(!warnings.empty());
  auto es = r.outputSize(source, e);
  EXPECT(es.ok());
  if (es) EXPECT(es.value().first > 320);   // the EXIF-rotated source is 320 wide; expand adds 20% more
  auto cancelled = CancellationToken{}; cancelled.cancel();
  EXPECT(!r.renderRegion(source, d, Rect{0, 0, 10, 10}, cancelled).ok());
}

static MutableImagePtr tiled2d(Renderer& r, const ImagePtr& src, const EditDocument& d, int rows, int cols, ExportStats* stats = nullptr) {
  Rgba8ImageSink sink;
  ExportOptions eo; eo.tileRows = rows; eo.tileCols = cols;
  auto st = r.exportTiled(src, d, sink, eo);
  EXPECT(st.ok());
  if (!st.ok()) { std::printf("    export error: %s\n", st.error().message.c_str()); return nullptr; }
  if (stats) *stats = st.value();
  return sink.image();
}

TEST(tiled_two_dimensional_tiles_equal_the_whole_image) {
  ImagePtr src = texturedSource(700, 260, 6);   // EXIF rotation included
  const std::pair<int, int> shapes[] = {{40, 70}, {97, 130}, {1000, 64}, {7, 333}, {260, 700}};
  Renderer r;
  struct Case { const char* name; EditDocument doc; };
  const Case cases[] = {
      {"neighbourhood", docOf({{"clarity", R"({"amount":60})"}, {"sharpen", R"({"amount":70,"radius":2})"}, {"denoise", R"({"luminance":40,"color":50})"}})},
      {"glow+blur", docOf({{"glamour-glow", R"({"glow":60})"}, {"lens-blur", R"({"strength":60,"rx":0.15,"ry":0.1,"angle":15})"}})},
      {"geometry", docOf({{"straighten", R"({"angle":5})"}, {"crop", R"({"x":0.1,"y":0.1,"width":0.7,"height":0.8})"}, {"orientation", R"({"quarterTurns":1})"},
                          {"clarity", R"({"amount":40})"}, {"vignette", R"({"amount":-40})"}, {"grain", R"({"amount":30,"seed":3})"}})},
      {"local", docOf({{"local", R"({"mask":[{"type":"radial","cx":0.4,"cy":0.5,"rx":0.3,"ry":0.2}],"operations":[{"type":"structure","parameters":{"amount":60}}]})"}})},
  };
  for (const Case& c : cases) {
    auto whole = wholeImage(r, src, c.doc);
    for (auto [rows, cols] : shapes) {
      auto t = tiled2d(r, src, c.doc, rows, cols);
      if (!t) continue;
      const int diff = maxDiff(*whole, *t);
      if (diff > 1) std::printf("    %s: tile %dx%d max diff %d\n", c.name, cols, rows, diff);
      EXPECT(diff <= 1);
    }
  }
}

TEST(tiled_export_cuts_into_columns_when_margins_would_not_fit) {
  // A wide image with a big blur: full-width bands cannot fit the budget, narrower tiles can.
  ImagePtr src = texturedSource(6000, 480);
  EditDocument d = docOf({{"sharpen", R"({"amount":60,"radius":5})"}, {"vignette", R"({"amount":-30})"}});
  Renderer r(0);
  Rgba8ImageSink sink;
  ExportOptions eo;
  eo.memoryBudgetBytes = 36u << 20;
  const size_t before = Image::liveBytes();
  Image::resetPeakLiveBytes();
  auto st = r.exportTiled(src, d, sink, eo);
  EXPECT(st.ok());
  if (!st) return;
  const size_t peak = Image::peakLiveBytes() - before - sink.image()->sizeBytes();
  std::printf("    measured peak %zu MB\n", peak >> 20);
  EXPECT(peak <= st.value().estimatedPeakBytes);   // the estimate is a true upper bound for column tiles too
  std::printf("    tile %dx%d, %d tiles, estimate %zu MB, recompute x%.2f\n", st.value().tileCols, st.value().tileRows, st.value().tiles,
              st.value().estimatedPeakBytes >> 20, st.value().recomputeFactor);
  EXPECT(st.value().tileCols < 6000);             // it chose columns
  EXPECT(!st.value().overBudget);                 // and now fits the budget
  EXPECT(st.value().estimatedPeakBytes <= eo.memoryBudgetBytes);
  EXPECT(st.value().warnings.empty());
  auto whole = wholeImage(r, src, d);
  EXPECT(maxDiff(*whole, *sink.image()) <= 1);

  // Without the column option the same edit cannot fit at this budget (what happened before).
  ExportOptions fullWidth = eo; fullWidth.tileCols = 6000;
  Rgba8ImageSink s2;
  auto st2 = r.exportTiled(src, d, s2, fullWidth);
  EXPECT(st2.ok());

  // Small images keep their full-width bands.
  ImagePtr small = texturedSource(400, 300);
  Rgba8ImageSink s3;
  auto st3 = r.exportTiled(small, d, s3, {});
  EXPECT(st3.ok());
  if (st3) EXPECT_EQ(st3.value().tileCols, 400);
}

TEST(tiled_equals_whole_for_lightroom_tools) {
  ImagePtr src = texturedSource(900, 260);
  expectTiledMatches("color-grading", src, docOf({{"color-grading", R"({"shadowsHue":200,"shadowsSat":60,"highlightsHue":35,"highlightsSat":50,"globalHue":10,"globalSat":20,"balance":20,"blending":60})"}}));
  expectTiledMatches("calibration", src, docOf({{"calibration", R"({"redHue":30,"blueSat":40,"greenHue":-20,"shadowsTint":30})"}}));
  expectTiledMatches("parametric-curve", src, docOf({{"parametric-curve", R"({"shadows":50,"darks":-30,"lights":40,"highlights":-50,"midSplit":55})"}}));
  expectTiledMatches("detail", src, docOf({{"detail", R"({"amount":90,"radius":1.5,"detail":60,"masking":40})"}}));
  expectTiledMatches("texture", src, docOf({{"texture", R"({"amount":70})"}}));
  expectTiledMatches("dehaze+clarity", src, docOf({{"dehaze", R"({"amount":70})"}, {"clarity", R"({"amount":30})"}}));
  expectTiledMatches("add haze", src, docOf({{"dehaze", R"({"amount":-60})"}}));
  expectTiledMatches("in local", src, docOf({{"local", R"({"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.35,"ry":0.3}],
      "operations":[{"type":"dehaze","parameters":{"amount":60}},{"type":"detail","parameters":{"amount":80,"masking":30}},{"type":"color-grading","parameters":{"globalSat":40}}]})"}}));
  expectTiledMatches("chain", src, docOf({{"straighten", R"({"angle":3})"}, {"dehaze", R"({"amount":50})"}, {"color-grading", R"({"shadowsHue":210,"shadowsSat":50})"},
                                          {"detail", R"({"amount":60})"}, {"crop", R"({"x":0.1,"y":0.1,"width":0.8,"height":0.8})"}}));
}

TEST(tiled_equals_whole_for_halation) {
  ImagePtr src = texturedSource(900, 260);
  expectTiledMatches("halation", src, docOf({{"halation", R"({"amount":80,"threshold":55,"radius":60,"hue":10})"}}));
  expectTiledMatches("halation+clarity", src, docOf({{"halation", R"({"amount":60,"threshold":50})"}, {"clarity", R"({"amount":30})"}}));
  expectTiledMatches("local", src, docOf({{"local", R"({"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.35,"ry":0.3}],"operations":[{"type":"halation","parameters":{"amount":70,"threshold":50}}]})"}}));
}

TEST(tiled_equals_whole_for_channel_mixer) {
  expectTiledMatches("channel-mixer", texturedSource(300, 220), docOf({{"channel-mixer", R"({"rr":10,"rg":95,"rb":-5,"gr":60,"gg":30,"gb":10,"bb":80})"}}));
}

TEST(tiled_equals_whole_for_advanced_retouching) {
  ImagePtr src = texturedSource(700, 220);
  expectTiledMatches("denoise-nlm", src, docOf({{"denoise-nlm", R"({"luminance":60,"color":40,"detail":30,"search":2})"}}));
  expectTiledMatches("deblur", src, docOf({{"deblur", R"({"amount":80,"radius":1.2,"iterations":3})"}}));
  expectTiledMatches("soften-skin", src, docOf({{"soften-skin", R"({"amount":80,"radius":12,"smoothness":40,"skinOnly":30})"}}));
  expectTiledMatches("red-eye", src, docOf({{"red-eye", R"({"spots":[{"x":0.3,"y":0.4,"radius":0.05},{"x":0.7,"y":0.5,"radius":0.04}],"sensitivity":90})"}}));
  expectTiledMatches("chain", src, docOf({{"denoise-nlm", R"({"luminance":40,"search":1})"}, {"soften-skin", R"({"amount":50,"radius":8})"}, {"detail", R"({"amount":50})"}}));
}

TEST(tiled_heavy_filters_get_smaller_tiles_than_light_ones) {
  ImagePtr src = texturedSource(2400, 1200);
  auto bandRows = [&](const EditDocument& d) {
    Renderer r;
    Rgba8ImageSink sink; ExportOptions eo; eo.memoryBudgetBytes = 96ull << 20;
    auto st = r.exportTiled(src, d, sink, eo);
    EXPECT(st.ok());
    return st.ok() ? st.value().tileRows : 0;
  };
  const int light = bandRows(docOf({{"exposure", R"({"ev":0.3})"}}));
  const int skin = bandRows(docOf({{"soften-skin", R"({"amount":50,"radius":10})"}}));
  const int nlm = bandRows(docOf({{"denoise-nlm", R"({"luminance":40,"search":1})"}}));
  std::printf("    band rows with a 96 MB budget: light %d, soften-skin %d, nlm %d\n", light, skin, nlm);
  EXPECT(skin < light);
  EXPECT(nlm < light);
  EXPECT(skin < nlm);   // soften-skin needs the most scratch
}
