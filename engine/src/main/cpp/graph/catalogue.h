// Introspection for UIs: the built-in presets and the available operations.
#pragma once

#include <string>

namespace lightspot {

// JSON array of the built-in "Looks" (see looks.h), each in Preset::toJson() form.
std::string looksJson();

// JSON array describing every registered operation:
//   [{"type","version","tileable","imageSpecific","source","defaults":{...normalized defaults}}]
std::string operationsJson();

}  // namespace lightspot
