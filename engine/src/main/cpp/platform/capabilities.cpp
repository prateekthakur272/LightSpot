#include "platform/capabilities.h"

#include "base/json.h"
#include "gpu/vulkan_probe.h"
#include "image-io/image_io.h"
#include "raw/raw_decoder.h"

#ifdef LIGHTSPOT_HAVE_OPENCV
#include <opencv2/core.hpp>
#endif

namespace lightspot {

#ifdef LIGHTSPOT_HAVE_OPENCV
bool hasOpenCV() { return true; }
std::string openCVVersion() { return cv::getVersionString(); }
#else
bool hasOpenCV() { return false; }
std::string openCVVersion() { return {}; }
#endif

const std::string& buildInfoJson() {
  static const std::string info = [] {
    Json j = Json::object();
    j.set("raw", isRawDecoderAvailable());
    j.set("png", isFormatSupported(ImageFormat::Png));
    j.set("jpeg", isFormatSupported(ImageFormat::Jpeg));
    j.set("opencv", hasOpenCV());
    j.set("opencvVersion", openCVVersion());
    const VulkanInfo& vk = probeVulkan();
    j.set("vulkanCompiled", vk.compiled);
    j.set("vulkan", vk.available);
    j.set("vulkanCompute", vk.hasCompute);
    j.set("vulkanApiVersion", static_cast<int>(vk.apiVersion));
    j.set("vulkanDevice", vk.deviceName);
    j.set("pointerBits", static_cast<int>(sizeof(void*) * 8));
    return j.dump();
  }();
  return info;
}

}  // namespace lightspot
