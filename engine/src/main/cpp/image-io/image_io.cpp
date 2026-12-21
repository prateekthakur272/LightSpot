#include "image-io/image_io.h"
#include "color/icc.h"
#include "image-io/exif.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "color/color.h"

#ifdef LIGHTSPOT_HAVE_PNG
#include <png.h>
#include <csetjmp>
#endif
#ifdef LIGHTSPOT_HAVE_JPEG
#include <csetjmp>
#include <cstdio>
#include <jpeglib.h>
#endif

namespace lightspot {

ImageFormat sniffFormat(const uint8_t* d, size_t n) {
  if (n >= 8 && std::memcmp(d, "\x89PNG\r\n\x1a\n", 8) == 0) return ImageFormat::Png;
  if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return ImageFormat::Jpeg;
  if (n >= 2 && d[0] == 'P' && d[1] == '6') return ImageFormat::Ppm;
  return ImageFormat::Unknown;
}

bool isFormatSupported(ImageFormat f) {
  switch (f) {
    case ImageFormat::Ppm: return true;
#ifdef LIGHTSPOT_HAVE_PNG
    case ImageFormat::Png: return true;
#endif
#ifdef LIGHTSPOT_HAVE_JPEG
    case ImageFormat::Jpeg: return true;
#endif
    default: return false;
  }
}

// ------------------------------------------------------------------ PPM

namespace {

Result<MutableImagePtr> decodePpm(const uint8_t* d, size_t n) {
  size_t pos = 2;
  auto readInt = [&](long& out) {
    while (pos < n) {
      if (d[pos] == '#') { while (pos < n && d[pos] != '\n') ++pos; }
      else if (d[pos] == ' ' || d[pos] == '\t' || d[pos] == '\n' || d[pos] == '\r') ++pos;
      else break;
    }
    if (pos >= n || d[pos] < '0' || d[pos] > '9') return false;
    out = 0;
    while (pos < n && d[pos] >= '0' && d[pos] <= '9') {
      out = out * 10 + (d[pos++] - '0');
      if (out > 1000000) return false;
    }
    return true;
  };
  long w, h, maxv;
  if (!readInt(w) || !readInt(h) || !readInt(maxv) || w <= 0 || h <= 0 || maxv != 255)
    return makeError(ErrorCode::DecodeFailed, "unsupported or malformed PPM header");
  ++pos;  // single whitespace after maxval
  const size_t need = static_cast<size_t>(w) * h * 3;
  if (pos > n || n - pos < need) return makeError(ErrorCode::DecodeFailed, "truncated PPM data");
  auto img = Image::create(static_cast<int>(w), static_cast<int>(h), PixelFormat::RGBA8, ColorSpace::SRGB);
  if (!img) return img;
  const uint8_t* s = d + pos;
  for (int y = 0; y < h; ++y) {
    uint8_t* row = img.value()->row<uint8_t>(y);
    for (int x = 0; x < w; ++x, s += 3, row += 4) { row[0] = s[0]; row[1] = s[1]; row[2] = s[2]; row[3] = 255; }
  }
  return img;
}

Result<std::vector<uint8_t>> encodePpm(const Image& rgba8) {
  std::string header = "P6\n" + std::to_string(rgba8.width()) + " " + std::to_string(rgba8.height()) + "\n255\n";
  std::vector<uint8_t> out(header.begin(), header.end());
  out.reserve(out.size() + static_cast<size_t>(rgba8.width()) * rgba8.height() * 3);
  for (int y = 0; y < rgba8.height(); ++y) {
    const uint8_t* p = rgba8.row<uint8_t>(y);
    for (int x = 0; x < rgba8.width(); ++x, p += 4) out.insert(out.end(), {p[0], p[1], p[2]});
  }
  return out;
}

}  // namespace

// ------------------------------------------------------------------ PNG

#ifdef LIGHTSPOT_HAVE_PNG
namespace {

// Does the PNG carry colour information (sRGB, gAMA, iCCP or cHRM before the image data)? 
bool pngHasColourInfo(const uint8_t* d, size_t n) {
  size_t p = 8;
  while (p + 12 <= n) {
    const size_t len = (size_t(d[p]) << 24) | (size_t(d[p + 1]) << 16) | (size_t(d[p + 2]) << 8) | d[p + 3];
    if (len > n - p - 12) break;
    const uint8_t* type = d + p + 4;
    if (!std::memcmp(type, "IDAT", 4)) break;
    if (!std::memcmp(type, "sRGB", 4) || !std::memcmp(type, "gAMA", 4) || !std::memcmp(type, "iCCP", 4) || !std::memcmp(type, "cHRM", 4)) return true;
    p += 12 + len;
  }
  return false;
}

// libpng's simplified API assumes that the samples of a 16-bit PNG without colour information are *linear* light and
// sRGB-encodes them, which makes such files (scientific tools, some editors) come out washed out: browsers and
// Photoshop read them as sRGB. Read those with the low-level API, keeping the sample values and dropping to 8 bits.
struct PngMemReader { const uint8_t* d; size_t n, pos; };

Result<MutableImagePtr> decodePngUntagged16(const uint8_t* d, size_t n) {
  png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
  png_infop info = png ? png_create_info_struct(png) : nullptr;
  if (!png || !info) { if (png) png_destroy_read_struct(&png, nullptr, nullptr); return makeError(ErrorCode::OutOfMemory, "PNG: cannot create decoder"); }
  PngMemReader mem{d, n, 0};
  MutableImagePtr img;
  std::vector<png_bytep> rows;
  if (setjmp(png_jmpbuf(png))) {
    png_destroy_read_struct(&png, &info, nullptr);
    return makeError(ErrorCode::DecodeFailed, "PNG: corrupt 16-bit image");
  }
  png_set_read_fn(png, &mem, [](png_structp p, png_bytep out, png_size_t len) {
    auto* m = static_cast<PngMemReader*>(png_get_io_ptr(p));
    if (len > m->n - m->pos) png_error(p, "truncated");
    std::memcpy(out, m->d + m->pos, len);
    m->pos += len;
  });
  png_read_info(png, info);
  const png_uint_32 w = png_get_image_width(png, info), h = png_get_image_height(png, info);
  if (w == 0 || h == 0 || static_cast<int64_t>(w) * h > kMaxPixels) png_error(png, "unsupported dimensions");
  png_set_expand(png);                                  // palette / low bit depth / tRNS to full samples
  png_set_strip_16(png);                                // keep the sample values, high byte (the data is taken as sRGB)
  png_set_gray_to_rgb(png);
  png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);       // opaque unless the file has alpha
  png_read_update_info(png, info);
  auto created = Image::create(static_cast<int>(w), static_cast<int>(h), PixelFormat::RGBA8, ColorSpace::SRGB);
  if (!created) { png_destroy_read_struct(&png, &info, nullptr); return created; }
  img = created.take();
  rows.resize(h);
  for (png_uint_32 y = 0; y < h; ++y) rows[y] = img->row<uint8_t>(static_cast<int>(y));
  png_read_image(png, rows.data());
  png_destroy_read_struct(&png, &info, nullptr);
  return img;
}

Result<MutableImagePtr> decodePng(const uint8_t* d, size_t n) {
  // IHDR: bit depth is byte 24 of the stream.
  if (n > 33 && d[24] == 16 && !pngHasColourInfo(d, n)) return decodePngUntagged16(d, n);
  png_image png;
  std::memset(&png, 0, sizeof png);
  png.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_memory(&png, d, n))
    return makeError(ErrorCode::DecodeFailed, std::string("PNG: ") + png.message);
  if (png.width == 0 || png.height == 0 || static_cast<int64_t>(png.width) * png.height > kMaxPixels) {
    png_image_free(&png);
    return makeError(ErrorCode::DecodeFailed, "PNG: unsupported dimensions");
  }
  png.format = PNG_FORMAT_RGBA;
  auto img = Image::create(static_cast<int>(png.width), static_cast<int>(png.height), PixelFormat::RGBA8, ColorSpace::SRGB);
  if (!img) { png_image_free(&png); return img; }
  if (!png_image_finish_read(&png, nullptr, img.value()->data(), static_cast<png_int_32>(img.value()->strideBytes()), nullptr)) {
    std::string msg = png.message;
    png_image_free(&png);
    return makeError(ErrorCode::DecodeFailed, "PNG: " + msg);
  }
  return img;
}

Result<std::vector<uint8_t>> encodePng(const Image& rgba8) {
  png_image png;
  std::memset(&png, 0, sizeof png);
  png.version = PNG_IMAGE_VERSION;
  png.width = rgba8.width();
  png.height = rgba8.height();
  png.format = PNG_FORMAT_RGBA;
  png_alloc_size_t size = 0;
  if (!png_image_write_get_memory_size(png, size, 0, rgba8.data(), static_cast<png_int_32>(rgba8.strideBytes()), nullptr))
    return makeError(ErrorCode::EncodeFailed, std::string("PNG: ") + png.message);
  std::vector<uint8_t> out(size);
  if (!png_image_write_to_memory(&png, out.data(), &size, 0, rgba8.data(), static_cast<png_int_32>(rgba8.strideBytes()), nullptr))
    return makeError(ErrorCode::EncodeFailed, std::string("PNG: ") + png.message);
  out.resize(size);
  return out;
}

}  // namespace
#endif

// ----------------------------------------------------------------- JPEG

int readJpegExifOrientation(const uint8_t* d, size_t n) {
  size_t p = 2;  // after SOI
  while (p + 4 <= n && d[p] == 0xFF) {
    const uint8_t marker = d[p + 1];
    if (marker == 0xDA || marker == 0xD9) break;  // start of scan / EOI
    const size_t len = (static_cast<size_t>(d[p + 2]) << 8) | d[p + 3];
    if (len < 2 || p + 2 + len > n) break;
    if (marker == 0xE1 && len >= 16 && std::memcmp(d + p + 4, "Exif\0\0", 6) == 0) {
      const uint8_t* t = d + p + 10;  // TIFF header
      const size_t tlen = len - 8;
      if (tlen < 8) return 1;
      const bool le = t[0] == 'I' && t[1] == 'I';
      if (!le && !(t[0] == 'M' && t[1] == 'M')) return 1;
      auto u16 = [&](size_t o) { return le ? t[o] | (t[o + 1] << 8) : (t[o] << 8) | t[o + 1]; };
      auto u32 = [&](size_t o) -> size_t {
        return le ? (size_t)t[o] | ((size_t)t[o + 1] << 8) | ((size_t)t[o + 2] << 16) | ((size_t)t[o + 3] << 24)
                  : ((size_t)t[o] << 24) | ((size_t)t[o + 1] << 16) | ((size_t)t[o + 2] << 8) | t[o + 3];
      };
      const size_t ifd = u32(4);
      if (ifd + 2 > tlen) return 1;
      const size_t count = u16(ifd);
      for (size_t i = 0; i < count; ++i) {
        const size_t e = ifd + 2 + i * 12;
        if (e + 12 > tlen) return 1;
        if (u16(e) == 0x0112) {
          const int v = u16(e + 8);
          return (v >= 1 && v <= 8) ? v : 1;
        }
      }
      return 1;
    }
    p += 2 + len;
  }
  return 1;
}

#ifdef LIGHTSPOT_HAVE_JPEG
namespace {

struct JpegErr {
  jpeg_error_mgr pub;
  jmp_buf jump;
  char msg[JMSG_LENGTH_MAX];
};

// libjpeg would print warnings (e.g. truncated data) to stderr; the engine never logs.
// Truncated files decode as far as possible, matching other Android decoders.
void jpegEmitMessage(j_common_ptr, int) {}

void jpegErrorExit(j_common_ptr cinfo) {
  auto* e = reinterpret_cast<JpegErr*>(cinfo->err);
  (*cinfo->err->format_message)(cinfo, e->msg);
  longjmp(e->jump, 1);
}

Result<MutableImagePtr> decodeJpeg(const uint8_t* d, size_t n) {
  jpeg_decompress_struct cinfo;
  JpegErr err;
  err.msg[0] = 0;
  cinfo.err = jpeg_std_error(&err.pub);
  err.pub.error_exit = jpegErrorExit;
  err.pub.emit_message = jpegEmitMessage;
  MutableImagePtr img;  // declared before setjmp: destroyed normally on the error path below
  if (setjmp(err.jump)) {
    jpeg_destroy_decompress(&cinfo);
    return makeError(ErrorCode::DecodeFailed, std::string("JPEG: ") + err.msg);
  }
  jpeg_create_decompress(&cinfo);
  jpeg_mem_src(&cinfo, d, static_cast<unsigned long>(n));
  jpeg_read_header(&cinfo, TRUE);
  if (cinfo.image_width == 0 || cinfo.image_height == 0 ||
      static_cast<int64_t>(cinfo.image_width) * cinfo.image_height > kMaxPixels) {
    jpeg_destroy_decompress(&cinfo);
    return makeError(ErrorCode::DecodeFailed, "JPEG: unsupported dimensions");
  }
  // CMYK and YCCK (Photoshop and print workflows): libjpeg cannot produce RGB from them, so read CMYK and convert here.
  const bool cmyk = cinfo.jpeg_color_space == JCS_CMYK || cinfo.jpeg_color_space == JCS_YCCK;
  // Adobe writes CMYK inverted (255 = no ink); files without the Adobe marker store ink amounts directly.
  const bool inverted = cinfo.saw_Adobe_marker != 0;
  cinfo.out_color_space = cmyk ? JCS_CMYK : JCS_RGB;
  auto created = Image::create(static_cast<int>(cinfo.image_width), static_cast<int>(cinfo.image_height),
                               PixelFormat::RGBA8, ColorSpace::SRGB);
  if (!created) { jpeg_destroy_decompress(&cinfo); return created; }
  img = created.take();
  jpeg_start_decompress(&cinfo);
  std::vector<uint8_t> line(static_cast<size_t>(cinfo.output_width) * (cmyk ? 4 : 3));
  while (cinfo.output_scanline < cinfo.output_height) {
    JSAMPROW rp = line.data();
    const int y = static_cast<int>(cinfo.output_scanline);
    jpeg_read_scanlines(&cinfo, &rp, 1);
    uint8_t* o = img->row<uint8_t>(y);
    if (cmyk) {
      for (JDIMENSION x = 0; x < cinfo.output_width; ++x, o += 4) {
        const int c = line[x * 4], m = line[x * 4 + 1], yy = line[x * 4 + 2], k = line[x * 4 + 3];
        // inverted: stored value = 255 - ink, so R = C * K / 255; direct: R = (255 - C) * (255 - K) / 255.
        o[0] = static_cast<uint8_t>(inverted ? (c * k + 127) / 255 : ((255 - c) * (255 - k) + 127) / 255);
        o[1] = static_cast<uint8_t>(inverted ? (m * k + 127) / 255 : ((255 - m) * (255 - k) + 127) / 255);
        o[2] = static_cast<uint8_t>(inverted ? (yy * k + 127) / 255 : ((255 - yy) * (255 - k) + 127) / 255);
        o[3] = 255;
      }
    } else {
      for (JDIMENSION x = 0; x < cinfo.output_width; ++x, o += 4) {
        o[0] = line[x * 3]; o[1] = line[x * 3 + 1]; o[2] = line[x * 3 + 2]; o[3] = 255;
      }
    }
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  img->setOrientation(readJpegExifOrientation(d, n));
  if (auto exif = extractJpegExif(d, n); !exif.empty()) img->setExif(std::make_shared<const std::vector<uint8_t>>(std::move(exif)));
  return img;
}

Result<std::vector<uint8_t>> encodeJpeg(const Image& rgba8, int quality) {
  jpeg_compress_struct cinfo;
  JpegErr err;
  err.msg[0] = 0;
  cinfo.err = jpeg_std_error(&err.pub);
  err.pub.error_exit = jpegErrorExit;
  err.pub.emit_message = jpegEmitMessage;
  unsigned char* buf = nullptr;
  unsigned long size = 0;
  if (setjmp(err.jump)) {
    jpeg_destroy_compress(&cinfo);
    std::free(buf);
    return makeError(ErrorCode::EncodeFailed, std::string("JPEG: ") + err.msg);
  }
  jpeg_create_compress(&cinfo);
  jpeg_mem_dest(&cinfo, &buf, &size);
  cinfo.image_width = rgba8.width();
  cinfo.image_height = rgba8.height();
  cinfo.input_components = 3;
  cinfo.in_color_space = JCS_RGB;
  jpeg_set_defaults(&cinfo);
  jpeg_set_quality(&cinfo, std::clamp(quality, 1, 100), TRUE);
  jpeg_start_compress(&cinfo, TRUE);
  std::vector<uint8_t> line(static_cast<size_t>(rgba8.width()) * 3);
  while (cinfo.next_scanline < cinfo.image_height) {
    const uint8_t* p = rgba8.row<uint8_t>(static_cast<int>(cinfo.next_scanline));
    for (int x = 0; x < rgba8.width(); ++x, p += 4) { line[x * 3] = p[0]; line[x * 3 + 1] = p[1]; line[x * 3 + 2] = p[2]; }
    JSAMPROW rp = line.data();
    jpeg_write_scanlines(&cinfo, &rp, 1);
  }
  jpeg_finish_compress(&cinfo);
  std::vector<uint8_t> out(buf, buf + size);
  jpeg_destroy_compress(&cinfo);
  std::free(buf);
  return out;
}

}  // namespace
#endif

// ------------------------------------------------------------- dispatch

namespace {

// Honours an embedded ICC profile: sRGB needs nothing, Display P3 is tagged (the pipeline converts exactly),
// other RGB matrix profiles (Adobe RGB, ProPhoto, Rec.2020...) are converted to sRGB with out-of-gamut
// colours clipped. LUT-based, Lab and non-RGB profiles are ignored (the pixels are taken as sRGB).
void applyEmbeddedProfile(Image& img, const std::vector<uint8_t>& icc) {
  if (icc.empty()) return;
  const IccInput profile = parseIccProfile(icc.data(), icc.size());
  switch (profile.kind) {
    case IccInput::Kind::DisplayP3: img.setColorSpace(ColorSpace::DisplayP3); break;
    case IccInput::Kind::Matrix: convertToSrgb(profile, img.data(), img.width(), img.height(), img.strideBytes()); break;
    default: break;
  }
}

}  // namespace

Result<MutableImagePtr> decodeImage(const uint8_t* d, size_t n) {
  if (!d || n == 0) return makeError(ErrorCode::InvalidArgument, "empty input");
  const ImageFormat f = sniffFormat(d, n);
  switch (f) {
    case ImageFormat::Ppm: return decodePpm(d, n);
#ifdef LIGHTSPOT_HAVE_PNG
    case ImageFormat::Png: {
      auto img = decodePng(d, n);
      if (img) {
        if (auto exif = extractPngExif(d, n); !exif.empty()) {
          img.value()->setOrientation(tiffOrientation(exif));
          img.value()->setExif(std::make_shared<const std::vector<uint8_t>>(std::move(exif)));
        }
        applyEmbeddedProfile(*img.value(), extractPngIcc(d, n));
        if (auto xmp = extractPngXmp(d, n); !xmp.empty()) img.value()->setXmp(std::make_shared<const std::vector<uint8_t>>(std::move(xmp)));
      }
      return img;
    }
#endif
#ifdef LIGHTSPOT_HAVE_JPEG
    case ImageFormat::Jpeg: {
      auto img = decodeJpeg(d, n);
      if (img) {
        applyEmbeddedProfile(*img.value(), extractJpegIcc(d, n));
        if (auto xmp = extractJpegXmp(d, n); !xmp.empty()) img.value()->setXmp(std::make_shared<const std::vector<uint8_t>>(std::move(xmp)));
        if (auto iptc = extractJpegIptc(d, n); !iptc.empty()) img.value()->setIptc(std::make_shared<const std::vector<uint8_t>>(std::move(iptc)));
      }
      return img;
    }
#endif
    case ImageFormat::Unknown: return makeError(ErrorCode::UnsupportedFormat, "unrecognized image format");
    default: return makeError(ErrorCode::UnsupportedFormat, "this build has no decoder for the detected format");
  }
}

Result<std::vector<uint8_t>> encodeImage(const Image& img, ImageFormat format, int quality) {
  if (!isFormatSupported(format)) return makeError(ErrorCode::UnsupportedFormat, "format not available in this build");
  auto conv = toRgba8(img);
  if (!conv) return conv.error();
  const Image& px = *conv.value();
  switch (format) {
    case ImageFormat::Ppm: return encodePpm(px);
#ifdef LIGHTSPOT_HAVE_PNG
    case ImageFormat::Png: return encodePng(px);
#endif
#ifdef LIGHTSPOT_HAVE_JPEG
    case ImageFormat::Jpeg: return encodeJpeg(px, quality);
#endif
    default: break;
  }
  (void)quality;
  return makeError(ErrorCode::UnsupportedFormat, "format not available in this build");
}

}  // namespace lightspot
