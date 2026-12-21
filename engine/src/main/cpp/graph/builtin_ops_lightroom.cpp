// Lightroom-style develop tools. Parameter reference (ranges are clamped; defaults in brackets):
//
//   color-grading   <range>Hue [0,360], <range>Sat [0,100] (0), <range>Lum [-100,100] (0) for shadows, midtones, highlights
//                   and global; blending [0,100] (50), balance [-100,100] (0)
//   calibration     redHue, redSat, greenHue, greenSat, blueHue, blueSat, shadowsTint  [-100,100]
//   dehaze          amount [-100,100]: + removes haze (whole-image dark channel plane), - adds it
//   lens-correction distortion [-100,100], scale [50,150] (100), caRed, caBlue [-100,100], vignette [-100,100],
//                   defringePurple, defringeGreen [0,100]       (resamples: whole image, never tiled)
//   detail          amount [0,150] (0), radius [0.5,3] (1), detail [0,100] (25), masking [0,100] (0)
//   texture         amount [-100,100]
//   parametric-curve highlights, lights, darks, shadows [-100,100]; shadowSplit (25), midSplit (50), highlightSplit (75) [5,95]
#include "filters/filters.h"
#include "filters/lightroom.h"
#include "graph/op_helpers.h"

namespace lightspot::ops {

namespace {

#define WHEEL(name) {#name "Hue", 0, 0, 360}, {#name "Sat", 0, 0, 100}, {#name "Lum", 0, -100, 100}
constexpr Spec kGrading[] = {WHEEL(shadows), WHEEL(midtones), WHEEL(highlights), WHEEL(global), {"blending", 50, 0, 100}, {"balance", 0, -100, 100}};
#undef WHEEL
constexpr Spec kCalibration[] = {{"redHue", 0, -100, 100}, {"redSat", 0, -100, 100}, {"greenHue", 0, -100, 100}, {"greenSat", 0, -100, 100},
                                 {"blueHue", 0, -100, 100}, {"blueSat", 0, -100, 100}, {"shadowsTint", 0, -100, 100}};
constexpr Spec kDehaze[] = {{"amount", 0, -100, 100}};
constexpr Spec kLensCorr[] = {{"distortion", 0, -100, 100}, {"scale", 100, 50, 150}, {"caRed", 0, -100, 100}, {"caBlue", 0, -100, 100},
                              {"vignette", 0, -100, 100}, {"defringePurple", 0, 0, 100}, {"defringeGreen", 0, 0, 100}};
constexpr Spec kDetail[] = {{"amount", 0, 0, 150}, {"radius", 1.0, 0.5, 3.0}, {"detail", 25, 0, 100}, {"masking", 0, 0, 100}};
constexpr Spec kTexture[] = {{"amount", 0, -100, 100}};
constexpr Spec kParametric[] = {{"highlights", 0, -100, 100}, {"lights", 0, -100, 100}, {"darks", 0, -100, 100}, {"shadows", 0, -100, 100},
                                {"shadowSplit", 25, 5, 95}, {"midSplit", 50, 5, 95}, {"highlightSplit", 75, 5, 95}};

float f(const Json& n, const char* k) { return static_cast<float>(n[k].number()); }

GradingWheel wheelOf(const Json& n, const char* name) {
  const std::string s(name);
  return {f(n, (s + "Hue").c_str()), f(n, (s + "Sat").c_str()), f(n, (s + "Lum").c_str())};
}

ColorGradingParams gradingOf(const Json& n) {
  ColorGradingParams p;
  p.shadows = wheelOf(n, "shadows"); p.midtones = wheelOf(n, "midtones"); p.highlights = wheelOf(n, "highlights"); p.global = wheelOf(n, "global");
  p.blending = f(n, "blending"); p.balance = f(n, "balance");
  return p;
}

DetailParams detailOf(const Json& n) { return {f(n, "amount"), f(n, "radius"), f(n, "detail"), f(n, "masking")}; }

ParametricCurveParams parametricOf(const Json& n) {
  return {f(n, "highlights"), f(n, "lights"), f(n, "darks"), f(n, "shadows"), f(n, "shadowSplit"), f(n, "midSplit"), f(n, "highlightSplit")};
}

LensCorrectionParams lensCorrOf(const Json& n) {
  LensCorrectionParams p;
  p.distortion = f(n, "distortion"); p.scale = f(n, "scale"); p.caRed = f(n, "caRed"); p.caBlue = f(n, "caBlue");
  p.vignette = f(n, "vignette"); p.defringePurple = f(n, "defringePurple"); p.defringeGreen = f(n, "defringeGreen");
  return p;
}

}  // namespace

void registerLightroomOps(OperationRegistry& r) {
  {
    OperationDef d;
    d.type = "color-grading"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kGrading); };
    d.presetHolds = [](const std::string& key) { return key.size() > 3 && key.compare(key.size() - 3, 3, "Hue") == 0; };   // hue angles
    d.isIdentity = [](const Json& n) { return gradingOf(n).shadows.isNeutral() && gradingOf(n).midtones.isNeutral() && gradingOf(n).highlights.isNeutral() && gradingOf(n).global.isNeutral(); };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyColorGrading(*in, gradingOf(n))); };
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "calibration"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kCalibration); };
    d.isIdentity = [](const Json& n) { return isDef(n, kCalibration); };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame&) {
      return wrap(applyCalibration(*in, {f(n, "redHue"), f(n, "redSat"), f(n, "greenHue"), f(n, "greenSat"), f(n, "blueHue"), f(n, "blueSat"), f(n, "shadowsTint")}));
    };
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "dehaze"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kDehaze); };
    d.isIdentity = [](const Json& n) { return n["amount"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyDehaze(*in, f(n, "amount"), fr)); };
    // Only removing haze needs the whole-image dark channel; adding it is a plain blend.
    d.planes = [](const Json& n, int W, int H) { return n["amount"].number() > 0 ? dehazePlanes(W, H) : std::vector<PlaneRequest>{}; };
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "lens-correction"; d.tileable = false;   // it resamples the image
    d.normalize = [](const Json& p) { return norm(p, kLensCorr); };
    d.isIdentity = [](const Json& n) { return lensCorrOf(n).isIdentity(); };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyLensCorrection(*in, lensCorrOf(n))); };
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "detail"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kDetail); };
    d.isIdentity = [](const Json& n) { return n["amount"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyDetail(*in, detailOf(n), fr)); };
    d.halo = [](const Json& n, int W, int H) { return detailHalo(detailOf(n), W, H); };
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "texture"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kTexture); };
    d.isIdentity = [](const Json& n) { return n["amount"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyTexture(*in, f(n, "amount"), fr)); };
    d.halo = [](const Json&, int W, int H) { return textureHalo(W, H); };
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "parametric-curve"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kParametric); };
    d.isIdentity = [](const Json& n) { return n["highlights"].number() == 0 && n["lights"].number() == 0 && n["darks"].number() == 0 && n["shadows"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyToneLut(*in, buildParametricToneLut(parametricOf(n)))); };
    r.add(std::move(d));
  }
}

}  // namespace lightspot::ops
