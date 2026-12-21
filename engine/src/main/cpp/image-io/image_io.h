// Decoding and encoding of interchange formats into engine images.
//
// Always available: PPM (P6) - handy for tests and tooling.
// Optional (CMake LIGHTSPOT_WITH_PNG / LIGHTSPOT_WITH_JPEG): PNG via libpng,
// JPEG via libjpeg(-turbo). Imported files are untrusted input: dimensions are
// validated before allocation and failures come back as Error values.
// Decoded images are RGBA8, sRGB. JPEG decode records the EXIF orientation on
// the image; the renderer applies it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "image/image.h"

namespace lightspot {

enum class ImageFormat { Unknown, Ppm, Png, Jpeg };

ImageFormat sniffFormat(const uint8_t* data, size_t size);
bool isFormatSupported(ImageFormat f);  // compiled in?

Result<MutableImagePtr> decodeImage(const uint8_t* data, size_t size);

// quality (1..100) applies to JPEG only. Input of any pixel format is
// converted to 8-bit sRGB first. PNG/PPM ignore quality; PPM drops alpha.
Result<std::vector<uint8_t>> encodeImage(const Image& img, ImageFormat format, int quality = 92);

// Reads the EXIF orientation (1..8) from a JPEG byte stream; 1 if absent/invalid.
int readJpegExifOrientation(const uint8_t* data, size_t size);

}  // namespace lightspot
