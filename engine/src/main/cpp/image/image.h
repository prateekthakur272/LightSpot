// Engine-owned image buffer, independent of Android Bitmap.
//
// Ownership: images are created through Image::create and shared via
// shared_ptr. Once published as ImagePtr (const) they are immutable, which
// is what makes render-cache sharing safe. Pixel data never crosses JNI as
// arrays for ordinary processing; the C API hands out opaque handles.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "base/result.h"

namespace lightspot {

enum class PixelFormat : uint8_t {
  RGBA8,     // 8-bit per channel, interleaved
  RGBA32F,   // 32-bit float per channel, interleaved
};

enum class ColorSpace : uint8_t {
  SRGB,        // sRGB primaries, sRGB transfer (display-referred)
  LinearSRGB,  // sRGB primaries, linear light (working space)
  DisplayP3,   // P3 primaries (D65), sRGB transfer
  LinearDisplayP3,
};

constexpr bool isLinearSpace(ColorSpace cs) {
  return cs == ColorSpace::LinearSRGB || cs == ColorSpace::LinearDisplayP3;
}
constexpr bool hasP3Primaries(ColorSpace cs) {
  return cs == ColorSpace::DisplayP3 || cs == ColorSpace::LinearDisplayP3;
}

enum class AlphaMode : uint8_t { Straight, Premultiplied };

constexpr int bytesPerPixel(PixelFormat f) { return f == PixelFormat::RGBA8 ? 4 : 16; }

// Hard cap against malformed or hostile inputs (pixels, not bytes).
// 64-bit: ~268 MP. 32-bit ABIs: ~67 MP, so that width*height*16 bytes (a float RGBA working image,
// and the intermediate buffers sized from it) cannot overflow size_t.
constexpr int64_t kMaxPixels = sizeof(size_t) >= 8 ? (1ll << 28) : (1ll << 26);

class Image;

// Where an image (typically a tile) sits inside the full image an operation is
// logically working on. Position- and scale-dependent operations (vignette, grain,
// masks, blur radii) use it so a tile renders exactly like the same region of the
// whole image. A default Frame means "this image is the whole image".
struct LowPassSet;  // image/lowpass.h

struct Frame {
  int x0 = 0, y0 = 0;
  int fullW = 0, fullH = 0;  // 0 = take from the image itself
  // Whole-image low-pass planes for operations with a very large blur radius (image/lowpass.h). Supplied by the
  // tiled exporter, which computes them once from the entire image; null means "this image is the whole image,
  // compute them from it". An operation's k-th plane is planes[planeBase + k].
  const LowPassSet* lowPass = nullptr;
  int planeBase = 0;
};

using ImagePtr = std::shared_ptr<const Image>;
using MutableImagePtr = std::shared_ptr<Image>;

class Image {
 public:
  static Result<MutableImagePtr> create(int width, int height, PixelFormat format,
                                        ColorSpace colorSpace,
                                        AlphaMode alpha = AlphaMode::Straight);

  int width() const { return width_; }
  int height() const { return height_; }
  PixelFormat format() const { return format_; }
  ColorSpace colorSpace() const { return colorSpace_; }
  AlphaMode alphaMode() const { return alpha_; }
  size_t strideBytes() const { return stride_; }
  size_t sizeBytes() const { return data_.size(); }
  // Process-unique identity; used as the source part of render-cache keys.
  uint64_t uid() const { return uid_; }

  // EXIF orientation (1..8) still to be applied to the pixels. 1 = upright.
  int orientation() const { return orientation_; }
  void setOrientation(int o) { orientation_ = (o >= 1 && o <= 8) ? o : 1; }
  void setColorSpace(ColorSpace cs) { colorSpace_ = cs; }

  // EXIF (TIFF payload) of the file this image was decoded from; carried by the source, not by edits.
  const std::shared_ptr<const std::vector<uint8_t>>& exif() const { return exif_; }
  void setExif(std::shared_ptr<const std::vector<uint8_t>> e) { exif_ = std::move(e); }
  // XMP packet (UTF-8 XML) and IPTC-NAA records of the source file, carried like the EXIF.
  const std::shared_ptr<const std::vector<uint8_t>>& xmp() const { return xmp_; }
  void setXmp(std::shared_ptr<const std::vector<uint8_t>> x) { xmp_ = std::move(x); }
  const std::shared_ptr<const std::vector<uint8_t>>& iptc() const { return iptc_; }
  void setIptc(std::shared_ptr<const std::vector<uint8_t>> i) { iptc_ = std::move(i); }

  uint8_t* data() { return data_.data(); }
  const uint8_t* data() const { return data_.data(); }

  template <class T = uint8_t>
  T* row(int y) { return reinterpret_cast<T*>(data_.data() + stride_ * static_cast<size_t>(y)); }
  template <class T = uint8_t>
  const T* row(int y) const { return reinterpret_cast<const T*>(data_.data() + stride_ * static_cast<size_t>(y)); }

  // Deep copy with a fresh uid.
  Result<MutableImagePtr> clone() const;

  Frame frame() const { return Frame{0, 0, width_, height_}; }

  // Exact accounting of pixel memory held by live Image objects (process-wide).
  // Diagnostics and tests: it shows what the engine really holds, unlike RSS,
  // which the OS allocator inflates.
  static size_t liveBytes();
  static size_t peakLiveBytes();
  static void resetPeakLiveBytes();  // peak := current

  ~Image();

  Image(const Image&) = delete;
  Image& operator=(const Image&) = delete;

 private:
  Image() = default;

  int width_ = 0, height_ = 0;
  PixelFormat format_ = PixelFormat::RGBA8;
  ColorSpace colorSpace_ = ColorSpace::SRGB;
  AlphaMode alpha_ = AlphaMode::Straight;
  int orientation_ = 1;
  std::shared_ptr<const std::vector<uint8_t>> exif_, xmp_, iptc_;
  size_t stride_ = 0;
  uint64_t uid_ = 0;
  std::vector<uint8_t> data_;
};

inline Frame resolveFrame(const Frame& f, const Image& in) {
  Frame r = f;
  if (!(f.fullW > 0 && f.fullH > 0)) { r.fullW = in.width(); r.fullH = in.height(); }
  return r;
}

}  // namespace lightspot
