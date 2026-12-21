// Masks: a list of components combined in order into one coverage plane (0..1).
//
// Coordinates are normalized to the image the mask is evaluated on (x/width,
// y/height) and sizes are fractions of the long edge, so a mask means the same
// thing at preview and export resolution. Geometry that comes *after* a mask in
// the edit order moves the mask with the pixels; geometry before it does not.
//
// Component JSON (all numbers clamped; `mode` = add|subtract|intersect, the first
// component's mode is ignored; every component accepts `invert`):
//   linear     x0,y0 (full effect) -> x1,y1 (no effect), smooth ramp between
//   radial     cx,cy centre; rx,ry radii (fraction of long edge); angle deg;
//              feather 0..100 (soft edge width as % of radius)
//   brush      strokes:[{points:[[x,y],..], radius, hardness 0..1, flow 0..1, erase}]
//   luminance  min,max (0..1 encoded luma); feather 0..1
//   color      hue 0..360, range 0..180 (deg), minSat 0..1, feather 0..100 (%)
#pragma once

#include <vector>

#include "base/json.h"
#include "image/image.h"

namespace lightspot {

constexpr int kMaxMaskComponents = 32;
constexpr int kMaxBrushStrokes = 256;
constexpr int kMaxStrokePoints = 20000;

// Validates and canonicalizes (clamps, fills defaults) a mask component array.
Result<Json> normalizeMask(const Json& components);

// Renders a *normalized* mask against `img` (working format). Returns width*height
// coverage values in [0,1]. An empty component list covers the whole image.
// `frame` places `img` (e.g. a tile) inside the full image the mask is defined on.
Result<std::vector<float>> renderMask(const Json& normalized, const Image& img, const Frame& frame = {});

}  // namespace lightspot
