#include "image-io/row_sink.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef LIGHTSPOT_HAVE_PNG
#include <png.h>
#endif
#ifdef LIGHTSPOT_HAVE_JPEG
#include <csetjmp>
#include <jpeglib.h>
#endif

namespace lightspot {

Status Rgba8ImageSink::begin(int w, int h, ColorSpace cs) {
  auto img = Image::create(w, h, PixelFormat::RGBA8, cs);
  if (!img) return img.error();
  image_ = img.take();
  nextRow_ = 0;
  return Status::Ok();
}

Status Rgba8ImageSink::rows(int y0, int n, const uint8_t* src, size_t stride) {
  if (!image_ || y0 != nextRow_ || n < 0 || y0 + n > image_->height())
    return makeError(ErrorCode::InvalidArgument, "rows delivered out of order");
  for (int i = 0; i < n; ++i)
    std::memcpy(image_->row<uint8_t>(y0 + i), src + stride * i, static_cast<size_t>(image_->width()) * 4);
  nextRow_ += n;
  return Status::Ok();
}

namespace {

// Shared temp-file handling and ordering checks.
class FileSinkBase : public RowSink {
 public:
  explicit FileSinkBase(std::string path) : path_(std::move(path)), tmp_(path_ + ".part") {}
  ~FileSinkBase() override { discard(); }

  Status begin(int w, int h, ColorSpace cs) override {
    if (cs != ColorSpace::SRGB)
      return makeError(ErrorCode::UnsupportedFormat, "file export supports sRGB only (ICC embedding not implemented)");
    if (w <= 0 || h <= 0) return makeError(ErrorCode::InvalidArgument, "bad dimensions");
    w_ = w; h_ = h; next_ = 0;
    file_ = std::fopen(tmp_.c_str(), "wb");
    if (!file_) return makeError(ErrorCode::IoError, "cannot create " + tmp_);
    return start();
  }

  Status rows(int y0, int n, const uint8_t* px, size_t stride) override {
    if (!file_ || y0 != next_ || n < 0 || y0 + n > h_)
      return makeError(ErrorCode::InvalidArgument, "rows delivered out of order");
    for (int i = 0; i < n; ++i) {
      if (Status s = writeRow(px + stride * i); !s) return s;
    }
    next_ += n;
    return Status::Ok();
  }

  Status finish() override {
    if (!file_ || next_ != h_) return makeError(ErrorCode::InvalidArgument, "export incomplete");
    if (Status s = end(); !s) return s;
    const bool flushed = std::fflush(file_) == 0;
    const bool closed = std::fclose(file_) == 0;
    file_ = nullptr;
    if (!flushed || !closed) { std::remove(tmp_.c_str()); return makeError(ErrorCode::IoError, "write failed (disk full?)"); }
    if (std::rename(tmp_.c_str(), path_.c_str()) != 0) {
      std::remove(tmp_.c_str());
      return makeError(ErrorCode::IoError, "cannot move result to " + path_);
    }
    return Status::Ok();
  }

  void abort() override { discard(); }

 protected:
  virtual Status start() = 0;
  virtual Status writeRow(const uint8_t* rgba) = 0;
  virtual Status end() = 0;
  virtual void release() {}  // free encoder state

  void discard() {
    release();
    if (file_) { std::fclose(file_); file_ = nullptr; std::remove(tmp_.c_str()); }
  }

  std::string path_, tmp_;
  std::FILE* file_ = nullptr;
  int w_ = 0, h_ = 0, next_ = 0;
};

class PpmSink : public FileSinkBase {
 public:
  using FileSinkBase::FileSinkBase;
 protected:
  Status start() override {
    std::fprintf(file_, "P6\n%d %d\n255\n", w_, h_);
    line_.resize(static_cast<size_t>(w_) * 3);
    return Status::Ok();
  }
  Status writeRow(const uint8_t* p) override {
    for (int x = 0; x < w_; ++x) std::memcpy(&line_[static_cast<size_t>(x) * 3], p + x * 4, 3);
    if (std::fwrite(line_.data(), 1, line_.size(), file_) != line_.size()) return makeError(ErrorCode::IoError, "write failed");
    return Status::Ok();
  }
  Status end() override { return Status::Ok(); }
 private:
  std::vector<uint8_t> line_;
};

#ifdef LIGHTSPOT_HAVE_PNG
class PngSink : public FileSinkBase {
 public:
  using FileSinkBase::FileSinkBase;
 protected:
  static void onError(png_structp png, png_const_charp msg) {
    static_cast<PngSink*>(png_get_error_ptr(png))->msg_ = msg;
    png_longjmp(png, 1);
  }
  static void onWarning(png_structp, png_const_charp) {}

  Status start() override {
    png_ = png_create_write_struct(PNG_LIBPNG_VER_STRING, this, onError, onWarning);
    if (png_) info_ = png_create_info_struct(png_);
    if (!png_ || !info_) return makeError(ErrorCode::OutOfMemory, "PNG: cannot create encoder");
    if (setjmp(png_jmpbuf(png_))) return makeError(ErrorCode::EncodeFailed, "PNG: " + msg_);
    png_init_io(png_, file_);
    png_set_IHDR(png_, info_, w_, h_, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_set_sRGB(png_, info_, PNG_sRGB_INTENT_PERCEPTUAL);
    png_write_info(png_, info_);
    return Status::Ok();
  }
  Status writeRow(const uint8_t* p) override {
    if (setjmp(png_jmpbuf(png_))) return makeError(ErrorCode::EncodeFailed, "PNG: " + msg_);
    png_write_row(png_, p);
    return Status::Ok();
  }
  Status end() override {
    if (setjmp(png_jmpbuf(png_))) return makeError(ErrorCode::EncodeFailed, "PNG: " + msg_);
    png_write_end(png_, info_);
    return Status::Ok();
  }
  void release() override {
    if (png_) { png_destroy_write_struct(&png_, info_ ? &info_ : nullptr); png_ = nullptr; info_ = nullptr; }
  }
 private:
  png_structp png_ = nullptr;
  png_infop info_ = nullptr;
  std::string msg_;
};
#endif

#ifdef LIGHTSPOT_HAVE_JPEG
class JpegSink : public FileSinkBase {
 public:
  JpegSink(std::string path, int quality) : FileSinkBase(std::move(path)), quality_(std::clamp(quality, 1, 100)) {}
 protected:
  struct Err { jpeg_error_mgr pub; jmp_buf jump; char msg[JMSG_LENGTH_MAX]; };
  static void onExit(j_common_ptr c) {
    auto* e = reinterpret_cast<Err*>(c->err);
    (*c->err->format_message)(c, e->msg);
    longjmp(e->jump, 1);
  }
  static void onMessage(j_common_ptr, int) {}

  Status fail() { return makeError(ErrorCode::EncodeFailed, std::string("JPEG: ") + err_.msg); }

  Status start() override {
    err_.msg[0] = 0;
    cinfo_.err = jpeg_std_error(&err_.pub);
    err_.pub.error_exit = onExit;
    err_.pub.emit_message = onMessage;
    if (setjmp(err_.jump)) return fail();
    jpeg_create_compress(&cinfo_);
    created_ = true;
    jpeg_stdio_dest(&cinfo_, file_);
    cinfo_.image_width = w_;
    cinfo_.image_height = h_;
    cinfo_.input_components = 3;
    cinfo_.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo_);
    jpeg_set_quality(&cinfo_, quality_, TRUE);
    jpeg_start_compress(&cinfo_, TRUE);
    line_.resize(static_cast<size_t>(w_) * 3);
    return Status::Ok();
  }
  Status writeRow(const uint8_t* p) override {
    for (int x = 0; x < w_; ++x) std::memcpy(&line_[static_cast<size_t>(x) * 3], p + x * 4, 3);
    if (setjmp(err_.jump)) return fail();
    JSAMPROW rp = line_.data();
    jpeg_write_scanlines(&cinfo_, &rp, 1);
    return Status::Ok();
  }
  Status end() override {
    if (setjmp(err_.jump)) return fail();
    jpeg_finish_compress(&cinfo_);
    return Status::Ok();
  }
  void release() override {
    if (created_) { jpeg_destroy_compress(&cinfo_); created_ = false; }
  }
 private:
  int quality_;
  jpeg_compress_struct cinfo_{};
  Err err_{};
  bool created_ = false;
  std::vector<uint8_t> line_;
};
#endif

}  // namespace

Result<std::unique_ptr<RowSink>> createFileSink(const std::string& path, ImageFormat format, int quality) {
  if (path.empty()) return makeError(ErrorCode::InvalidArgument, "empty path");
  if (!isFormatSupported(format)) return makeError(ErrorCode::UnsupportedFormat, "format not available in this build");
  std::unique_ptr<RowSink> sink;
  switch (format) {
    case ImageFormat::Ppm: sink = std::make_unique<PpmSink>(path); break;
#ifdef LIGHTSPOT_HAVE_PNG
    case ImageFormat::Png: sink = std::make_unique<PngSink>(path); break;
#endif
#ifdef LIGHTSPOT_HAVE_JPEG
    case ImageFormat::Jpeg: sink = std::make_unique<JpegSink>(path, quality); break;
#endif
    default: return makeError(ErrorCode::UnsupportedFormat, "format not available in this build");
  }
  (void)quality;
  return sink;
}

}  // namespace lightspot
