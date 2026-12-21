// Display-referred histogram (sRGB-encoded values), for the editor's histogram widget.
#pragma once

#include <array>
#include <cstdint>

#include "image/image.h"

namespace lightspot {

struct Histogram {
  std::array<uint32_t, 256> r{}, g{}, b{}, luma{};
};

Histogram computeHistogram(const Image& img);

}  // namespace lightspot
