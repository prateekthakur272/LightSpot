// Destination for rendered output delivered as horizontal bands, top to bottom.
// This is what lets an export run in bounded memory: the full result never has
// to exist in RAM, bands go straight to an encoder.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include <string>

#include "image/image.h"
#include "image-io/image_io.h"

namespace lightspot {

class RowSink {
 public:
  virtual ~RowSink() = default;
  // EXIF (TIFF payload) to embed; call before begin(). Formats without EXIF support ignore it.
  virtual void setExif(std::vector<uint8_t> /*tiffPayload*/) {}
  // XMP packet / IPTC-NAA records to embed (JPEG: both; PNG: XMP only); call before begin().
  virtual void setXmp(std::vector<uint8_t> /*packet*/) {}
  virtual void setIptc(std::vector<uint8_t> /*records*/) {}
  virtual Status begin(int width, int height, ColorSpace space) = 0;
  // `n` rows starting at row y0, RGBA8 encoded for the space given to begin().
  virtual Status rows(int y0, int n, const uint8_t* rgba8, size_t strideBytes) = 0;
  virtual Status finish() = 0;
  // Called instead of finish() when the export fails or is cancelled; discard partial output.
  virtual void abort() {}
};

// Collects everything into an in-memory RGBA8 image (small outputs, tests).
class Rgba8ImageSink : public RowSink {
 public:
  Status begin(int width, int height, ColorSpace space) override;
  Status rows(int y0, int n, const uint8_t* rgba8, size_t strideBytes) override;
  Status finish() override { return Status::Ok(); }
  MutableImagePtr image() const { return image_; }

 private:
  MutableImagePtr image_;
  int nextRow_ = 0;
};

// Streams to `path` through a temporary "<path>.part" file that is renamed into
// place by finish() and deleted by abort(), so a crash or cancel never leaves a
// truncated file at the destination. PPM always; PNG/JPEG when compiled in.
// Only sRGB output is accepted until ICC profile embedding exists: writing P3
// pixels without a profile would display with the wrong colours.
Result<std::unique_ptr<RowSink>> createFileSink(const std::string& path, ImageFormat format, int jpegQuality = 92);

}  // namespace lightspot
