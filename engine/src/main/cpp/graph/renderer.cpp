#include "graph/renderer.h"
#include "gpu/gpu_filters.h"

#include <algorithm>
#include <cmath>

#include "base/hash.h"
#include "color/color.h"
#include "geometry/resample.h"
#include "geometry/transform.h"

namespace lightspot {

namespace {
// Bump when the meaning of an existing operation changes, to invalidate caches.
constexpr const char* kPipelineVersion = "lightspot.render.1";
}  // namespace

Result<Renderer::Plan> Renderer::plan(const EditDocument& doc, uint64_t key, bool isRaw,
                                      std::vector<std::string>& warnings) const {
  Plan plan;

  // Pass 1: the source operation (RAW development) decides what the base image is, so it
  // must be known before any step key is derived. The last enabled one wins.
  const OperationDef* developDef = nullptr;
  for (const auto& [type, def] : registry_.all()) if (def.sourceOp) { developDef = &def; break; }
  for (const Operation& op : doc.operations) {
    const OperationDef* def = registry_.find(op.type);
    if (!op.enabled || !def || !def->sourceOp || op.version > def->version) continue;
    auto norm = def->normalize(op.version < def->version && def->migrate ? def->migrate(op.params, op.version) : op.params);
    if (!norm) return makeError(ErrorCode::InvalidArgument, "operation '" + op.id + "': " + norm.error().message);
    if (isRaw) plan.develop = norm.take();
    else warnings.push_back("'" + op.type + "' (" + op.id + ") applies to RAW sources only; ignored");
  }
  if (isRaw && plan.develop.isNull() && developDef) {  // no develop operation: defaults, so keys stay stable
    auto n = developDef->normalize(Json::object());
    if (n) plan.develop = n.take();
  }
  if (isRaw) key = hashCombine(key, hashString(plan.develop.dump()));
  plan.baseKey = key;

  // Pass 2: pixel operations.
  for (const Operation& op : doc.operations) {
    if (!op.enabled) continue;
    const OperationDef* def = registry_.find(op.type);
    if (!def) { warnings.push_back("unknown operation '" + op.type + "' (" + op.id + ") skipped"); continue; }
    if (op.version > def->version) {
      warnings.push_back("operation '" + op.id + "' uses newer version " + std::to_string(op.version) + " than supported; skipped");
      continue;
    }
    if (def->sourceOp) continue;
    auto norm = def->normalize(op.version < def->version && def->migrate ? def->migrate(op.params, op.version) : op.params);
    if (!norm) return makeError(ErrorCode::InvalidArgument, "operation '" + op.id + "': " + norm.error().message);
    if (def->isIdentity(norm.value())) continue;
    key = hashCombine(key, hashString(def->type));
    key = hashCombine(key, static_cast<uint64_t>(def->version));
    key = hashCombine(key, hashString(norm.value().dump()));
    plan.steps.push_back({&op, def, norm.take(), key});
  }
  return plan;
}

// Source -> upright, working-format, optionally downscaled proxy.
Result<ImagePtr> Renderer::buildBase(const SourcePtr& source, const Json& develop, int maxDimension) {
  auto loaded = source->loadScaled(maxDimension, develop);
  if (!loaded) return loaded.error();
  ImagePtr cur = loaded.take();
  if (source->orientation() != 1) {
    auto r = applyQuarterTransform(*cur, exifTransform(source->orientation()));
    if (!r) return r.error();
    r.value()->setOrientation(1);
    cur = r.take();
  }
  return cur;
}

Result<RenderResult> Renderer::render(const SourcePtr& source, const EditDocument& doc,
                                      const RenderOptions& opt) {
  if (!source) return makeError(ErrorCode::InvalidArgument, "null source image");
  if (opt.cancel.cancelled()) return makeError(ErrorCode::Cancelled, "render cancelled");

  RenderResult result;

  uint64_t baseKey = hashCombine(hashString(kPipelineVersion), source->uid());
  baseKey = hashCombine(baseKey, static_cast<uint64_t>(opt.maxDimension));
  auto planned = plan(doc, baseKey, source->isRaw(), result.warnings);
  if (!planned) return planned.error();
  const std::vector<PlanStep>& steps = planned.value().steps;
  const Json& develop = planned.value().develop;
  baseKey = planned.value().baseKey;

  // Resume from the deepest cached node.
  ImagePtr cur;
  size_t start = 0;
  if (opt.useCache) {
    for (size_t i = steps.size(); i-- > 0;) {
      if ((cur = cache_.get(steps[i].key))) { start = i + 1; result.operationsFromCache = static_cast<int>(start); break; }
    }
    if (!cur) cur = cache_.get(baseKey);
  }
  if (!cur) {
    auto base = buildBase(source, develop, opt.maxDimension);
    if (!base) return base.error();
    cur = base.take();
    if (opt.useCache) cache_.put(baseKey, cur);
  }

  bool gpuReported = false;
  for (size_t i = start; i < steps.size(); ++i) {
    if (opt.cancel.cancelled()) return makeError(ErrorCode::Cancelled, "render cancelled");
    if (opt.gpu != RenderOptions::Gpu::Off && gpuSupports(steps[i].def->type)) {
      size_t j = i;
      while (j < steps.size() && gpuSupports(steps[j].def->type)) ++j;   // the run of GPU-capable nodes starting here
      std::vector<std::string> types;
      for (size_t k = i; k < j; ++k) types.push_back(steps[k].def->type);
      if (opt.gpu == RenderOptions::Gpu::Always ? gpuAvailable() : (gpuAvailable() && gpuWorthIt(types))) {
        std::vector<GpuStep> run;
        for (size_t k = i; k < j; ++k) run.push_back({steps[k].def->type, steps[k].params, Frame{}});
        auto onGpu = gpuRun(cur, run);
        if (onGpu) {
          cur = onGpu.take();
          result.operationsExecuted += static_cast<int>(j - i);
          result.gpuOperations += static_cast<int>(j - i);
          if (opt.useCache) cache_.put(steps[j - 1].key, cur);   // intermediate nodes of the run are not materialized
          i = j - 1;
          continue;
        }
        if (!gpuReported) { result.warnings.push_back("GPU skipped, rendered on the CPU: " + onGpu.error().message); gpuReported = true; }
      }
    }
    auto next = steps[i].def->apply(cur, steps[i].params, Frame{});
    if (!next) return makeError(next.error().code, "operation '" + steps[i].op->id + "': " + next.error().message);
    cur = next.take();
    ++result.operationsExecuted;
    if (opt.useCache) cache_.put(steps[i].key, cur);
  }
  if (opt.cancel.cancelled()) return makeError(ErrorCode::Cancelled, "render cancelled");

  result.image = std::move(cur);
  return result;
}

}  // namespace lightspot
