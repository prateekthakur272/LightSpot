#include "raw/raw_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef LIGHTSPOT_HAVE_LIBRAW
#include "libraw/libraw.h"
#endif

namespace lightspot {

#ifndef LIGHTSPOT_HAVE_LIBRAW

bool isRawDecoderAvailable() { return false; }
Result<std::shared_ptr<const RawSource>> openRaw(const uint8_t*, size_t, const RawOpenOptions&) {
  return makeError(ErrorCode::UnsupportedFormat, "this build has no RAW decoder");
}
Result<std::shared_ptr<const RawSource>> openRawFile(const std::string&, const RawOpenOptions&) {
  return makeError(ErrorCode::UnsupportedFormat, "this build has no RAW decoder");
}

#else

std::shared_ptr<const RawSource> makeProcessedRawSource(int w, int h, std::vector<uint16_t> rgb16, RawInfo info);

bool isRawDecoderAvailable() { return true; }

namespace {

Error fromLibRaw(int code, const char* what) {
  const std::string msg = std::string(what) + ": " + libraw_strerror(code);
  switch (code) {
    case LIBRAW_FILE_UNSUPPORTED:
    case LIBRAW_UNSUPPORTED_THUMBNAIL: return makeError(ErrorCode::UnsupportedFormat, msg);
    case LIBRAW_UNSUFFICIENT_MEMORY:
    case LIBRAW_MEMPOOL_OVERFLOW: return makeError(ErrorCode::OutOfMemory, msg);
    case LIBRAW_IO_ERROR:
    case LIBRAW_CANCELLED_BY_CALLBACK: return makeError(ErrorCode::IoError, msg);
    default: return makeError(ErrorCode::DecodeFailed, msg);
  }
}

// LibRaw's flip (0, 3, 5, 6) in EXIF terms.
int exifFromFlip(int flip) {
  switch (flip) {
    case 3: return 3;
    case 5: return 8;
    case 6: return 6;
    default: return 1;
  }
}

// LibRaw reports recoverable data errors on stderr by default; the engine never logs.
void silentDataError(void*, const char*, const int) {}

bool finiteAll(const float* v, int n) {
  for (int i = 0; i < n; ++i) if (!std::isfinite(v[i])) return false;
  return true;
}

void fillCommonInfo(LibRaw& lr, RawInfo& info) {
  const auto& d = lr.imgdata;
  info.make = d.idata.normalized_make[0] ? d.idata.normalized_make : d.idata.make;
  info.model = d.idata.normalized_model[0] ? d.idata.normalized_model : d.idata.model;
  info.lens = d.lens.Lens;
  info.iso = d.other.iso_speed;
  info.shutterSeconds = d.other.shutter;
  info.aperture = d.other.aperture;
  info.focalLengthMm = d.other.focal_len;
  info.timestamp = static_cast<long long>(d.other.timestamp);
  info.orientation = exifFromFlip(d.sizes.flip);
  // LibRaw marks "no BaselineExposure tag" with -999; anything outside a sane range is treated as absent.
  const float be = d.color.dng_levels.baseline_exposure;
  info.baselineExposureEv = (std::isfinite(be) && be > -10.0f && be < 10.0f) ? be : 0.0f;
}

// 3-colour Bayer with a plain 2x2 repeat that LibRaw gave us as a raw mosaic?
bool isPlainBayer(LibRaw& lr) {
  const auto& d = lr.imgdata;
  if (!d.rawdata.raw_image || d.idata.colors != 3 || d.idata.is_foveon) return false;
  if (d.idata.filters <= 1000u || d.idata.filters == 9u) return false;  // 0 none, 1 Leaf, 9 X-Trans, small codes: special
  return true;
}

Result<std::shared_ptr<const RawSource>> developWithLibRaw(LibRaw& lr, RawInfo info) {
  auto& p = lr.imgdata.params;
  p.output_color = 1;        // sRGB primaries
  p.output_bps = 16;
  p.gamm[0] = p.gamm[1] = 1; // linear
  p.no_auto_bright = 1;
  p.use_camera_wb = 1;
  p.highlight = 0;           // clip
  p.user_flip = 0;           // orientation is applied by the renderer
  int rc = lr.dcraw_process();
  if (rc != LIBRAW_SUCCESS) return fromLibRaw(rc, "LibRaw processing");
  int err = 0;
  libraw_processed_image_t* img = lr.dcraw_make_mem_image(&err);
  if (!img) return fromLibRaw(err ? err : LIBRAW_UNSPECIFIED_ERROR, "LibRaw output");
  struct Free { libraw_processed_image_t* i; ~Free() { LibRaw::dcraw_clear_mem(i); } } guard{img};
  if (img->type != LIBRAW_IMAGE_BITMAP || img->bits != 16 || img->colors != 3 || img->width == 0 || img->height == 0)
    return makeError(ErrorCode::UnsupportedFormat, "unexpected LibRaw output format");
  if (static_cast<int64_t>(img->width) * img->height > kMaxPixels)
    return makeError(ErrorCode::InvalidArgument, "RAW image exceeds maximum supported size");
  std::vector<uint16_t> rgb(static_cast<size_t>(img->width) * img->height * 3);
  std::memcpy(rgb.data(), img->data, rgb.size() * sizeof(uint16_t));
  info.width = img->width;
  info.height = img->height;
  info.processedByLibRaw = true;
  info.cfa.clear();
  info.warnings.push_back("developed by LibRaw's pipeline with the camera white balance; white balance is not adjustable");
  return makeProcessedRawSource(img->width, img->height, std::move(rgb), std::move(info));
}

Result<std::shared_ptr<const RawSource>> build(LibRaw& lr, const RawOpenOptions& opt) {
  auto& d = lr.imgdata;
  if (static_cast<int64_t>(d.sizes.raw_width) * d.sizes.raw_height > kMaxPixels || d.sizes.width == 0 || d.sizes.height == 0)
    return makeError(ErrorCode::InvalidArgument, "RAW image has unsupported dimensions");
  int rc = lr.unpack();
  if (rc != LIBRAW_SUCCESS) return fromLibRaw(rc, "LibRaw unpack");

  RawInfo info;
  fillCommonInfo(lr, info);
  info.width = d.sizes.width;
  info.height = d.sizes.height;

  if (opt.forceLibRawPipeline || !isPlainBayer(lr)) return developWithLibRaw(lr, std::move(info));

  // ---- Bayer: take the active-area mosaic and the colour data, then let LibRaw go.
  BayerData b;
  b.width = d.sizes.width;
  b.height = d.sizes.height;
  const int top = d.sizes.top_margin, left = d.sizes.left_margin, stride = d.sizes.raw_width;
  if (top + b.height > d.sizes.raw_height || left + b.width > d.sizes.raw_width)
    return makeError(ErrorCode::DecodeFailed, "RAW active area exceeds the sensor data");
  try {
    b.mosaic.resize(static_cast<size_t>(b.width) * b.height);
  } catch (const std::bad_alloc&) {
    return makeError(ErrorCode::OutOfMemory, "cannot allocate mosaic");
  }
  for (int y = 0; y < b.height; ++y)
    std::memcpy(&b.mosaic[static_cast<size_t>(y) * b.width], d.rawdata.raw_image + static_cast<size_t>(top + y) * stride + left,
                static_cast<size_t>(b.width) * sizeof(uint16_t));

  // CFA colours of the four positions (LibRaw colour 3 is the second green).
  std::string cfa;
  for (int pos = 0; pos < 4; ++pos) {
    int c = lr.COLOR(pos >> 1, pos & 1);
    if (c == 3) c = 1;
    if (c < 0 || c > 2) return developWithLibRaw(lr, std::move(info));
    b.cfa[pos] = static_cast<uint8_t>(c);
    cfa += "RGB"[c];
  }
  info.cfa = cfa;

  // Black and white levels, including LibRaw's per-channel and repeating-pattern corrections.
  const auto& col = d.color;
  const unsigned pr = col.cblack[4], pc = col.cblack[5];
  for (int pos = 0; pos < 4; ++pos) {
    float black = static_cast<float>(col.black) + static_cast<float>(col.cblack[lr.COLOR(pos >> 1, pos & 1)]);
    if (pr > 0 && pc > 0 && pr * pc + 6 <= LIBRAW_CBLACK_SIZE)
      black += static_cast<float>(col.cblack[6 + (static_cast<unsigned>(pos >> 1) % pr) * pc + (static_cast<unsigned>(pos & 1) % pc)]);
    b.black[pos] = black;
    b.white[pos] = static_cast<float>(col.maximum > 0 ? col.maximum : 65535u);
  }
  info.blackLevel = (b.black[0] + b.black[1] + b.black[2] + b.black[3]) / 4;
  info.whiteLevel = b.white[0];

  // Colour: pre_mul and rgb_cam come from the same camera-matrix computation (LibRaw's cam_xyz_coeff).
  bool matrixOk = finiteAll(&col.rgb_cam[0][0], 12) && finiteAll(col.pre_mul, 3) && col.pre_mul[0] > 0 && col.pre_mul[1] > 0 && col.pre_mul[2] > 0;
  if (matrixOk) {
    float diag = 0;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { b.rgbCam[i * 3 + j] = col.rgb_cam[i][j]; diag += std::fabs(col.rgb_cam[i][j]); }
    matrixOk = diag > 0.5f;
  }
  if (matrixOk) {
    for (int c = 0; c < 3; ++c) b.d65Mul[c] = col.pre_mul[c] / col.pre_mul[1];
  } else {
    info.warnings.push_back("no usable camera colour matrix; colours are approximate (assuming sRGB primaries)");
  }
  const bool wbOk = finiteAll(col.cam_mul, 3) && col.cam_mul[0] > 0 && col.cam_mul[1] > 0 && col.cam_mul[2] > 0;
  for (int c = 0; c < 3; ++c) b.asShotMul[c] = wbOk ? col.cam_mul[c] / col.cam_mul[1] : b.d65Mul[c];
  if (!wbOk) info.warnings.push_back("camera white balance missing; assuming daylight");
  b.baselineExposureEv = info.baselineExposureEv;
  for (int c = 0; c < 3; ++c) info.asShotMultipliers[c] = b.asShotMul[c];
  estimateAsShot(b, info.asShotTemperature, info.asShotTint);

  lr.recycle();  // drop LibRaw's copy of the sensor data
  return makeBayerSource(std::move(b), std::move(info));
}

}  // namespace

Result<std::shared_ptr<const RawSource>> openRaw(const uint8_t* data, size_t size, const RawOpenOptions& opt) {
  if (!data || size < 16) return makeError(ErrorCode::InvalidArgument, "empty input");
  try {
    auto lr = std::make_unique<LibRaw>();
    lr->set_dataerror_handler(silentDataError, nullptr);
    int rc = lr->open_buffer(data, size);
    if (rc != LIBRAW_SUCCESS) return fromLibRaw(rc, "not a supported RAW file");
    return build(*lr, opt);
  } catch (const std::bad_alloc&) {
    return makeError(ErrorCode::OutOfMemory, "out of memory decoding RAW");
  } catch (...) {
    return makeError(ErrorCode::DecodeFailed, "RAW decoder failed");
  }
}

Result<std::shared_ptr<const RawSource>> openRawFile(const std::string& path, const RawOpenOptions& opt) {
  if (path.empty()) return makeError(ErrorCode::InvalidArgument, "empty path");
  try {
    auto lr = std::make_unique<LibRaw>();
    lr->set_dataerror_handler(silentDataError, nullptr);
    int rc = lr->open_file(path.c_str());
    if (rc != LIBRAW_SUCCESS) return fromLibRaw(rc, "cannot open RAW file");
    return build(*lr, opt);
  } catch (const std::bad_alloc&) {
    return makeError(ErrorCode::OutOfMemory, "out of memory decoding RAW");
  } catch (...) {
    return makeError(ErrorCode::DecodeFailed, "RAW decoder failed");
  }
}

#endif

}  // namespace lightspot
