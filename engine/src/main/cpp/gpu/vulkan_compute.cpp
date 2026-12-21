#include "gpu/vulkan_compute.h"

#ifdef LIGHTSPOT_HAVE_VULKAN

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <mutex>

namespace lightspot {

namespace {

const uint32_t kSpirv[] =
#include "gpu/pointwise_spv.inc"
    ;

struct PushConstants {
  uint32_t op, width, height, auxOffset;
  float p[16];
};
static_assert(sizeof(PushConstants) == 80, "push constants must stay within the 128 bytes Vulkan guarantees");

Error vkError(const char* what, VkResult r) {
  return makeError(ErrorCode::Internal, std::string("Vulkan: ") + what + " failed (VkResult " + std::to_string(static_cast<int>(r)) + ")");
}

struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  void* mapped = nullptr;
  VkDeviceSize size = 0;
};

}  // namespace

struct VulkanCompute::Impl {
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  VkPhysicalDeviceMemoryProperties memProps{};
  VkDeviceSize maxStorageRange = 0;

  VkShaderModule shader = VK_NULL_HANDLE;
  VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
  VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
  VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
  VkCommandPool commandPool = VK_NULL_HANDLE;
  VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;

  Buffer image, aux;
  std::mutex mutex;

  // Host-visible, coherent memory (cached when available): on phones the CPU and GPU share it, so "upload" is a copy.
  int findHostMemory(uint32_t typeBits) const {
    const VkMemoryPropertyFlags want[] = {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT};
    for (VkMemoryPropertyFlags flags : want)
      for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i)
        if ((typeBits & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & flags) == flags) return static_cast<int>(i);
    return -1;
  }

  void destroyBuffer(Buffer& b) {
    if (b.mapped) vkUnmapMemory(device, b.memory);
    if (b.buffer) vkDestroyBuffer(device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device, b.memory, nullptr);
    b = Buffer{};
  }

  Status ensureBuffer(Buffer& b, VkDeviceSize needed, bool& reallocated) {
    if (b.size >= needed && b.buffer) return Status::Ok();
    destroyBuffer(b);
    reallocated = true;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = needed;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (VkResult r = vkCreateBuffer(device, &bi, nullptr, &b.buffer); r != VK_SUCCESS) return vkError("vkCreateBuffer", r);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, b.buffer, &req);
    const int type = findHostMemory(req.memoryTypeBits);
    if (type < 0) return makeError(ErrorCode::Internal, "Vulkan: no host-visible coherent memory type");
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = static_cast<uint32_t>(type);
    if (VkResult r = vkAllocateMemory(device, &ai, nullptr, &b.memory); r != VK_SUCCESS) return vkError("vkAllocateMemory", r);
    if (VkResult r = vkBindBufferMemory(device, b.buffer, b.memory, 0); r != VK_SUCCESS) return vkError("vkBindBufferMemory", r);
    if (VkResult r = vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped); r != VK_SUCCESS) return vkError("vkMapMemory", r);
    b.size = needed;
    return Status::Ok();
  }

  Status init(std::string& deviceName) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "LightSpot";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (VkResult r = vkCreateInstance(&ici, nullptr, &instance); r != VK_SUCCESS) return vkError("vkCreateInstance", r);

    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (count) vkEnumeratePhysicalDevices(instance, &count, devices.data());
    int bestRank = 0;
    for (VkPhysicalDevice d : devices) {
      VkPhysicalDeviceProperties props;
      vkGetPhysicalDeviceProperties(d, &props);
      const int rank = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 4 : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3
                       : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 2 : 1;
      uint32_t qn = 0;
      vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
      std::vector<VkQueueFamilyProperties> qs(qn);
      vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
      for (uint32_t i = 0; i < qn; ++i)
        if ((qs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && rank > bestRank) {
          bestRank = rank; physical = d; family = i; deviceName = props.deviceName; maxStorageRange = props.limits.maxStorageBufferRange;
          break;
        }
    }
    if (!physical) return makeError(ErrorCode::Internal, "Vulkan: no device with a compute queue");
    vkGetPhysicalDeviceMemoryProperties(physical, &memProps);

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family; qi.queueCount = 1; qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi;
    if (VkResult r = vkCreateDevice(physical, &di, nullptr, &device); r != VK_SUCCESS) return vkError("vkCreateDevice", r);
    vkGetDeviceQueue(device, family, 0, &queue);

    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = sizeof kSpirv; sm.pCode = kSpirv;
    if (VkResult r = vkCreateShaderModule(device, &sm, nullptr, &shader); r != VK_SUCCESS) return vkError("vkCreateShaderModule", r);

    VkDescriptorSetLayoutBinding bindings[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
      bindings[i].binding = i;
      bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      bindings[i].descriptorCount = 1;
      bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 2; dl.pBindings = bindings;
    if (VkResult r = vkCreateDescriptorSetLayout(device, &dl, nullptr, &setLayout); r != VK_SUCCESS) return vkError("vkCreateDescriptorSetLayout", r);

    VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PushConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1; pl.pSetLayouts = &setLayout; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &pcr;
    if (VkResult r = vkCreatePipelineLayout(device, &pl, nullptr, &pipelineLayout); r != VK_SUCCESS) return vkError("vkCreatePipelineLayout", r);

    VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; pi.stage.module = shader; pi.stage.pName = "main";
    pi.layout = pipelineLayout;
    if (VkResult r = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pi, nullptr, &pipeline); r != VK_SUCCESS) return vkError("vkCreateComputePipelines", r);

    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = 1; dp.poolSizeCount = 1; dp.pPoolSizes = &ps;
    if (VkResult r = vkCreateDescriptorPool(device, &dp, nullptr, &descriptorPool); r != VK_SUCCESS) return vkError("vkCreateDescriptorPool", r);
    VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    da.descriptorPool = descriptorPool; da.descriptorSetCount = 1; da.pSetLayouts = &setLayout;
    if (VkResult r = vkAllocateDescriptorSets(device, &da, &descriptorSet); r != VK_SUCCESS) return vkError("vkAllocateDescriptorSets", r);

    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; cp.queueFamilyIndex = family;
    if (VkResult r = vkCreateCommandPool(device, &cp, nullptr, &commandPool); r != VK_SUCCESS) return vkError("vkCreateCommandPool", r);
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = commandPool; ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ca.commandBufferCount = 1;
    if (VkResult r = vkAllocateCommandBuffers(device, &ca, &commandBuffer); r != VK_SUCCESS) return vkError("vkAllocateCommandBuffers", r);
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (VkResult r = vkCreateFence(device, &fi, nullptr, &fence); r != VK_SUCCESS) return vkError("vkCreateFence", r);
    return Status::Ok();
  }

  void updateDescriptors() {
    VkDescriptorBufferInfo bi[2] = {{image.buffer, 0, VK_WHOLE_SIZE}, {aux.buffer, 0, VK_WHOLE_SIZE}};
    VkWriteDescriptorSet w[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
      w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      w[i].dstSet = descriptorSet; w[i].dstBinding = i; w[i].descriptorCount = 1;
      w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; w[i].pBufferInfo = &bi[i];
    }
    vkUpdateDescriptorSets(device, 2, w, 0, nullptr);
  }
};

VulkanCompute::VulkanCompute() : impl_(new Impl) {}
VulkanCompute::~VulkanCompute() = default;   // the process-wide instance is intentionally never torn down

VulkanCompute* VulkanCompute::instance() {
  static VulkanCompute* inst = [] () -> VulkanCompute* {
    auto* v = new VulkanCompute;
    if (Status s = v->impl_->init(v->deviceName_); !s) { delete v->impl_; v->impl_ = nullptr; delete v; return nullptr; }
    return v;
  }();
  return inst;
}

Status VulkanCompute::run(int width, int height, const Upload& upload, const std::vector<GpuDispatch>& dispatches,
                          const std::vector<float>& aux, const Download& download) {
  Impl& g = *impl_;
  std::lock_guard<std::mutex> lock(g.mutex);
  const VkDeviceSize imageBytes = static_cast<VkDeviceSize>(width) * height * 16;
  const VkDeviceSize auxBytes = std::max<VkDeviceSize>(16, aux.size() * sizeof(float));
  if (imageBytes > g.maxStorageRange) return makeError(ErrorCode::UnsupportedFormat, "image too large for a Vulkan storage buffer");
  if (auxBytes > g.maxStorageRange) return makeError(ErrorCode::UnsupportedFormat, "tables too large for a Vulkan storage buffer");

  bool realloc = false;
  if (Status s = g.ensureBuffer(g.image, imageBytes, realloc); !s) return s;
  if (Status s = g.ensureBuffer(g.aux, auxBytes, realloc); !s) return s;
  if (realloc) g.updateDescriptors();

  upload(static_cast<float*>(g.image.mapped));
  if (!aux.empty()) std::memcpy(g.aux.mapped, aux.data(), aux.size() * sizeof(float));

  VkCommandBuffer cb = g.commandBuffer;
  vkResetCommandBuffer(cb, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  if (VkResult r = vkBeginCommandBuffer(cb, &bi); r != VK_SUCCESS) return vkError("vkBeginCommandBuffer", r);
  vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipeline);
  vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipelineLayout, 0, 1, &g.descriptorSet, 0, nullptr);
  const uint32_t gx = static_cast<uint32_t>((width + 15) / 16), gy = static_cast<uint32_t>((height + 15) / 16);
  for (const GpuDispatch& d : dispatches) {
    PushConstants pc{};
    pc.op = d.op; pc.width = static_cast<uint32_t>(width); pc.height = static_cast<uint32_t>(height); pc.auxOffset = d.auxOffset;
    std::memcpy(pc.p, d.p, sizeof pc.p);
    vkCmdPushConstants(cb, g.pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, &pc);
    vkCmdDispatch(cb, gx, gy, 1);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};   // the next dispatch reads what this one wrote
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
  }
  VkMemoryBarrier toHost{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  toHost.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
  toHost.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &toHost, 0, nullptr, 0, nullptr);
  if (VkResult r = vkEndCommandBuffer(cb); r != VK_SUCCESS) return vkError("vkEndCommandBuffer", r);

  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1; si.pCommandBuffers = &cb;
  if (VkResult r = vkQueueSubmit(g.queue, 1, &si, g.fence); r != VK_SUCCESS) return vkError("vkQueueSubmit", r);
  const VkResult waited = vkWaitForFences(g.device, 1, &g.fence, VK_TRUE, 10ull * 1000 * 1000 * 1000);
  vkResetFences(g.device, 1, &g.fence);
  if (waited != VK_SUCCESS) return vkError("vkWaitForFences", waited);

  download(static_cast<const float*>(g.image.mapped));
  return Status::Ok();
}

}  // namespace lightspot

#else  // no Vulkan in this build

namespace lightspot {
struct VulkanCompute::Impl {};
VulkanCompute::VulkanCompute() = default;
VulkanCompute::~VulkanCompute() = default;
VulkanCompute* VulkanCompute::instance() { return nullptr; }
Status VulkanCompute::run(int, int, const Upload&, const std::vector<GpuDispatch>&, const std::vector<float>&, const Download&) {
  return makeError(ErrorCode::UnsupportedFormat, "built without Vulkan");
}
}  // namespace lightspot

#endif
