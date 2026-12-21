// Transfer functions and working-space conversions.
//
// Policy: all editing operations run on RGBA32F, linear-light sRGB-primaries
// data ("working format"). 8-bit sRGB is only an interchange/display format.
// Display P3 inputs are converted to sRGB primaries (out-of-gamut colours become
// values outside [0,1], which float processing preserves). ICC profile embedding
// (Little CMS) is still open (architecture doc, open question 5).
#pragma once

#include <cmath>

#include "image/image.h"
#include "image/rect.h"

namespace lightspot {

inline float srgbToLinear(float v) {
  return v <= 0.04045f ? v * (1.0f / 12.92f) : std::pow((v + 0.055f) * (1.0f / 1.055f), 2.4f);
}
inline float linearToSrgb(float v) {
  if (v <= 0.0f) return 0.0f;
  return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

// Rec.709 luma weights (valid for both linear and encoded use).
constexpr float kLumaR = 0.2126f, kLumaG = 0.7152f, kLumaB = 0.0722f;

// Linear-light primaries conversion (D65 white point both sides).
inline void p3ToSrgbLinear(float* c) {
  const float r = c[0], g = c[1], b = c[2];
  c[0] = 1.2249401f * r - 0.2249404f * g;
  c[1] = -0.0420569f * r + 1.0420571f * g;
  c[2] = -0.0196376f * r - 0.0786361f * g + 1.0982735f * b;
}
inline void srgbToP3Linear(float* c) {
  const float r = c[0], g = c[1], b = c[2];
  c[0] = 0.8224621f * r + 0.1775380f * g;
  c[1] = 0.0331941f * r + 0.9668058f * g;
  c[2] = 0.0170827f * r + 0.0723974f * g + 0.9105199f * b;
}

// Row `y` of any supported image as RGBA32F, linear light, sRGB primaries, straight alpha.
// dst must hold width*4 floats.
void convertRowToWorking(const Image& in, int y, float* dst);
// Same for pixels [x0, x0+n) of the row; dst holds n*4 floats.
void convertRowToWorking(const Image& in, int y, int x0, int n, float* dst);

// A rectangular region of `in`, converted to the working format. Only the pixels
// inside the region are touched, so a narrow strip of a huge image is cheap.
Result<MutableImagePtr> loadRegionWorking(const Image& in, const Rect& region);

// Convert any supported image to the working format (RGBA32F, LinearSRGB).
// Returns a new image; does not alias the input.
Result<MutableImagePtr> toWorking(const Image& in);

// Convert to display format: RGBA8, encoded for `target` (SRGB or DisplayP3),
// values clamped to [0,1]. The result is tagged with `target`.
Result<MutableImagePtr> toRgba8(const Image& in, ColorSpace target = ColorSpace::SRGB);

}  // namespace lightspot
