// ICC profiles for the colour spaces the engine can write. Generated in code (ICC v2.1 matrix/TRC
// profiles, ~3 KB), so no colour-management library or profile file is needed.
#pragma once

#include <cstdint>
#include <vector>

#include "image/image.h"

namespace lightspot {

// A complete profile for SRGB or DisplayP3 (both use the sRGB transfer curve). The linear variants and
// anything else return an empty vector. The bytes are built once and stay valid.
const std::vector<uint8_t>& iccProfileFor(ColorSpace cs);

// Profile description string ("sRGB", "Display P3").
const char* iccDescriptionFor(ColorSpace cs);

// A matrix/TRC RGB profile for arbitrary colorants (XYZ, D50-adapted). gamma <= 0 uses the sRGB curve, otherwise
// a pure power law. For tests and tools (e.g. to build an Adobe RGB profile).
std::vector<uint8_t> makeMatrixProfile(const char* name, const double r[3], const double g[3], const double b[3], double gamma);

// An embedded profile read from a source file.
struct IccInput {
  enum class Kind {
    Srgb,         // equivalent to sRGB: nothing to do
    DisplayP3,    // equivalent to Display P3: tag the image DisplayP3, the pipeline converts exactly
    Matrix,       // another RGB matrix/TRC profile: convert to sRGB with convertToSrgb()
    Unsupported,  // LUT based, Lab PCS, CMYK, gray...: treated as sRGB
  };
  Kind kind = Kind::Unsupported;
  // Matrix kind: 256-entry decoding tables (encoded 8-bit value -> linear) and the 3x3 matrix to linear sRGB.
  float lut[3][256];
  float toSrgb[9];
};
// Parses (untrusted) profile bytes; never fails, never reads out of bounds.
IccInput parseIccProfile(const uint8_t* data, size_t size);
// Converts RGBA8 pixels (rows of `stride` bytes) encoded in the profile's space to sRGB, clipping out-of-gamut colours.
void convertToSrgb(const IccInput& profile, uint8_t* rgba, int width, int height, size_t stride);

}  // namespace lightspot
