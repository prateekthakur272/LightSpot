// RAW files as image sources, plus the metadata the editor shows.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "base/json.h"
#include "graph/source.h"
#include "raw/raw_develop.h"

namespace lightspot {

struct RawInfo {
  std::string make, model, lens;
  float iso = 0, shutterSeconds = 0, aperture = 0, focalLengthMm = 0;
  long long timestamp = 0;       // seconds since the epoch, 0 = unknown
  int width = 0, height = 0;     // active image area, before orientation
  int orientation = 1;           // EXIF
  std::string cfa;               // e.g. "RGGB"; empty when not a Bayer mosaic
  float blackLevel = 0, whiteLevel = 0;
  std::array<float, 3> asShotMultipliers = {1, 1, 1};
  float asShotTemperature = 0, asShotTint = 0;   // initial values for the white-balance sliders
  float baselineExposureEv = 0;
  // True when LibRaw's own pipeline produced the pixels (X-Trans, Foveon, linear DNG, ...):
  // white balance is then fixed to the camera's and develop parameters other than exposure are ignored.
  bool processedByLibRaw = false;
  std::vector<std::string> warnings;

  Json toJson() const;
};

class RawSource : public ImageSource {
 public:
  bool isRaw() const override { return true; }
  virtual const RawInfo& info() const = 0;
  // EXIF built from info(): camera, lens, exposure, date.
  std::shared_ptr<const std::vector<uint8_t>> exif() const override;
};

// Builds sources from already-decoded data. Public so the develop pipeline can be
// exercised without a RAW file (tests, other decoders).
std::shared_ptr<const RawSource> makeBayerSource(BayerData data, RawInfo info);

}  // namespace lightspot
