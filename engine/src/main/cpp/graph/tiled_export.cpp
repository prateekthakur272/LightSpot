// Tiled (band-wise) full-resolution export.
//
// The edit is compiled into a chain of stages. For every output band we walk the
// chain backwards to find which region each stage must read (adding halos for
// neighbourhood operations and inverting geometry), load only that region of the
// source, then run the stages forwards on the shrinking regions. Because each
// operation is given its Frame, a band renders exactly like the same rows of a
// whole-image render.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>

#include "base/hash.h"
#include "color/color.h"
#include "filters/creative.h"
#include "geometry/resample.h"
#include "geometry/transform.h"
#include "image-io/exif.h"
#include "graph/renderer.h"

namespace lightspot {

namespace {

constexpr int kMinTileRows = 16;
constexpr int kMinTileCols = 128;
constexpr int kWorkingBytesPerPixel = 16;
constexpr int kLiveImagesPerStage = 3;  // input + output + scratch planes, conservative

struct Stage {
  const OperationDef* def = nullptr;  // null: the implicit EXIF-orientation stage
  Json params;
  QuarterTransform exif;
  int inW = 0, inH = 0, outW = 0, outH = 0;
  // Whole-image low-pass planes this stage reads (see image/lowpass.h): requested at compile time, filled by
  // computePlanes() before any tile runs. For a `local` stage these are all its nested operations' planes.
  std::vector<PlaneRequest> requests;
  std::shared_ptr<LowPassSet> planes;
  int planeBase = 0;   // where this stage's planes start inside `planes` (non-zero for nested operations)
  uint64_t key = 0;    // render-cache chain key of this stage's output (0 for the EXIF stage)

  bool isGeometry() const { return def == nullptr || def->geometry.has_value(); }
  int halo() const { return (def && def->halo) ? std::max(0, def->halo(params, inW, inH)) : 0; }

  // Region of this stage's input needed to produce `out`.
  Rect inputRect(const Rect& out) const {
    if (!def) return quarterInputRect(exif, out, inW, inH);
    if (def->geometry) return def->geometry->inputRect(out, inW, inH, params);
    return out.expanded(halo(), inW, inH);
  }
};

// Rectangles r[0..n]: r[k] is the region of stage k's input; r[n] is the output band.
std::vector<Rect> backwardRects(const std::vector<Stage>& stages, const Rect& band) {
  std::vector<Rect> r(stages.size() + 1);
  r.back() = band;
  for (size_t k = stages.size(); k-- > 0;) r[k] = stages[k].inputRect(r[k + 1]);
  return r;
}

size_t estimateBytes(const std::vector<Stage>& stages, const Rect& band) {
  const std::vector<Rect> rects = backwardRects(stages, band);
  constexpr long long kBase = kWorkingBytesPerPixel * kLiveImagesPerStage;
  long long peak = rects.back().area() * kBase;
  for (size_t k = 0; k < stages.size(); ++k) {
    const long long scratch = stages[k].def ? stages[k].def->scratchBytesPerPixel : 0;   // filters with big temporary planes
    peak = std::max(peak, rects[k].area() * (kBase + scratch));
  }
  return static_cast<size_t>(peak);
}

// Streams an already complete image to the sink (fallback path).
Status streamImage(const Image& img, ColorSpace space, RowSink& sink, const ExportOptions& opt) {
  if (Status s = sink.begin(img.width(), img.height(), space); !s) return s;
  const int rows = std::max(1, std::min(img.height(), (16 << 20) / std::max(1, img.width() * 4)));
  for (int y = 0; y < img.height(); y += rows) {
    if (opt.cancel.cancelled()) return makeError(ErrorCode::Cancelled, "export cancelled");
    const int n = std::min(rows, img.height() - y);
    auto band = cropPixels(img, 0, y, img.width(), n);
    if (!band) return band.error();
    auto px = toRgba8(*band.value(), space);
    if (!px) return px.error();
    if (Status s = sink.rows(y, n, px.value()->data(), px.value()->strideBytes()); !s) return s;
    if (opt.progress) opt.progress(static_cast<float>(y + n) / img.height());
  }
  return sink.finish();
}

// Stage chain for the planned operations (plus the implicit EXIF stage); `w`,`h` start as the source size
// and end as the output size.
template <class Steps>
std::vector<Stage> compileStages(const SourcePtr& source, const Steps& steps, int& w, int& h) {
  std::vector<Stage> stages;
  w = source->width();
  h = source->height();
  if (source->orientation() != 1) {
    Stage st;
    st.exif = exifTransform(source->orientation());
    st.inW = w; st.inH = h;
    quarterOutputSize(st.exif, w, h, st.outW, st.outH);
    w = st.outW; h = st.outH;
    stages.push_back(std::move(st));
  }
  for (const auto& ps : steps) {
    Stage st;
    st.def = ps.def;
    st.params = ps.params;
    st.inW = w; st.inH = h;
    if (ps.def->geometry) ps.def->geometry->outputSize(w, h, ps.params, st.outW, st.outH);
    else { st.outW = w; st.outH = h; }
    st.key = ps.key;
    if (ps.def->planes) {
      st.requests = ps.def->planes(ps.params, st.inW, st.inH);
      if (!st.requests.empty()) {
        st.planes = std::make_shared<LowPassSet>();
        st.planes->planes.resize(st.requests.size());
      }
    }
    w = st.outW; h = st.outH;
    stages.push_back(std::move(st));
  }
  return stages;
}

// Renders the output rectangle `out` (output coordinates): loads only the source region it needs and runs the
// stages on the shrinking regions. `rect` = backwardRects(stages, out).
Result<ImagePtr> runStages(const std::vector<Stage>& stages, const std::vector<Rect>& rect, const SourcePtr& source,
                           const Json& develop, const CancellationToken& cancel) {
  auto loaded = source->loadRegion(rect[0], develop);
  if (!loaded) return loaded.error();
  ImagePtr img = loaded.take();
  for (size_t k = 0; k < stages.size(); ++k) {
    if (cancel.cancelled()) return makeError(ErrorCode::Cancelled, "render cancelled");
    const Stage& st = stages[k];
    if (img->width() != rect[k].w || img->height() != rect[k].h)
      return makeError(ErrorCode::Internal, "tile size mismatch before stage " + std::to_string(k));

    Result<ImagePtr> next = img;
    if (!st.def) {
      auto r = applyQuarterTransform(*img, st.exif);
      if (!r) return r.error();
      next = ImagePtr(r.take());
    } else if (st.def->geometry) {
      next = st.def->geometry->apply(img, rect[k], rect[k + 1], st.inW, st.inH, st.params);
    } else {
      next = st.def->apply(img, st.params, Frame{rect[k].x, rect[k].y, st.inW, st.inH, st.planes.get(), st.planeBase});
      if (next && !(rect[k + 1] == rect[k])) {  // drop the halo
        auto c = cropPixels(*next.value(), rect[k + 1].x - rect[k].x, rect[k + 1].y - rect[k].y, rect[k + 1].w, rect[k + 1].h);
        if (!c) return c.error();
        next = ImagePtr(c.take());
      }
    }
    if (!next) return makeError(next.error().code, "operation stage " + std::to_string(k) + ": " + next.error().message);
    img = next.take();  // the previous tile image is released here
  }
  return img;
}

// ---- choosing the tile shape
// Tiles are `rows` high and `cols` wide; a band of `rows` full-width rows is cut into column segments when that
// is what it takes to fit the budget. Neighbourhood operations need a margin on every side, so a wide band of a
// very large image can cost more in margin than in picture: narrower tiles trade memory for recomputed margin.
// `work` measures that recomputation (pixels processed per stage, relative to the tile itself). Candidates are
// powers of two.
struct TileShape {
  int rows = 0, cols = 0;
  size_t estimate = 0;      // bytes, a true upper bound of the live pixel memory of one tile
  double work = 1.0;
  bool overBudget = false;  // nothing fit: the cheapest compromise was taken
};

TileShape chooseTile(const std::vector<Stage>& stages, int w, int h, size_t budget, int forceRows, int forceCols) {
  auto tileOf = [&](int r, int c) { return Rect{(w - c) / 2, (h - r) / 2, c, r}; };  // interior tile: the worst case
  auto work = [&](int r, int c) {
    double total = 0;
    for (const Rect& q : backwardRects(stages, tileOf(r, c))) total += static_cast<double>(q.area());
    // 1.0 = every stage processes exactly the tile's pixels; larger means halo / geometry overhead.
    return total / (static_cast<double>(stages.size() + 1) * c * r);
  };
  // Float working images, plus the 8-bit output of the tile and, when a band is cut into segments, the band
  // buffer they are assembled in.
  auto bytes = [&](int r, int c) {
    return estimateBytes(stages, tileOf(r, c)) + static_cast<size_t>(c) * r * 4 + (c < w ? static_cast<size_t>(w) * r * 4 : 0);
  };
  TileShape t;
  t.rows = h; t.cols = w;
  if (forceRows > 0 || forceCols > 0) {
    if (forceRows > 0) t.rows = std::min(h, forceRows);
    if (forceCols > 0) t.cols = std::min(w, forceCols);
  } else {
    std::vector<int> rowCands, colCands;
    for (int r = h; r >= kMinTileRows; r /= 2) rowCands.push_back(r);
    if (rowCands.empty() || rowCands.back() > kMinTileRows) rowCands.push_back(std::min(h, kMinTileRows));
    for (int c = w; c >= kMinTileCols; c /= 2) colCands.push_back(c);
    if (colCands.empty() || colCands.back() > kMinTileCols) colCands.push_back(std::min(w, kMinTileCols));
    int bestR = -1, bestC = -1;
    double bestWork = 1e300;
    for (int c : colCands) {  // for each width, the tallest tile that fits; keep the cheapest overall
      for (int r : rowCands) {
        if (bytes(r, c) > budget) continue;
        const double wk = work(r, c);
        // Full width wins unless a narrower tile does clearly less work (fewer, simpler tiles).
        if (wk < bestWork * (c < w ? 0.9 : 1.0)) { bestR = r; bestC = c; bestWork = wk; }
        break;
      }
    }
    if (bestR < 0) {
      // Nothing fits (huge margins, tiny budget). Minimizing memory alone would make tiles so thin that nearly
      // all the work is margin recomputation, so trade the two off.
      double bestScore = 1e300;
      for (int c : colCands)
        for (int r : rowCands) {
          const double score = static_cast<double>(bytes(r, c)) * work(r, c);
          if (score < bestScore) { bestScore = score; bestR = r; bestC = c; }
        }
      t.overBudget = true;
    }
    t.rows = std::min(bestR, h);
    t.cols = std::min(bestC, w);
  }
  t.estimate = bytes(t.rows, t.cols);
  t.work = work(t.rows, t.cols);
  return t;
}

// ---- whole-image low-pass planes
// Operations with a very large blur radius read their low-frequency layer from a plane built from the entire
// image (image/lowpass.h). A plane of stage k is built by streaming the image through stages 0..k-1 in tiles
// and averaging each tile into the plane's reduced grid, so memory stays bounded, and each tile of the real
// render then needs no margin for it. A `local` stage whose nested operations need planes is handled one nested
// operation at a time, running the nested chain up to that operation (unmasked) as extra stages.
using PlaneCacheMap = std::map<uint64_t, std::shared_ptr<LowPassSet>>;

struct PlaneJobs {
  int total = 0, done = 0;   // for progress
};

// Streams the image through `chain` (whose output is w x h) and builds one plane per request.
Status runPlaneJob(const std::vector<Stage>& chain, int w, int h, const std::vector<PlaneRequest>& reqs, const SourcePtr& source,
                   const Json& develop, const CancellationToken& cancel, size_t budget, LowPassSet& out, int base) {
  std::vector<LowPassBuilder> builders;
  for (const PlaneRequest& r : reqs) builders.emplace_back(r, w, h);
  const TileShape t = chooseTile(chain, w, h, budget, 0, 0);
  for (int y0 = 0; y0 < h; y0 += t.rows) {
    const int n = std::min(t.rows, h - y0);
    for (int x0 = 0; x0 < w; x0 += t.cols) {
      if (cancel.cancelled()) return makeError(ErrorCode::Cancelled, "export cancelled");
      const int sw = std::min(t.cols, w - x0);
      auto img = runStages(chain, backwardRects(chain, Rect{x0, y0, sw, n}), source, develop, cancel);
      if (!img) return img.error();
      for (LowPassBuilder& b : builders) b.add(*img.value(), x0, y0);
    }
  }
  for (size_t i = 0; i < builders.size(); ++i) out.planes[static_cast<size_t>(base) + i] = builders[i].finish();
  return Status::Ok();
}

int countPlaneJobs(const std::vector<Stage>& stages) {
  int jobs = 0;
  for (const Stage& st : stages) {
    if (st.requests.empty()) continue;
    if (st.def && st.def->type == "local") {
      for (const Json& o : st.params["operations"].items()) {
        const OperationDef* d = OperationRegistry::builtin().find(o["type"].string());
        if (d && d->planes && !d->planes(o["parameters"], st.inW, st.inH).empty()) ++jobs;
      }
    } else {
      ++jobs;
    }
  }
  return jobs;
}

// Fills every stage's planes, in order (later stages' jobs read earlier stages' planes). With a cache, planes of a
// stage whose chain key is known are reused and new ones are stored under hash(salt, stage key).
Status computePlanes(std::vector<Stage>& stages, const SourcePtr& source, const Json& develop, const CancellationToken& cancel,
                     size_t budget, PlaneCacheMap* cache, std::mutex* cacheMutex, uint64_t salt, PlaneJobs* progress,
                     const std::function<void()>& onJobDone) {
  for (size_t k = 0; k < stages.size(); ++k) {
    Stage& st = stages[k];
    if (st.requests.empty()) continue;
    const uint64_t cacheKey = hashCombine(salt, st.key);
    if (cache) {
      std::lock_guard<std::mutex> lock(*cacheMutex);
      auto it = cache->find(cacheKey);
      if (it != cache->end() && it->second->planes.size() == st.requests.size()) {
        st.planes = it->second;
        continue;
      }
    }
    std::vector<Stage> prefix(stages.begin(), stages.begin() + static_cast<std::ptrdiff_t>(k));
    if (st.def && st.def->type == "local") {
      // Nested operation j needs the image after nested operations 0..j-1: append them as unmasked stages.
      int base = 0;
      for (const Json& o : st.params["operations"].items()) {
        const OperationDef* d = OperationRegistry::builtin().find(o["type"].string());
        if (!d) continue;
        std::vector<PlaneRequest> reqs = d->planes ? d->planes(o["parameters"], st.inW, st.inH) : std::vector<PlaneRequest>{};
        if (!reqs.empty()) {
          if (Status s = runPlaneJob(prefix, st.inW, st.inH, reqs, source, develop, cancel, budget, *st.planes, base); !s) return s;
          if (onJobDone) onJobDone();
        }
        Stage v;   // this nested operation as a stage, for the jobs of the operations after it
        v.def = d; v.params = o["parameters"];
        v.inW = v.outW = st.inW; v.inH = v.outH = st.inH;
        v.requests = reqs; v.planes = st.planes; v.planeBase = base;
        prefix.push_back(std::move(v));
        base += static_cast<int>(reqs.size());
      }
    } else {
      if (Status s = runPlaneJob(prefix, st.inW, st.inH, st.requests, source, develop, cancel, budget, *st.planes, 0); !s) return s;
      if (onJobDone) onJobDone();
    }
    if (cache) {
      std::lock_guard<std::mutex> lock(*cacheMutex);
      if (cache->size() >= 32) cache->clear();   // planes are small, but the keys are unbounded: keep it simple
      (*cache)[cacheKey] = st.planes;
    }
  }
  (void)progress;
  return Status::Ok();
}

}  // namespace

Result<ExportStats> Renderer::exportTiled(const SourcePtr& source, const EditDocument& doc, RowSink& sink,
                                          const ExportOptions& opt) {
  if (!source) return makeError(ErrorCode::InvalidArgument, "null source image");
  if (opt.outputSpace != ColorSpace::SRGB && opt.outputSpace != ColorSpace::DisplayP3)
    return makeError(ErrorCode::InvalidArgument, "output space must be SRGB or DisplayP3");
  if (opt.cancel.cancelled()) return makeError(ErrorCode::Cancelled, "export cancelled");

  ExportStats stats;
  auto fail = [&](Error e) -> Result<ExportStats> { sink.abort(); return e; };
  // Hands the sink the source's EXIF, corrected for the finished image size.
  auto giveMetadata = [&](int w, int h) {
    if (!opt.keepMetadata) return;
    std::vector<uint8_t> exif = source->exif() ? exifForExport(*source->exif(), w, h, opt.stripLocation) : std::vector<uint8_t>{};
    if (!exif.empty()) sink.setExif(std::move(exif));
    if (opt.stripLocation) return;  // XMP / IPTC can carry place names and GPS: drop them with the location
    if (source->xmp()) {
      std::vector<uint8_t> xmp = xmpForExport(*source->xmp(), w, h);
      if (!xmp.empty()) sink.setXmp(std::move(xmp));
    }
    if (source->iptc()) sink.setIptc(*source->iptc());
  };

  auto planned = plan(doc, 0, source->isRaw(), stats.warnings);
  if (!planned) return fail(planned.error());
  const Json develop = planned.value().develop;

  bool allTileable = true;
  for (const PlanStep& s : planned.value().steps) allTileable = allTileable && s.def->tileable;

  // Fallback: some operation cannot be evaluated per tile.
  if (!allTileable) {
    stats.usedFallback = true;
    stats.warnings.push_back("an operation does not support tiling; exported by whole-image rendering");
    RenderOptions ro;
    ro.useCache = false;
    ro.cancel = opt.cancel;
    auto full = render(source, doc, ro);
    if (!full) return fail(full.error());
    ImagePtr whole = full.value().image;
    if (opt.maxDimension > 0 && std::max(whole->width(), whole->height()) > opt.maxDimension) {
      const double k = static_cast<double>(opt.maxDimension) / std::max(whole->width(), whole->height());
      auto small = resize(*whole, std::max(1, static_cast<int>(std::lround(whole->width() * k))),
                          std::max(1, static_cast<int>(std::lround(whole->height() * k))));
      if (!small) return fail(small.error());
      whole = ImagePtr(small.take());
      stats.downscaled = true;
    }
    stats.width = whole->width();
    stats.height = whole->height();
    stats.tiles = 1;
    stats.tileRows = stats.height;
    stats.estimatedPeakBytes = whole->sizeBytes() * kLiveImagesPerStage;
    giveMetadata(stats.width, stats.height);
    if (Status s = streamImage(*whole, opt.outputSpace, sink, opt); !s) return fail(s.error());
    return stats;
  }

  // ---- compile stages
  int w = 0, h = 0;
  std::vector<Stage> stages = compileStages(source, planned.value().steps, w, h);
  stats.width = w;
  stats.height = h;

  // ---- reduced-size output: render from a downscaled source instead of tiling the full-size image
  if (opt.maxDimension > 0 && std::max(w, h) > opt.maxDimension) {
    const double k = static_cast<double>(opt.maxDimension) / std::max(w, h);
    const int outW = std::max(1, static_cast<int>(std::lround(w * k))), outH = std::max(1, static_cast<int>(std::lround(h * k)));
    // The proxy limit applies to the (oriented) source, not to the cropped result.
    const int srcLong = std::max(source->width(), source->height());
    RenderOptions ro;
    ro.maxDimension = std::max(1, static_cast<int>(std::lround(srcLong * k)));
    ro.useCache = false;
    ro.cancel = opt.cancel;
    auto proxy = render(source, doc, ro);
    if (!proxy) return fail(proxy.error());
    ImagePtr img = proxy.value().image;
    if (img->width() != outW || img->height() != outH) {
      auto fitted = resize(*img, outW, outH);
      if (!fitted) return fail(fitted.error());
      img = ImagePtr(fitted.take());
    }
    stats.downscaled = true;
    stats.width = img->width();
    stats.height = img->height();
    stats.tiles = 1;
    stats.tileRows = stats.height;
    stats.estimatedPeakBytes = img->sizeBytes() * kLiveImagesPerStage;
    for (auto& wmsg : proxy.value().warnings) stats.warnings.push_back(wmsg);
    giveMetadata(stats.width, stats.height);
    if (Status s = streamImage(*img, opt.outputSpace, sink, opt); !s) return fail(s.error());
    return stats;
  }

  // ---- whole-image low-pass planes for large-radius operations (one streaming pass each)
  const int planeJobs = countPlaneJobs(stages);
  int planeJobsDone = 0;
  if (planeJobs > 0) {
    stats.planePasses = planeJobs;
    auto onJob = [&]() {
      ++planeJobsDone;
      if (opt.progress) opt.progress(0.5f * static_cast<float>(planeJobsDone) / planeJobs);   // the planes are the first half
    };
    if (Status s = computePlanes(stages, source, develop, opt.cancel, opt.memoryBudgetBytes, nullptr, nullptr, 0, nullptr, onJob); !s)
      return fail(s.error().code == ErrorCode::Cancelled ? makeError(ErrorCode::Cancelled, "export cancelled") : s.error());
  }
  const float progressBase = planeJobs > 0 ? 0.5f : 0.0f, progressSpan = 1.0f - progressBase;

  // ---- choose the tile shape
  const TileShape shape = chooseTile(stages, w, h, opt.memoryBudgetBytes, opt.tileRows, opt.tileCols);
  const int rows = shape.rows, cols = shape.cols;
  if (shape.overBudget) stats.warnings.push_back("memory budget too small for this edit's neighbourhood operations; using larger tiles");
  stats.tileRows = rows;
  stats.tileCols = cols;
  stats.estimatedPeakBytes = shape.estimate;
  stats.overBudget = shape.overBudget && opt.tileRows <= 0 && opt.tileCols <= 0;
  stats.recomputeFactor = shape.work;

  giveMetadata(w, h);
  if (Status s = sink.begin(w, h, opt.outputSpace); !s) return fail(s.error());

  // ---- render band by band, each band in column segments
  auto cancelled = [&]() { return makeError(ErrorCode::Cancelled, "export cancelled"); };
  for (int y0 = 0; y0 < h; y0 += rows) {
    if (opt.cancel.cancelled()) return fail(cancelled());
    const int n = std::min(rows, h - y0);

    MutableImagePtr bandPixels;  // only needed when a band is assembled from several segments
    for (int x0 = 0; x0 < w; x0 += cols) {
      if (opt.cancel.cancelled()) return fail(cancelled());
      const int sw = std::min(cols, w - x0);
      const std::vector<Rect> rect = backwardRects(stages, Rect{x0, y0, sw, n});
      auto rendered = runStages(stages, rect, source, develop, opt.cancel);
      if (!rendered) return fail(rendered.error().code == ErrorCode::Cancelled ? cancelled() : rendered.error());
      ImagePtr img = rendered.take();
      if (img->width() != sw || img->height() != n) return fail(makeError(ErrorCode::Internal, "tile size mismatch"));
      auto px = toRgba8(*img, opt.outputSpace);
      if (!px) return fail(px.error());
      img.reset();
      ++stats.tiles;
      if (sw == w) {  // the whole band in one piece
        if (Status s = sink.rows(y0, n, px.value()->data(), px.value()->strideBytes()); !s) return fail(s.error());
        break;
      }
      if (!bandPixels) {
        auto b = Image::create(w, n, PixelFormat::RGBA8, opt.outputSpace);
        if (!b) return fail(b.error());
        bandPixels = b.take();
      }
      for (int y = 0; y < n; ++y)
        std::memcpy(bandPixels->row<uint8_t>(y) + static_cast<size_t>(x0) * 4, px.value()->row<uint8_t>(y), static_cast<size_t>(sw) * 4);
      if (opt.progress) opt.progress(progressBase + progressSpan * (static_cast<float>(y0) + n * static_cast<float>(x0 + sw) / w) / h);
    }
    if (bandPixels)
      if (Status s = sink.rows(y0, n, bandPixels->data(), bandPixels->strideBytes()); !s) return fail(s.error());
    if (opt.progress) opt.progress(progressBase + progressSpan * static_cast<float>(y0 + n) / h);
  }

  if (Status s = sink.finish(); !s) return fail(s.error());
  return stats;
}

Result<ImagePtr> Renderer::renderRegion(const SourcePtr& source, const EditDocument& doc, const Rect& region,
                                        const CancellationToken& cancel, std::vector<std::string>* warnings) {
  if (!source) return makeError(ErrorCode::InvalidArgument, "null source image");
  if (cancel.cancelled()) return makeError(ErrorCode::Cancelled, "render cancelled");
  std::vector<std::string> localWarnings;
  std::vector<std::string>& warn = warnings ? *warnings : localWarnings;

  auto planned = plan(doc, 0, source->isRaw(), warn);
  if (!planned) return planned.error();
  bool allTileable = true;
  for (const PlanStep& s : planned.value().steps) allTileable = allTileable && s.def->tileable;

  auto bad = [&](int w, int h) {
    return region.x < 0 || region.y < 0 || region.w <= 0 || region.h <= 0 || region.x >= w || region.y >= h
               ? makeError(ErrorCode::InvalidArgument, "region lies outside the image (" + std::to_string(w) + "x" + std::to_string(h) + ")")
               : Error{};
  };
  if (!allTileable) {  // some operation needs the whole image: render it and cut the region out
    warn.push_back("an operation does not support tiling; rendered whole-image to produce the region");
    RenderOptions ro;
    ro.useCache = false;
    ro.cancel = cancel;
    auto full = render(source, doc, ro);
    if (!full) return full.error();
    const Image& img = *full.value().image;
    if (region.x < 0 || region.y < 0 || region.w <= 0 || region.h <= 0 || region.x >= img.width() || region.y >= img.height())
      return bad(img.width(), img.height());
    const Rect clipped = region.expanded(0, img.width(), img.height());
    auto crop = cropPixels(img, clipped.x, clipped.y, clipped.w, clipped.h);
    if (!crop) return crop.error();
    return ImagePtr(crop.take());
  }

  int w = 0, h = 0;
  std::vector<Stage> stages = compileStages(source, planned.value().steps, w, h);
  if (region.x < 0 || region.y < 0 || region.w <= 0 || region.h <= 0 || region.x >= w || region.y >= h) return bad(w, h);
  const Rect clipped = region.expanded(0, w, h);
  // Large-radius operations read whole-image planes: built once per edit (one streaming pass) and then reused,
  // so panning a 100% view does not repeat the pass.
  if (Status s = computePlanes(stages, source, planned.value().develop, cancel, 256ull << 20, &planeCache_, &planeMutex_,
                               source->uid(), nullptr, nullptr);
      !s)
    return s.error();
  return runStages(stages, backwardRects(stages, clipped), source, planned.value().develop, cancel);
}

Result<std::pair<int, int>> Renderer::outputSize(const SourcePtr& source, const EditDocument& doc) const {
  if (!source) return makeError(ErrorCode::InvalidArgument, "null source image");
  std::vector<std::string> warnings;
  auto planned = plan(doc, 0, source->isRaw(), warnings);
  if (!planned) return planned.error();
  int w = source->width(), h = source->height();
  if (source->orientation() != 1) { int ow, oh; quarterOutputSize(exifTransform(source->orientation()), w, h, ow, oh); w = ow; h = oh; }
  for (const PlanStep& ps : planned.value().steps) {
    if (ps.def->geometry) { int ow, oh; ps.def->geometry->outputSize(w, h, ps.params, ow, oh); w = ow; h = oh; }
    else if (ps.def->type == "expand") {  // not a tiled geometry stage, but it changes the size
      int ow, oh;
      ExpandParams p; p.left = float(ps.params["left"].number()); p.top = float(ps.params["top"].number());
      p.right = float(ps.params["right"].number()); p.bottom = float(ps.params["bottom"].number());
      expandedSize(p, w, h, ow, oh); w = ow; h = oh;
    }
  }
  return std::make_pair(w, h);
}

void Renderer::trimMemory(Trim level) {
  switch (level) {
    case Trim::Light: cache_.trimTo(cache_.bytes() / 2); break;
    case Trim::Moderate: cache_.clear(); break;
    case Trim::Critical: {
      cache_.clear();
      std::lock_guard<std::mutex> lock(planeMutex_);
      planeCache_.clear();
      break;
    }
  }
}

}  // namespace lightspot
