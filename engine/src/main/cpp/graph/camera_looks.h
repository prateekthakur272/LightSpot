// Camera and film looks (Kodak, Fujifilm, Nikon, Hasselblad, Canon, Sony, Leica, Ilford, Polaroid, CineStill, Lomography, Agfa):
// preset JSON documents, parsed by builtinLooks(). See camera_looks.cpp for what they are and are not.
#pragma once

#include <cstddef>

namespace lightspot {

extern const char* const kCameraLooks[];
extern const size_t kCameraLookCount;

}  // namespace lightspot
