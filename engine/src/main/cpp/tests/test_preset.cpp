#include "graph/history.h"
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

TEST(preset_strength_keeps_hue_angles_and_interpolates_amounts) {
  // Half of "teal" must be a weaker teal, not yellow-green: the hue is a direction, only the saturation is an amount.
  auto preset = Preset::parse(R"({"name":"t","operations":[{"type":"color-grading","parameters":{"shadowsHue":200,"shadowsSat":60,"highlightsHue":35,"highlightsSat":40,"blending":80}},
                                {"type":"grain","parameters":{"amount":40,"seed":17}}]})").take();
  for (float a : {1.0f, 0.5f, 0.25f}) {
    auto d = applyPreset(EditDocument{}, preset, a).take();
    EXPECT_EQ(d.operations[0].params["shadowsHue"].number(), 200.0);
    EXPECT_EQ(d.operations[0].params["highlightsHue"].number(), 35.0);
    EXPECT_NEAR(d.operations[0].params["shadowsSat"].number(), 60.0 * a, 1e-9);
    EXPECT_EQ(d.operations[1].params["seed"].number(), 17.0);                     // a seed is not an amount either
    EXPECT_NEAR(d.operations[1].params["amount"].number(), 40.0 * a, 1e-9);
  }
  // blending (50 by default) moves between its default and the preset value like any amount.
  EXPECT_NEAR(applyPreset(EditDocument{}, preset, 0.5f).take().operations[0].params["blending"].number(), 50 + 30 * 0.5, 1e-9);
  // Brand, description and the monochrome flag survive a JSON round trip.
  auto meta = Preset::parse(R"({"name":"X","brand":"Acme","description":"inspired by","monochrome":true,"operations":[]})").take();
  EXPECT_EQ(meta.brand, std::string("Acme"));
  EXPECT(meta.monochrome);
  auto back = Preset::fromJson(meta.toJson()).take();
  EXPECT_EQ(back.description, std::string("inspired by"));
  EXPECT(back.monochrome);
}

TEST(edit_history_undoes_redoes_and_coalesces_slider_drags) {
  EditDocument a;
  EditHistory h(a);
  auto withEv = [](double ev) { EditDocument d; Operation o; o.id = "exposure-1"; o.type = "exposure"; o.params = Json::object(); o.params.set("ev", ev); d.operations.push_back(o); return d; };
  EXPECT(!h.canUndo());
  for (double ev : {0.1, 0.2, 0.3, 0.4}) h.commit(withEv(ev), "exposure-1");   // one drag
  EXPECT_EQ(h.size(), size_t(2));                                               // initial + one step
  h.commit(withEv(1.0));                                                        // a separate edit
  EXPECT_EQ(h.size(), size_t(3));
  EXPECT(h.undo()); EXPECT_NEAR(h.current().operations[0].params["ev"].number(), 0.4, 1e-9);
  EXPECT(h.undo()); EXPECT(h.current().operations.empty());
  EXPECT(!h.undo());
  EXPECT(h.redo()); EXPECT(h.redo()); EXPECT(!h.redo());
  EXPECT_NEAR(h.current().operations[0].params["ev"].number(), 1.0, 1e-9);
  h.undo();
  h.commit(withEv(2.0));                                                        // a new edit after undo drops the redo branch
  EXPECT(!h.canRedo());
}
