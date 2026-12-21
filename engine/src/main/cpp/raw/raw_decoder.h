// Opens camera RAW files through LibRaw.
//
// LibRaw is used for what it is best at: understanding hundreds of container and
// compression formats and the camera metadata. For ordinary 3-colour Bayer sensors
// (almost every camera and every phone DNG) the decoded mosaic is then developed by
// raw_develop.cpp in float, so white balance stays adjustable and exports can be tiled.
// Anything else (Fuji X-Trans, Foveon, 4-colour or already-demosaiced files) is
// developed by LibRaw's own pipeline with the camera white balance.
#pragma once

#include <memory>
#include <string>

#include "raw/raw_source.h"

namespace lightspot {

struct RawOpenOptions {
  // Develop with LibRaw's pipeline even for Bayer files (cross-checking, unusual files).
  bool forceLibRawPipeline = false;
};

// Whether this build contains the RAW decoder (CMake LIGHTSPOT_WITH_RAW).
bool isRawDecoderAvailable();

Result<std::shared_ptr<const RawSource>> openRaw(const uint8_t* data, size_t size, const RawOpenOptions& options = {});
Result<std::shared_ptr<const RawSource>> openRawFile(const std::string& path, const RawOpenOptions& options = {});

}  // namespace lightspot
