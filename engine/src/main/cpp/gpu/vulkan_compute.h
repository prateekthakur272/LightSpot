// A small Vulkan compute runner: uploads an RGBA32F image to a storage buffer, applies a sequence of dispatches of
// the per-pixel shader (gpu/shaders/pointwise.comp) and reads it back. Everything is reported as an Error value;
// callers fall back to the CPU. Vulkan 1.0, no extensions, no validation layers.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "base/result.h"

namespace lightspot {

struct GpuDispatch {
  uint32_t op = 0;
  uint32_t auxOffset = 0;   // first float of this operation's tables in the aux buffer
  float p[16] = {};
};

class VulkanCompute {
 public:
  // The process-wide runner, created on first use; null when Vulkan or a compute queue is not available.
  static VulkanCompute* instance();

  const std::string& deviceName() const { return deviceName_; }

  // Applies `dispatches` in order to a w x h RGBA32F image (4 floats per pixel, tightly packed). `upload` fills the
  // mapped GPU buffer (a pointer to width*height*4 floats), `download` reads the result from it: the image is
  // copied exactly once each way, straight between the caller's storage and GPU-visible memory. Thread safe
  // (calls are serialized).
  using Upload = std::function<void(float* gpuPixels)>;
  using Download = std::function<void(const float* gpuPixels)>;
  Status run(int width, int height, const Upload& upload, const std::vector<GpuDispatch>& dispatches, const std::vector<float>& aux,
             const Download& download);

  struct Impl;

 private:
  VulkanCompute();
  ~VulkanCompute();
  std::string deviceName_;
  [[maybe_unused]] Impl* impl_ = nullptr;
};

}  // namespace lightspot
