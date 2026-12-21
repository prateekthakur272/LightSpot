#include <cstdio>
#include <unistd.h>
#include <filesystem>
#include <fstream>

#include "capi/lightspot_engine.h"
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
  Rgba8ImageSink s1, s2;
  ExportOptions eo; eo.tileRows = 64;
  auto plain = r.exportTiled(src, docOf({{"exposure", R"({"ev":0.2})"}}), s1, eo).take();
  auto clar = r.exportTiled(src, docOf({{"clarity", R"({"amount":50})"}}), s2, eo).take();
  EXPECT(clar.estimatedPeakBytes > plain.estimatedPeakBytes * 2);   // clarity needs a wide margin around each band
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
  EXPECT(!p3->begin(4, 4, ColorSpace::DisplayP3).ok());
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

TEST(capi_export_file_roundtrip) {
  std::vector<uint8_t> px(300 * 200 * 4, 90);
  for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
  ls_image* src = nullptr;
  EXPECT_EQ(ls_image_from_rgba8(px.data(), 300, 200, 300 * 4, &src), LS_OK);
  ls_engine* e = ls_engine_create(0);
  const std::string path = tempPath("capi.png");
  const char* json = R"({"schemaVersion":1,"operations":[{"id":"o","type":"orientation","parameters":{"quarterTurns":1}},
                         {"id":"e","type":"exposure","parameters":{"ev":1}}]})";
  struct Progress { int calls = 0; float last = 0; } prog;
  int w = 0, h = 0;
  const ls_format fmt = isFormatSupported(ImageFormat::Png) ? LS_FORMAT_PNG : LS_FORMAT_PPM;
  EXPECT_EQ(ls_export_file(e, src, json, path.c_str(), fmt, 90, 64 * 1024, nullptr,
                           [](float f, void* u) { auto* p = static_cast<Progress*>(u); ++p->calls; p->last = f; }, &prog, &w, &h), LS_OK);
  EXPECT_EQ(w, 200);
  EXPECT_EQ(h, 300);
  EXPECT(prog.calls > 1);
  EXPECT_NEAR(prog.last, 1.0, 1e-6);

  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  ls_image* back = nullptr;
  EXPECT_EQ(ls_image_decode(bytes.data(), bytes.size(), &back), LS_OK);
  EXPECT_EQ(ls_image_width(back), 200);
  std::vector<uint8_t> out(200 * 300 * 4);
  EXPECT_EQ(ls_image_copy_rgba8(back, out.data(), 200 * 4), LS_OK);
  EXPECT_NEAR(out[0], 124, 2);   // sRGB 90 + one stop in linear light

  EXPECT_EQ(ls_export_file(e, src, "{bad", path.c_str(), fmt, 90, 0, nullptr, nullptr, nullptr, nullptr, nullptr), LS_ERR_PARSE);
  EXPECT_EQ(ls_export_file(e, src, json, "/no/such/dir/x.png", fmt, 90, 0, nullptr, nullptr, nullptr, nullptr, nullptr), LS_ERR_IO);
  ls_cancel* c = ls_cancel_create();
  ls_cancel_trigger(c);
  EXPECT_EQ(ls_export_file(e, src, json, path.c_str(), fmt, 90, 0, c, nullptr, nullptr, nullptr, nullptr), LS_ERR_CANCELLED);
  ls_cancel_release(c);
  EXPECT(fs::exists(path));   // the earlier good export survived the failed ones
  fs::remove(path);
  ls_image_release(back); ls_image_release(src); ls_engine_destroy(e);
}
