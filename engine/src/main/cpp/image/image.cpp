#include "image/image.h"

#include <atomic>
#include <cstring>
#include <limits>
#include <new>

namespace lightspot {

namespace {
std::atomic<uint64_t> g_nextUid{1};
std::atomic<size_t> g_live{0};
std::atomic<size_t> g_peak{0};

void noteAlloc(size_t n) {
  const size_t now = g_live.fetch_add(n) + n;
  size_t peak = g_peak.load();
  while (now > peak && !g_peak.compare_exchange_weak(peak, now)) {}
}
}  // namespace

size_t Image::liveBytes() { return g_live.load(); }
size_t Image::peakLiveBytes() { return g_peak.load(); }
void Image::resetPeakLiveBytes() { g_peak.store(g_live.load()); }
Image::~Image() { g_live.fetch_sub(data_.size()); }

Result<MutableImagePtr> Image::create(int width, int height, PixelFormat format,
                                      ColorSpace colorSpace, AlphaMode alpha) {
  if (width <= 0 || height <= 0)
    return makeError(ErrorCode::InvalidArgument, "image dimensions must be positive");
  if (static_cast<int64_t>(width) * height > kMaxPixels)
    return makeError(ErrorCode::InvalidArgument, "image exceeds maximum supported size");

  if (static_cast<uint64_t>(width) * height * bytesPerPixel(format) > std::numeric_limits<size_t>::max() / 2)
    return makeError(ErrorCode::OutOfMemory, "image does not fit in the address space");

  // Image has a private ctor, so std::make_shared cannot be used.
  std::shared_ptr<Image> img(new Image());
  img->width_ = width;
  img->height_ = height;
  img->format_ = format;
  img->colorSpace_ = colorSpace;
  img->alpha_ = alpha;
  img->stride_ = static_cast<size_t>(width) * bytesPerPixel(format);
  img->uid_ = g_nextUid.fetch_add(1);
  try {
    img->data_.assign(img->stride_ * static_cast<size_t>(height), 0);
  } catch (const std::bad_alloc&) {
    return makeError(ErrorCode::OutOfMemory, "cannot allocate image buffer");
  }
  noteAlloc(img->data_.size());
  return img;
}

Result<MutableImagePtr> Image::clone() const {
  auto out = create(width_, height_, format_, colorSpace_, alpha_);
  if (!out) return out;
  std::memcpy(out.value()->data(), data(), data_.size());
  out.value()->orientation_ = orientation_;
  return out;
}

}  // namespace lightspot
