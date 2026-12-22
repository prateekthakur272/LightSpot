#include "graph/looks.h"

#include <map>
#include <string>

#include "graph/camera_looks.h"

namespace lightspot {

namespace {

// One line for each of the general looks, shown under the name in a picker.
std::string describe(const std::string& name) {
  static const std::map<std::string, std::string> d = {
      {"Portrait", "Soft, flattering skin with a gentle glow and lifted shadows."},
      {"Smooth", "Smooths texture and adds a soft glow for a clean, dreamy finish."},
      {"Pop", "Vivid colour and punchy midtones that make a picture jump."},
      {"Accent", "Dramatic local contrast with extra ambiance and a touch of vibrance."},
      {"Faded Glow", "Faded, warm film tones with a glowing highlight bloom."},
      {"Morning", "Bright, warm morning light with a soft golden glow."},
      {"Bright", "Opens shadows and brightens the whole picture."},
      {"Fine Art", "Muted colour, strong tonal contrast and a gentle dark vignette."},
      {"Push", "HDR-style detail and rich colour, pushed hard."},
      {"Structure", "Crisp texture and micro-contrast for rough surfaces and architecture."},
      {"Silhouette", "Darkens the scene so bright backgrounds turn subjects into shapes."},
      {"Black & White", "Classic monochrome with balanced contrast."},
      {"Noir", "Deep blacks, hard contrast, grain and a heavy vignette."},
      {"Vintage Film", "Faded colour, warm cast and a soft vignette like an old print."},
      {"Retro", "Light leaks, scratches and grain for a worn, retro feel."},
      {"Grainy Film", "Visible film grain with softly faded blacks."},
      {"Grunge", "Gritty texture, strong contrast and muted colour."},
      {"Teal & Orange", "Cinema colour: warm skin tones against cool teal shadows."},
      {"Cinematic", "Wide-screen movie mood with graded shadows and highlights."},
      {"Bleach Bypass", "Silvery, desaturated, high-contrast look of skipped-bleach film."},
      {"Clear Sky", "Deepens blue skies and removes haze."},
      {"Soft Skin", "Gently smooths skin texture while keeping eyes and edges sharp."},
      {"Matte Film", "Lifted blacks and muted colour for a modern matte finish."},
  };
  auto it = d.find(name);
  return it != d.end() ? it->second : std::string();
}

const char* kLooks[] = {
    R"({"name":"Portrait","operations":[
      {"type":"structure","parameters":{"amount":-20}},{"type":"ambiance","parameters":{"amount":20}},
      {"type":"tone","parameters":{"shadows":15,"highlights":-10}},{"type":"glamour-glow","parameters":{"glow":25,"warmth":15}}]})",
    R"({"name":"Smooth","operations":[
      {"type":"structure","parameters":{"amount":-45}},{"type":"glamour-glow","parameters":{"glow":35}},
      {"type":"color","parameters":{"vibrance":10}}]})",
    R"({"name":"Pop","operations":[
      {"type":"color","parameters":{"vibrance":45,"saturation":15}},{"type":"tonal-contrast","parameters":{"mid":35,"high":15}},
      {"type":"brightness","parameters":{"amount":10}}]})",
    R"({"name":"Accent","operations":[
      {"type":"drama","parameters":{"amount":35}},{"type":"ambiance","parameters":{"amount":30}},
      {"type":"color","parameters":{"vibrance":20}}]})",
    R"({"name":"Faded Glow","operations":[
      {"type":"vintage","parameters":{"fade":45,"warmth":25,"saturation":-10,"vignette":15}},
      {"type":"glamour-glow","parameters":{"glow":40,"warmth":20}}]})",
    R"({"name":"Morning","operations":[
      {"type":"exposure","parameters":{"ev":0.25}},{"type":"ambiance","parameters":{"amount":30}},
      {"type":"glamour-glow","parameters":{"glow":30,"warmth":35}},{"type":"white-balance","parameters":{"temperature":5600}}]})",
    R"({"name":"Bright","operations":[
      {"type":"brightness","parameters":{"amount":35}},{"type":"ambiance","parameters":{"amount":20}},
      {"type":"tone","parameters":{"shadows":30,"whites":10}}]})",
    R"({"name":"Fine Art","operations":[
      {"type":"tonal-contrast","parameters":{"high":30,"mid":40,"low":30}},{"type":"drama","parameters":{"amount":30}},
      {"type":"color","parameters":{"saturation":-25}},{"type":"vignette","parameters":{"amount":-25}}]})",
    R"({"name":"Push","operations":[
      {"type":"hdr-scape","parameters":{"strength":50,"shadows":40,"saturation":15}},{"type":"color","parameters":{"vibrance":20}}]})",
    R"({"name":"Structure","operations":[
      {"type":"structure","parameters":{"amount":60}},{"type":"tonal-contrast","parameters":{"high":30,"mid":20}},
      {"type":"sharpen","parameters":{"amount":30}}]})",
    R"({"name":"Silhouette","operations":[
      {"type":"exposure","parameters":{"ev":-0.6}},{"type":"tone","parameters":{"contrast":50,"blacks":-40,"shadows":-30}},
      {"type":"vignette","parameters":{"amount":-55}}]})",
    R"({"name":"Black & White","operations":[
      {"type":"black-white","parameters":{"filter":"neutral","contrast":20}}]})",
    R"({"name":"Noir","operations":[{"type":"noir","parameters":{"strength":70,"wash":10,"grain":30,"vignette":40}}]})",
    R"({"name":"Vintage Film","operations":[
      {"type":"vintage","parameters":{"fade":40,"warmth":40,"saturation":-15,"vignette":35}},
      {"type":"grain","parameters":{"amount":25,"size":30}}]})",
    R"({"name":"Retro","operations":[
      {"type":"retrolux","parameters":{"leak":55,"leakAngle":40,"scratches":30,"contrast":25,"grain":25}}]})",
    R"({"name":"Grainy Film","operations":[
      {"type":"grainy-film","parameters":{"grain":55,"size":35,"fade":25,"contrast":15}}]})",
    R"({"name":"Grunge","operations":[{"type":"grunge","parameters":{"texture":55,"contrast":30,"saturation":-25}}]})",
    R"({"name":"Teal & Orange","operations":[
      {"type":"color-grading","parameters":{"shadowsHue":195,"shadowsSat":45,"highlightsHue":35,"highlightsSat":55,"midtonesHue":30,"midtonesSat":10,"blending":60}},
      {"type":"tone","parameters":{"contrast":20}},{"type":"color","parameters":{"vibrance":15}}]})",
    R"({"name":"Cinematic","operations":[
      {"type":"color-grading","parameters":{"shadowsHue":215,"shadowsSat":35,"shadowsLum":-10,"highlightsHue":45,"highlightsSat":30,"balance":-10}},
      {"type":"parametric-curve","parameters":{"shadows":-25,"highlights":-10,"lights":15}},{"type":"texture","parameters":{"amount":15}},
      {"type":"vignette","parameters":{"amount":-25}}]})",
    R"({"name":"Bleach Bypass","operations":[
      {"type":"color","parameters":{"saturation":-45}},{"type":"tone","parameters":{"contrast":45,"blacks":-20}},
      {"type":"texture","parameters":{"amount":30}},{"type":"grain","parameters":{"amount":20,"size":35}}]})",
    R"({"name":"Clear Sky","operations":[
      {"type":"dehaze","parameters":{"amount":35}},{"type":"color","parameters":{"vibrance":25}},
      {"type":"hsl","parameters":{"blueSat":25,"aquaSat":15,"blueLum":-15}},{"type":"detail","parameters":{"amount":40,"radius":1,"detail":30,"masking":25}}]})",
    R"({"name":"Soft Skin","operations":[
      {"type":"texture","parameters":{"amount":-35}},{"type":"glamour-glow","parameters":{"glow":20,"warmth":10}},
      {"type":"tone","parameters":{"highlights":-15,"shadows":10}},{"type":"calibration","parameters":{"redSat":-10}}]})",
    R"({"name":"Matte Film","operations":[
      {"type":"parametric-curve","parameters":{"shadows":35,"darks":15,"highlights":-15}},
      {"type":"color-grading","parameters":{"shadowsHue":190,"shadowsSat":25,"highlightsHue":50,"highlightsSat":20,"globalSat":0}},
      {"type":"color","parameters":{"saturation":-12}},{"type":"grain","parameters":{"amount":25,"size":30}}]})",
};

}  // namespace

const std::vector<Preset>& builtinLooks() {
  static const std::vector<Preset> looks = [] {
    std::vector<Preset> v;
    auto add = [&](const char* text) {
      auto p = Preset::parse(text);
      if (!p) return;
      Preset preset = p.take();
      if (preset.brand.empty()) preset.brand = "LightSpot";
      if (preset.description.empty()) preset.description = describe(preset.name);
      v.push_back(std::move(preset));
    };
    for (const char* text : kLooks) add(text);
    for (size_t i = 0; i < kCameraLookCount; ++i) add(kCameraLooks[i]);
    return v;
  }();
  return looks;
}

}  // namespace lightspot
