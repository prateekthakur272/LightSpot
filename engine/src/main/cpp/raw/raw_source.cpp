#include "raw/raw_source.h"

#include <algorithm>
#include <cmath>

#include "geometry/resample.h"
#include "image-io/exif.h"

namespace lightspot {

Json RawInfo::toJson() const {
  Json j = Json::object();
  j.set("make", make).set("model", model).set("lens", lens);
  j.set("iso", iso).set("shutterSeconds", shutterSeconds).set("aperture", aperture).set("focalLengthMm", focalLengthMm);
  j.set("timestamp", static_cast<double>(timestamp));
  j.set("width", width).set("height", height).set("orientation", orientation).set("cfa", cfa);
  j.set("blackLevel", blackLevel).set("whiteLevel", whiteLevel);
  j.set("asShotMultipliers", Json::array().push(asShotMultipliers[0]).push(asShotMultipliers[1]).push(asShotMultipliers[2]));
  j.set("asShotTemperature", asShotTemperature).set("asShotTint", asShotTint);
  j.set("baselineExposureEv", baselineExposureEv).set("processedByLibRaw", processedByLibRaw);
  Json w = Json::array();
  for (const auto& s : warnings) w.push(s);
  j.set("warnings", std::move(w));
  return j;
}

namespace {

uint64_t nextSourceUid() {
  // Shares the Image uid counter so a source can never collide with a raster image in cache keys.
  auto probe = Image::create(1, 1, PixelFormat::RGBA8, ColorSpace::SRGB);
  return probe.value()->uid();
}

Result<MutableImagePtr> downscaleTo(MutableImagePtr full, int maxDimension) {
  const int longest = std::max(full->width(), full->height());
  if (maxDimension <= 0 || longest <= maxDimension) return full;
  const double s = static_cast<double>(maxDimension) / longest;
  return resize(*full, std::max(1, static_cast<int>(std::lround(full->width() * s))),
                std::max(1, static_cast<int>(std::lround(full->height() * s))));
}

// --------------------------------------------------------- Bayer, developed by us

class BayerSource : public RawSource {
 public:
  BayerSource(BayerData d, RawInfo info) : d_(std::move(d)), info_(std::move(info)), uid_(nextSourceUid()) {}
  int width() const override { return d_.width; }
  int height() const override { return d_.height; }
  int orientation() const override { return info_.orientation; }
  uint64_t uid() const override { return uid_; }
  const RawInfo& info() const override { return info_; }

  Result<MutableImagePtr> loadRegion(const Rect& r, const Json& develop) const override {
    return developRegion(d_, developParamsFrom(develop), r);
  }

  Result<MutableImagePtr> loadScaled(int maxDimension, const Json& develop) const override {
    const DevelopParams p = developParamsFrom(develop);
    const int longest = std::max(d_.width, d_.height);
    if (maxDimension > 0 && longest / 2 >= maxDimension) {
      // At least 2x smaller than the sensor: binning each 2x2 quad is both faster and cleaner
      // than demosaicing and then shrinking.
      auto half = developHalf(d_, p);
      if (!half) return half;
      return downscaleTo(half.take(), maxDimension);
    }
    auto full = developRegion(d_, p, Rect{0, 0, d_.width, d_.height});
    if (!full) return full;
    return downscaleTo(full.take(), maxDimension);
  }

 private:
  BayerData d_;
  RawInfo info_;
  uint64_t uid_;
};

}  // namespace

std::shared_ptr<const std::vector<uint8_t>> RawSource::exif() const {
  const RawInfo& i = info();
  ExifFields f;
  f.make = i.make; f.model = i.model; f.lens = i.lens;
  f.iso = i.iso; f.shutterSeconds = i.shutterSeconds; f.aperture = i.aperture; f.focalLengthMm = i.focalLengthMm;
  f.timestamp = i.timestamp; f.width = i.width; f.height = i.height;
  return std::make_shared<const std::vector<uint8_t>>(buildExif(f));
}

std::shared_ptr<const RawSource> makeBayerSource(BayerData data, RawInfo info) {
  return std::make_shared<BayerSource>(std::move(data), std::move(info));
}

// Used by raw_decoder.cpp for layouts we do not develop ourselves.
std::shared_ptr<const RawSource> makeProcessedRawSource(int w, int h, std::vector<uint16_t> rgb16, RawInfo info);

namespace {

// --------------------------------------- pixels produced by LibRaw's own pipeline

class ProcessedSource : public RawSource {
 public:
  ProcessedSource(int w, int h, std::vector<uint16_t> rgb, RawInfo info)
      : w_(w), h_(h), rgb_(std::move(rgb)), info_(std::move(info)), uid_(nextSourceUid()) {}
  int width() const override { return w_; }
  int height() const override { return h_; }
  int orientation() const override { return info_.orientation; }
  uint64_t uid() const override { return uid_; }
  const RawInfo& info() const override { return info_; }

  Result<MutableImagePtr> loadRegion(const Rect& r, const Json& develop) const override {
    if (r.empty() || r.x < 0 || r.y < 0 || r.right() > w_ || r.bottom() > h_)
      return makeError(ErrorCode::InvalidArgument, "region outside image");
    auto out = Image::create(r.w, r.h, PixelFormat::RGBA32F, ColorSpace::LinearSRGB);
    if (!out) return out;
    const float gain = std::exp2(developParamsFrom(develop).exposureEv);
    for (int y = 0; y < r.h; ++y) {
      float* o = out.value()->row<float>(y);
      const uint16_t* s = &rgb_[(static_cast<size_t>(r.y + y) * w_ + r.x) * 3];
      for (int x = 0; x < r.w; ++x, o += 4, s += 3) {
        o[0] = s[0] * (gain / 65535.0f); o[1] = s[1] * (gain / 65535.0f); o[2] = s[2] * (gain / 65535.0f); o[3] = 1.0f;
      }
    }
    return out;
  }

  Result<MutableImagePtr> loadScaled(int maxDimension, const Json& develop) const override {
    auto full = loadRegion(Rect{0, 0, w_, h_}, develop);
    if (!full) return full;
    return downscaleTo(full.take(), maxDimension);
  }

 private:
  int w_, h_;
  std::vector<uint16_t> rgb_;
  RawInfo info_;
  uint64_t uid_;
};

}  // namespace

std::shared_ptr<const RawSource> makeProcessedRawSource(int w, int h, std::vector<uint16_t> rgb16, RawInfo info) {
  return std::make_shared<ProcessedSource>(w, h, std::move(rgb16), std::move(info));
}

}  // namespace lightspot
