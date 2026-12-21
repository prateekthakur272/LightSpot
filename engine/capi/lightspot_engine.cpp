#include "capi/lightspot_engine.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "color/color.h"
#include "color/histogram.h"
#include "graph/renderer.h"
#include "image-io/image_io.h"
#include "raw/raw_decoder.h"

using namespace lightspot;

struct ls_engine { Renderer renderer; explicit ls_engine(size_t b) : renderer(b) {} };
struct ls_image {
  ImagePtr image;                          // raster pixels; null for a RAW handle
  SourcePtr source;                        // set for RAW handles
  std::shared_ptr<const RawSource> raw;    // metadata of a RAW handle
};
struct ls_cancel { CancellationToken token; };

namespace {

thread_local std::string g_lastError;

ls_status fail(const Error& e) {
  g_lastError = e.message;
  switch (e.code) {
    case ErrorCode::InvalidArgument: return LS_ERR_INVALID_ARGUMENT;
    case ErrorCode::UnsupportedFormat: return LS_ERR_UNSUPPORTED_FORMAT;
    case ErrorCode::DecodeFailed: return LS_ERR_DECODE_FAILED;
    case ErrorCode::EncodeFailed: return LS_ERR_ENCODE_FAILED;
    case ErrorCode::IoError: return LS_ERR_IO;
    case ErrorCode::OutOfMemory: return LS_ERR_OUT_OF_MEMORY;
    case ErrorCode::Cancelled: return LS_ERR_CANCELLED;
    case ErrorCode::NotFound: return LS_ERR_NOT_FOUND;
    case ErrorCode::ParseError: return LS_ERR_PARSE;
    default: return LS_ERR_INTERNAL;
  }
}
ls_status bad(const char* msg) { return fail(makeError(ErrorCode::InvalidArgument, msg)); }

// Exceptions must never unwind across the C boundary.
template <class F>
ls_status guarded(F&& f) {
  try {
    return f();
  } catch (const std::bad_alloc&) {
    return fail(makeError(ErrorCode::OutOfMemory, "out of memory"));
  } catch (const std::exception& e) {
    return fail(makeError(ErrorCode::Internal, e.what()));
  } catch (...) {
    return fail(makeError(ErrorCode::Internal, "unknown error"));
  }
}

}  // namespace

extern "C" {

const char* ls_last_error(void) { return g_lastError.c_str(); }
uint32_t ls_abi_version(void) { return 1; }

ls_engine* ls_engine_create(size_t cache_bytes) {
  try { return new ls_engine(cache_bytes ? cache_bytes : (256ull << 20)); } catch (...) { return nullptr; }
}
void ls_engine_destroy(ls_engine* e) { delete e; }
void ls_engine_clear_cache(ls_engine* e) { if (e) e->renderer.cache().clear(); }

ls_cancel* ls_cancel_create(void) { try { return new ls_cancel(); } catch (...) { return nullptr; } }
void ls_cancel_trigger(ls_cancel* c) { if (c) c->token.cancel(); }
void ls_cancel_release(ls_cancel* c) { delete c; }

ls_status ls_image_from_rgba8(const uint8_t* px, int w, int h, int stride, ls_image** out) {
  return guarded([&]() -> ls_status {
    if (!px || !out || w <= 0 || h <= 0 || stride < w * 4) return bad("bad arguments");
    auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB);
    if (!img) return fail(img.error());
    for (int y = 0; y < h; ++y) std::memcpy(img.value()->row<uint8_t>(y), px + static_cast<size_t>(y) * stride, static_cast<size_t>(w) * 4);
    *out = new ls_image{ImagePtr(img.take())};
    return LS_OK;
  });
}

ls_status ls_image_decode(const uint8_t* data, size_t size, ls_image** out) {
  return guarded([&]() -> ls_status {
    if (!out) return bad("null out");
    auto img = decodeImage(data, size);
    if (!img) return fail(img.error());
    *out = new ls_image{ImagePtr(img.take())};
    return LS_OK;
  });
}

int ls_image_width(const ls_image* i) { return !i ? 0 : i->image ? i->image->width() : i->source->width(); }
int ls_image_height(const ls_image* i) { return !i ? 0 : i->image ? i->image->height() : i->source->height(); }

ls_status ls_raw_open_buffer(const uint8_t* data, size_t size, ls_image** out) {
  return guarded([&]() -> ls_status {
    if (!out) return bad("null out");
    auto raw = openRaw(data, size);
    if (!raw) return fail(raw.error());
    *out = new ls_image{nullptr, raw.value(), raw.value()};
    return LS_OK;
  });
}

ls_status ls_raw_open_file(const char* path, ls_image** out) {
  return guarded([&]() -> ls_status {
    if (!path || !out) return bad("bad arguments");
    auto raw = openRawFile(path);
    if (!raw) return fail(raw.error());
    *out = new ls_image{nullptr, raw.value(), raw.value()};
    return LS_OK;
  });
}

ls_status ls_image_info_json(const ls_image* i, char** out) {
  return guarded([&]() -> ls_status {
    if (!i || !out) return bad("bad arguments");
    Json j = i->raw ? i->raw->info().toJson() : Json::object();
    j.set("raw", i->raw != nullptr);
    j.set("width", ls_image_width(i)).set("height", ls_image_height(i));
    const std::string text = j.dump();
    *out = static_cast<char*>(std::malloc(text.size() + 1));
    if (!*out) return fail(makeError(ErrorCode::OutOfMemory, "out of memory"));
    std::memcpy(*out, text.c_str(), text.size() + 1);
    return LS_OK;
  });
}

ls_status ls_image_copy_rgba8(const ls_image* i, uint8_t* dst, int stride) {
  return guarded([&]() -> ls_status {
    if (!i || !dst) return bad("bad arguments");
    if (!i->image) return bad("a RAW handle has no pixels until it is rendered");
    if (stride < i->image->width() * 4) return bad("stride too small");
    auto px = toRgba8(*i->image);
    if (!px) return fail(px.error());
    for (int y = 0; y < px.value()->height(); ++y)
      std::memcpy(dst + static_cast<size_t>(y) * stride, px.value()->row<uint8_t>(y), static_cast<size_t>(px.value()->width()) * 4);
    return LS_OK;
  });
}

ls_status ls_image_encode(const ls_image* i, ls_format fmt, int quality, uint8_t** data, size_t* size) {
  return guarded([&]() -> ls_status {
    if (!i || !data || !size) return bad("bad arguments");
    if (!i->image) return bad("a RAW handle has no pixels until it is rendered");
    ImageFormat f = fmt == LS_FORMAT_PNG ? ImageFormat::Png : fmt == LS_FORMAT_JPEG ? ImageFormat::Jpeg : ImageFormat::Ppm;
    auto enc = encodeImage(*i->image, f, quality);
    if (!enc) return fail(enc.error());
    auto* buf = static_cast<uint8_t*>(std::malloc(enc.value().size()));
    if (!buf) return fail(makeError(ErrorCode::OutOfMemory, "out of memory"));
    std::memcpy(buf, enc.value().data(), enc.value().size());
    *data = buf;
    *size = enc.value().size();
    return LS_OK;
  });
}

void ls_buffer_free(uint8_t* data) { std::free(data); }
void ls_image_release(ls_image* i) { delete i; }

ls_status ls_render(ls_engine* e, const ls_image* src, const char* json, int maxDim, int useCache,
                    ls_cancel* cancel, ls_image** out, char** warnings) {
  return guarded([&]() -> ls_status {
    if (!e || !src || !json || !out || maxDim < 0) return bad("bad arguments");
    auto doc = EditDocument::parse(json);
    if (!doc) return fail(doc.error());
    RenderOptions opt;
    opt.maxDimension = maxDim;
    opt.useCache = useCache != 0;
    if (cancel) opt.cancel = cancel->token;
    SourcePtr source = src->source ? src->source : makeImageSource(src->image);
    auto r = e->renderer.render(source, doc.value(), opt);
    if (!r) return fail(r.error());
    if (warnings) {
      std::string joined;
      for (const auto& w : r.value().warnings) { if (!joined.empty()) joined += '\n'; joined += w; }
      *warnings = static_cast<char*>(std::malloc(joined.size() + 1));
      if (*warnings) std::memcpy(*warnings, joined.c_str(), joined.size() + 1);
    }
    *out = new ls_image{r.value().image};
    return LS_OK;
  });
}

ls_status ls_export_file(ls_engine* e, const ls_image* src, const char* json, const char* path, ls_format fmt,
                         int quality, size_t budget, ls_cancel* cancel, ls_progress_fn progress, void* user,
                         int* outW, int* outH) {
  return guarded([&]() -> ls_status {
    if (!e || !src || !json || !path) return bad("bad arguments");
    auto doc = EditDocument::parse(json);
    if (!doc) return fail(doc.error());
    ImageFormat f = fmt == LS_FORMAT_PNG ? ImageFormat::Png : fmt == LS_FORMAT_JPEG ? ImageFormat::Jpeg : ImageFormat::Ppm;
    auto sink = createFileSink(path, f, quality);
    if (!sink) return fail(sink.error());
    ExportOptions opt;
    if (budget) opt.memoryBudgetBytes = budget;
    if (cancel) opt.cancel = cancel->token;
    if (progress) opt.progress = [progress, user](float v) { progress(v, user); };
    SourcePtr source = src->source ? src->source : makeImageSource(src->image);
    auto st = e->renderer.exportTiled(source, doc.value(), *sink.value(), opt);
    if (!st) return fail(st.error());
    if (outW) *outW = st.value().width;
    if (outH) *outH = st.value().height;
    return LS_OK;
  });
}

ls_status ls_image_histogram(const ls_image* i, uint32_t* out) {
  return guarded([&]() -> ls_status {
    if (!i || !out) return bad("bad arguments");
    if (!i->image) return bad("a RAW handle has no pixels until it is rendered");
    Histogram h = computeHistogram(*i->image);
    std::memcpy(out, h.r.data(), 256 * 4); std::memcpy(out + 256, h.g.data(), 256 * 4);
    std::memcpy(out + 512, h.b.data(), 256 * 4); std::memcpy(out + 768, h.luma.data(), 256 * 4);
    return LS_OK;
  });
}

}  // extern "C"
