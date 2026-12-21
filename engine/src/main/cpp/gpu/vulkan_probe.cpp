#include "gpu/vulkan_probe.h"

#include <mutex>
#include <vector>

#ifdef LIGHTSPOT_HAVE_VULKAN
#include <vulkan/vulkan.h>
#endif

namespace lightspot {
namespace {

VulkanInfo doProbe() {
  VulkanInfo info;
#ifdef LIGHTSPOT_HAVE_VULKAN
  info.compiled = true;

  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName = "LightSpot";
  app.apiVersion = VK_API_VERSION_1_0;
  VkInstanceCreateInfo ici{};
  ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  ici.pApplicationInfo = &app;

  VkInstance instance = VK_NULL_HANDLE;
  if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS || !instance) return info;

  uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance, &count, nullptr);
  std::vector<VkPhysicalDevice> devices(count);
  if (count > 0) vkEnumeratePhysicalDevices(instance, &count, devices.data());
  devices.resize(count);

  auto rank = [](VkPhysicalDeviceType t) {
    switch (t) {
      case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
      case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
      case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
      default: return 1;  // CPU / other
    }
  };
  int best = 0;
  for (VkPhysicalDevice d : devices) {
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(d, &props);
    if (rank(props.deviceType) <= best) continue;
    best = rank(props.deviceType);
    info.available = true;
    info.apiVersion = props.apiVersion;
    info.deviceName = props.deviceName;
    uint32_t qc = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(d, &qc, nullptr);
    std::vector<VkQueueFamilyProperties> q(qc);
    vkGetPhysicalDeviceQueueFamilyProperties(d, &qc, q.data());
    info.hasCompute = false;
    for (const auto& f : q)
      if (f.queueFlags & VK_QUEUE_COMPUTE_BIT) info.hasCompute = true;
  }
  vkDestroyInstance(instance, nullptr);
#endif
  return info;
}

}  // namespace

const VulkanInfo& probeVulkan() {
  static std::once_flag once;
  static VulkanInfo info;
  std::call_once(once, [] { info = doProbe(); });
  return info;
}

}  // namespace lightspot
