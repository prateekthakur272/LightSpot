// Representative, strong settings for every operation (anything missing is run with its defaults): used by the golden-image test
// and by the real-image checker, so both exercise the same edits.
#pragma once

#include <map>
#include <string>

namespace {

const std::map<std::string, std::string>& strongParams() {
  static const std::map<std::string, std::string> m = {
      {"denoise-nlm", R"({"luminance":60,"color":40,"detail":30,"search":2})"}, {"deblur", R"({"amount":80,"radius":1.2,"iterations":4})"},
      {"soften-skin", R"({"amount":80,"radius":12,"smoothness":40,"skinOnly":40})"},
      {"red-eye", R"({"spots":[{"x":0.4,"y":0.4,"radius":0.08},{"x":0.7,"y":0.3,"radius":0.06}],"sensitivity":90})"},
      {"exposure", R"({"ev":1.5})"}, {"white-balance", R"({"temperature":4200,"tint":30})"},
      {"tone", R"({"contrast":50,"highlights":-60,"shadows":60,"whites":30,"blacks":-30})"}, {"color", R"({"saturation":40,"vibrance":60})"},
      {"curve", R"({"master":[[0,0],[0.3,0.2],[0.7,0.85],[1,1]],"red":[[0,0],[1,0.9]]})"},
      {"orientation", R"({"quarterTurns":1,"flipH":true})"}, {"crop", R"({"x":0.1,"y":0.15,"width":0.7,"height":0.6})"}, {"straighten", R"({"angle":6})"},
      {"hsl", R"({"redSat":40,"blueHue":30,"greenLum":-30,"orangeSat":-40})"}, {"sharpen", R"({"amount":120,"radius":2,"threshold":10})"},
      {"clarity", R"({"amount":80})"}, {"denoise", R"({"luminance":70,"color":80})"}, {"vignette", R"({"amount":-70,"roundness":20})"},
      {"grain", R"({"amount":60,"size":40,"seed":3})"}, {"brightness", R"({"amount":50})"}, {"ambiance", R"({"amount":70})"},
      {"structure", R"({"amount":80})"}, {"black-white", R"({"filter":"red","contrast":30,"toning":40})"}, {"noir", R"({"strength":80,"wash":30})"},
      {"glamour-glow", R"({"glow":70,"warmth":30})"}, {"tonal-contrast", R"({"high":60,"mid":50,"low":70})"}, {"hdr-scape", R"({"strength":80,"shadows":50,"saturation":20})"},
      {"drama", R"({"amount":80,"saturation":-20})"}, {"lens-blur", R"({"strength":70,"rx":0.15,"ry":0.1,"angle":20,"vignette":40})"},
      {"grunge", R"({"texture":70,"seed":2})"}, {"grainy-film", R"({"grain":60,"fade":40,"seed":5})"}, {"vintage", R"({"fade":50,"warmth":50,"vignette":50})"},
      {"retrolux", R"({"leak":70,"scratches":50,"grain":30,"seed":4})"}, {"frame", R"({"style":"rounded","width":6,"r":0.9,"g":0.85,"b":0.8})"},
      {"perspective", R"({"vertical":40,"horizontal":-20,"rotate":3})"}, {"expand", R"({"left":0.1,"right":0.05,"top":0.1,"fill":"smart"})"},
      {"heal", R"({"spots":[{"x":0.5,"y":0.5,"radius":0.03},{"x":0.2,"y":0.3,"radius":0.02}]})"},
      {"color-grading", R"({"shadowsHue":200,"shadowsSat":60,"highlightsHue":35,"highlightsSat":60,"globalHue":20,"globalSat":20,"balance":10})"},
      {"calibration", R"({"redHue":30,"greenSat":-30,"blueHue":-25,"blueSat":40,"shadowsTint":30})"}, {"dehaze", R"({"amount":70})"},
      {"lens-correction", R"({"distortion":30,"scale":105,"caRed":30,"caBlue":-30,"vignette":40,"defringePurple":60,"defringeGreen":40})"},
      {"detail", R"({"amount":100,"radius":1.5,"detail":50,"masking":40})"}, {"texture", R"({"amount":70})"},
      {"parametric-curve", R"({"shadows":50,"darks":-30,"lights":40,"highlights":-50})"},
      {"local", R"({"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.3,"ry":0.2,"feather":40},{"type":"luminance","min":0.1,"max":0.9,"feather":0.2,"mode":"intersect"}],
          "operations":[{"type":"exposure","parameters":{"ev":0.8}},{"type":"clarity","parameters":{"amount":50}},{"type":"dehaze","parameters":{"amount":40}}]})"},
  };
  return m;
}


}  // namespace
