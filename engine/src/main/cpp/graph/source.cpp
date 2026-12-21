#include "graph/source.h"

#include <algorithm>
#include <cmath>

#include "color/color.h"
#include "geometry/resample.h"

namespace lightspot {

namespace {

class ImageBackedSource : public ImageSource {
 public:
  explicit ImageBackedSource(ImagePtr img) : img_(std::move(img)) {}
  int width() const override { return img_->width(); }
  int height() const override { return img_->height(); }
  int orientation() const override { return img_->orientation(); }
  uint64_t uid() const override { return img_->uid(); }
  std::shared_ptr<const std::vector<uint8_t>> exif() const override { return img_->exif(); }
  std::shared_ptr<const std::vector<uint8_t>> xmp() const override { return img_->xmp(); }
  std::shared_ptr<const std::vector<uint8_t>> iptc() const override { return img_->iptc(); }

  Result<MutableImagePtr> loadRegion(const Rect& r, const Json&) const override {
    return loadRegionWorking(*img_, r);
  }

  Result<MutableImagePtr> loadScaled(int maxDimension, const Json&) const override {
    const int longest = std::max(img_->width(), img_->height());
    if (maxDimension > 0 && longest > maxDimension) {
      // Downscale straight from the source format: no full-size float copy is made.
      const double s = static_cast<double>(maxDimension) / longest;
      const int dw = std::max(1, static_cast<int>(std::lround(img_->width() * s)));
      const int dh = std::max(1, static_cast<int>(std::lround(img_->height() * s)));
      return resizeToWorking(*img_, dw, dh);
    }
    return toWorking(*img_);
  }

 private:
  ImagePtr img_;
};

}  // namespace

SourcePtr makeImageSource(ImagePtr image) {
  if (!image) return nullptr;
  return std::make_shared<ImageBackedSource>(std::move(image));
}

}  // namespace lightspot
