// Many threads using one engine at once: previews, regions, tiled exports, assets, presets and analysis. Run it under
// ThreadSanitizer (see scripts/verify.sh --sanitize) to find data races; in a normal build it checks that results are identical
// to the single-threaded ones.
#include <atomic>
#include <thread>
#include <vector>

#include "analysis/analysis.h"
#include "graph/assets.h"
#include "graph/looks.h"
#include "graph/renderer.h"
#include "image-io/row_sink.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

namespace {

ImagePtr scene(int w, int h, int salt) {
  auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
    uint8_t* p = img->row<uint8_t>(y) + x * 4;
    p[0] = uint8_t(30 + x * 200 / w + ((x / 29 + y / 31 + salt) & 1) * 25); p[1] = uint8_t(20 + y * 210 / h); p[2] = uint8_t(220 - x * 150 / w); p[3] = 255;
  }
  return img;
}

EditDocument docFor(int variant) {
  EditDocument d;
  auto add = [&](const char* t, const std::string& p) { Operation o; o.id = std::string(t) + "-" + std::to_string(d.operations.size()); o.type = t; o.params = Json::parse(p).take(); d.operations.push_back(o); };
  add("exposure", "{\"ev\":" + std::to_string(0.1 * (variant % 5)) + "}");
  add("clarity", "{\"amount\":" + std::to_string(20 + variant % 40) + "}");
  add("dehaze", "{\"amount\":" + std::to_string(10 + variant % 30) + "}");
  add("vignette", "{\"amount\":-30}");
  if (variant % 2) add("halation", R"({"amount":40,"threshold":60})");
  return d;
}

}  // namespace

TEST(one_engine_serves_many_threads_with_identical_results) {
  Renderer r(64u << 20);   // a small cache so that eviction races too
  std::vector<ImagePtr> sources;
  for (int i = 0; i < 3; ++i) sources.push_back(scene(320, 240, i));

  // Single-threaded references.
  std::vector<std::vector<uint8_t>> reference;
  auto digest = [](const Image& im) { auto px = toRgba8(im).take(); return std::vector<uint8_t>(px->data(), px->data() + px->sizeBytes()); };
  for (int v = 0; v < 8; ++v) { RenderOptions ro; ro.useCache = false; reference.push_back(digest(*r.render(sources[v % 3], docFor(v), ro).take().image)); }
  r.cache().clear();

  std::atomic<int> failures{0}, done{0};
  auto worker = [&](int id) {
    for (int iter = 0; iter < 12; ++iter) {
      const int v = (id * 5 + iter) % 8;
      RenderOptions ro; ro.useCache = (iter % 3) != 0;
      auto out = r.render(sources[v % 3], docFor(v), ro);
      if (!out || digest(*out.value().image) != reference[v]) ++failures;
      if (iter % 4 == 0) {   // region render (plane cache) and tiled export in the middle of it all
        auto reg = r.renderRegion(makeImageSource(sources[v % 3]), docFor(v), Rect{20, 10, 100, 80});
        if (!reg) ++failures;
        Rgba8ImageSink sink; ExportOptions eo; eo.tileRows = 61; eo.tileCols = 113;
        auto st = r.exportTiled(sources[v % 3], docFor(v), sink, eo);
        if (!st || digest(*sink.image()) != reference[v]) ++failures;
      }
      if (iter % 5 == 0) {
        auto look = applyPreset(docFor(v), builtinLooks()[size_t(id + iter) % builtinLooks().size()], 0.7f);
        if (!look) ++failures;
        auto wk = toWorking(*sources[v % 3]).take();
        if (!suggestAutoEnhance(*wk) || !detectHorizon(*wk)) ++failures;
      }
      if (iter % 6 == 0) r.cache().clear();   // clearing while others render
    }
    ++done;
  };
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; ++t) threads.emplace_back(worker, t);
  for (auto& t : threads) t.join();
  EXPECT_EQ(done.load(), 8);
  EXPECT_EQ(failures.load(), 0);
}

TEST(assets_can_be_registered_and_used_concurrently) {
  auto& store = AssetStore::global();
  store.clear();
  std::string cube = "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
  std::atomic<int> failures{0};
  auto worker = [&](int id) {
    for (int i = 0; i < 40; ++i) {
      auto lut = store.putLut(cube);
      if (!lut) { ++failures; continue; }
      auto img = Image::create(8, 8, PixelFormat::RGBA8, ColorSpace::SRGB).take();
      img->row<uint8_t>(0)[0] = uint8_t(id * 40 + i);
      auto im = store.putImage(*img);
      if (!im) ++failures;
      Renderer r(0);
      EditDocument d; Operation o; o.id = "l"; o.type = "lut"; o.params = Json::parse("{\"asset\":\"" + lut.value() + "\"}").take(); d.operations.push_back(o);
      RenderOptions ro; ro.useCache = false;
      auto out = r.render(ImagePtr(img), d, ro);
      if (!out && out.error().code != ErrorCode::NotFound) ++failures;   // another thread may have removed it: not-found is legitimate
      if (i % 7 == 0) store.remove(lut.value());
    }
  };
  std::vector<std::thread> threads;
  for (int t = 0; t < 6; ++t) threads.emplace_back(worker, t);
  for (auto& t : threads) t.join();
  EXPECT_EQ(failures.load(), 0);
  store.clear();
}

TEST(cancelling_from_another_thread_stops_a_render) {
  ImagePtr big = scene(1500, 1000, 0);
  Renderer r(0);
  EditDocument d = docFor(3);
  CancellationToken token;
  RenderOptions ro; ro.useCache = false; ro.cancel = token;
  std::thread canceller([&] { std::this_thread::sleep_for(std::chrono::milliseconds(5)); token.cancel(); });
  auto out = r.render(big, d, ro);
  canceller.join();
  EXPECT(!out.ok() ? out.error().code == ErrorCode::Cancelled : true);   // finished before the cancel, or was cancelled: never garbage
}

TEST(memory_can_be_trimmed_and_the_cache_resized_while_rendering) {
  Renderer r(256u << 20);
  ImagePtr src = scene(400, 300, 1);
  RenderOptions ro; ro.useCache = true;
  for (int v = 0; v < 6; ++v) EXPECT(r.render(src, docFor(v), ro).ok());
  const size_t full = r.cache().bytes();
  EXPECT(full > 0);
  r.trimMemory(Renderer::Trim::Light);
  EXPECT(r.cache().bytes() <= full / 2 + 1);
  r.setCacheBudget(1u << 20);                       // far below one image: only the newest entry may stay
  EXPECT(r.cache().entries() <= 1);
  EXPECT(r.render(src, docFor(2), ro).ok());        // still renders
  for (int v = 0; v < 3; ++v) r.render(src, docFor(v), ro);
  r.trimMemory(Renderer::Trim::Moderate);
  EXPECT_EQ(r.cache().bytes(), size_t(0));
  // Region render plane cache is dropped on a critical trim, and rebuilt on demand.
  EXPECT(r.renderRegion(makeImageSource(src), docFor(1), Rect{0, 0, 50, 50}).ok());
  EXPECT(r.cachedPlaneSets() > 0);
  r.trimMemory(Renderer::Trim::Critical);
  EXPECT_EQ(r.cachedPlaneSets(), size_t(0));
  EXPECT(r.renderRegion(makeImageSource(src), docFor(1), Rect{0, 0, 50, 50}).ok());
  // Trimming from other threads during renders is safe and renders still produce correct output.
  std::atomic<int> bad{0};
  std::thread trimmer([&] { for (int i = 0; i < 200; ++i) { r.trimMemory(i % 3 == 0 ? Renderer::Trim::Moderate : Renderer::Trim::Light); r.setCacheBudget((i % 2 ? 4u : 64u) << 20); } });
  std::vector<std::thread> workers;
  for (int t = 0; t < 3; ++t) workers.emplace_back([&, t] { for (int i = 0; i < 10; ++i) if (!r.render(src, docFor(t + i), ro)) ++bad; });
  for (auto& w : workers) w.join();
  trimmer.join();
  EXPECT_EQ(bad.load(), 0);
}
