// Introspection for UIs: the built-in presets and the available operations.
#pragma once

#include <string>

namespace lightspot {

// JSON array of the built-in "Looks" (see looks.h), each in Preset::toJson() form.
std::string looksJson();

// JSON array describing every registered operation, enough to build a UI without hard-coding anything:
//   [{"type","label","category","version","tileable","imageSpecific","source","defaults":{...},
//     "params":[{"name","label","kind":"number|bool|string|array|object","default",
//                number: "min","max","step","integer"; string: "choices" (when it is a fixed list)}]}]
// Ranges are not stored anywhere else: they are read back from the engine's own normalization, so they are what it really clamps to.
std::string operationsJson();

}  // namespace lightspot
