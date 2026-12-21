// Vulkan capability probe. This is the foundation for the GPU backend: it only creates (and
// destroys) a VkInstance and inspects the physical devices. No GPU image processing yet.
#pragma once
#include <cstdint>
#include <string>

namespace lightspot {

struct VulkanInfo {
  bool compiled = false;   // built with Vulkan support (LIGHTSPOT_HAVE_VULKAN)
  bool available = false;  // an instance could be created and a device exists
  uint32_t apiVersion = 0; // highest Vulkan API version of the chosen device (VK_MAKE_VERSION)
  bool hasCompute = false; // chosen device has a compute-capable queue family
  std::string deviceName;  // chosen device (prefers a discrete/integrated GPU over a CPU device)
};

// Result is computed once and cached; thread-safe.
const VulkanInfo& probeVulkan();

}  // namespace lightspot
