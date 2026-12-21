// Evaluates an EditDocument against a source image.
//
// Preview and export share the same operation semantics; they differ only in
// resolution (maxDimension) and whether intermediates are cached.
// Cache keys chain: source uid + proxy size -> op1 -> op2 ..., built from
// canonical (normalized) parameters, so editing operation N only re-runs
// operations N..end.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "base/cancel.h"
#include "graph/edit_document.h"
#include "graph/registry.h"
#include "graph/source.h"
#include "graph/render_cache.h"
#include "image-io/row_sink.h"

namespace lightspot {

struct RenderOptions {
  // Longest edge of the evaluation proxy. 0 = full resolution (export).
  int maxDimension = 0;
  // Preview: true (intermediates are cached). Export: set false to avoid
  // retaining full-resolution intermediates.
  bool useCache = true;
  CancellationToken cancel;
};

struct RenderResult {
  ImagePtr image;                    // RGBA32F, LinearSRGB, orientation applied
  std::vector<std::string> warnings; // skipped/unsupported operations
  int operationsExecuted = 0;        // nodes actually evaluated (not served from cache)
  int operationsFromCache = 0;       // leading nodes skipped thanks to a cache hit
};

struct ExportOptions {
  // Upper bound for the working set of one tile (all intermediate images of the
  // stage chain). Tiles shrink until the estimate fits; if even the smallest tile
  // cannot (very large blur radii), it is used anyway and ExportStats says so.
  size_t memoryBudgetBytes = 256ull << 20;
  int tileRows = 0;  // force a tile height (mainly for tests); 0 = derive from the budget
  ColorSpace outputSpace = ColorSpace::SRGB;
  CancellationToken cancel;
  std::function<void(float)> progress;  // 0..1, called after each tile
};

struct ExportStats {
  int width = 0, height = 0;
  int tiles = 0;
  int tileRows = 0;
  size_t estimatedPeakBytes = 0;
  double recomputeFactor = 1.0;  // work relative to an overhead-free export (1 = none; grows with halos/rotation)
  bool overBudget = false;     // smallest possible tile still exceeded the budget
  bool usedFallback = false;   // an operation was not tile-capable: rendered whole-image
  std::vector<std::string> warnings;
};

class Renderer {
 public:
  explicit Renderer(size_t cacheBytes = 256ull << 20,
                    const OperationRegistry& registry = OperationRegistry::builtin())
      : registry_(registry), cache_(cacheBytes) {}

  Result<RenderResult> render(const SourcePtr& source, const EditDocument& doc,
                              const RenderOptions& options = {});
  Result<RenderResult> render(const ImagePtr& source, const EditDocument& doc,
                              const RenderOptions& options = {}) {
    return render(makeImageSource(source), doc, options);
  }

  // Renders at full resolution in horizontal tiles and streams the result to
  // `sink` band by band, so memory use is bounded by the budget instead of the
  // image size. The result is identical to render() (up to 8-bit rounding).
  // On failure or cancellation the sink is aborted.
  Result<ExportStats> exportTiled(const SourcePtr& source, const EditDocument& doc, RowSink& sink,
                                  const ExportOptions& options = {});
  Result<ExportStats> exportTiled(const ImagePtr& source, const EditDocument& doc, RowSink& sink,
                                  const ExportOptions& options = {}) {
    return exportTiled(makeImageSource(source), doc, sink, options);
  }

  RenderCache& cache() { return cache_; }

 private:
  struct PlanStep {
    const Operation* op;
    const OperationDef* def;
    Json params;   // normalized
    uint64_t key;  // cache key of this node's output
  };
  struct Plan {
    std::vector<PlanStep> steps;
    Json develop;  // normalized parameters of the source operation (RAW develop); null for raster sources
    uint64_t baseKey = 0;  // cache key of the base image (source + proxy size + develop parameters)
  };
  // Resolves enabled, known, non-identity operations; unknown/newer ones become warnings.
  // `isRaw` decides whether a source operation is honoured or reported as ignored.
  Result<Plan> plan(const EditDocument& doc, uint64_t baseKey, bool isRaw, std::vector<std::string>& warnings) const;

  Result<ImagePtr> buildBase(const SourcePtr& source, const Json& develop, int maxDimension);

  const OperationRegistry& registry_;
  RenderCache cache_;
};

}  // namespace lightspot
