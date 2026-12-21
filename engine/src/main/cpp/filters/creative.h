// Creative / Snapseed-style operations on the working format (RGBA32F, linear sRGB).
//
// Conventions as in detail.h: radii are relative to the image's long edge (reference 1000 px)
// so preview and export match; `frame` places a tile inside the whole image; every *Halo()
// is the exact margin a tile needs; functions never modify their input.
#pragma once

#include <array>
#include <string>
#include <vector>
#include <vector>

#include "image/image.h"
#include "image/lowpass.h"

namespace lightspot {

// ---- Tune Image extras
Result<MutableImagePtr> applyBrightness(const Image& in, float amount);                  // -100..100
Result<MutableImagePtr> applyAmbiance(const Image& in, float amount, const Frame& f = {});  // -100..100
int ambianceHalo(int W, int H);  // 0: the blur comes from a whole-image plane
std::vector<PlaneRequest> ambiancePlanes(int W, int H);

// ---- Details
Result<MutableImagePtr> applyStructure(const Image& in, float amount, const Frame& f = {});  // -100..100
int structureHalo(int W, int H);

// ---- Filters
struct BlackWhiteParams {
  std::string filter = "neutral";  // neutral|red|orange|yellow|green|blue (colour filter on the lens)
  float contrast = 0, brightness = 0;  // -100..100
  float toning = 0;                    // 0..100 sepia
  float mix = 100;                     // 0..100: how much of the black-and-white is blended over the colour original
};
// The channel mix of a colour filter (neutral, red, ...): weights of encoded R, G, B.
std::array<float, 3> blackWhiteMix(const std::string& filter);
Result<MutableImagePtr> applyBlackWhite(const Image& in, const BlackWhiteParams& p);

struct NoirParams { float strength = 50, wash = 0, grain = 20, vignette = 30; int seed = 0; };  // 0..100
Result<MutableImagePtr> applyNoir(const Image& in, const NoirParams& p, const Frame& f = {});

struct GlamourParams { float glow = 50, saturation = 0, warmth = 0; };  // glow 0..100; others -100..100
Result<MutableImagePtr> applyGlamourGlow(const Image& in, const GlamourParams& p, const Frame& f = {});
int glamourHalo(int W, int H);
std::vector<PlaneRequest> glamourPlanes(int W, int H);

struct TonalContrastParams { float high = 0, mid = 0, low = 0; };  // -100..100 (highlights/midtones/shadows)
Result<MutableImagePtr> applyTonalContrast(const Image& in, const TonalContrastParams& p, const Frame& f = {});
int tonalContrastHalo(int W, int H);
std::vector<PlaneRequest> tonalContrastPlanes(int W, int H);

struct HdrParams { float strength = 50, saturation = 0, shadows = 0; };  // 0..100, -100..100, 0..100
Result<MutableImagePtr> applyHdrScape(const Image& in, const HdrParams& p, const Frame& f = {});
int hdrHalo(int W, int H);  // the fine scale only; the coarse scale is a plane
std::vector<PlaneRequest> hdrPlanes(int W, int H);

struct DramaParams { float amount = 50, saturation = 0; };  // 0..100, -100..100
Result<MutableImagePtr> applyDrama(const Image& in, const DramaParams& p, const Frame& f = {});
int dramaHalo(int W, int H);
std::vector<PlaneRequest> dramaPlanes(int W, int H);

struct LensBlurParams {
  bool linear = false;         // false: elliptical focus area, true: focus band
  float cx = 0.5f, cy = 0.5f;  // focus centre, normalized
  float rx = 0.2f, ry = 0.2f;  // half sizes as fraction of the long edge (linear: rx = half band width)
  float angle = 0;             // degrees
  float strength = 50, transition = 50, vignette = 0;  // 0..100
};
Result<MutableImagePtr> applyLensBlur(const Image& in, const LensBlurParams& p, const Frame& f = {});
int lensBlurHalo(const LensBlurParams& p, int W, int H);
std::vector<PlaneRequest> lensBlurPlanes(const LensBlurParams& p, int W, int H);

struct GrungeParams { float texture = 50, contrast = 20, saturation = -20; int seed = 0; };  // 0..100, +-100
Result<MutableImagePtr> applyGrunge(const Image& in, const GrungeParams& p, const Frame& f = {});

struct GrainyFilmParams { float grain = 40, size = 30, fade = 20, contrast = 10; int seed = 0; };
Result<MutableImagePtr> applyGrainyFilm(const Image& in, const GrainyFilmParams& p, const Frame& f = {});

struct VintageParams { float fade = 30, warmth = 30, saturation = -10, vignette = 30; };
Result<MutableImagePtr> applyVintage(const Image& in, const VintageParams& p, const Frame& f = {});

struct RetroluxParams { float leak = 50, leakAngle = 45, scratches = 30, contrast = 20, saturation = 0, grain = 25; int seed = 0; };
Result<MutableImagePtr> applyRetrolux(const Image& in, const RetroluxParams& p, const Frame& f = {});

struct FrameParams {
  std::string style = "solid";  // solid|rounded|double|polaroid
  float width = 5;              // 0..30, % of the short edge
  float r = 1, g = 1, b = 1;    // sRGB colour 0..1
};
Result<MutableImagePtr> applyFrame(const Image& in, const FrameParams& p, const Frame& f = {});

// ---- Channel mixer: every output channel is a weighted mix of the input channels (in sRGB-encoded values, as in Photoshop).
// Percent weights; the identity is red = (100, 0, 0), green = (0, 100, 0), blue = (0, 0, 100).
struct ChannelMixerParams {
  float m[3][3] = {{100, 0, 0}, {0, 100, 0}, {0, 0, 100}};   // m[out][in]
};
Result<MutableImagePtr> applyChannelMixer(const Image& in, const ChannelMixerParams& p);

// ---- Halation: light bleeding around bright areas, with a colour (film's red-orange glow around lights and highlights).
struct HalationParams {
  float amount = 0;       // 0..100
  float threshold = 70;   // 0..100: encoded luma above which a pixel glows
  float radius = 40;      // 0..100: how far the glow spreads (about 0.4% to 3.4% of the long edge)
  float hue = 8;          // degrees: 0 red, 30 orange
  float saturation = 85;  // 0..100
};
Result<MutableImagePtr> applyHalation(const Image& in, const HalationParams& p, const Frame& f = {});
int halationHalo(const HalationParams& p, int W, int H);   // 0: the glow comes from a whole-image plane
std::vector<PlaneRequest> halationPlanes(const HalationParams& p, int W, int H);

// ---- Geometry that is not tileable (whole-image only)
// Keystone / rotate. vertical/horizontal -100..100 (about +-30 deg), rotate -45..45 deg,
// scale 50..150 %. Zooms in as much as needed so no empty corners show (when scale >= 100).
Result<MutableImagePtr> applyPerspective(const Image& in, float vertical, float horizontal, float rotate, float scale);

// Canvas expansion. Margins are fractions of the width/height (0..1).
struct ExpandParams {
  float left = 0, top = 0, right = 0, bottom = 0;
  std::string fill = "smart";  // smart (mirrored, progressively blurred) | mirror | color
  float r = 0, g = 0, b = 0;   // sRGB colour for fill = color
};
Result<MutableImagePtr> applyExpand(const Image& in, const ExpandParams& p);
void expandedSize(const ExpandParams& p, int W, int H, int& outW, int& outH);

// Healing / spot removal.
struct HealSpot {
  float x = 0, y = 0;     // target centre, normalized
  float radius = 0.02f;   // fraction of the long edge
  bool autoSource = true;
  float sx = 0, sy = 0;   // source centre when !autoSource
};
Result<MutableImagePtr> applyHeal(const Image& in, const std::vector<HealSpot>& spots);

}  // namespace lightspot
