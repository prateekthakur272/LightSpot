// Evaluates an EditDocument against a source image.
//
// Preview and export share the same operation semantics; they differ only in
// resolution (maxDimension) and whether intermediates are cached.
// Cache keys chain: source uid + proxy size -> op1 -> op2 ..., built from
// canonical (normalized) parameters, so editing operation N only re-runs
// operations N..end.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <mutex>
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
  // Run per-pixel operations on the GPU (Vulkan, gpu/gpu_filters.h) for interactive preview. The GPU agrees with the
  // CPU to within a few 8-bit levels, not bit for bit; exports always use the CPU.
  //   Off:    CPU only.
  //   Auto:   use the GPU for runs of consecutive supported operations that are expected to beat the CPU, taking
  //           the image transfer into account (gpuWorthIt()); everything else, or no Vulkan, stays on the CPU.
  //   Always: every supported operation on the GPU (tests, benchmarks).
  enum class Gpu { Off, Auto, Always };
  Gpu gpu = Gpu::Off;
  CancellationToken cancel;
};

struct RenderResult {
  ImagePtr image;                    // RGBA32F, LinearSRGB, orientation applied
  std::vector<std::string> warnings; // skipped/unsupported operations
  int operationsExecuted = 0;        // nodes actually evaluated (not served from cache)
  int operationsFromCache = 0;       // leading nodes skipped thanks to a cache hit
  int gpuOperations = 0;             // nodes that ran on the GPU (RenderOptions::gpu)
};

struct ExportOptions {
  // Upper bound for the working set of one tile (all intermediate images of the
  // stage chain). Tiles shrink until the estimate fits; if even the smallest tile
  // cannot (very large blur radii), it is used anyway and ExportStats says so.
  size_t memoryBudgetBytes = 256ull << 20;
  int tileRows = 0;  // force a tile height (mainly for tests); 0 = derive from the budget
  int tileCols = 0;  // force a tile width (tests); 0 = derive from the budget (full width unless margins are too big)
  ColorSpace outputSpace = ColorSpace::SRGB;
  // Longest edge of the *output*. 0 = full resolution (tiled, bounded memory). A smaller value renders
  // from a downscaled copy of the source, so memory stays proportional to the output size; an output
  // that is already no larger than this is exported at full resolution unchanged.
  int maxDimension = 0;
  // Embed the source file's EXIF (camera, exposure, date, ...) in the output, corrected for the edit:
  // orientation reset, new pixel size, thumbnail removed. Only JPEG and PNG outputs carry it, and only
  // JPEG sources provide it. stripLocation removes the GPS position (and its data) as well. XMP (JPEG, PNG) and
  // IPTC (JPEG) travel with it, corrected the same way; they can name places, so stripLocation drops them entirely.
  bool keepMetadata = true;
  bool stripLocation = false;
  CancellationToken cancel;
  std::function<void(float)> progress;  // 0..1, called after each tile
};

struct ExportStats {
  int width = 0, height = 0;
  int tiles = 0;
  int tileRows = 0;
  int tileCols = 0;
  int planePasses = 0;           // streaming passes that built whole-image low-pass planes (large-radius operations)
  size_t estimatedPeakBytes = 0;
  double recomputeFactor = 1.0;  // work relative to an overhead-free export (1 = none; grows with halos/rotation)
  bool overBudget = false;     // smallest possible tile still exceeded the budget
  bool usedFallback = false;   // an operation was not tile-capable: rendered whole-image
  bool downscaled = false;     // rendered from a downscaled source because of ExportOptions::maxDimension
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

  // Full-resolution pixels of `region` (output coordinates of the finished image, i.e. 100% zoom), as
  // linear RGBA32F. Only the part of the source that region depends on is read, so a small window of a
  // huge photo is cheap. Equals the same rectangle of a full render(). Operations that cannot be tiled
  // fall back to a whole-image render (reported in `warnings`, when given). The region is clipped to the
  // image; it must overlap it. Use outputSize() to learn the bounds.
  Result<ImagePtr> renderRegion(const SourcePtr& source, const EditDocument& doc, const Rect& region,
                                const CancellationToken& cancel = {}, std::vector<std::string>* warnings = nullptr);

  // Size of the finished image at full resolution (orientation, crop, expand, ... applied).
  Result<std::pair<int, int>> outputSize(const SourcePtr& source, const EditDocument& doc) const;

  RenderCache& cache() { return cache_; }

  // Reacts to memory pressure: how hard to cut back. The assets (LUTs, overlay images) and running renders are untouched; results
  // are simply recomputed when needed again.
  //   Light:    keep at most half of the render cache.
  //   Moderate: drop the whole render cache.
  //   Critical: also drop the low-pass plane cache of renderRegion.
  enum class Trim { Light, Moderate, Critical };
  void trimMemory(Trim level);
  // Sets the render cache budget in bytes (evicts at once if it shrinks). The default is 256 MiB: lower it on small devices.
  void setCacheBudget(size_t bytes) { cache_.setMaxBytes(bytes); }
  // Number of edits whose low-pass planes are cached for renderRegion (diagnostics, tests).
  size_t cachedPlaneSets() { std::lock_guard<std::mutex> lock(planeMutex_); return planeCache_.size(); }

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
  // Low-pass planes of recent edits, for renderRegion (keyed by source and operation chain).
  std::map<uint64_t, std::shared_ptr<LowPassSet>> planeCache_;
  std::mutex planeMutex_;
};

}  // namespace lightspot
