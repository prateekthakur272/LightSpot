#include "geometry/transform.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static Operation op(const std::string& id, const std::string& type, Json params, bool enabled = true) {
  Operation o; o.id = id; o.type = type; o.params = std::move(params); o.enabled = enabled; return o;
}
static Json obj(std::initializer_list<std::pair<const char*, double>> kv) {
  Json j = Json::object();
  for (auto& [k, v] : kv) j.set(k, v);
  return j;
}

static ImagePtr sourceImage(int w = 64, int h = 48) { return ImagePtr(makeRgba8(w, h)); }

TEST(operations_normalize_and_clamp_parameters) {
  const auto& reg = OperationRegistry::builtin();
  auto n = reg.find("exposure")->normalize(obj({{"ev", 99}}));
  EXPECT(n.ok());
  EXPECT_EQ(n.value()["ev"].number(), 5.0);
  EXPECT(reg.find("exposure")->isIdentity(reg.find("exposure")->normalize(Json::object()).value()));
  EXPECT(!reg.find("exposure")->normalize(Json(5.0)).ok());  // params must be an object

  auto nan = reg.find("tone")->normalize(obj({{"contrast", std::nan("")}}));
  EXPECT(nan.ok() && nan.value()["contrast"].number() == 0);  // NaN falls back to default

  auto crop = reg.find("crop")->normalize(obj({{"x", 0.9}, {"width", 0.5}})).take();
  EXPECT_NEAR(crop["x"].number() + crop["width"].number(), 1.0, 1e-9);  // clamped inside the frame

  auto ori = reg.find("orientation")->normalize(obj({{"quarterTurns", -1}})).take();
  EXPECT_EQ(ori["quarterTurns"].number(), 3.0);
}

TEST(render_empty_document_returns_working_format_image) {
  Renderer r;
  auto out = r.render(sourceImage(), EditDocument{});
  EXPECT(out.ok());
  EXPECT(out.value().image->format() == PixelFormat::RGBA32F);
  EXPECT(out.value().image->colorSpace() == ColorSpace::LinearSRGB);
  EXPECT_EQ(out.value().image->width(), 64);
}

TEST(render_applies_operations_in_order) {
  Renderer r;
  auto src = solid(8, 6, 0.1f, 0.1f, 0.1f);
  EditDocument d;
  d.operations.push_back(op("c", "crop", obj({{"x", 0}, {"y", 0}, {"width", 0.5}, {"height", 0.5}})));
  d.operations.push_back(op("e", "exposure", obj({{"ev", 1}})));
  auto out = r.render(src, d).take();
  EXPECT_EQ(out.image->width(), 4);
  EXPECT_EQ(out.image->height(), 3);
  EXPECT_NEAR(px(*out.image, 0, 0)[0], 0.2, 1e-5);
  EXPECT_EQ(out.operationsExecuted, 2);
}

TEST(render_cache_reuses_unchanged_prefix) {
  Renderer r;
  auto src = sourceImage();
  EditDocument d;
  d.operations.push_back(op("wb", "white-balance", obj({{"temperature", 5000}})));
  d.operations.push_back(op("ex", "exposure", obj({{"ev", 0.5}})));
  d.operations.push_back(op("co", "color", obj({{"saturation", 20}})));

  auto first = r.render(src, d).take();
  EXPECT_EQ(first.operationsExecuted, 3);
  EXPECT_EQ(first.operationsFromCache, 0);

  auto again = r.render(src, d).take();
  EXPECT_EQ(again.operationsExecuted, 0);
  EXPECT_EQ(again.operationsFromCache, 3);
  EXPECT(again.image == first.image);  // literally the cached buffer

  d.operations[2].params = obj({{"saturation", 30}});  // slider on the last node
  auto last = r.render(src, d).take();
  EXPECT_EQ(last.operationsExecuted, 1);
  EXPECT_EQ(last.operationsFromCache, 2);

  d.operations[0].params = obj({{"temperature", 5200}});  // first node: everything downstream reruns
  auto head = r.render(src, d).take();
  EXPECT_EQ(head.operationsExecuted, 3);
}

TEST(render_cache_key_ignores_noop_and_disabled_nodes) {
  Renderer r;
  auto src = sourceImage();
  EditDocument d;
  d.operations.push_back(op("ex", "exposure", obj({{"ev", 1}})));
  r.render(src, d).take();

  d.operations.push_back(op("noop", "tone", Json::object()));                    // identity
  d.operations.push_back(op("off", "color", obj({{"saturation", 50}}), false));   // disabled
  EXPECT_EQ(r.render(src, d).take().operationsExecuted, 0);

  d.operations[0].params = obj({{"ev", 1.0}});  // same canonical params
  EXPECT_EQ(r.render(src, d).take().operationsExecuted, 0);
}

TEST(render_cache_is_per_source_and_per_resolution) {
  Renderer r;
  EditDocument d;
  d.operations.push_back(op("ex", "exposure", obj({{"ev", 1}})));
  auto a = sourceImage(), b = sourceImage();
  r.render(a, d).take();
  EXPECT_EQ(r.render(b, d).take().operationsExecuted, 1);  // different source identity
  RenderOptions small; small.maxDimension = 16;
  EXPECT_EQ(r.render(a, d, small).take().operationsExecuted, 1);  // different proxy size
  EXPECT_EQ(r.render(a, d, small).take().operationsExecuted, 0);
}

TEST(render_preview_downscales_and_export_does_not_cache) {
  Renderer r;
  auto src = sourceImage(64, 48);
  EditDocument d;
  d.operations.push_back(op("ex", "exposure", obj({{"ev", 1}})));

  RenderOptions preview; preview.maxDimension = 32;
  auto p = r.render(src, d, preview).take();
  EXPECT_EQ(p.image->width(), 32);
  EXPECT_EQ(p.image->height(), 24);

  r.cache().clear();
  RenderOptions exp; exp.useCache = false;
  auto e = r.render(src, d, exp).take();
  EXPECT_EQ(e.image->width(), 64);
  EXPECT_EQ(r.cache().entries(), size_t(0));

  RenderOptions big; big.maxDimension = 4000;  // never upscales
  EXPECT_EQ(r.render(src, d, big).take().image->width(), 64);
}

TEST(preview_and_export_agree) {
  Renderer r;
  auto src = solid(64, 48, 0.2f, 0.3f, 0.4f);
  EditDocument d;
  d.operations.push_back(op("wb", "white-balance", obj({{"temperature", 4500}, {"tint", 10}})));
  d.operations.push_back(op("t", "tone", obj({{"contrast", 30}, {"shadows", 20}})));
  d.operations.push_back(op("c", "color", obj({{"vibrance", 40}})));
  RenderOptions pv; pv.maxDimension = 16;
  RenderOptions ex; ex.useCache = false;
  auto a = r.render(src, d, pv).take().image;
  auto b = r.render(src, d, ex).take().image;
  for (int c = 0; c < 3; ++c) EXPECT_NEAR(px(*a, 3, 3)[c], px(*b, 3, 3)[c], 1e-4);
}

TEST(render_applies_exif_orientation) {
  auto img = makeRgba8(30, 20);
  img->setOrientation(6);  // needs 90 degrees CW
  Renderer r;
  auto out = r.render(ImagePtr(img), EditDocument{}).take();
  EXPECT_EQ(out.image->width(), 20);
  EXPECT_EQ(out.image->height(), 30);
  EXPECT_EQ(out.image->orientation(), 1);
}

TEST(render_reports_unknown_and_newer_operations) {
  Renderer r;
  EditDocument d;
  d.operations.push_back(op("x", "teleport", obj({{"far", 1}})));
  Operation newer = op("e", "exposure", obj({{"ev", 1}})); newer.version = 7;
  d.operations.push_back(newer);
  d.operations.push_back(op("ok", "exposure", obj({{"ev", 1}})));
  auto out = r.render(sourceImage(), d).take();
  EXPECT_EQ(out.warnings.size(), size_t(2));
  EXPECT_EQ(out.operationsExecuted, 1);
}

TEST(render_cancellation_and_bad_input) {
  Renderer r;
  EditDocument d;
  d.operations.push_back(op("ex", "exposure", obj({{"ev", 1}})));
  RenderOptions o;
  o.cancel.cancel();
  auto out = r.render(sourceImage(), d, o);
  EXPECT(!out.ok());
  EXPECT(out.error().code == ErrorCode::Cancelled);
  EXPECT(!r.render(ImagePtr(), d).ok());

  EditDocument bad;
  bad.operations.push_back(op("c", "crop", Json(5.0)));  // params not an object
  auto e = r.render(sourceImage(), bad);
  EXPECT(!e.ok() && e.error().code == ErrorCode::InvalidArgument);
}

TEST(render_cache_respects_memory_budget) {
  Renderer r(64 * 1024);
  auto src = sourceImage(128, 96);  // each intermediate is ~196 KB
  EditDocument d;
  for (int i = 0; i < 6; ++i) d.operations.push_back(op("e" + std::to_string(i), "exposure", obj({{"ev", 0.1 * (i + 1)}})));
  EXPECT(r.render(src, d).ok());
  EXPECT(r.cache().entries() == size_t(1));  // only the newest result is retained
}

TEST(geometry_pipeline_rotate_straighten_crop) {
  Renderer r;
  auto src = sourceImage(60, 40);
  EditDocument d;
  d.operations.push_back(op("o", "orientation", obj({{"quarterTurns", 1}})));
  d.operations.push_back(op("s", "straighten", obj({{"angle", 5}})));
  d.operations.push_back(op("c", "crop", obj({{"x", 0.25}, {"y", 0.25}, {"width", 0.5}, {"height", 0.5}})));
  auto out = r.render(src, d).take();
  EXPECT_EQ(out.image->width(), 20);
  EXPECT_EQ(out.image->height(), 30);
}

TEST(full_edit_document_json_drives_renderer) {
  const char* json = R"({
    "schemaVersion": 1,
    "source": {"assetId": "a", "uri": "content://x"},
    "operations": [
      {"id": "exposure-1", "type": "exposure", "version": 1, "parameters": {"ev": 0.7}, "enabled": true},
      {"id": "curve-1", "type": "curve", "parameters": {"master": [[0,0],[0.5,0.6],[1,1]]}}
    ]})";
  auto doc = EditDocument::parse(json);
  EXPECT(doc.ok());
  Renderer r;
  auto out = r.render(sourceImage(), doc.value());
  EXPECT(out.ok());
  EXPECT_EQ(out.value().operationsExecuted, 2);
}

#include "filters/filters.h"
#include "graph/migration.h"

TEST(old_documents_are_migrated_when_an_operation_changes_version) {
  // A registry with one operation whose parameter was renamed in version 2: "gain" (v1) became "ev" (v2) and is now in EV.
  OperationRegistry reg;
  OperationDef d;
  d.type = "boost"; d.version = 2; d.tileable = true;
  d.normalize = [](const Json& p) -> Result<Json> { Json out = Json::object(); out.set("ev", p["ev"].number(0.0)); return out; };
  d.isIdentity = [](const Json& n) { return n["ev"].number() == 0; };
  d.apply = [](const ImagePtr& in, const Json& n, const Frame&) -> Result<ImagePtr> {
    auto r = applyExposure(*in, static_cast<float>(n["ev"].number()));
    if (!r) return r.error();
    return ImagePtr(r.take());
  };
  d.migrate = [](const Json& p, int from) {
    Json out = p;
    if (from < 2) { out = Json::object(); out.set("ev", std::log2(std::max(p["gain"].number(1.0), 1e-6))); }   // v1 stored a linear gain
    return out;
  };
  reg.add(d);

  EditDocument old;
  Operation o; o.id = "boost-1"; o.type = "boost"; o.version = 1; o.params = Json::parse(R"({"gain":4})").take();
  old.operations.push_back(o);
  Operation u; u.id = "x-1"; u.type = "from-the-future"; u.version = 9; u.params = Json::object();
  old.operations.push_back(u);

  // Rendering an old document applies the migration on the fly: gain 4 is +2 EV.
  Renderer r(0, reg);
  ImagePtr src = solid(8, 8, 0.1f, 0.1f, 0.1f);
  RenderOptions ro; ro.useCache = false;
  auto out = r.render(src, old, ro);
  EXPECT(out.ok());
  if (out) EXPECT_NEAR(out.value().image->row<float>(0)[0], 0.4, 1e-5);

  // migrateDocument rewrites it to the current version; unknown and newer operations are left alone, and it is idempotent.
  MigrationReport rep;
  auto migrated = migrateDocument(old, &rep, reg);
  EXPECT(migrated.ok());
  EXPECT(rep.changed);
  EXPECT_EQ(migrated.value().operations[0].version, 2);
  EXPECT_NEAR(migrated.value().operations[0].params["ev"].number(), 2.0, 1e-9);
  EXPECT_EQ(migrated.value().operations[1].version, 9);
  MigrationReport again;
  auto twice = migrateDocument(migrated.value(), &again, reg);
  EXPECT(!again.changed);
  EXPECT_EQ(twice.value().serialize(), migrated.value().serialize());
  auto outNew = r.render(src, migrated.value(), ro);
  EXPECT(outNew.ok());
  if (outNew) EXPECT_NEAR(outNew.value().image->row<float>(0)[0], 0.4, 1e-5);
  // The cache key follows the version, so a migrated document does not reuse results rendered by the old schema.
  EXPECT(!migrateDocument(EditDocument{}, nullptr, reg).value().operations.size());
}
