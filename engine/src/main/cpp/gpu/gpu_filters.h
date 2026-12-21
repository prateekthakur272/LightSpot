// GPU execution of per-pixel operations (Vulkan compute). An accelerator for interactive rendering: Renderer::render
// hands it runs of consecutive supported operations (RenderOptions::gpu) and uses the CPU for everything else, and
// for everything when Vulkan is missing or a run fails. Exports always use the CPU path, which stays the reference:
// the GPU's pow/exp are not bit-identical to the CPU's, so GPU results agree with it to within a few 8-bit levels
// (verified on a device) rather than exactly.
#pragma once

#include <string>
#include <vector>

#include "base/json.h"
#include "image/image.h"

namespace lightspot {

// A Vulkan compute device is present and usable.
bool gpuAvailable();
const std::string& gpuDeviceName();

// Operations with a GPU kernel: exposure, white-balance, tone, parametric-curve, color, curve, brightness, vignette, black-white.
bool gpuSupports(const std::string& operationType);

// Whether running these operations (in this order, one upload and one download) is expected to beat the CPU. Moving
// the image costs about 30 ms per megapixel, so a run pays off only when it contains enough arithmetic-heavy work
// (tone, colour, curves, brightness, vignette, black and white: roughly 10-50 ms per megapixel on a phone CPU);
// exposure and white balance are a multiply and never pay for themselves alone.
bool gpuWorthIt(const std::vector<std::string>& operationTypes);

struct GpuStep {
  std::string type;
  Json params;   // normalized parameters, as the registry produces them
  Frame frame;   // where the image sits in the full image (position-dependent operations)
};

// Applies the steps in order on the GPU; `in` must be linear RGBA32F. Returns a new image.
Result<ImagePtr> gpuRun(const ImagePtr& in, const std::vector<GpuStep>& steps);

}  // namespace lightspot
