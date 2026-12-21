#include "graph/renderer.h"
#include "masking/mask.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static Json obj(std::initializer_list<std::pair<const char*, Json>> kv) {
  Json j = Json::object();
  for (auto& [k, v] : kv) j.set(k, v);
  return j;
}
static Json arr(std::initializer_list<Json> items) {
  Json j = Json::array();
  for (const auto& i : items) j.push(i);
  return j;
}
static std::vector<float> render(const Json& comps, const Image& img) {
  auto n = normalizeMask(comps);
  EXPECT(n.ok());
  auto m = renderMask(n.value(), img);
  EXPECT(m.ok());
  return m.take();
}
static float at(const std::vector<float>& m, int w, int x, int y) { return m[static_cast<size_t>(y) * w + x]; }

TEST(mask_empty_covers_everything) {
  auto img = solid(10, 8, 0.5f, 0.5f, 0.5f);
  for (float v : render(Json::array(), *img)) EXPECT_EQ(v, 1.0f);
  for (float v : render(Json(), *img)) EXPECT_EQ(v, 1.0f);
}

TEST(mask_linear_gradient) {
  auto img = solid(40, 100, 0.5f, 0.5f, 0.5f);
  auto m = render(arr({obj({{"type", "linear"}, {"x0", 0.5}, {"y0", 0.2}, {"x1", 0.5}, {"y1", 0.8}})}), *img);
  EXPECT_NEAR(at(m, 40, 20, 5), 1.0, 1e-6);    // before the start: full effect
  EXPECT_NEAR(at(m, 40, 20, 95), 0.0, 1e-6);   // beyond the end: none
  EXPECT_NEAR(at(m, 40, 20, 50), 0.5, 0.02);   // halfway
  for (int y = 1; y < 100; ++y) EXPECT(at(m, 40, 20, y) <= at(m, 40, 20, y - 1) + 1e-6f);  // monotone
  EXPECT_NEAR(at(m, 40, 3, 50), at(m, 40, 30, 50), 1e-6);  // constant along the gradient's perpendicular
  auto inv = render(arr({obj({{"type", "linear"}, {"y0", 0.2}, {"y1", 0.8}, {"invert", true}})}), *img);
  EXPECT_NEAR(at(inv, 40, 20, 5), 0.0, 1e-6);
}

TEST(mask_radial_ellipse_and_feather) {
  auto img = solid(100, 100, 0.5f, 0.5f, 0.5f);
  auto hard = render(arr({obj({{"type", "radial"}, {"cx", 0.5}, {"cy", 0.5}, {"rx", 0.3}, {"ry", 0.3}, {"feather", 0}})}), *img);
  EXPECT_NEAR(at(hard, 100, 50, 50), 1.0, 1e-6);
  EXPECT_NEAR(at(hard, 100, 50, 90), 0.0, 1e-6);
  EXPECT_NEAR(at(hard, 100, 50, 25), 1.0, 1e-6);   // inside radius 30px
  auto soft = render(arr({obj({{"type", "radial"}, {"cx", 0.5}, {"cy", 0.5}, {"rx", 0.3}, {"ry", 0.3}, {"feather", 100}})}), *img);
  EXPECT(at(soft, 100, 50, 35) > 0.0f && at(soft, 100, 50, 35) < 1.0f);

  auto wide = render(arr({obj({{"type", "radial"}, {"rx", 0.4}, {"ry", 0.1}, {"feather", 0}})}), *img);
  EXPECT_NEAR(at(wide, 100, 80, 50), 1.0, 1e-6);   // inside along x
  EXPECT_NEAR(at(wide, 100, 50, 80), 0.0, 1e-6);   // outside along y
  auto rot = render(arr({obj({{"type", "radial"}, {"rx", 0.4}, {"ry", 0.1}, {"angle", 90}, {"feather", 0}})}), *img);
  EXPECT_NEAR(at(rot, 100, 50, 80), 1.0, 1e-6);    // rotated a quarter turn
  EXPECT_NEAR(at(rot, 100, 80, 50), 0.0, 1e-6);
}

TEST(mask_brush_paints_and_erases) {
  auto img = solid(100, 100, 0.5f, 0.5f, 0.5f);
  Json stroke = obj({{"points", arr({arr({0.2, 0.5}), arr({0.8, 0.5})})}, {"radius", 0.06}, {"hardness", 1.0}, {"flow", 1.0}});
  auto m = render(arr({obj({{"type", "brush"}, {"strokes", arr({stroke})}})}), *img);
  EXPECT_NEAR(at(m, 100, 50, 50), 1.0, 1e-5);
  EXPECT_NEAR(at(m, 100, 20, 50), 1.0, 1e-5);
  EXPECT_NEAR(at(m, 100, 50, 80), 0.0, 1e-6);
  EXPECT_NEAR(at(m, 100, 5, 50), 0.0, 1e-6);

  Json eraser = obj({{"points", arr({arr({0.5, 0.5})})}, {"radius", 0.05}, {"hardness", 1.0}, {"erase", true}});
  auto e = render(arr({obj({{"type", "brush"}, {"strokes", arr({stroke, eraser})}})}), *img);
  EXPECT_NEAR(at(e, 100, 50, 50), 0.0, 1e-5);
  EXPECT_NEAR(at(e, 100, 30, 50), 1.0, 1e-5);

  Json soft = obj({{"points", arr({arr({0.5, 0.5})})}, {"radius", 0.2}, {"hardness", 0.0}, {"flow", 1.0}});
  auto s = render(arr({obj({{"type", "brush"}, {"strokes", arr({soft})}})}), *img);
  EXPECT(at(s, 100, 50, 50) > at(s, 100, 60, 50) && at(s, 100, 60, 50) > at(s, 100, 68, 50));  // soft falloff

  // Strokes partly outside the image must not crash.
  Json edge = obj({{"points", arr({arr({-0.5, -0.5}), arr({1.5, 1.5})})}, {"radius", 0.3}});
  EXPECT(normalizeMask(arr({obj({{"type", "brush"}, {"strokes", arr({edge})}})})).ok());
  render(arr({obj({{"type", "brush"}, {"strokes", arr({edge})}})}), *img);
}

TEST(mask_luminance_and_colour_selection) {
  auto img = makeWorking(4, 1, [](int x, int, float* p) {
    const float cols[4][3] = {{0.05f, 0.05f, 0.05f}, {0.5f, 0.5f, 0.5f}, {0.9f, 0.1f, 0.1f}, {0.1f, 0.1f, 0.9f}};
    for (int c = 0; c < 3; ++c) p[c] = srgbToLinear(cols[x][c]);
  });
  auto lum = render(arr({obj({{"type", "luminance"}, {"min", 0}, {"max", 0.2}, {"feather", 0.05}})}), *img);
  EXPECT_NEAR(at(lum, 4, 0, 0), 1.0, 1e-5);  // shadows selected
  EXPECT_NEAR(at(lum, 4, 1, 0), 0.0, 1e-5);  // midtones not

  auto red = render(arr({obj({{"type", "color"}, {"hue", 0}, {"range", 30}})}), *img);
  EXPECT(at(red, 4, 2, 0) > 0.9f);
  EXPECT_NEAR(at(red, 4, 3, 0), 0.0, 1e-5);   // blue is far away in hue
  EXPECT_NEAR(at(red, 4, 1, 0), 0.0, 1e-5);   // neutral grey has no hue
  auto blue = render(arr({obj({{"type", "color"}, {"hue", 240}, {"range", 30}})}), *img);
  EXPECT(at(blue, 4, 3, 0) > 0.9f);
  EXPECT_NEAR(at(blue, 4, 2, 0), 0.0, 1e-5);
}

TEST(mask_components_combine) {
  auto img = solid(100, 100, 0.5f, 0.5f, 0.5f);
  Json left = obj({{"type", "linear"}, {"x0", 0.3}, {"y0", 0.5}, {"x1", 0.5}, {"y1", 0.5}});   // left side on
  Json top = obj({{"type", "linear"}, {"x0", 0.5}, {"y0", 0.3}, {"x1", 0.5}, {"y1", 0.5}});    // top side on
  auto both = render(arr({left, obj({{"type", "linear"}, {"x0", 0.5}, {"y0", 0.3}, {"x1", 0.5}, {"y1", 0.5}, {"mode", "intersect"}})}), *img);
  EXPECT_NEAR(at(both, 100, 5, 5), 1.0, 1e-5);
  EXPECT_NEAR(at(both, 100, 95, 5), 0.0, 1e-5);
  EXPECT_NEAR(at(both, 100, 5, 95), 0.0, 1e-5);

  Json topSub = top; topSub.set("mode", "subtract");
  auto sub = render(arr({left, topSub}), *img);
  EXPECT_NEAR(at(sub, 100, 5, 95), 1.0, 1e-5);   // left but not top
  EXPECT_NEAR(at(sub, 100, 5, 5), 0.0, 1e-5);

  Json topAdd = top;
  auto uni = render(arr({left, topAdd}), *img);
  EXPECT_NEAR(at(uni, 100, 95, 5), 1.0, 1e-5);
  EXPECT_NEAR(at(uni, 100, 95, 95), 0.0, 1e-5);
}

TEST(mask_validation) {
  EXPECT(!normalizeMask(Json(5.0)).ok());
  EXPECT(!normalizeMask(arr({Json(1.0)})).ok());
  EXPECT(!normalizeMask(arr({obj({{"type", "teleport"}})})).ok());
  EXPECT(!normalizeMask(arr({obj({{"type", "linear"}, {"mode", "xor"}})})).ok());
  EXPECT(!normalizeMask(arr({obj({{"type", "brush"}, {"strokes", arr({obj({{"points", arr({Json(1.0)})}})})}})})).ok());
  Json many = Json::array();
  for (int i = 0; i < 40; ++i) many.push(obj({{"type", "linear"}}));
  EXPECT(!normalizeMask(many).ok());
  Json strokes = Json::array();
  for (int i = 0; i < 300; ++i) strokes.push(obj({{"points", Json::array()}}));
  EXPECT(!normalizeMask(arr({obj({{"type", "brush"}, {"strokes", strokes}})})).ok());
  auto n = normalizeMask(arr({obj({{"type", "radial"}, {"rx", 99.0}, {"cx", std::nan("")}})})).take();
  EXPECT_EQ(n.items()[0]["rx"].number(), 2.0);
  EXPECT_EQ(n.items()[0]["cx"].number(), 0.5);
}

// ---- local adjustment node

static Operation localOp(const std::string& id, Json params) {
  Operation o; o.id = id; o.type = "local"; o.params = std::move(params); return o;
}
static Json exposureOp(double ev) { return obj({{"type", "exposure"}, {"parameters", obj({{"ev", ev}})}}); }

TEST(local_adjustment_applies_through_mask) {
  Renderer r;
  auto src = ImagePtr(solid(100, 20, 0.1f, 0.1f, 0.1f));
  Json params = obj({{"mask", arr({obj({{"type", "linear"}, {"x0", 0.4}, {"y0", 0.5}, {"x1", 0.6}, {"y1", 0.5}})})},
                     {"operations", arr({exposureOp(1)})}});
  // The linear mask above runs along y; make it horizontal instead:
  params.set("mask", arr({obj({{"type", "linear"}, {"x0", 0.4}, {"y0", 0.0}, {"x1", 0.6}, {"y1", 0.0}})}));
  EditDocument d;
  d.operations.push_back(localOp("l", params));
  auto out = r.render(src, d).take().image;
  // Whole row shares one value along y for this mask; compare against the brush-free expectations:
  EXPECT(px(*out, 50, 10)[0] >= 0.1f - 1e-6f);

  // Cleaner check with a radial mask: inside brightened, outside untouched.
  Json radial = obj({{"mask", arr({obj({{"type", "radial"}, {"cx", 0.25}, {"cy", 0.5}, {"rx", 0.1}, {"ry", 0.1}, {"feather", 0}})})},
                     {"operations", arr({exposureOp(1)})}});
  EditDocument d2;
  d2.operations.push_back(localOp("l", radial));
  auto o2 = r.render(src, d2).take().image;
  EXPECT_NEAR(px(*o2, 25, 10)[0], 0.2, 1e-5);
  EXPECT_NEAR(px(*o2, 80, 10)[0], 0.1, 1e-6);

  radial.set("invert", true);
  EditDocument d3;
  d3.operations.push_back(localOp("l", radial));
  auto o3 = r.render(src, d3).take().image;
  EXPECT_NEAR(px(*o3, 25, 10)[0], 0.1, 1e-6);
  EXPECT_NEAR(px(*o3, 80, 10)[0], 0.2, 1e-5);

  radial.set("invert", false).set("amount", 50);
  EditDocument d4;
  d4.operations.push_back(localOp("l", radial));
  EXPECT_NEAR(px(*r.render(src, d4).take().image, 25, 10)[0], 0.15, 1e-5);   // half-way blend
}

TEST(local_adjustment_chains_operations_and_ignores_noops) {
  const auto& reg = OperationRegistry::builtin();
  const OperationDef* local = reg.find("local");
  auto n = local->normalize(obj({{"operations", arr({exposureOp(0), exposureOp(1), obj({{"type", "color"}, {"parameters", obj({{"saturation", -100}})}})})}}));
  EXPECT(n.ok());
  EXPECT_EQ(n.value()["operations"].items().size(), size_t(2));   // the identity exposure was dropped
  EXPECT(!local->isIdentity(n.value()));
  EXPECT(local->isIdentity(local->normalize(Json::object()).value()));
  EXPECT(local->isIdentity(local->normalize(obj({{"operations", arr({exposureOp(1)})}, {"amount", 0}})).value()));

  Renderer r;
  auto src = ImagePtr(solid(8, 8, 0.4f, 0.2f, 0.1f));
  EditDocument d;
  d.operations.push_back(localOp("l", obj({{"operations", arr({exposureOp(1), obj({{"type", "color"}, {"parameters", obj({{"saturation", -100}})}})})}})));
  auto out = r.render(src, d).take().image;   // empty mask = whole image
  const float* p = px(*out, 4, 4);
  EXPECT_NEAR(p[0], p[1], 1e-4);   // desaturated
  EXPECT_NEAR(p[1], p[2], 1e-4);
  EXPECT(luma(p) > luma(px(*src, 4, 4)));  // and brightened
}

TEST(local_adjustment_rejects_geometry_nesting_and_unknowns) {
  const OperationDef* local = OperationRegistry::builtin().find("local");
  for (const char* t : {"crop", "orientation", "straighten", "local", "teleport"}) {
    auto n = local->normalize(obj({{"operations", arr({obj({{"type", t}})})}}));
    EXPECT(!n.ok());
  }
  EXPECT(!local->normalize(obj({{"operations", Json(3.0)}})).ok());
  EXPECT(!local->normalize(obj({{"mask", arr({obj({{"type", "nope"}})})}})).ok());
  Json many = Json::array();
  for (int i = 0; i < 20; ++i) many.push(exposureOp(0.1 * (i + 1)));
  EXPECT(!local->normalize(obj({{"operations", many}})).ok());
}

TEST(local_adjustment_cache_follows_mask_edits) {
  Renderer r;
  auto src = ImagePtr(makeRgba8(64, 48));
  EditDocument d;
  Operation ex; ex.id = "ex"; ex.type = "exposure"; ex.params = obj({{"ev", 0.5}});
  d.operations.push_back(ex);
  Json mask = arr({obj({{"type", "radial"}, {"cx", 0.5}, {"cy", 0.5}, {"rx", 0.2}, {"ry", 0.2}})});
  d.operations.push_back(localOp("l", obj({{"mask", mask}, {"operations", arr({exposureOp(1)})}})));
  r.render(src, d).take();
  EXPECT_EQ(r.render(src, d).take().operationsExecuted, 0);
  Json moved = arr({obj({{"type", "radial"}, {"cx", 0.6}, {"cy", 0.5}, {"rx", 0.2}, {"ry", 0.2}})});
  d.operations[1].params.set("mask", moved);
  auto out = r.render(src, d).take();
  EXPECT_EQ(out.operationsExecuted, 1);       // only the local node re-ran
  EXPECT_EQ(out.operationsFromCache, 1);
}
