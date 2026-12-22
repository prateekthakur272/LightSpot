// Advanced retouching and restoration: non-local-means noise reduction, deconvolution deblur, skin smoothing (guided filter)
// and red-eye correction. Radii that depend on the picture size are relative to the long edge (1000 px reference) so previews
// and exports match; pixel-level ones (the noise search window) are fixed in pixels because noise is per pixel.
#pragma once

#include <vector>

#include "image/image.h"

namespace lightspot {

// ---- Non-local-means noise reduction. Averages every pixel with the pixels whose 3x3 surroundings look alike within a
// (2*search+1)^2 window, so flat areas are smoothed strongly while edges and texture are kept: much better than a blur.
struct NlmParams {
  float luminance = 0;   // 0..100: strength on brightness
  float detail = 50;     // 0..100: how much fine detail to protect (higher = gentler on texture)
  float color = 0;       // 0..100: extra smoothing of colour noise
  int search = 3;        // 1..5: half size of the search window; larger finds more matches and costs more
};
Result<MutableImagePtr> applyNlmDenoise(const Image& in, const NlmParams& p, const Frame& frame = {});
int nlmHalo(const NlmParams& p);

// ---- Deblur: Richardson-Lucy deconvolution with a Gaussian point-spread function, on luminance. Recovers lens and
// motion-free defocus blur; `noise` damps the amplification of grain.
struct DeblurParams {
  float amount = 0;      // 0..100: how much of the recovered sharpness to apply
  float radius = 1.0f;   // 0.3..3: size of the blur to undo (sigma in px at a 1000 px long edge)
  int iterations = 8;    // 1..12
  float noise = 30;      // 0..100: damping of noise amplification
};
Result<MutableImagePtr> applyDeblur(const Image& in, const DeblurParams& p, const Frame& frame = {});
int deblurHalo(const DeblurParams& p, int fullW, int fullH);

// ---- Skin smoothing: a guided (edge-preserving) filter removes fine texture such as pores and blemishes, applied mostly to
// skin-coloured areas. Edges, eyes, hair and lips keep their sharpness because the filter follows the picture's edges.
struct SoftenSkinParams {
  float amount = 0;       // 0..100
  float radius = 30;      // 1..100: the size of the texture to remove (about 0.05% to 1.5% of the long edge)
  float smoothness = 50;  // 0..100: how strong a contrast still counts as "texture"
  float keepDetail = 20;  // 0..100: share of the fine detail to put back so skin does not look plastic
  float skinOnly = 100;   // 0..100: 100 limits the effect to skin tones, 0 smooths the whole picture
  float tolerance = 50;   // 0..100: how wide the range of colours counted as skin is
};
Result<MutableImagePtr> applySoftenSkin(const Image& in, const SoftenSkinParams& p, const Frame& frame = {});
int softenSkinHalo(const SoftenSkinParams& p, int fullW, int fullH);

// ---- Red-eye: inside each circle, red pupils are desaturated and darkened.
struct RedEyeSpot {
  float x = 0.5f, y = 0.5f;   // normalized centre of the eye
  float radius = 0.02f;       // fraction of the long edge
};
struct RedEyeParams {
  std::vector<RedEyeSpot> spots;
  float sensitivity = 50;     // 0..100: how little red already counts as red-eye
  float darken = 40;          // 0..100: how much to darken the corrected pupil
};
Result<MutableImagePtr> applyRedEye(const Image& in, const RedEyeParams& p, const Frame& frame = {});

}  // namespace lightspot
