// The surface the JNI layer drives: renderer, sources, encode/decode, presets, catalogue, build info.
#include <cstring>
#include <set>

#include "base/cancel.h"
#include "base/json.h"
#include "color/color.h"
#include "color/histogram.h"
#include "graph/catalogue.h"
#include "graph/edit_document.h"
#include "graph/looks.h"
#include "graph/renderer.h"
#include "image-io/image_io.h"
#include "platform/capabilities.h"
#include "raw/raw_decoder.h"
#include "test_util.h"

using namespace testutil;
using namespace lightspot;

static ImagePtr grey(int w, int h, uint8_t v) {
  auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) { uint8_t* p = img->row<uint8_t>(y) + x * 4; p[0] = p[1] = p[2] = v; p[3] = 255; }
  return img;
}

TEST(api_render_roundtrip) {
  Renderer r;
  const auto doc = EditDocument::parse(R"({"schemaVersion":1,"operations":[
      {"id":"e","type":"exposure","parameters":{"ev":1}},
      {"id":"x","type":"hologram","parameters":{}}]})").take();
  RenderOptions opt;
  opt.maxDimension = 20;
  auto res = r.render(makeImageSource(grey(40, 30, 128)), doc, opt);
  EXPECT(res.ok());
  const RenderResult& out = res.value();
  EXPECT_EQ(out.image->width(), 20);
  EXPECT_EQ(out.image->height(), 15);
  EXPECT_EQ(out.warnings.size(), size_t(1));
  EXPECT(out.warnings[0].find("hologram") != std::string::npos);

  auto px = toRgba8(*out.image).take();
  EXPECT_NEAR(px->row<uint8_t>(0)[0], 174, 2);  // sRGB 128 doubled in linear light (one stop)
  EXPECT_EQ(int(px->row<uint8_t>(0)[3]), 255);
  EXPECT_EQ(computeHistogram(*px).r[px->row<uint8_t>(0)[0]], 300u);
}

TEST(api_errors_are_values) {
  Renderer r(1 << 20);
  SourcePtr src = makeImageSource(grey(4, 4, 2));
  EXPECT(!EditDocument::parse("{not json").ok());
  EXPECT(EditDocument::parse("{not json").error().code == ErrorCode::ParseError);
  EXPECT(!EditDocument::parse(R"({"schemaVersion":1,"operations":[{"id":"a","type":"crop","parameters":5}]})").ok());
  EXPECT(!r.render(SourcePtr{}, EditDocument{}, {}).ok());
  uint8_t junk[4] = {'j', 'u', 'n', 'k'};
  EXPECT(decodeImage(junk, 4).error().code == ErrorCode::UnsupportedFormat);
  EXPECT(!Image::create(100000, 100000, PixelFormat::RGBA8, ColorSpace::SRGB).ok());
}

TEST(api_cancellation_and_encode_roundtrip) {
  Renderer r;
  SourcePtr src = makeImageSource(grey(16, 16, 20));
  EditDocument empty;
  RenderOptions opt;
  opt.cancel.cancel();
  auto cancelled = r.render(src, empty, opt);
  EXPECT(!cancelled.ok());
  EXPECT(cancelled.error().code == ErrorCode::Cancelled);

  opt = RenderOptions{};
  opt.useCache = false;
  auto res = r.render(src, empty, opt);
  EXPECT(res.ok());
  auto bytes = encodeImage(*toRgba8(*res.value().image).take(), ImageFormat::Ppm, 90);
  EXPECT(bytes.ok());
  auto back = decodeImage(bytes.value().data(), bytes.value().size());
  EXPECT(back.ok());
  EXPECT_EQ(back.value()->width(), 16);
}

TEST(api_build_info_reports_features) {
  auto j = Json::parse(buildInfoJson());
  EXPECT(j.ok());
  EXPECT_EQ(j.value()["raw"].boolean(), isRawDecoderAvailable());
  EXPECT_EQ(j.value()["png"].boolean(), isFormatSupported(ImageFormat::Png));
  EXPECT_EQ(j.value()["jpeg"].boolean(), isFormatSupported(ImageFormat::Jpeg));
  EXPECT_EQ(j.value()["opencv"].boolean(), hasOpenCV());
  EXPECT_EQ(j.value()["pointerBits"].number(), double(sizeof(void*) * 8));
  EXPECT(&buildInfoJson() == &buildInfoJson());  // computed once
}

TEST(api_looks_and_operations_catalogue) {
  auto arr = Json::parse(looksJson()).take();
  EXPECT(arr.items().size() >= 12);
  EXPECT_EQ(arr.items().size(), builtinLooks().size());

  auto cat = Json::parse(operationsJson()).take();
  bool hasGlow = false, healIsImageSpecific = false;
  for (const Json& o : cat.items()) {
    hasGlow = hasGlow || o["type"].string() == "glamour-glow";
    if (o["type"].string() == "heal") healIsImageSpecific = o["imageSpecific"].boolean() && !o["tileable"].boolean();
    EXPECT(o["defaults"].isObject());
  }
  EXPECT(hasGlow);
  EXPECT(healIsImageSpecific);

  // Every look merges at partial strength and renders on the real registry.
  Renderer r;
  SourcePtr src = makeImageSource(grey(16, 16, 90));
  for (const Preset& look : builtinLooks()) {
    auto doc = applyPreset(EditDocument{}, look, 0.6f);
    EXPECT(doc.ok());
    if (!doc) { std::printf("    look failed: %s: %s\n", look.name.c_str(), doc.error().message.c_str()); continue; }
    EXPECT(EditDocument::parse(doc.value().serialize()).ok());
    auto res = r.render(src, doc.value(), {});
    EXPECT(res.ok());
  }
  Preset bad = Preset::parse(R"({"operations":[{"type":"crop","parameters":{}}]})").take();
  EXPECT(!applyPreset(EditDocument{}, bad).ok());
}

TEST(operation_metadata_describes_every_parameter_truthfully) {
  auto cat = Json::parse(operationsJson()).take();
  std::set<std::string> categories;
  int params = 0, numbers = 0;
  for (const Json& op : cat.items()) {
    const std::string type = op["type"].string();
    EXPECT(!op["label"].string().empty());
    EXPECT(!op["category"].string().empty());
    categories.insert(op["category"].string());
    EXPECT(op["category"].string() != "Other");   // every operation has been given a place in the UI
    const OperationDef* def = OperationRegistry::builtin().find(type);
    auto defaults = def->normalize(Json::object()).take();
    EXPECT_EQ(op["params"].items().size(), defaults.members().size());   // every parameter is described, none invented
    for (const Json& pj : op["params"].items()) {
      ++params;
      const std::string key = pj["name"].string();
      EXPECT(!pj["label"].string().empty());
      EXPECT(pj["default"].dump() == defaults[key].dump());
      if (pj["kind"].string() == "number") {
        ++numbers;
        const double lo = pj["min"].number(), hi = pj["max"].number(), d = pj["default"].number();
        EXPECT(lo <= d && d <= hi);
        EXPECT(pj["step"].number() > 0);
        // The advertised range is exactly what the engine accepts: the ends survive normalization, beyond them is clamped.
        for (auto [probe, expected] : {std::pair<double, double>{lo, lo}, {hi, hi}, {lo - 1000, lo}, {hi + 1000, hi}}) {
          Json in = Json::object(); in.set(key, probe);
          auto n = def->normalize(in);
          EXPECT(n.ok());
          if (n) EXPECT_NEAR(n.value()[key].number(), expected, 1e-6);
        }
      } else if (pj["kind"].string() == "string") {
        // A choice list must be complete and honest: each choice survives, anything else falls back to the first.
        if (pj["choices"].isArray()) {
          EXPECT(!pj["choices"].items().empty());
          for (const Json& c : pj["choices"].items()) {
            Json in = Json::object(); in.set(key, c.string());
            auto n = def->normalize(in);
            EXPECT(n.ok());
            if (n) EXPECT_EQ(n.value()[key].string(), c.string());
          }
          Json bogus = Json::object(); bogus.set(key, std::string("definitely-not-a-choice"));
          auto b = def->normalize(bogus);   // rejected, or replaced by the first choice: never passed through
          EXPECT(!b.ok() || b.value()[key].string() == pj["choices"].items()[0].string());
        } else if (type != "lut" && type != "overlay") {
          std::printf("    %s.%s is a string with no choice list\n", type.c_str(), key.c_str());
          EXPECT(false);
        }
      }
    }
  }
  EXPECT(categories.size() >= 7);
  std::printf("    %d parameters (%d numeric) across %zu operations\n", params, numbers, cat.items().size());
  EXPECT(params > 150 && numbers > 130);
  // A couple of known facts, to catch a probe that went wrong.
  for (const Json& op : cat.items()) {
    if (op["type"].string() == "exposure") { const Json& p = op["params"].items()[0]; EXPECT_EQ(p["min"].number(), -5.0); EXPECT_EQ(p["max"].number(), 5.0); EXPECT_EQ(p["label"].string(), std::string("Exposure (EV)")); }
    if (op["type"].string() == "black-white") { bool sawFilter = false; for (const Json& p : op["params"].items()) if (p["name"].string() == "filter") sawFilter = p["choices"].items().size() == 6; EXPECT(sawFilter); }
  }
}
