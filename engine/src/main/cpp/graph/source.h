// Where pixels come from. A raster Image is one source; a RAW file is another,
// which develops (white balance, demosaic, colour) on demand for exactly the
// region or size the renderer asks for. Everything downstream - preview, cache,
// tiled export - talks to this interface, so RAW needs no special cases there.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "base/json.h"
#include "image/image.h"
#include "image/rect.h"

namespace lightspot {

class ImageSource {
 public:
  virtual ~ImageSource() = default;

  // Size of the image before EXIF orientation is applied.
  virtual int width() const = 0;
  virtual int height() const = 0;
  // EXIF orientation (1..8) the renderer must still apply.
  virtual int orientation() const { return 1; }
  // EXIF (TIFF payload) of the original file, if known; exported with the result unless disabled.
  virtual std::shared_ptr<const std::vector<uint8_t>> exif() const { return nullptr; }
  // XMP packet and IPTC-NAA records of the original file, if any.
  virtual std::shared_ptr<const std::vector<uint8_t>> xmp() const { return nullptr; }
  virtual std::shared_ptr<const std::vector<uint8_t>> iptc() const { return nullptr; }
  // Process-unique identity, part of render-cache keys.
  virtual uint64_t uid() const = 0;
  // RAW sources take `develop` parameters (the "raw-develop" operation); raster sources ignore them.
  virtual bool isRaw() const { return false; }

  // `region` at full resolution, working format (RGBA32F, linear sRGB, straight alpha).
  virtual Result<MutableImagePtr> loadRegion(const Rect& region, const Json& develop) const = 0;
  // The whole image, downscaled (never upscaled) so its long edge is <= maxDimension;
  // 0 = full resolution. Working format, orientation not applied.
  virtual Result<MutableImagePtr> loadScaled(int maxDimension, const Json& develop) const = 0;
};

using SourcePtr = std::shared_ptr<const ImageSource>;

// Wraps a raster image. The source keeps the image alive; uid() equals image->uid().
SourcePtr makeImageSource(ImagePtr image);

}  // namespace lightspot
