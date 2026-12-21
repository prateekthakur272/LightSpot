#pragma once

#include <array>

#include "image/image.h"

namespace lightspot {

// Eight hue bands, in order: red, orange, yellow, green, aqua, blue, purple, magenta.
constexpr int kHslBands = 8;
struct HslBand { float hue = 0, sat = 0, lum = 0; };  // each -100..100
using HslParams = std::array<HslBand, kHslBands>;

// Targeted colour adjustment: hue shifts up to +-30 degrees at 100, saturation
// scales by 0..2x, luminance moves by up to +-0.25. Neutral pixels are unaffected.
Result<MutableImagePtr> applyHsl(const Image& in, const HslParams& p);

}  // namespace lightspot
