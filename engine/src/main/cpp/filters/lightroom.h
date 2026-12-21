// Lightroom-style develop tools: colour grading, calibration, dehaze, lens correction, detail (sharpening) and
// texture, and a parametric tone curve. Conventions as in creative.h: radii relative to the long edge, `frame`
// places a tile in the full image, nothing modifies its input.
#pragma once

#include <vector>

#include "image/image.h"
#include "image/lowpass.h"

namespace lightspot {

// ---- Colour grading: three tonal wheels (shadows, midtones, highlights) plus a global one.
struct GradingWheel {
  float hue = 0;   // degrees 0..360
  float sat = 0;   // 0..100: strength of the tint
  float lum = 0;   // -100..100: lightness shift of that tonal range
  bool isNeutral() const { return sat == 0 && lum == 0; }
};
struct ColorGradingParams {
  GradingWheel shadows, midtones, highlights, global;
  float blending = 50;  // 0..100: how softly the three ranges overlap
  float balance = 0;    // -100..100: moves the ranges towards shadows (-) or highlights (+)
};
Result<MutableImagePtr> applyColorGrading(const Image& in, const ColorGradingParams& p);

// ---- Calibration: hue and saturation of the three primaries, and a green/magenta tint of the shadows.
struct CalibrationParams {
  float redHue = 0, redSat = 0, greenHue = 0, greenSat = 0, blueHue = 0, blueSat = 0;  // -100..100
  float shadowsTint = 0;                                                                // -100..100 (+ = magenta)
};
Result<MutableImagePtr> applyCalibration(const Image& in, const CalibrationParams& p);

// ---- Dehaze: dark-channel prior with a whole-image dark channel plane and atmospheric light.
// amount -100..100: positive removes haze, negative adds it.
Result<MutableImagePtr> applyDehaze(const Image& in, float amount, const Frame& frame = {});
std::vector<PlaneRequest> dehazePlanes(int fullW, int fullH);

// ---- Lens correction (whole image: it resamples).
struct LensCorrectionParams {
  float distortion = 0;       // -100..100: + corrects barrel distortion, - corrects pincushion
  float scale = 100;          // 50..150 %: zoom, to hide the borders a correction can expose
  float caRed = 0, caBlue = 0;          // -100..100: lateral chromatic aberration (radial scale of the red / blue channel)
  float vignette = 0;         // -100..100: + brightens the corners (corrects lens vignetting)
  float defringePurple = 0, defringeGreen = 0;  // 0..100: remove purple / green fringes along high-contrast edges
  bool isIdentity() const {
    return distortion == 0 && scale == 100 && caRed == 0 && caBlue == 0 && vignette == 0 && defringePurple == 0 && defringeGreen == 0;
  }
};
Result<MutableImagePtr> applyLensCorrection(const Image& in, const LensCorrectionParams& p);

// ---- Detail: luminance sharpening as in Lightroom's Detail panel, and texture.
struct DetailParams {
  float amount = 0;    // 0..150
  float radius = 1.0f; // 0.5..3 (sigma in pixels at a 1000 px long edge)
  float detail = 25;   // 0..100: low = suppress halos, high = bring out fine detail
  float masking = 0;   // 0..100: restrict sharpening to edges (0 = everywhere)
};
Result<MutableImagePtr> applyDetail(const Image& in, const DetailParams& p, const Frame& frame = {});
int detailHalo(const DetailParams& p, int fullW, int fullH);

// Texture: mid-frequency contrast that spares strong edges. amount -100..100.
Result<MutableImagePtr> applyTexture(const Image& in, float amount, const Frame& frame = {});
int textureHalo(int fullW, int fullH);

// ---- Parametric tone curve: four region sliders and three split points (all 0..100 for splits, -100..100 for
// the regions), as a tone table for applyToneLut().
struct ParametricCurveParams {
  float highlights = 0, lights = 0, darks = 0, shadows = 0;
  float shadowSplit = 25, midSplit = 50, highlightSplit = 75;
};
std::vector<float> buildParametricToneLut(const ParametricCurveParams& p);

}  // namespace lightspot
