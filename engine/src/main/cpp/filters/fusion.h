// Exposure fusion (Mertens, Kautz, Van Reeth): merges a bracket of differently exposed photos into one picture that keeps the
// detail of the dark and the bright parts, without building an HDR radiance map or needing exposure metadata. Each pixel of each
// photo gets a quality weight (contrast, saturation, how well exposed it is) and the photos are blended in a Laplacian pyramid so
// that seams do not show. Hand-held brackets are aligned first (median-threshold-bitmap translation search).
#pragma once

#include <utility>
#include <vector>

#include "image/image.h"

namespace lightspot {

struct FuseParams {
  bool align = true;         // correct small hand-held shifts (up to about 30 px)
  float contrast = 1.0f;     // weight exponents: 0 ignores the measure, higher favours it
  float saturation = 1.0f;
  float exposure = 1.0f;
  float exposureSigma = 0.2f;   // width of the "well exposed" bell around mid grey (encoded values)
};

// Images must be linear RGBA32F of equal size; 2..9 of them, in any order. Returns linear RGBA32F.
Result<MutableImagePtr> fuseExposures(const std::vector<ImagePtr>& images, const FuseParams& p = {});

// The integer translation (dx, dy) that, applied to `image`, best lines it up with `reference` (searches +-31 px).
// Exposed for testing and for apps that want to align frames themselves.
std::pair<int, int> estimateShift(const Image& reference, const Image& image);

}  // namespace lightspot
