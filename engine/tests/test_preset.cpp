#include "graph/preset.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static const char* kPreset = R"({
  "name": "Warm Film",
  "operations": [
    {"type": "exposure", "parameters": {"ev": 1.0}},
    {"type": "tone", "parameters": {"contrast": 40, "shadows": 20}},
    {"type": "curve", "parameters": {"master": [[0,0],[0.5,0.7],[1,1]]}},
    {"type": "vignette", "parameters": {"amount": -50}}
  ]})";

TEST(preset_applies_replaces_and_appends) {
  auto preset = Preset::parse(kPreset);
  EXPECT(preset.ok());
  EXPECT_EQ(preset.value().name, std::string("Warm Film"));

  EditDocument doc;
  Operation own; own.id = "my-exposure"; own.type = "exposure"; own.params.set("ev", -2.0);
  doc.operations.push_back(own);
  auto out = applyPreset(doc, preset.value()).take();
  EXPECT_EQ(out.operations.size(), size_t(4));
  EXPECT_EQ(out.operations[0].id, std::string("my-exposure"));   // replaced in place, id kept
  EXPECT_EQ(out.operations[0].params["ev"].number(), 1.0);
  EXPECT_EQ(out.operations[1].id, std::string("tone-1"));
  EXPECT_EQ(doc.operations[0].params["ev"].number(), -2.0);       // input document untouched

  // Applying twice does not duplicate anything.
  auto twice = applyPreset(out, preset.value()).take();
  EXPECT_EQ(twice.operations.size(), size_t(4));
  EXPECT_EQ(twice.serialize(), out.serialize());
}

TEST(preset_amount_interpolates_towards_neutral) {
  auto preset = Preset::parse(kPreset).take();
  auto half = applyPreset(EditDocument{}, preset, 0.5f).take();
  EXPECT_NEAR(half.operations[0].params["ev"].number(), 0.5, 1e-9);
  EXPECT_NEAR(half.operations[1].params["contrast"].number(), 20, 1e-9);
  EXPECT_NEAR(half.operations[3].params["amount"].number(), -25, 1e-9);
  EXPECT_NEAR(half.operations[3].params["midpoint"].number(), 50, 1e-9);   // neutral default stays put
  // Curve point (0.5, 0.7) slides half-way to the identity line (0.5, 0.6).
  EXPECT_NEAR(half.operations[2].params["master"].items()[1].items()[1].number(), 0.6, 1e-6);

  auto zero = applyPreset(EditDocument{}, preset, 0.0f).take();
  Renderer r;
  auto src = ImagePtr(makeRgba8(16, 16));
  auto a = r.render(src, zero).take();
  EXPECT_EQ(a.operationsExecuted, 0);   // everything is a no-op at zero strength
  EXPECT_EQ(applyPreset(EditDocument{}, preset, 5.0f).take().operations[0].params["ev"].number(), 1.0);  // clamped to 1
}

TEST(preset_rejects_image_specific_and_unknown_operations) {
  for (const char* t : {"crop", "orientation", "straighten", "local", "teleport"}) {
    Preset p; Operation o; o.type = t; p.operations.push_back(o);
    EXPECT(!applyPreset(EditDocument{}, p).ok());
  }
  EXPECT(!Preset::parse("[1]").ok());
  EXPECT(!Preset::parse(R"({"operations":[{"parameters":{}}]})").ok());
  EXPECT(!Preset::parse(R"({"operations":[{"type":"exposure","parameters":3}]})").ok());
}

TEST(preset_json_roundtrip_and_render) {
  auto preset = Preset::parse(kPreset).take();
  auto again = Preset::fromJson(preset.toJson()).take();
  EXPECT_EQ(again.toJson().dump(), preset.toJson().dump());

  auto doc = applyPreset(EditDocument{}, preset).take();
  Renderer r;
  auto out = r.render(ImagePtr(makeRgba8(32, 32)), doc);
  EXPECT(out.ok());
  EXPECT_EQ(out.value().operationsExecuted, 4);
}
