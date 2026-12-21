// Pixel operations on the working format (RGBA32F, linear sRGB).
// Every function returns a new image and leaves its input untouched, so
// results can be cached and shared.
#pragma once

#include <array>
#include <vector>

#include "image/image.h"

namespace lightspot {

// Linear-light gain of 2^ev.
Result<MutableImagePtr> applyExposure(const Image& in, float ev);

// Scene illuminant `temperatureK` is balanced to D65 (6500 K = neutral).
// tint > 0 shifts towards magenta, < 0 towards green. Range about [-150, 150].
Result<MutableImagePtr> applyWhiteBalance(const Image& in, float temperatureK, float tint);

// Per-channel gains of a white balance change (green is 1 before tint; normalized to keep white's luminance).
std::array<float, 3> whiteBalanceGains(float temperatureK, float tint);

struct ToneParams {
  float contrast = 0, highlights = 0, shadows = 0, whites = 0, blacks = 0;  // [-100, 100]
  bool isIdentity() const {
    return contrast == 0 && highlights == 0 && shadows == 0 && whites == 0 && blacks == 0;
  }
};
// Luminance-driven tone controls, applied in perceptual (sRGB-encoded) space
// with hue-preserving chroma scaling.
Result<MutableImagePtr> applyTone(const Image& in, const ToneParams& p);

// The tone curve of applyTone as a table over encoded luma [0,1] (kToneLutSize entries, monotone). Exposed so a GPU
// implementation can use exactly the same curve.
constexpr int kToneLutSize = 1024;
std::vector<float> buildToneLut(const ToneParams& p);

// Applies a tone table (kToneLutSize entries over encoded luma) with the hue-preserving ratio method of applyTone.
Result<MutableImagePtr> applyToneLut(const Image& in, const std::vector<float>& lut);

// saturation and vibrance in [-100, 100]. Vibrance weights low-saturation
// pixels more strongly than already-saturated ones.
Result<MutableImagePtr> applyColor(const Image& in, float saturation, float vibrance);

using CurvePoints = std::vector<std::array<float, 2>>;  // (x, y) in [0, 1]

struct CurveParams {
  CurvePoints master, red, green, blue;  // empty = identity
};
// Monotone cubic (Fritsch-Carlson) curves in sRGB-encoded space. Master is
// applied first, then the per-channel curves.
Result<MutableImagePtr> applyCurves(const Image& in, const CurveParams& p);

// Builds a lookup table of `size` samples over [0,1] through the points.
// Exposed for tests. Never overshoots between control points.
std::vector<float> buildCurveLut(const CurvePoints& points, int size);

}  // namespace lightspot
