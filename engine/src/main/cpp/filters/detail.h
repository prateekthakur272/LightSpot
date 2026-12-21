// Spatial and detail operations. All radii are given relative to the image's
// long edge (reference: 1000 px) so a preview and a full-resolution export look
// the same, which a fixed pixel radius would not guarantee.
#pragma once

#include <cstdint>
#include <vector>

#include "image/image.h"
#include "image/lowpass.h"

namespace lightspot {

struct SharpenParams {
  float amount = 0;      // 0..150
  float radius = 1.0f;   // sigma in pixels at a 1000 px long edge, 0.3..5
  float threshold = 0;   // 0..100: ignore detail below this contrast (noise gate)
};
// `frame` says where `in` sits inside the full image (default: it is the whole image).
// *Halo() is the margin of extra pixels a tile needs around the region it must produce.
Result<MutableImagePtr> applySharpen(const Image& in, const SharpenParams& p, const Frame& frame = {});
int sharpenHalo(const SharpenParams& p, int fullW, int fullH);

// Large-radius local contrast on midtones. amount -100..100.
Result<MutableImagePtr> applyClarity(const Image& in, float amount, const Frame& frame = {});
int clarityHalo(int fullW, int fullH);  // 0: the blur comes from a whole-image plane
std::vector<PlaneRequest> clarityPlanes(int fullW, int fullH);

// Edge-preserving noise reduction. luminance and color 0..100.
Result<MutableImagePtr> applyDenoise(const Image& in, float luminance, float color, const Frame& frame = {});
int denoiseHalo(float luminance, float color, int fullW, int fullH);

struct VignetteParams {
  float amount = 0;       // -100 (dark) .. 100 (light)
  float midpoint = 50;    // 0..100: distance from centre where the effect starts
  float feather = 50;     // 0..100
  float roundness = 0;    // -100 follows the frame .. 100 perfect circle
};
Result<MutableImagePtr> applyVignette(const Image& in, const VignetteParams& p, const Frame& frame = {});

struct GrainParams {
  float amount = 0;   // 0..100
  float size = 25;    // 0..100
  int seed = 0;
};
// Deterministic luminance grain: same seed, size and image size give identical output.
Result<MutableImagePtr> applyGrain(const Image& in, const GrainParams& p, const Frame& frame = {});

}  // namespace lightspot
