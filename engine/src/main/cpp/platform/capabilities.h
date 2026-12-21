// What this build can do: optional codecs/decoders and third-party backends.
#pragma once
#include <string>

namespace lightspot {

bool hasOpenCV();
// OpenCV version string (e.g. "4.13.0"), empty when OpenCV is not compiled in.
std::string openCVVersion();

// JSON object describing the build, e.g.
//   {"raw":true,"png":false,"jpeg":false,"opencv":true,"opencvVersion":"4.13.0",
//    "vulkanCompiled":true,"vulkan":true,"vulkanCompute":true,"vulkanApiVersion":4198400,
//    "vulkanDevice":"...","pointerBits":64}
// "raw": RAW files can be opened. "png"/"jpeg": the codec is compiled in (PPM is always there).
// "vulkan": a device was found at runtime (probed once); "vulkanCompute": it has a compute queue.
// Computed once; the reference stays valid for the life of the process.
const std::string& buildInfoJson();

}  // namespace lightspot
