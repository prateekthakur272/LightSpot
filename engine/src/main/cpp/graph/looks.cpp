#include "graph/looks.h"

namespace lightspot {

namespace {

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
};

}  // namespace

const std::vector<Preset>& builtinLooks() {
  static const std::vector<Preset> looks = [] {
    std::vector<Preset> v;
    for (const char* text : kLooks) {
      auto p = Preset::parse(text);
      if (p) v.push_back(p.take());
    }
    return v;
  }();
  return looks;
}

}  // namespace lightspot
