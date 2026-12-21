// Blend a second image over the photo (double exposure, textures, light leaks, frames with alpha).
#pragma once

#include <string>

#include "image/image.h"

namespace lightspot {

struct OverlayParams {
  std::string blend = "normal";   // normal multiply screen overlay soft-light add difference lighten darken
  std::string fit = "cover";      // cover | contain | stretch
  float opacity = 1;              // 0..1 (multiplied by the overlay's own alpha)
  float scale = 1;                // extra zoom about the centre
  float offsetX = 0, offsetY = 0; // shift as a fraction of the frame
  bool flipH = false;
};

// `overlay` must be RGBA32F linear. It is mapped onto the whole frame (the frame, not the tile), so tiles
// of an export match a whole-image render.
Result<MutableImagePtr> applyOverlay(const Image& in, const Image& overlay, const OverlayParams& p, const Frame& frame = {});

}  // namespace lightspot
