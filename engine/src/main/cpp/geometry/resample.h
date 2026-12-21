#pragma once

#include "image/image.h"

namespace lightspot {

// Separable triangle-filter resize with proper anti-aliasing when downscaling.
// Input must be RGBA32F. Colour is accumulated alpha-weighted.
Result<MutableImagePtr> resize(const Image& in, int dstWidth, int dstHeight);

// Like resize(), but accepts any pixel format / colour space and produces the
// working format (RGBA32F, LinearSRGB). Converts rows on the fly, so a huge 8-bit
// source is never expanded to float at full size.
Result<MutableImagePtr> resizeToWorking(const Image& in, int dstWidth, int dstHeight);

}  // namespace lightspot
