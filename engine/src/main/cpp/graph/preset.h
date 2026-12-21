// Presets: a named bundle of adjustment operations that can be applied to any
// document at a chosen strength. Geometry and local adjustments are image
// specific and therefore rejected.
#pragma once

#include <string>
#include <vector>

#include "graph/edit_document.h"
#include "graph/registry.h"

namespace lightspot {

struct Preset {
  std::string name;
  std::string brand;        // "Kodak", "Fujifilm", ... ("LightSpot" for the general looks): lets a UI group looks
  std::string description;  // one line: what the look is modelled on
  bool monochrome = false;  // black and white (including toned): a UI can offer these separately
  std::vector<Operation> operations;

  Json toJson() const;
  static Result<Preset> fromJson(const Json& j);
  static Result<Preset> parse(std::string_view text);
};

// Returns a copy of `doc` with the preset merged in. An existing operation of the
// same type is replaced (keeping its id); otherwise the operation is appended.
// `amount` in [0,1] interpolates every numeric parameter from its default (0) to
// the preset's value (1); curves interpolate towards the identity line.
Result<EditDocument> applyPreset(const EditDocument& doc, const Preset& preset, float amount = 1.0f,
                                 const OperationRegistry& registry = OperationRegistry::builtin());

}  // namespace lightspot
