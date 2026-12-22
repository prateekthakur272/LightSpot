#include "graph/catalogue.h"

#include <cctype>
#include <cmath>
#include <map>
#include <vector>

#include "graph/looks.h"
#include "graph/registry.h"

namespace lightspot {

std::string looksJson() {
  Json arr = Json::array();
  for (const Preset& p : builtinLooks()) arr.push(p.toJson());
  return arr.dump();
}

namespace {

// ---- presentation metadata the engine cannot derive from its parameters

struct OpPresentation { const char* type; const char* label; const char* category; };
const OpPresentation kPresentation[] = {
    {"exposure", "Exposure", "Basic"}, {"white-balance", "White Balance", "Basic"}, {"tone", "Tone", "Basic"}, {"color", "Color", "Basic"},
    {"brightness", "Brightness", "Basic"}, {"ambiance", "Ambiance", "Basic"}, {"curve", "Tone Curve", "Basic"}, {"parametric-curve", "Parametric Curve", "Basic"},
    {"hsl", "Color Mixer", "Color"}, {"color-grading", "Color Grading", "Color"}, {"calibration", "Calibration", "Color"}, {"channel-mixer", "Channel Mixer", "Color"},
    {"lut", "LUT", "Color"}, {"black-white", "Black & White", "Color"},
    {"sharpen", "Sharpen", "Detail"}, {"detail", "Sharpening", "Detail"}, {"clarity", "Clarity", "Detail"}, {"structure", "Structure", "Detail"},
    {"texture", "Texture", "Detail"}, {"denoise", "Noise Reduction", "Detail"}, {"dehaze", "Dehaze", "Detail"},
    {"vignette", "Vignette", "Effects"}, {"grain", "Grain", "Effects"}, {"halation", "Halation", "Effects"}, {"glamour-glow", "Glamour Glow", "Effects"},
    {"lens-blur", "Lens Blur", "Effects"}, {"hdr-scape", "HDR Scape", "Effects"}, {"drama", "Drama", "Effects"}, {"tonal-contrast", "Tonal Contrast", "Effects"},
    {"noir", "Noir", "Effects"}, {"grunge", "Grunge", "Effects"}, {"grainy-film", "Grainy Film", "Effects"}, {"vintage", "Vintage", "Effects"},
    {"retrolux", "Retrolux", "Effects"}, {"frame", "Frame", "Effects"}, {"overlay", "Overlay", "Effects"},
    {"crop", "Crop", "Geometry"}, {"orientation", "Rotate & Flip", "Geometry"}, {"straighten", "Straighten", "Geometry"}, {"perspective", "Perspective", "Geometry"},
    {"expand", "Expand", "Geometry"}, {"lens-correction", "Lens Correction", "Geometry"},
    {"heal", "Heal", "Retouch"}, {"red-eye", "Red-Eye", "Retouch"}, {"soften-skin", "Soften Skin", "Retouch"},
    {"denoise-nlm", "Noise Reduction (Advanced)", "Detail"}, {"deblur", "Deblur", "Detail"}, {"local", "Local Adjustment", "Selective"}, {"raw-develop", "RAW Develop", "RAW"},
};

// Parameters that are a choice from a fixed list. The first entry is what an unknown value falls back to.
struct ChoiceSet { const char* type; const char* key; std::vector<const char*> values; };
const std::vector<ChoiceSet>& choiceSets() {
  static const std::vector<ChoiceSet> sets = {
      {"black-white", "filter", {"neutral", "red", "orange", "yellow", "green", "blue"}},
      {"lens-blur", "mode", {"radial", "linear"}},
      {"frame", "style", {"solid", "rounded", "double", "polaroid"}},
      {"expand", "fill", {"smart", "mirror", "color"}},
      {"overlay", "blend", {"normal", "multiply", "screen", "overlay", "soft-light", "add", "difference", "lighten", "darken"}},
      {"overlay", "fit", {"cover", "contain", "stretch"}},
      {"raw-develop", "whiteBalance", {"asShot", "custom"}},
      {"raw-develop", "highlights", {"clip", "keep"}},
  };
  return sets;
}

std::string titleOf(const std::string& key) {   // "shadowsHue" -> "Shadows Hue", "rx" -> "Rx"
  static const std::map<std::string, std::string> special = {{"ev", "Exposure (EV)"}, {"cx", "Center X"}, {"cy", "Center Y"}, {"rx", "Width"}, {"ry", "Height"},
      {"hue", "Hue"}, {"seed", "Seed"}, {"r", "Red"}, {"g", "Green"}, {"b", "Blue"}, {"hsl", "HSL"}};
  if (auto it = special.find(key); it != special.end()) return it->second;
  std::string out;
  for (size_t i = 0; i < key.size(); ++i) {
    const char c = key[i];
    if (i == 0) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    else if (std::isupper(static_cast<unsigned char>(c))) { out += ' '; out += c; }
    else out += c;
  }
  return out;
}

std::string titleOfType(const std::string& type) {
  std::string out;
  bool up = true;
  for (char c : type) { if (c == '-') { out += ' '; up = true; } else { out += up ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c; up = false; } }
  return out;
}

double step(double lo, double hi, bool integer) {
  if (integer) return 1;
  const double range = hi - lo;
  if (range <= 2.5) return 0.01;
  if (range <= 12) return 0.05;
  if (range <= 40) return 0.1;
  return 1;
}

}  // namespace

std::string operationsJson() {
  Json arr = Json::array();
  for (const auto& [type, def] : OperationRegistry::builtin().all()) {
    Json o = Json::object();
    const OpPresentation* pres = nullptr;
    for (const OpPresentation& p : kPresentation) if (type == p.type) pres = &p;
    o.set("type", type).set("label", pres ? pres->label : titleOfType(type)).set("category", pres ? pres->category : "Other");
    o.set("version", def.version).set("tileable", def.tileable);
    o.set("imageSpecific", isImageSpecificOp(type)).set("source", def.sourceOp);
    auto defaults = def.normalize(Json::object());
    const Json defaultsJson = defaults ? defaults.take() : Json::object();
    Json params = Json::array();
    for (const auto& [key, value] : defaultsJson.members()) {
      Json pj = Json::object();
      pj.set("name", key).set("label", titleOf(key)).set("default", value);
      if (value.isNumber()) {
        // Ask the engine itself what it clamps to: it is the authority, and this cannot drift from the implementation.
        auto probe = [&](double v) -> double {
          Json in = Json::object();
          in.set(key, v);
          auto n = def.normalize(in);
          return n ? n.value()[key].number(value.number()) : value.number();
        };
        const double lo = probe(-1e9), hi = probe(1e9);
        const bool integer = value.number() == std::floor(value.number()) && lo == std::floor(lo) && hi == std::floor(hi) &&
                             (key == "seed" || key == "quarterTurns" || key == "search" || key == "iterations");
        pj.set("kind", "number").set("min", lo).set("max", hi).set("step", step(lo, hi, integer)).set("integer", integer);
      } else if (value.isBool()) {
        pj.set("kind", "bool");
      } else if (value.isString()) {
        pj.set("kind", "string");
        for (const ChoiceSet& cs : choiceSets())
          if (type == cs.type && key == cs.key) {
            Json choices = Json::array();
            for (const char* v : cs.values) choices.push(std::string(v));
            pj.set("choices", std::move(choices));
          }
      } else {
        pj.set("kind", value.isArray() ? "array" : "object");
      }
      params.push(std::move(pj));
    }
    o.set("params", std::move(params));
    o.set("defaults", defaultsJson);
    arr.push(std::move(o));
  }
  return arr.dump();
}

}  // namespace lightspot
