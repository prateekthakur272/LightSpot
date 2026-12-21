// "Looks": built-in presets, one tap starting points (Snapseed's Looks tool). Each is an ordinary
// Preset, so applyPreset() merges it into a document at any strength and the user can keep editing.
#pragma once

#include <vector>

#include "graph/preset.h"

namespace lightspot {

const std::vector<Preset>& builtinLooks();

}  // namespace lightspot
