// RAW development: from a Bayer mosaic to linear sRGB, in float.
//
//   mosaic -> black level / white level -> white-balance multipliers
//          -> highlight clipping -> demosaic -> camera RGB to linear sRGB -> exposure
//
// Nothing is quantized to 8 or 16 bits on the way, and white balance is a parameter
// of this stage rather than baked in, so changing it never needs a new decode.
// The functions work on any region and are independent of LibRaw, which only
// supplies the BayerData (see raw_decoder.h).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "base/json.h"
#include "image/image.h"
#include "image/rect.h"

namespace lightspot {

struct BayerData {
  int width = 0, height = 0;           // active area
  std::vector<uint16_t> mosaic;        // width*height samples, row-major, black level still included
  uint8_t cfa[4] = {0, 1, 1, 2};       // colour (0=R, 1=G, 2=B) at (row&1)*2 + (col&1) of the active area
  float black[4] = {0, 0, 0, 0};       // per CFA position
  float white[4] = {65535, 65535, 65535, 65535};
  // WB'd camera RGB -> linear sRGB, row-major. WB'd means: native camera values times the
  // multipliers of an illuminant, which maps that illuminant's neutral to (1,1,1).
  float rgbCam[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  float d65Mul[3] = {1, 1, 1};         // multipliers for a D65 neutral (the matrix above is defined for it)
  float asShotMul[3] = {1, 1, 1};      // G = 1
  float baselineExposureEv = 0;        // DNG BaselineExposure
};

struct DevelopParams {
  bool asShot = true;
  float temperature = 5500;   // K, used when !asShot
  float tint = 0;             // -150..150, + = magenta
  float exposureEv = 0;
  bool clipHighlights = true; // clip every channel at the weakest channel's saturation; false keeps the colour cast
  bool baselineExposure = true;
};

// Canonicalizes the "raw-develop" operation parameters (clamps, defaults).
Result<Json> normalizeDevelopParams(const Json& params);
DevelopParams developParamsFrom(const Json& normalized);

// White-balance multipliers (G = 1) for the parameters.
std::array<float, 3> whiteBalanceMultipliers(const BayerData& d, const DevelopParams& p);

// Temperature and tint that reproduce the as-shot multipliers (for initialising the sliders).
void estimateAsShot(const BayerData& d, float& kelvin, float& tint);

// Full-resolution development of `region` (needs a 2 px margin of mosaic, mirrored at the
// image edges, so a region renders exactly like the same pixels of the whole image).
Result<MutableImagePtr> developRegion(const BayerData& d, const DevelopParams& p, const Rect& region);

// Quick development at half resolution: every 2x2 quad becomes one pixel, no interpolation.
Result<MutableImagePtr> developHalf(const BayerData& d, const DevelopParams& p);

}  // namespace lightspot
