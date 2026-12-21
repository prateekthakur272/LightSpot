// Runs the engine over real photographs and RAW files and reports anything suspicious. Not part of the unit tests (it
// needs files): build target `lightspot_real_check`, run as   lightspot_real_check <directory-with-images> [more files...]
//
// Raster checks (PNG / JPEG): every operation with strong settings must give finite pixels and the right size; every
// tileable operation must export in 2D tiles exactly like the whole-image render; all looks and the auto adjustment must
// render; exports must round-trip; previews must agree with the full render; regions must equal the full render; nothing may leak.
// RAW checks: metadata, develop controls behave monotonically, previews are plausibly exposed, tiled export equals the
// whole render, and the result is compared with LibRaw's own pipeline.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "analysis/analysis.h"
#include "color/color.h"
#include "color/histogram.h"
#include "graph/looks.h"
#include "graph/renderer.h"
#include "image-io/image_io.h"
#include "image-io/row_sink.h"
#include "raw/raw_decoder.h"
#include "raw/raw_source.h"
#ifdef LIGHTSPOT_HAVE_LIBRAW
#include <libraw/libraw.h>
#endif

using namespace lightspot;
namespace fs = std::filesystem;

namespace {

int g_problems = 0;
std::string g_file;

void problem(const std::string& what) {
  ++g_problems;
  std::printf("  PROBLEM [%s] %s\n", g_file.c_str(), what.c_str());
}
double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::vector<uint8_t> readFile(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// Strong, representative settings for every operation (anything missing is run with its defaults).
const std::map<std::string, std::string>& strongParams() {
  static const std::map<std::string, std::string> m = {
      {"exposure", R"({"ev":1.5})"}, {"white-balance", R"({"temperature":4200,"tint":30})"},
      {"tone", R"({"contrast":50,"highlights":-60,"shadows":60,"whites":30,"blacks":-30})"}, {"color", R"({"saturation":40,"vibrance":60})"},
      {"curve", R"({"master":[[0,0],[0.3,0.2],[0.7,0.85],[1,1]],"red":[[0,0],[1,0.9]]})"},
      {"orientation", R"({"quarterTurns":1,"flipH":true})"}, {"crop", R"({"x":0.1,"y":0.15,"width":0.7,"height":0.6})"}, {"straighten", R"({"angle":6})"},
      {"hsl", R"({"redSat":40,"blueHue":30,"greenLum":-30,"orangeSat":-40})"}, {"sharpen", R"({"amount":120,"radius":2,"threshold":10})"},
      {"clarity", R"({"amount":80})"}, {"denoise", R"({"luminance":70,"color":80})"}, {"vignette", R"({"amount":-70,"roundness":20})"},
      {"grain", R"({"amount":60,"size":40,"seed":3})"}, {"brightness", R"({"amount":50})"}, {"ambiance", R"({"amount":70})"},
      {"structure", R"({"amount":80})"}, {"black-white", R"({"filter":"red","contrast":30,"toning":40})"}, {"noir", R"({"strength":80,"wash":30})"},
      {"glamour-glow", R"({"glow":70,"warmth":30})"}, {"tonal-contrast", R"({"high":60,"mid":50,"low":70})"}, {"hdr-scape", R"({"strength":80,"shadows":50,"saturation":20})"},
      {"drama", R"({"amount":80,"saturation":-20})"}, {"lens-blur", R"({"strength":70,"rx":0.15,"ry":0.1,"angle":20,"vignette":40})"},
      {"grunge", R"({"texture":70,"seed":2})"}, {"grainy-film", R"({"grain":60,"fade":40,"seed":5})"}, {"vintage", R"({"fade":50,"warmth":50,"vignette":50})"},
      {"retrolux", R"({"leak":70,"scratches":50,"grain":30,"seed":4})"}, {"frame", R"({"style":"rounded","width":6,"r":0.9,"g":0.85,"b":0.8})"},
      {"perspective", R"({"vertical":40,"horizontal":-20,"rotate":3})"}, {"expand", R"({"left":0.1,"right":0.05,"top":0.1,"fill":"smart"})"},
      {"heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.03},{"x":0.2,"y":0.3,"radius":0.02}]})"},
      {"color-grading", R"({"shadowsHue":200,"shadowsSat":60,"highlightsHue":35,"highlightsSat":60,"globalHue":20,"globalSat":20,"balance":10})"},
      {"calibration", R"({"redHue":30,"greenSat":-30,"blueHue":-25,"blueSat":40,"shadowsTint":30})"}, {"dehaze", R"({"amount":70})"},
      {"lens-correction", R"({"distortion":30,"scale":105,"caRed":30,"caBlue":-30,"vignette":40,"defringePurple":60,"defringeGreen":40})"},
      {"detail", R"({"amount":100,"radius":1.5,"detail":50,"masking":40})"}, {"texture", R"({"amount":70})"},
      {"parametric-curve", R"({"shadows":50,"darks":-30,"lights":40,"highlights":-50})"},
      {"local", R"({"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.3,"ry":0.2,"feather":40},{"type":"luminance","min":0.1,"max":0.9,"feather":0.2,"mode":"intersect"}],
          "operations":[{"type":"exposure","parameters":{"ev":0.8}},{"type":"clarity","parameters":{"amount":50}},{"type":"dehaze","parameters":{"amount":40}}]})"},
  };
  return m;
}

EditDocument docOf(const std::string& type, const std::string& params) {
  EditDocument d;
  Operation o; o.id = type + "-1"; o.type = type; o.params = Json::parse(params).take();
  d.operations.push_back(std::move(o));
  return d;
}

struct Stats { double mean = 0, minV = 1e30, maxV = -1e30; long long nonFinite = 0, outOfGamut = 0; };

Stats statsOf(const Image& img) {
  Stats s;
  double sum = 0; long long n = 0;
  for (int y = 0; y < img.height(); ++y) {
    const float* p = img.row<float>(y);
    for (int x = 0; x < img.width(); ++x, p += 4) {
      for (int c = 0; c < 4; ++c) if (!std::isfinite(p[c])) ++s.nonFinite;
      if (p[0] < -1e-4f || p[1] < -1e-4f || p[2] < -1e-4f) ++s.outOfGamut;
      for (int c = 0; c < 3; ++c) { s.minV = std::min<double>(s.minV, p[c]); s.maxV = std::max<double>(s.maxV, p[c]); }
      sum += linearToSrgb(kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2]);
      ++n;
    }
  }
  s.mean = n ? sum / n : 0;
  return s;
}

int maxDiff8(const Image& a, const Image& b) {
  if (a.width() != b.width() || a.height() != b.height()) return 999;
  int m = 0;
  for (int y = 0; y < a.height(); ++y) for (int i = 0; i < a.width() * 4; ++i) m = std::max(m, std::abs(int(a.row<uint8_t>(y)[i]) - int(b.row<uint8_t>(y)[i])));
  return m;
}

double psnr(const Image& a, const Image& b) {
  double se = 0; long long n = 0;
  for (int y = 0; y < a.height(); ++y) for (int x = 0; x < a.width(); ++x) for (int c = 0; c < 3; ++c) {
    const double d = double(a.row<uint8_t>(y)[x * 4 + c]) - b.row<uint8_t>(y)[x * 4 + c]; se += d * d; ++n;
  }
  return se == 0 ? 99.0 : 10 * std::log10(255.0 * 255.0 / (se / n));
}

// ---------------------------------------------------------------------------------------------------------------------

void checkOperations(const SourcePtr& src, int W, int H, const std::string& label) {
  Renderer r(0);
  const size_t liveBefore = Image::liveBytes();
  std::set<std::string> untested;
  for (const auto& [type, def] : OperationRegistry::builtin().all()) {
    if (def.sourceOp) continue;
    auto it = strongParams().find(type);
    if (it == strongParams().end()) { untested.insert(type); continue; }
    EditDocument doc = docOf(type, it->second);
    RenderOptions ro; ro.useCache = false;
    const double t0 = nowMs();
    auto whole = r.render(src, doc, ro);
    const double ms = nowMs() - t0;
    if (!whole) { problem(label + " " + type + ": render failed: " + whole.error().message); continue; }
    const Image& out = *whole.value().image;
    const Stats st = statsOf(out);
    if (st.nonFinite) problem(label + " " + type + ": " + std::to_string(st.nonFinite) + " NaN/Inf values");
    if (st.outOfGamut > static_cast<long long>(out.width()) * out.height() / 50) problem(label + " " + type + ": many negative values (" + std::to_string(st.outOfGamut) + ")");
    if (st.maxV > 1e3) problem(label + " " + type + ": runaway values (max " + std::to_string(st.maxV) + ")");
    if (!whole.value().warnings.empty()) problem(label + " " + type + ": warning: " + whole.value().warnings[0]);
    const bool resizes = type == "crop" || type == "expand" || type == "orientation";
    if (!resizes && (out.width() != W || out.height() != H) && type != "perspective") problem(label + " " + type + ": output size changed to " + std::to_string(out.width()) + "x" + std::to_string(out.height()));
    std::printf("    %-18s %7.0f ms  mean luma %.3f%s\n", type.c_str(), ms, st.mean, def.tileable ? "" : "  (whole-image)");
    // Geometry that is meant to keep the picture where it is must not zoom into a corner or fill with black.
    if (type == "perspective" || type == "straighten" || type == "lens-correction") {
      RenderOptions ro2; ro2.useCache = false;
      const RenderResult baseRender = r.render(src, EditDocument{}, ro2).take();   // keep the result alive while its image is read
      const Stats base = statsOf(*baseRender.image);
      if (std::fabs(st.mean - base.mean) > 0.08) problem(label + " " + type + ": average brightness moved from " + std::to_string(base.mean) + " to " + std::to_string(st.mean) + " (zoomed into a corner? filled with black?)");
      long long black = 0;
      for (int y = 0; y < out.height(); ++y) for (int x = 0; x < out.width(); ++x) { const float* p = out.row<float>(y) + x * 4; if (p[0] + p[1] + p[2] < 0.003f) ++black; }
      long long blackBase = 0;
      { const Image& bi = *baseRender.image; for (int y = 0; y < bi.height(); ++y) for (int x = 0; x < bi.width(); ++x) { const float* p = bi.row<float>(y) + x * 4; if (p[0] + p[1] + p[2] < 0.003f) ++blackBase; } }
      if (black > blackBase + static_cast<long long>(out.width()) * out.height() / 100) problem(label + " " + type + ": introduced " + std::to_string(100.0 * (black - blackBase) / (double(out.width()) * out.height())) + "% black pixels");
    }

    // Tileable operations: 2D tiled export must equal the whole render (8-bit).
    if (def.tileable) {
      auto ref = toRgba8(out);
      Rgba8ImageSink sink; ExportOptions eo; eo.tileRows = 97; eo.tileCols = 211;
      auto st2 = r.exportTiled(src, doc, sink, eo);
      if (!st2) { problem(label + " " + type + ": tiled export failed: " + st2.error().message); continue; }
      const int d = maxDiff8(*ref.value(), *sink.image());
      if (d > 1) problem(label + " " + type + ": tiled export differs from the whole render by " + std::to_string(d) + " levels");
    }
  }
  if (!untested.empty()) { std::printf("    (no strong settings for:"); for (auto& t : untested) std::printf(" %s", t.c_str()); std::printf(")\n"); }
  if (Image::liveBytes() != liveBefore) problem(label + ": " + std::to_string(Image::liveBytes() - liveBefore) + " bytes of images leaked after the operations");
}

double clippedFraction(const Image& img) {   // pixels with any channel at or above 1.0 in linear light
  long long c = 0;
  for (int y = 0; y < img.height(); ++y) for (int x = 0; x < img.width(); ++x) { const float* p = img.row<float>(y) + x * 4; if (std::max({p[0], p[1], p[2]}) >= 0.995f) ++c; }
  return double(c) / (double(img.width()) * img.height());
}

void checkLooksAndAuto(const SourcePtr& src, const Image* rasterForAuto, const std::string& label) {
  Renderer r(0);
  for (const Preset& look : builtinLooks())
    for (float amount : {0.4f, 1.0f}) {
      auto doc = applyPreset(EditDocument{}, look, amount);
      if (!doc) { problem(label + " look '" + look.name + "': " + doc.error().message); continue; }
      RenderOptions ro; ro.useCache = false;
      auto out = r.render(src, doc.value(), ro);
      if (!out) { problem(label + " look '" + look.name + "' @" + std::to_string(amount) + ": " + out.error().message); continue; }
      const Stats st = statsOf(*out.value().image);
      if (st.nonFinite) problem(label + " look '" + look.name + "': NaN/Inf");
      if (st.mean < 0.02 || st.mean > 0.98) problem(label + " look '" + look.name + "' @" + std::to_string(amount) + ": degenerate result (mean luma " + std::to_string(st.mean) + ")");
    }
  if (rasterForAuto) {
    auto preset = suggestAutoEnhance(*rasterForAuto);
    if (!preset) { problem(label + " auto: " + preset.error().message); return; }
    std::printf("    auto proposes:");
    for (const Operation& o : preset.value().operations) std::printf(" %s%s", o.type.c_str(), o.params.dump().c_str());
    std::printf("\n");
    auto doc = applyPreset(EditDocument{}, preset.value());
    RenderOptions ro; ro.useCache = false;
    auto out = r.render(src, doc.take(), ro);
    if (!out) { problem(label + " auto render: " + out.error().message); return; }
    const Stats before = statsOf(*r.render(src, EditDocument{}, ro).take().image), after = statsOf(*out.value().image);
    std::printf("    auto: median-ish mean luma %.3f -> %.3f\n", before.mean, after.mean);
    // Auto must not blow out highlights that were fine.
    const double clipBefore = clippedFraction(*r.render(src, EditDocument{}, ro).take().image), clipAfter = clippedFraction(*out.value().image);
    std::printf("    auto: clipped pixels %.2f%% -> %.2f%%\n", 100 * clipBefore, 100 * clipAfter);
    if (clipAfter > clipBefore + 0.03) problem(label + " auto: clips " + std::to_string(100 * (clipAfter - clipBefore)) + "% more of the picture to white");
    if (after.nonFinite) problem(label + " auto: NaN/Inf");
    if (std::fabs(after.mean - before.mean) > 0.35) problem(label + " auto: changed the average brightness drastically");
  }
}

void checkPreviewsRegionsExport(const SourcePtr& src, int W, int H, const std::string& label, const std::string& outDir) {
  Renderer r;
  // A realistic edit chain, including plane-based operations.
  EditDocument doc;
  auto add = [&](const char* t, const char* p) { Operation o; o.id = std::string(t) + "-" + std::to_string(doc.operations.size()); o.type = t; o.params = Json::parse(p).take(); doc.operations.push_back(o); };
  add("white-balance", R"({"temperature":5600,"tint":8})"); add("tone", R"({"contrast":25,"shadows":30,"highlights":-25})"); add("dehaze", R"({"amount":25})");
  add("clarity", R"({"amount":35})"); add("color-grading", R"({"shadowsHue":210,"shadowsSat":30,"highlightsHue":40,"highlightsSat":25})");
  add("detail", R"({"amount":50,"radius":1,"masking":20})"); add("vignette", R"({"amount":-25})");

  RenderOptions full; full.useCache = false;
  auto ref = r.render(src, doc, full);
  if (!ref) { problem(label + " chain: " + ref.error().message); return; }
  const Stats refStats = statsOf(*ref.value().image);

  // Previews at several sizes: same aspect, similar brightness.
  for (int dim : {256, 640, 1600}) {
    if (dim >= std::max(W, H)) continue;
    RenderOptions po; po.maxDimension = dim; po.useCache = false;
    auto pv = r.render(src, doc, po);
    if (!pv) { problem(label + " preview " + std::to_string(dim) + ": " + pv.error().message); continue; }
    const Image& p = *pv.value().image;
    if (std::max(p.width(), p.height()) != dim) problem(label + " preview " + std::to_string(dim) + ": long edge is " + std::to_string(std::max(p.width(), p.height())));
    if (std::fabs(double(p.width()) / p.height() - double(ref.value().image->width()) / ref.value().image->height()) > 0.02) problem(label + " preview " + std::to_string(dim) + ": aspect ratio drifted");
    const double dm = std::fabs(statsOf(p).mean - refStats.mean);
    if (dm > 0.02) problem(label + " preview " + std::to_string(dim) + ": brightness differs from full render by " + std::to_string(dm));
  }

  // Region renders equal the same window of the full render.
  const int OW = ref.value().image->width(), OH = ref.value().image->height();
  SourcePtr s = src;
  const Rect windows[] = {{0, 0, std::min(200, OW), std::min(150, OH)}, {OW / 3, OH / 4, std::min(260, OW / 2), std::min(180, OH / 2)}, {std::max(0, OW - 120), std::max(0, OH - 90), 120, 90}};
  for (const Rect& w : windows) {
    auto reg = r.renderRegion(s, doc, w);
    if (!reg) { problem(label + " region: " + reg.error().message); continue; }
    double worst = 0;
    for (int y = 0; y < reg.value()->height(); ++y) for (int x = 0; x < reg.value()->width() * 4; ++x)
      worst = std::max(worst, double(std::fabs(reg.value()->row<float>(y)[x] - ref.value().image->row<float>(w.y + y)[w.x * 4 + x])));
    if (worst > 3e-3) problem(label + " region (" + std::to_string(w.x) + "," + std::to_string(w.y) + "): differs from the full render by " + std::to_string(worst));
  }

  // Exports: PNG must round-trip, JPEG must be close, tiled in a small memory budget.
  auto refPx = toRgba8(*ref.value().image).take();
  for (ImageFormat fmt : {ImageFormat::Png, ImageFormat::Jpeg}) {
    const std::string path = outDir + "/export_" + label + (fmt == ImageFormat::Png ? ".png" : ".jpg");
    auto sink = createFileSink(path, fmt, 92).take();
    ExportOptions eo; eo.memoryBudgetBytes = 24u << 20;
    const double t0 = nowMs();
    auto st = r.exportTiled(src, doc, *sink, eo);
    if (!st) { problem(label + " export " + path + ": " + st.error().message); continue; }
    auto bytes = readFile(path);
    auto back = decodeImage(bytes.data(), bytes.size());
    if (!back) { problem(label + " export did not decode: " + back.error().message); continue; }
    if (back.value()->width() != OW || back.value()->height() != OH) { problem(label + " export size wrong"); continue; }
    if (fmt == ImageFormat::Png) {
      const int d = maxDiff8(*refPx, *back.value());
      if (d > 1) problem(label + " PNG export differs from the render by " + std::to_string(d));
    } else {
      const double p = psnr(*refPx, *back.value());
      if (p < 33) problem(label + " JPEG export PSNR only " + std::to_string(p));
    }
    std::printf("    export %s: %zu KB, %d tiles of %dx%d, %.0f ms, planes %d, est %zu MB\n", fmt == ImageFormat::Png ? "png" : "jpg", bytes.size() / 1024,
                st.value().tiles, st.value().tileCols, st.value().tileRows, nowMs() - t0, st.value().planePasses, st.value().estimatedPeakBytes >> 20);
  }

  // Exposure round trip: +1 EV then -1 EV should give back the picture away from clipping.
  EditDocument up = docOf("exposure", R"({"ev":1})");
  Operation down; down.id = "d"; down.type = "exposure"; down.params = Json::parse(R"({"ev":-1})").take();
  up.operations.push_back(down);
  auto round = r.render(src, up, full), orig = r.render(src, EditDocument{}, full);
  if (round && orig) {
    double worst = 0;
    for (int y = 0; y < orig.value().image->height(); y += 7) for (int x = 0; x < orig.value().image->width() * 4; x += 5)
      worst = std::max(worst, double(std::fabs(round.value().image->row<float>(y)[x] - orig.value().image->row<float>(y)[x])));
    if (worst > 1e-4) problem(label + " exposure +1/-1 is not an identity (diff " + std::to_string(worst) + ")");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

// Odd shapes that real files do have (a 1-pixel icon, a banner strip, a panorama slice): every operation, in whole-image and
// tiled form, must either work or return an error: never crash, never produce NaN, never change the size unexpectedly.
void checkDegenerateSizes() {
  g_file = "(degenerate sizes)";
  std::printf("\n== degenerate sizes\n");
  const std::pair<int, int> sizes[] = {{1, 1}, {2, 2}, {3, 1}, {1, 3}, {5, 5}, {16, 1}, {1, 64}, {7, 13}, {255, 3}, {3, 255}, {33, 17}};
  Renderer r(0);
  int runs = 0;
  for (auto [w, h] : sizes) {
    auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB).take();
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { uint8_t* p = img->row<uint8_t>(y) + x * 4; p[0] = uint8_t(x * 37 + y * 11); p[1] = uint8_t(x * 5 + y * 71); p[2] = uint8_t(200 - x * 3); p[3] = 255; }
    for (const auto& [type, def] : OperationRegistry::builtin().all()) {
      if (def.sourceOp) continue;
      auto it = strongParams().find(type);
      if (it == strongParams().end()) continue;
      EditDocument doc = docOf(type, it->second);
      RenderOptions ro; ro.useCache = false;
      auto out = r.render(ImagePtr(img), doc, ro);
      ++runs;
      const std::string where = type + " on " + std::to_string(w) + "x" + std::to_string(h);
      if (!out) { problem(where + ": " + out.error().message); continue; }
      if (statsOf(*out.value().image).nonFinite) problem(where + ": NaN/Inf");
      if (def.tileable) {
        Rgba8ImageSink sink; ExportOptions eo; eo.tileRows = 2; eo.tileCols = 3;
        auto st = r.exportTiled(ImagePtr(img), doc, sink, eo);
        if (!st) { problem(where + " (tiled): " + st.error().message); continue; }
        auto ref = toRgba8(*out.value().image).take();
        if (maxDiff8(*ref, *sink.image()) > 1) problem(where + ": tiled export differs from the whole render");
      }
    }
    // Presets and auto adjust on the same shapes.
    for (const Preset& look : builtinLooks()) {
      auto d = applyPreset(EditDocument{}, look, 1.0f);
      RenderOptions ro; ro.useCache = false;
      if (d && !r.render(ImagePtr(img), d.value(), ro)) problem("look '" + look.name + "' fails on " + std::to_string(w) + "x" + std::to_string(h));
    }
    auto wk = toWorking(*img).take();
    auto pre = suggestAutoEnhance(*wk);
    if (!pre) problem("auto adjust fails on " + std::to_string(w) + "x" + std::to_string(h) + ": " + pre.error().message);
    auto hz = detectHorizon(*wk);
    if (!hz) problem("horizon detection fails on " + std::to_string(w) + "x" + std::to_string(h) + ": " + hz.error().message);
  }
  std::printf("  %d operation runs on %zu odd sizes\n", runs, sizeof sizes / sizeof sizes[0]);
}

void checkRaster(const fs::path& path, const std::string& outDir) {
  g_file = path.filename().string();
  std::printf("\n== %s\n", g_file.c_str());
  auto bytes = readFile(path);
  const double t0 = nowMs();
  auto img = decodeImage(bytes.data(), bytes.size());
  if (!img) { problem("decode failed: " + img.error().message); return; }
  std::printf("  %dx%d decoded in %.0f ms, orientation %d, colour space %d, exif %s\n", img.value()->width(), img.value()->height(), nowMs() - t0,
              img.value()->orientation(), int(img.value()->colorSpace()), img.value()->exif() ? "yes" : "no");
  ImagePtr image = img.take();
  SourcePtr src = makeImageSource(image);
  auto working = toWorking(*image);
  Renderer probe;
  RenderOptions po; po.useCache = false;
  const int W = probe.render(src, EditDocument{}, po).take().image->width(), H = probe.render(src, EditDocument{}, po).take().image->height();
  const std::string label = path.stem().string();
  checkOperations(src, W, H, label);
  checkLooksAndAuto(src, working.value().get(), label);
  checkPreviewsRegionsExport(src, W, H, label, outDir);
}

#ifdef LIGHTSPOT_HAVE_LIBRAW
// Our development at the camera's own white balance against LibRaw's complete pipeline (camera WB, sRGB, linear output,
// no auto brightness) on the same file: the chromaticity of the average colour and of the shadows / highlights must agree.
void compareWithLibRaw(const fs::path& path, const Image& ours) {
  LibRaw lr;
  lr.imgdata.params.use_camera_wb = 1;
  lr.imgdata.params.output_color = 1;       // sRGB primaries
  lr.imgdata.params.output_bps = 16;
  lr.imgdata.params.gamm[0] = lr.imgdata.params.gamm[1] = 1.0;   // linear
  lr.imgdata.params.no_auto_bright = 1;
  lr.imgdata.params.half_size = 1;
  lr.imgdata.params.user_flip = 0;
  if (lr.open_file(path.string().c_str()) != LIBRAW_SUCCESS || lr.unpack() != LIBRAW_SUCCESS || lr.dcraw_process() != LIBRAW_SUCCESS) { std::printf("  (LibRaw reference: could not process)\n"); return; }
  int err = 0;
  libraw_processed_image_t* im = lr.dcraw_make_mem_image(&err);
  if (!im) return;
  double ref[3] = {0, 0, 0}, mine[3] = {0, 0, 0};
  double refSh[3] = {0, 0, 0}, mineSh[3] = {0, 0, 0}, refHi[3] = {0, 0, 0}, mineHi[3] = {0, 0, 0};
  long long nRef = 0, nSh = 0, nHi = 0;
  const uint16_t* d = reinterpret_cast<const uint16_t*>(im->data);
  for (int y = 0; y < im->height; y += 3) for (int x = 0; x < im->width; x += 3) {
    const uint16_t* p = d + (static_cast<size_t>(y) * im->width + x) * 3;
    const double v[3] = {p[0] / 65535.0, p[1] / 65535.0, p[2] / 65535.0};
    for (int c = 0; c < 3; ++c) ref[c] += v[c];
    ++nRef;
    const double L = 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
    if (L < 0.04) { for (int c = 0; c < 3; ++c) refSh[c] += v[c]; ++nSh; }
    if (L > 0.30 && L < 0.8) { for (int c = 0; c < 3; ++c) refHi[c] += v[c]; ++nHi; }
  }
  long long mSh = 0, mHi = 0, nMine = 0;
  for (int y = 0; y < ours.height(); y += 3) for (int x = 0; x < ours.width(); x += 3) {
    const float* p = ours.row<float>(y) + x * 4;
    for (int c = 0; c < 3; ++c) mine[c] += p[c];
    ++nMine;
    const double L = 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
    if (L < 0.04) { for (int c = 0; c < 3; ++c) mineSh[c] += p[c]; ++mSh; }
    if (L > 0.30 && L < 0.8) { for (int c = 0; c < 3; ++c) mineHi[c] += p[c]; ++mHi; }
  }
  LibRaw::dcraw_clear_mem(im);
  auto chroma = [](const double* a, long long n, double* rg, double* bg) { *rg = (a[0] / n) / (a[1] / n); *bg = (a[2] / n) / (a[1] / n); };
  double r1, b1, r2, b2;
  chroma(ref, nRef, &r1, &b1); chroma(mine, nMine, &r2, &b2);
  std::printf("  vs LibRaw (camera WB, sRGB): mean R/G %.3f vs %.3f, B/G %.3f vs %.3f; brightness (mean G) %.4f vs %.4f\n", r2, r1, b2, b1, mine[1] / nMine, ref[1] / nRef);
  if (std::fabs(r2 / r1 - 1) > 0.06 || std::fabs(b2 / b1 - 1) > 0.06) problem("average colour differs from LibRaw's pipeline by more than 6% (R/G " + std::to_string(r2 / r1) + ", B/G " + std::to_string(b2 / b1) + ")");
  if (nSh > 50 && mSh > 50) {
    chroma(refSh, nSh, &r1, &b1); chroma(mineSh, mSh, &r2, &b2);
    std::printf("  shadows: R/G %.3f vs %.3f, B/G %.3f vs %.3f\n", r2, r1, b2, b1);
    if (std::fabs(r2 / r1 - 1) > 0.15 || std::fabs(b2 / b1 - 1) > 0.15) problem("shadow colour differs from LibRaw's pipeline (R/G x" + std::to_string(r2 / r1) + ", B/G x" + std::to_string(b2 / b1) + ")");
  }
  if (nHi > 50 && mHi > 50) {
    chroma(refHi, nHi, &r1, &b1); chroma(mineHi, mHi, &r2, &b2);
    std::printf("  midtones: R/G %.3f vs %.3f, B/G %.3f vs %.3f\n", r2, r1, b2, b1);
    if (std::fabs(r2 / r1 - 1) > 0.08 || std::fabs(b2 / b1 - 1) > 0.08) problem("midtone colour differs from LibRaw's pipeline (R/G x" + std::to_string(r2 / r1) + ", B/G x" + std::to_string(b2 / b1) + ")");
  }
}
#endif

void checkRaw(const fs::path& path, const std::string& outDir) {
  g_file = path.filename().string();
  std::printf("\n== RAW %s (%zu MB)\n", g_file.c_str(), fs::file_size(path) >> 20);
  double t0 = nowMs();
  auto raw = openRawFile(path.string());
  if (!raw) { std::printf("  cannot open: %s\n", raw.error().message.c_str()); problem("openRawFile failed: " + raw.error().message); return; }
  const RawInfo& info = raw.value()->info();
  std::printf("  opened in %.0f ms: %s %s %dx%d cfa=%s black=%.0f white=%.0f iso=%.0f asShot=%.0fK tint=%.0f libraw=%d orientation=%d\n", nowMs() - t0, info.make.c_str(),
              info.model.c_str(), info.width, info.height, info.cfa.c_str(), info.blackLevel, info.whiteLevel, info.iso, info.asShotTemperature, info.asShotTint,
              info.processedByLibRaw, info.orientation);
  for (const std::string& w : info.warnings) std::printf("  warning: %s\n", w.c_str());
  if (info.width <= 0 || info.height <= 0) problem("no image size");
  if (!(info.whiteLevel > info.blackLevel)) problem("white level is not above black level");
  if (!info.processedByLibRaw && (info.asShotTemperature < 2000 || info.asShotTemperature > 15000)) problem("implausible as-shot temperature");
  SourcePtr src = raw.value();
  Renderer r(0);
  RenderOptions po; po.useCache = false; po.maxDimension = 1280;
  t0 = nowMs();
  auto pv = r.render(src, EditDocument{}, po);
  if (!pv) { problem("preview render: " + pv.error().message); return; }
  const Stats st = statsOf(*pv.value().image);
  std::printf("  1280 px preview in %.0f ms, mean luma %.3f (%dx%d)\n", nowMs() - t0, st.mean, pv.value().image->width(), pv.value().image->height());
  if (st.nonFinite) problem("preview has NaN/Inf");
  if (st.mean < 0.08 || st.mean > 0.85) problem("preview exposure implausible (mean luma " + std::to_string(st.mean) + ")");
  // Save a preview for a human to look at.
  {
    auto sink = createFileSink(outDir + "/raw_" + path.stem().string() + ".jpg", ImageFormat::Jpeg, 90).take();
    Rgba8ImageSink mem;
    (void)mem;
    auto px = toRgba8(*pv.value().image).take();
    sink->begin(px->width(), px->height(), ColorSpace::SRGB);
    sink->rows(0, px->height(), px->data(), px->strideBytes());
    sink->finish();
  }
#ifdef LIGHTSPOT_HAVE_LIBRAW
  compareWithLibRaw(path, *pv.value().image);
#endif
  // Develop controls: temperature warms/cools, exposure brightens, monotonically.
  auto meanWith = [&](const char* params) {
    EditDocument d = docOf("raw-develop", params);
    auto o = r.render(src, d, po);
    return o ? statsOf(*o.value().image).mean : -1.0;
  };
  const double e0 = meanWith(R"({"exposure":0})"), e1 = meanWith(R"({"exposure":1})"), em = meanWith(R"({"exposure":-1})");
  std::printf("  develop exposure -1/0/+1: mean luma %.3f / %.3f / %.3f\n", em, e0, e1);
  if (!info.processedByLibRaw && !(em < e0 && e0 < e1)) problem("develop exposure is not monotonic");
  if (!info.processedByLibRaw) {
    auto rb = [&](const char* params) { auto o = r.render(src, docOf("raw-develop", params), po); if (!o) return 0.0; const Image& im = *o.value().image; double rr = 0, bb = 0; for (int y = 0; y < im.height(); y += 4) for (int x = 0; x < im.width(); x += 4) { rr += im.row<float>(y)[x * 4]; bb += im.row<float>(y)[x * 4 + 2]; } return std::log2(rr / bb); };
    const double cool = rb(R"({"whiteBalance":"custom","temperature":3500,"tint":0})"), warm = rb(R"({"whiteBalance":"custom","temperature":9000,"tint":0})");
    std::printf("  develop temperature 3500K vs 9000K: log2(R/B) %.2f vs %.2f\n", cool, warm);
    if (!(cool < warm)) problem("develop temperature moves the wrong way");
  }
  // Full resolution: whole render vs memory-bounded tiled export of the same edit.
  EditDocument doc;
  auto add = [&](const char* t, const char* p) { Operation o; o.id = std::string(t) + "-" + std::to_string(doc.operations.size()); o.type = t; o.params = Json::parse(p).take(); doc.operations.push_back(o); };
  add("tone", R"({"contrast":20,"shadows":25})"); add("clarity", R"({"amount":30})"); add("sharpen", R"({"amount":50})");
  t0 = nowMs();
  RenderOptions fo; fo.useCache = false;
  auto whole = r.render(src, doc, fo);
  if (!whole) { problem("full-resolution render: " + whole.error().message); return; }
  std::printf("  full-resolution render %dx%d in %.0f ms\n", whole.value().image->width(), whole.value().image->height(), nowMs() - t0);
  auto refPx = toRgba8(*whole.value().image).take();
  Rgba8ImageSink sink; ExportOptions eo; eo.memoryBudgetBytes = 96u << 20;
  Image::resetPeakLiveBytes();
  const size_t base = Image::liveBytes();
  t0 = nowMs();
  auto st2 = r.exportTiled(src, doc, sink, eo);
  if (!st2) { problem("tiled export: " + st2.error().message); return; }
  std::printf("  tiled export in %.0f ms: %d tiles %dx%d, %d plane pass(es), estimated peak %zu MB\n", nowMs() - t0, st2.value().tiles, st2.value().tileCols,
              st2.value().tileRows, st2.value().planePasses, st2.value().estimatedPeakBytes >> 20);
  (void)base;
  const int d = maxDiff8(*refPx, *sink.image());
  if (d > 1) problem("tiled RAW export differs from the whole render by " + std::to_string(d) + " levels");
  // Region render of a RAW at 100%.
  const Rect win{whole.value().image->width() / 3, whole.value().image->height() / 3, 300, 200};
  auto reg = r.renderRegion(src, doc, win);
  if (!reg) problem("RAW region render: " + reg.error().message);
  else {
    double worst = 0;
    for (int y = 0; y < reg.value()->height(); ++y) for (int x = 0; x < reg.value()->width() * 4; ++x)
      worst = std::max(worst, double(std::fabs(reg.value()->row<float>(y)[x] - whole.value().image->row<float>(win.y + y)[win.x * 4 + x])));
    if (worst > 3e-3) problem("RAW region differs from the full render by " + std::to_string(worst));
  }
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);   // a crash must not swallow the report so far
  if (argc < 2) { std::printf("usage: lightspot_real_check <dir-or-files...>\n"); return 2; }
  std::vector<fs::path> files;
  for (int i = 1; i < argc; ++i) {
    fs::path p = argv[i];
    if (fs::is_directory(p)) { for (auto& e : fs::directory_iterator(p)) files.push_back(e.path()); } else files.push_back(p);
  }
  std::sort(files.begin(), files.end());
  const std::string outDir = (fs::temp_directory_path() / "lightspot_real_out").string();
  fs::create_directories(outDir);
  for (const fs::path& f : files) {
    std::string ext = f.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(c));
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg") checkRaster(f, outDir);
    else if (ext == ".dng" || ext == ".rw2" || ext == ".gpr" || ext == ".cr2" || ext == ".nef" || ext == ".arw") checkRaw(f, outDir);
  }
  if (argc > 1 && std::string(argv[1]) != "--no-degenerate") checkDegenerateSizes();
  std::printf("\n%d problem(s)\n", g_problems);
  return g_problems == 0 ? 0 : 1;
}
