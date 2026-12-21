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

#include "color/color.h"
#include "geometry/transform.h"
#include "graph/renderer.h"

namespace lightspot {

namespace {

constexpr int kMinTileRows = 16;
constexpr int kWorkingBytesPerPixel = 16;
constexpr int kLiveImagesPerStage = 3;  // input + output + scratch planes, conservative

struct Stage {
  const OperationDef* def = nullptr;  // null: the implicit EXIF-orientation stage
  Json params;
  QuarterTransform exif;
  int inW = 0, inH = 0, outW = 0, outH = 0;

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
  long long peak = 0;
  for (const Rect& r : backwardRects(stages, band)) peak = std::max(peak, r.area());
  return static_cast<size_t>(peak) * kWorkingBytesPerPixel * kLiveImagesPerStage;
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

}  // namespace

Result<ExportStats> Renderer::exportTiled(const SourcePtr& source, const EditDocument& doc, RowSink& sink,
                                          const ExportOptions& opt) {
  if (!source) return makeError(ErrorCode::InvalidArgument, "null source image");
  if (opt.outputSpace != ColorSpace::SRGB && opt.outputSpace != ColorSpace::DisplayP3)
    return makeError(ErrorCode::InvalidArgument, "output space must be SRGB or DisplayP3");
  if (opt.cancel.cancelled()) return makeError(ErrorCode::Cancelled, "export cancelled");

  ExportStats stats;
  auto fail = [&](Error e) -> Result<ExportStats> { sink.abort(); return e; };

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
    stats.width = full.value().image->width();
    stats.height = full.value().image->height();
    stats.tiles = 1;
    stats.tileRows = stats.height;
    stats.estimatedPeakBytes = full.value().image->sizeBytes() * kLiveImagesPerStage;
    if (Status s = streamImage(*full.value().image, opt.outputSpace, sink, opt); !s) return fail(s.error());
    return stats;
  }

  // ---- compile stages
  std::vector<Stage> stages;
  int w = source->width(), h = source->height();
  if (source->orientation() != 1) {
    Stage st;
    st.exif = exifTransform(source->orientation());
    st.inW = w; st.inH = h;
    quarterOutputSize(st.exif, w, h, st.outW, st.outH);
    w = st.outW; h = st.outH;
    stages.push_back(std::move(st));
  }
  for (const PlanStep& ps : planned.value().steps) {
    Stage st;
    st.def = ps.def;
    st.params = ps.params;
    st.inW = w; st.inH = h;
    if (ps.def->geometry) ps.def->geometry->outputSize(w, h, ps.params, st.outW, st.outH);
    else { st.outW = w; st.outH = h; }
    w = st.outW; h = st.outH;
    stages.push_back(std::move(st));
  }
  stats.width = w;
  stats.height = h;

  // ---- choose the band height
  // Candidates are powers of two between kMinTileRows and the full height. Taller
  // bands cost more memory but re-process fewer halo rows; `work` measures that
  // recomputation (pixels processed per stage, relative to the band itself).
  auto bandOf = [&](int r) { return Rect{0, (h - r) / 2, w, r}; };  // interior band: the worst case
  auto work = [&](int r) {
    double total = 0;
    for (const Rect& q : backwardRects(stages, bandOf(r))) total += static_cast<double>(q.area());
    // 1.0 = every stage processes exactly the band's pixels; larger means halo / geometry overhead.
    return total / (static_cast<double>(stages.size() + 1) * w * r);
  };
  int rows = h;
  if (opt.tileRows > 0) {
    rows = std::min(h, opt.tileRows);
  } else {
    std::vector<int> cands;
    for (int r = h; r >= kMinTileRows; r /= 2) cands.push_back(r);
    if (cands.empty() || cands.back() > kMinTileRows) cands.push_back(std::min(h, kMinTileRows));
    int best = -1;
    for (int r : cands)  // largest candidate that fits (candidates are in descending order)
      if (estimateBytes(stages, bandOf(r)) <= opt.memoryBudgetBytes) { best = r; break; }
    if (best < 0) {
      // Nothing fits (huge blur margins). Minimizing memory alone would make bands so
      // thin that nearly all the work is halo recomputation, so trade the two off.
      double bestScore = 1e300;
      for (int r : cands) {
        const double score = static_cast<double>(estimateBytes(stages, bandOf(r))) * work(r);
        if (score < bestScore) { bestScore = score; best = r; }
      }
      stats.warnings.push_back("memory budget too small for this edit's neighbourhood operations; using larger bands");
    }
    rows = std::min(best, h);
  }
  stats.tileRows = rows;
  stats.estimatedPeakBytes = estimateBytes(stages, bandOf(rows));
  stats.overBudget = opt.tileRows <= 0 && stats.estimatedPeakBytes > opt.memoryBudgetBytes;
  stats.recomputeFactor = work(rows);

  if (Status s = sink.begin(w, h, opt.outputSpace); !s) return fail(s.error());

  // ---- render band by band
  for (int y0 = 0; y0 < h; y0 += rows) {
    if (opt.cancel.cancelled()) return fail(makeError(ErrorCode::Cancelled, "export cancelled"));
    const int n = std::min(rows, h - y0);
    const std::vector<Rect> rect = backwardRects(stages, Rect{0, y0, w, n});

    auto loaded = source->loadRegion(rect[0], develop);
    if (!loaded) return fail(loaded.error());
    ImagePtr img = loaded.take();

    for (size_t k = 0; k < stages.size(); ++k) {
      if (opt.cancel.cancelled()) return fail(makeError(ErrorCode::Cancelled, "export cancelled"));
      const Stage& st = stages[k];
      if (img->width() != rect[k].w || img->height() != rect[k].h)
        return fail(makeError(ErrorCode::Internal, "tile size mismatch before stage " + std::to_string(k)));

      Result<ImagePtr> next = img;
      if (!st.def) {
        auto r = applyQuarterTransform(*img, st.exif);
        if (!r) return fail(r.error());
        next = ImagePtr(r.take());
      } else if (st.def->geometry) {
        next = st.def->geometry->apply(img, rect[k], rect[k + 1], st.inW, st.inH, st.params);
      } else {
        next = st.def->apply(img, st.params, Frame{rect[k].x, rect[k].y, st.inW, st.inH});
        if (next && !(rect[k + 1] == rect[k])) {  // drop the halo
          auto c = cropPixels(*next.value(), rect[k + 1].x - rect[k].x, rect[k + 1].y - rect[k].y, rect[k + 1].w, rect[k + 1].h);
          if (!c) return fail(c.error());
          next = ImagePtr(c.take());
        }
      }
      if (!next) return fail(makeError(next.error().code, "operation stage " + std::to_string(k) + ": " + next.error().message));
      img = next.take();  // the previous tile image is released here
    }

    if (img->width() != w || img->height() != n)
      return fail(makeError(ErrorCode::Internal, "band size mismatch"));
    auto px = toRgba8(*img, opt.outputSpace);
    if (!px) return fail(px.error());
    img.reset();
    if (Status s = sink.rows(y0, n, px.value()->data(), px.value()->strideBytes()); !s) return fail(s.error());
    ++stats.tiles;
    if (opt.progress) opt.progress(static_cast<float>(y0 + n) / h);
  }

  if (Status s = sink.finish(); !s) return fail(s.error());
  return stats;
}

}  // namespace lightspot
