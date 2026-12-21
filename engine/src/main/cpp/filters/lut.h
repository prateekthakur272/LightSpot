// 3D colour lookup tables (Adobe/Resolve ".cube" files), applied like a photo "filter".
#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "image/image.h"

namespace lightspot {

struct Lut3D {
  int size = 0;                          // entries per axis (2..kMaxLutSize)
  float domainMin[3] = {0, 0, 0};
  float domainMax[3] = {1, 1, 1};
  std::vector<float> table;              // size^3 RGB triples; red index varies fastest
};

constexpr int kMaxLutSize = 128;
constexpr size_t kMaxLutFileBytes = 64u << 20;

// Parses a .cube file (untrusted input). Only 3D LUTs are supported; 1D tables and malformed or
// oversized files are rejected with an error.
Result<std::shared_ptr<const Lut3D>> parseCubeLut(std::string_view text);

// The LUT is defined on sRGB-encoded values: pixels are encoded, looked up (trilinear), blended with the
// original by `amount` (0..1) and converted back to linear light.
Result<MutableImagePtr> applyLut(const Image& in, const Lut3D& lut, float amount);

}  // namespace lightspot
