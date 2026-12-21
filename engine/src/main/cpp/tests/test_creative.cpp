#include <cmath>

#include "filters/creative.h"
#include "graph/preset.h"
#include "graph/registry.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

namespace {

ImagePtr scene(int w, int h) {
  return makeWorking(w, h, [&](int x, int y, float* p) {
    const float block = (((x / 23) + (y / 19)) & 1) ? 0.55f : 0.18f;
    p[0] = std::clamp(block + 0.3f * x / w, 0.0f, 1.0f);
    p[1] = std::clamp(0.1f + 0.5f * y / h + 0.1f * block, 0.0f, 1.0f);
    p[2] = std::clamp(0.7f - 0.5f * x / w, 0.0f, 1.0f);
  });
}

double meanAbsDiff(const Image& a, const Image& b) {
  double s = 0;
  for (int y = 0; y < a.height(); ++y)
    for (int x = 0; x < a.width() * 4; ++x) s += std::fabs(a.row<float>(y)[x] - b.row<float>(y)[x]);
  return s / (double(a.width()) * a.height() * 4);
}

bool allFinite(const Image& a) {
  for (int y = 0; y < a.height(); ++y)
    for (int x = 0; x < a.width() * 4; ++x)
      if (!std::isfinite(a.row<float>(y)[x])) return false;
  return true;
}

Json J(const char* t) { return Json::parse(t).take(); }

// Applies a registry operation with strong parameters.
ImagePtr run(const char* type, const char* params, const ImagePtr& in) {
  const OperationDef* d = OperationRegistry::builtin().find(type);
  EXPECT(d != nullptr);
  if (!d) return in;
  auto n = d->normalize(J(params));
  EXPECT(n.ok());
  auto r = d->apply(in, n.value(), Frame{});
  EXPECT(r.ok());
  return r.ok() ? r.value() : in;
}

}  // namespace

TEST(creative_ops_are_registered_and_change_the_image) {
  ImagePtr src = scene(160, 120);
  struct C { const char* type; const char* params; };
  const C cases[] = {
      {"brightness", R"({"amount":60})"}, {"ambiance", R"({"amount":70})"}, {"structure", R"({"amount":80})"},
      {"black-white", R"({"filter":"red","contrast":30})"}, {"noir", R"({"strength":80,"wash":30})"},
      {"glamour-glow", R"({"glow":80,"warmth":20})"}, {"tonal-contrast", R"({"high":60,"mid":40,"low":60})"},
      {"hdr-scape", R"({"strength":80,"shadows":50})"}, {"drama", R"({"amount":80})"},
      {"lens-blur", R"({"strength":80,"rx":0.1,"ry":0.1})"}, {"grunge", R"({"texture":80})"},
      {"grainy-film", R"({"grain":60,"fade":40})"}, {"vintage", R"({"fade":50,"warmth":50,"vignette":50})"},
      {"retrolux", R"({"leak":80,"scratches":60,"grain":30})"}, {"frame", R"({"style":"double","width":8})"},
      {"perspective", R"({"vertical":40,"horizontal":-20,"rotate":3})"},
      {"heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.05}]})"},
  };
  for (const C& c : cases) {
    ImagePtr out = run(c.type, c.params, src);
    if (!out) continue;
    EXPECT_EQ(out->width(), src->width());
    EXPECT_EQ(out->height(), src->height());
    EXPECT(allFinite(*out));
    const double diff = meanAbsDiff(*src, *out);
    if (diff < 1e-4) std::printf("    %s did not change the image\n", c.type);
    EXPECT(diff > 1e-4);
    // Defaults are normalized and canonical: normalizing twice gives the same document.
    const OperationDef* d = OperationRegistry::builtin().find(c.type);
    auto n1 = d->normalize(J(c.params)).take();
    const bool same = d->normalize(n1).take().dump() == n1.dump();
    if (!same) std::printf("    %s: normalize is not idempotent\n", c.type);
    EXPECT(same);
  }
}

TEST(creative_identity_defaults_are_skipped) {
  for (const char* t : {"brightness", "ambiance", "structure", "glamour-glow", "tonal-contrast", "hdr-scape", "drama", "lens-blur",
                        "grunge", "vintage", "retrolux", "frame", "perspective", "expand", "heal"}) {
    const OperationDef* d = OperationRegistry::builtin().find(t);
    EXPECT(d != nullptr);
    if (d) EXPECT(d->isIdentity(d->normalize(Json::object()).take()));
  }
}

TEST(creative_black_white_is_grey_and_filters_shift_tones) {
  ImagePtr src = scene(64, 64);
  ImagePtr bw = run("black-white", "{}", src);
  for (int y = 0; y < 64; y += 9)
    for (int x = 0; x < 64; x += 9) {
      const float* p = px(*bw, x, y);
      EXPECT_NEAR(p[0], p[1], 1e-4);
      EXPECT_NEAR(p[1], p[2], 1e-4);
    }
  // A red pixel is brighter through a red filter than a blue one.
  ImagePtr red = solid(4, 4, 0.8f, 0.05f, 0.05f), blue = solid(4, 4, 0.05f, 0.05f, 0.8f);
  EXPECT(px(*run("black-white", R"({"filter":"red"})", red), 1, 1)[0] > px(*run("black-white", R"({"filter":"red"})", blue), 1, 1)[0]);
  // Toning makes red > blue.
  ImagePtr toned = run("black-white", R"({"toning":80})", solid(4, 4, 0.3f, 0.3f, 0.3f));
  const float* t = px(*toned, 1, 1);
  EXPECT(t[0] > t[2]);
  // Unknown filter names fall back to neutral.
  EXPECT_EQ(OperationRegistry::builtin().find("black-white")->normalize(J(R"({"filter":"bogus"})")).take()["filter"].string(), std::string("neutral"));
}

TEST(creative_brightness_is_monotonic_and_keeps_black_and_white) {
  ImagePtr src = makeWorking(16, 1, [](int x, int, float* p) { p[0] = p[1] = p[2] = x / 15.0f; });
  ImagePtr up = run("brightness", R"({"amount":50})", src), down = run("brightness", R"({"amount":-50})", src);
  for (int x = 1; x < 15; ++x) {
    EXPECT(px(*up, x, 0)[0] > px(*src, x, 0)[0]);
    EXPECT(px(*down, x, 0)[0] < px(*src, x, 0)[0]);
  }
  EXPECT_NEAR(px(*up, 0, 0)[0], 0, 1e-5);
  EXPECT_NEAR(px(*up, 15, 0)[0], 1, 1e-4);
}

TEST(creative_structure_adds_local_contrast_only_with_detail) {
  ImagePtr flat = solid(120, 120, 0.4f, 0.4f, 0.4f);
  EXPECT(meanAbsDiff(*flat, *run("structure", R"({"amount":100})", flat)) < 1e-4);
  ImagePtr tex = scene(400, 300);
  auto var = [](const Image& a) {
    double s = 0, s2 = 0; int n = 0;
    for (int y = 0; y < a.height(); ++y) for (int x = 0; x < a.width(); ++x) { const double l = luma(px(a, x, y)); s += l; s2 += l * l; ++n; }
    return s2 / n - (s / n) * (s / n);
  };
  EXPECT(var(*run("structure", R"({"amount":100})", tex)) > var(*tex));
  EXPECT(var(*run("structure", R"({"amount":-100})", tex)) < var(*tex));
}

TEST(creative_lens_blur_keeps_the_focus_area_sharp) {
  ImagePtr src = scene(600, 400);
  ImagePtr out = run("lens-blur", R"({"strength":100,"cx":0.5,"cy":0.5,"rx":0.12,"ry":0.12,"transition":20})", src);
  double centre = 0, edge = 0;
  for (int y = 190; y < 210; ++y) for (int x = 290; x < 310; ++x) centre += std::fabs(px(*out, x, y)[0] - px(*src, x, y)[0]);
  for (int y = 5; y < 25; ++y) for (int x = 5; x < 25; ++x) edge += std::fabs(px(*out, x, y)[0] - px(*src, x, y)[0]);
  EXPECT(centre < 1e-4);
  EXPECT(edge > 1.0);
  // Linear mode: a horizontal band stays sharp.
  ImagePtr lin = run("lens-blur", R"({"mode":"linear","strength":100,"cy":0.5,"rx":0.05,"angle":90})", src);
  EXPECT(meanAbsDiff(*lin, *src) > 1e-4);
}

TEST(creative_frame_paints_the_border_only) {
  ImagePtr src = solid(200, 150, 0.2f, 0.4f, 0.6f);
  for (const char* style : {"solid", "rounded", "double", "polaroid"}) {
    std::string p = std::string("{\"style\":\"") + style + "\",\"width\":10,\"r\":1,\"g\":0,\"b\":0}";
    ImagePtr out = run("frame", p.c_str(), src);
    EXPECT_NEAR(px(*out, 0, 0)[0], 1.0, 1e-4);   // corner: frame colour
    EXPECT_NEAR(px(*out, 0, 0)[1], 0.0, 1e-4);
    EXPECT_NEAR(px(*out, 100, 75)[0], 0.2, 1e-4);  // centre untouched
  }
  // Polaroid has a deeper bottom border than top.
  ImagePtr pol = run("frame", R"({"style":"polaroid","width":10,"r":1,"g":1,"b":1})", src);
  EXPECT_NEAR(px(*pol, 100, 149 - 20)[0], 1.0, 1e-4);   // inside the thick bottom
  EXPECT_NEAR(px(*pol, 100, 20)[0], 0.2, 1e-4);          // same offset from the top is photo
}

TEST(creative_perspective_never_shows_empty_corners) {
  ImagePtr src = solid(240, 160, 0.5f, 0.5f, 0.5f);
  for (const char* p : {R"({"vertical":60})", R"({"horizontal":-80})", R"({"rotate":12})", R"({"vertical":-100,"horizontal":100,"rotate":-30})"}) {
    ImagePtr out = run("perspective", p, src);
    for (auto [x, y] : {std::pair{0, 0}, {239, 0}, {0, 159}, {239, 159}, {120, 80}})
      EXPECT_NEAR(px(*out, x, y)[0], 0.5, 1e-3);  // a grey field stays grey: nothing black leaked in
  }
  // Keystone moves content: a vertical edge converges.
  ImagePtr grid = scene(240, 160);
  EXPECT(meanAbsDiff(*grid, *run("perspective", R"({"vertical":50})", grid)) > 0.01);
}

TEST(creative_expand_grows_the_canvas) {
  ImagePtr src = scene(100, 80);
  const OperationDef* d = OperationRegistry::builtin().find("expand");
  for (const char* fill : {"smart", "mirror", "color"}) {
    std::string p = std::string("{\"left\":0.1,\"right\":0.2,\"top\":0.25,\"bottom\":0,\"fill\":\"") + fill + "\",\"r\":1,\"g\":0,\"b\":0}";
    auto n = d->normalize(J(p.c_str())).take();
    auto out = d->apply(src, n, Frame{});
    EXPECT(out.ok());
    if (!out) continue;
    EXPECT_EQ(out.value()->width(), 130);
    EXPECT_EQ(out.value()->height(), 100);
    EXPECT(allFinite(*out.value()));
    // The original pixels sit at the offset.
    EXPECT_NEAR(px(*out.value(), 10 + 40, 20 + 30)[1], px(*src, 40, 30)[1], 1e-5);
    if (std::string(fill) == "color") { EXPECT_NEAR(px(*out.value(), 2, 2)[0], 1.0, 1e-5); EXPECT_NEAR(px(*out.value(), 2, 2)[1], 0.0, 1e-5); }
  }
  // Expansion composes with later operations through the renderer.
  EditDocument doc;
  Operation o; o.id = "e"; o.type = "expand"; o.params = J(R"({"left":0.5})"); doc.operations.push_back(o);
  Operation v; v.id = "v"; v.type = "vignette"; v.params = J(R"({"amount":-30})"); doc.operations.push_back(v);
  Renderer r;
  auto res = r.render(src, doc, {});
  EXPECT(res.ok());
  if (res.ok()) EXPECT_EQ(res.value().image->width(), 150);
}

TEST(creative_heal_removes_a_blemish) {
  const int W = 300, H = 200;
  ImagePtr src = makeWorking(W, H, [&](int x, int y, float* p) {
    const float base = 0.3f + 0.2f * x / W;
    const float d = std::hypot(x - 150.0f, y - 100.0f);
    const float spot = d < 7 ? 0.25f * (1.0f - d / 7.0f) + 0.12f : 0.0f;  // dark blemish
    p[0] = p[1] = p[2] = base - spot;
  });
  const float before = std::fabs(px(*src, 150, 100)[0] - (0.3f + 0.2f * 150 / W));
  ImagePtr out = run("heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.03}]})", src);
  const float after = std::fabs(px(*out, 150, 100)[0] - (0.3f + 0.2f * 150 / W));
  EXPECT(before > 0.2f);
  EXPECT(after < before * 0.2f);
  // Far from the spot nothing changes.
  EXPECT_NEAR(px(*out, 10, 10)[0], px(*src, 10, 10)[0], 1e-6);
  // Manual source works, and too many spots are rejected.
  ImagePtr man = run("heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.03,"sx":0.7,"sy":0.5}]})", src);
  EXPECT(std::fabs(px(*man, 150, 100)[0] - (0.3f + 0.2f * 150 / W)) < before * 0.3f);
  Json many = Json::object(); Json arr = Json::array();
  for (int i = 0; i < 65; ++i) arr.push(Json::object());
  many.set("spots", arr);
  EXPECT(!OperationRegistry::builtin().find("heal")->normalize(many).ok());
}

TEST(creative_image_specific_ops_cannot_be_presets_or_local) {
  for (const char* t : {"perspective", "expand", "heal"}) {
    Preset p; Operation o; o.type = t; p.operations.push_back(o);
    EXPECT(!applyPreset(EditDocument{}, p).ok());
    auto nested = OperationRegistry::builtin().find("local")->normalize(
        J((std::string(R"({"operations":[{"type":")") + t + R"(","parameters":{}}]})").c_str()));
    EXPECT(!nested.ok());
  }
  Preset ok; Operation o; o.type = "vintage"; o.params = J(R"({"fade":40})"); ok.operations.push_back(o);
  EXPECT(applyPreset(EditDocument{}, ok).ok());
}

TEST(creative_effects_are_deterministic) {
  ImagePtr src = scene(120, 90);
  for (const char* t : {"grunge", "retrolux", "noir", "grainy-film"}) {
    const char* p = std::string(t) == "grunge" ? R"({"texture":70,"seed":3})" : R"({"grain":50,"leak":50,"scratches":50,"seed":3})";
    EXPECT_EQ(meanAbsDiff(*run(t, p, src), *run(t, p, src)), 0.0);
  }
  EXPECT(meanAbsDiff(*run("grunge", R"({"texture":70,"seed":1})", src), *run("grunge", R"({"texture":70,"seed":2})", src)) > 1e-3);
}
