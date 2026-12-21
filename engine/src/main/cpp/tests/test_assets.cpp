#include <cmath>
#include <sstream>

#include "graph/assets.h"
#include "graph/registry.h"
#include "graph/renderer.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static std::string cube(int n, const char* mapping) {  // mapping: "id" | "swap" (R<->B) | "invert"
  std::ostringstream o;
  o << "# test\nTITLE \"t\"\nLUT_3D_SIZE " << n << "\n";
  for (int b = 0; b < n; ++b)
    for (int g = 0; g < n; ++g)
      for (int r = 0; r < n; ++r) {
        float R = float(r) / (n - 1), G = float(g) / (n - 1), B = float(b) / (n - 1);
        if (std::string(mapping) == "swap") std::swap(R, B);
        if (std::string(mapping) == "invert") { R = 1 - R; G = 1 - G; B = 1 - B; }
        o << R << " " << G << " " << B << "\n";
      }
  return o.str();
}

static ImagePtr run(const char* type, const std::string& params, const ImagePtr& in, const Frame& f = {}) {
  const OperationDef* d = OperationRegistry::builtin().find(type);
  auto n = d->normalize(Json::parse(params).take());
  EXPECT(n.ok());
  auto r = d->apply(in, n.value(), f);
  EXPECT(r.ok());
  return r.ok() ? r.value() : in;
}

TEST(lut_parse_accepts_valid_and_rejects_bad_files) {
  EXPECT(parseCubeLut(cube(4, "id")).ok());
  EXPECT(parseCubeLut("LUT_3D_SIZE 2\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n").ok());
  EXPECT(!parseCubeLut("").ok());                                   // no size
  EXPECT(!parseCubeLut("LUT_3D_SIZE 2\n0 0 0\n").ok());             // too few entries
  EXPECT(!parseCubeLut(cube(3, "id") + "0 0 0\n").ok());            // too many entries
  EXPECT(!parseCubeLut("LUT_1D_SIZE 4\n0 0 0\n").ok());             // 1D unsupported
  EXPECT(!parseCubeLut("LUT_3D_SIZE 1\n0 0 0\n").ok());
  EXPECT(!parseCubeLut("LUT_3D_SIZE 100000\n").ok());
  EXPECT(!parseCubeLut("LUT_3D_SIZE 2\nNONSENSE 1\n").ok());
  EXPECT(!parseCubeLut("LUT_3D_SIZE 2\nabc def ghi\n").ok());
  EXPECT(!parseCubeLut("LUT_3D_SIZE 2\n0 0 nan\n").ok());
  EXPECT(!parseCubeLut("0 0 0\nLUT_3D_SIZE 2\n").ok());              // data before size
  EXPECT(!parseCubeLut("LUT_3D_SIZE 2\nDOMAIN_MIN 1 1 1\nDOMAIN_MAX 0 0 0\n" + cube(2, "id").substr(cube(2, "id").find("0 0 0"))).ok());
}

TEST(lut_applies_trilinearly_in_encoded_space) {
  auto& store = AssetStore::global();
  const std::string idLut = store.putLut(cube(17, "id")).take(), swap = store.putLut(cube(9, "swap")).take(),
                    inv = store.putLut(cube(9, "invert")).take();
  EXPECT(idLut != swap);
  EXPECT(store.putLut(cube(17, "id")).take() == idLut);   // content addressed

  ImagePtr src = makeWorking(32, 8, [](int x, int y, float* p) { p[0] = x / 31.0f; p[1] = y / 7.0f * 0.7f; p[2] = 0.2f + 0.5f * x / 31.0f; });
  // Identity LUT: unchanged (trilinear on a linear ramp is exact up to float error).
  ImagePtr same = run("lut", "{\"asset\":\"" + idLut + "\"}", src);
  for (int x = 0; x < 32; ++x) for (int c = 0; c < 3; ++c) EXPECT_NEAR(px(*same, x, 3)[c], px(*src, x, 3)[c], 2e-3);
  // R<->B swap.
  ImagePtr sw = run("lut", "{\"asset\":\"" + swap + "\"}", src);
  EXPECT_NEAR(px(*sw, 20, 3)[0], px(*src, 20, 3)[2], 3e-3);
  EXPECT_NEAR(px(*sw, 20, 3)[2], px(*src, 20, 3)[0], 3e-3);
  // Invert in encoded space, and amount blends halfway.
  ImagePtr iv = run("lut", "{\"asset\":\"" + inv + "\"}", src);
  EXPECT_NEAR(linearToSrgb(px(*iv, 10, 2)[1]), 1.0f - linearToSrgb(px(*src, 10, 2)[1]), 3e-3);
  ImagePtr half = run("lut", "{\"asset\":\"" + inv + "\",\"amount\":50}", src);
  EXPECT_NEAR(linearToSrgb(px(*half, 10, 2)[1]), 0.5f * (1.0f - linearToSrgb(px(*src, 10, 2)[1]) + linearToSrgb(px(*src, 10, 2)[1])), 3e-3);

  // Unconfigured / zero-amount LUT is an identity; an unknown asset is an error, not a crash.
  const OperationDef* d = OperationRegistry::builtin().find("lut");
  EXPECT(d->isIdentity(d->normalize(Json::object()).take()));
  EXPECT(d->isIdentity(d->normalize(Json::parse("{\"asset\":\"" + idLut + "\",\"amount\":0}").take()).take()));
  auto missing = d->apply(src, d->normalize(Json::parse(R"({"asset":"lut-doesnotexist"})").take()).take(), Frame{});
  EXPECT(!missing.ok());
  EXPECT(missing.error().code == ErrorCode::NotFound);
  // Asset ids are sanitized.
  EXPECT_EQ(d->normalize(Json::parse(R"({"asset":"../../etc/passwd"})").take()).take()["asset"].string(), std::string());
  EXPECT(store.remove(idLut));
  EXPECT(!store.remove(idLut));
}

TEST(overlay_blend_modes_and_fit) {
  auto& store = AssetStore::global();
  ImagePtr base = solid(40, 20, 0.5f, 0.5f, 0.5f);
  // A 2:1 overlay: left half white, right half black, fully opaque.
  auto ov = Image::create(20, 10, PixelFormat::RGBA32F, ColorSpace::LinearSRGB).take();
  for (int y = 0; y < 10; ++y) for (int x = 0; x < 20; ++x) { float* p = ov->row<float>(y) + x * 4; p[0] = p[1] = p[2] = x < 10 ? 1.0f : 0.0f; p[3] = 1; }
  const std::string id = store.putImage(*ov).take();
  auto P = [&](const char* extra) { return "{\"asset\":\"" + id + "\"" + extra + "}"; };

  ImagePtr normal = run("overlay", P(""), base);
  EXPECT_NEAR(px(*normal, 5, 10)[0], 1.0, 1e-3);    // left: white
  EXPECT_NEAR(px(*normal, 35, 10)[0], 0.0, 1e-3);   // right: black
  ImagePtr mul = run("overlay", P(",\"blend\":\"multiply\""), base);
  EXPECT_NEAR(px(*mul, 5, 10)[0], 0.5, 2e-3);       // x1 keeps the base
  EXPECT_NEAR(px(*mul, 35, 10)[0], 0.0, 1e-3);
  ImagePtr scr = run("overlay", P(",\"blend\":\"screen\""), base);
  EXPECT_NEAR(px(*scr, 5, 10)[0], 1.0, 1e-3);
  EXPECT_NEAR(px(*scr, 35, 10)[0], 0.5, 2e-3);      // screen with black keeps the base
  ImagePtr half = run("overlay", P(",\"opacity\":50"), base);
  EXPECT(px(*half, 5, 10)[0] > 0.5f && px(*half, 5, 10)[0] < 1.0f);
  ImagePtr flip = run("overlay", P(",\"flipH\":true"), base);
  EXPECT_NEAR(px(*flip, 5, 10)[0], 0.0, 1e-3);

  // Contain on a taller frame leaves bars where the base shows through.
  ImagePtr tall = solid(20, 40, 0.25f, 0.25f, 0.25f);
  ImagePtr cont = run("overlay", P(",\"fit\":\"contain\""), tall);
  EXPECT_NEAR(px(*cont, 2, 2)[0], 0.25, 1e-4);      // top bar untouched
  EXPECT(std::fabs(px(*cont, 2, 20)[0] - 0.25f) > 0.1f);
  // Transparent overlay pixels leave the photo alone.
  auto clear = Image::create(4, 4, PixelFormat::RGBA32F, ColorSpace::LinearSRGB).take();
  for (int y = 0; y < 4; ++y) for (int x = 0; x < 16; ++x) clear->row<float>(y)[x] = x % 4 == 3 ? 0.0f : 1.0f;
  const std::string idClear = store.putImage(*clear).take();
  ImagePtr un = run("overlay", "{\"asset\":\"" + idClear + "\"}", base);
  EXPECT_NEAR(px(*un, 5, 5)[0], 0.5, 1e-5);

  const OperationDef* d = OperationRegistry::builtin().find("overlay");
  EXPECT(d->isIdentity(d->normalize(Json::object()).take()));
  EXPECT(!d->apply(base, d->normalize(Json::parse(R"({"asset":"img-nope"})").take()).take(), Frame{}).ok());
  // Normalization is canonical (idempotent) and rejects junk enums.
  auto n1 = d->normalize(Json::parse("{\"asset\":\"" + id + "\",\"blend\":\"bogus\",\"fit\":7}").take()).take();
  EXPECT_EQ(n1["blend"].string(), std::string("normal"));
  EXPECT_EQ(n1["fit"].string(), std::string("cover"));
  EXPECT_EQ(d->normalize(n1).take().dump(), n1.dump());
}

TEST(overlay_and_lut_render_through_the_graph_and_tile_exactly) {
  auto& store = AssetStore::global();
  const std::string lutId = store.putLut(cube(9, "invert")).take();
  auto tex = Image::create(64, 48, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 48; ++y) for (int x = 0; x < 64; ++x) { uint8_t* p = tex->row<uint8_t>(y) + x * 4; p[0] = x * 4; p[1] = y * 5; p[2] = (x ^ y) * 3; p[3] = 255; }
  const std::string imgId = store.putImage(*tex).take();

  auto src = Image::create(300, 200, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 200; ++y) for (int x = 0; x < 300; ++x) { uint8_t* p = src->row<uint8_t>(y) + x * 4; p[0] = x; p[1] = y; p[2] = (x * y) & 255; p[3] = 255; }
  EditDocument d;
  Operation a; a.id = "o"; a.type = "overlay"; a.params = Json::parse("{\"asset\":\"" + imgId + "\",\"blend\":\"soft-light\",\"opacity\":70,\"scale\":1.3,\"offsetX\":0.1}").take();
  Operation b; b.id = "l"; b.type = "lut"; b.params = Json::parse("{\"asset\":\"" + lutId + "\",\"amount\":60}").take();
  d.operations = {a, b};

  Renderer r;
  RenderOptions ro; ro.useCache = false;
  auto whole = toRgba8(*r.render(ImagePtr(src), d, ro).take().image).take();
  for (int rows : {7, 64}) {
    Rgba8ImageSink sink; ExportOptions eo; eo.tileRows = rows;
    EXPECT(r.exportTiled(ImagePtr(src), d, sink, eo).ok());
    int worst = 0;
    for (int y = 0; y < 200; ++y) for (int i = 0; i < 1200; ++i) worst = std::max(worst, std::abs(int(whole->row<uint8_t>(y)[i]) - int(sink.image()->row<uint8_t>(y)[i])));
    EXPECT(worst <= 1);
  }
  // Changing the asset changes the cache key: the same document with another LUT renders differently.
  const std::string other = store.putLut(cube(9, "swap")).take();
  EditDocument d2 = d; d2.operations[1].params.set("asset", other);
  ro.useCache = true;
  auto x1 = r.render(ImagePtr(src), d, ro).take();
  auto x2 = r.render(ImagePtr(src), d2, ro).take();
  EXPECT_EQ(x2.operationsFromCache, 1);   // overlay reused, LUT re-run
  EXPECT(x1.image.get() != x2.image.get());
}
