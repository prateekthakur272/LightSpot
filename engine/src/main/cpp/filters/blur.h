// Single-channel blur used by the spatial filters.
#pragma once

#include <vector>

namespace lightspot {

// Gaussian approximation (three box passes, O(1) per pixel regardless of
// sigma) on a w*h float plane, edges clamped. sigma < 0.5 is a no-op.
void gaussianBlurPlane(std::vector<float>& plane, int w, int h, float sigma);

// Distance (in pixels) beyond which a pixel cannot influence the blurred value of
// another, i.e. the margin a tile needs for gaussianBlurPlane to be exact. 0 when
// the blur is a no-op.
int gaussianBlurHalo(float sigma);

}  // namespace lightspot
