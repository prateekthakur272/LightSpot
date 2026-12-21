// JNI bridge between Kotlin (io.github.prateekthakur272.engine.NativeLib) and the C++ engine.
//
// The engine is called directly: no intermediate C API. Native objects cross the boundary as jlong
// handles to heap objects owned by Kotlin (released through the matching *Release/*Destroy call;
// releasing 0 is a no-op):
//   engine  -> lightspot::Renderer         cancel -> lightspot::CancellationToken
//   image   -> Asset (raster pixels, or a RAW source that only renders/exports)
// Every failure becomes io.github.prateekthakur272.engine.LightSpotException(status, message), where
// status = ErrorCode + 1 (see LightSpotException.Status).
#include <android/bitmap.h>
#include <jni.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <type_traits>
#include <vector>

#include "analysis/analysis.h"
#include "base/cancel.h"
#include "color/color.h"
#include "color/histogram.h"
#include "gpu/gpu_filters.h"
#include "graph/assets.h"
#include "graph/catalogue.h"
#include "graph/edit_document.h"
#include "graph/preset.h"
#include "graph/renderer.h"
#include "image-io/image_io.h"
#include "image-io/row_sink.h"
#include "platform/capabilities.h"
#include "raw/raw_decoder.h"

using namespace lightspot;

namespace {

constexpr const char* kExceptionClass = "io/github/prateekthakur272/engine/LightSpotException";
static_assert(static_cast<int>(ErrorCode::Internal) == 9, "LightSpotException.Status mirrors ErrorCode + 1");

// A raster image, or a RAW file (no pixels until rendered).
struct Asset {
  ImagePtr pixels;                         // null for RAW
  SourcePtr source;                        // what the renderer reads
  std::shared_ptr<const RawSource> raw;    // RAW only

  static Asset* ofImage(ImagePtr img) { return new Asset{img, makeImageSource(img), nullptr}; }
  static Asset* ofRaw(std::shared_ptr<const RawSource> r) { return new Asset{nullptr, r, r}; }
  int width() const { return source->width(); }
  int height() const { return source->height(); }
};

template <class T>
T* from(jlong h) { return reinterpret_cast<T*>(static_cast<intptr_t>(h)); }
template <class T>
jlong handle(T* p) { return static_cast<jlong>(reinterpret_cast<intptr_t>(p)); }

// ---- errors -------------------------------------------------------------------------------

struct NativeError { Error error; };   // thrown inside a JNI body, turned into a Java exception
struct JavaPending {};                 // a Java exception is already pending

[[noreturn]] void fail(ErrorCode code, std::string message) { throw NativeError{makeError(code, std::move(message))}; }
void require(bool ok, const char* message) { if (!ok) fail(ErrorCode::InvalidArgument, message); }

template <class T>
T must(Result<T>&& r) {
  if (!r) throw NativeError{r.error()};
  return r.take();
}
void must(const Status& s) { if (!s) throw NativeError{s.error()}; }

void throwJava(JNIEnv* env, ErrorCode code, const std::string& message) {
  if (env->ExceptionCheck()) return;
  jclass c = env->FindClass(kExceptionClass);
  if (!c) return;  // NoClassDefFoundError is pending
  jmethodID ctor = env->GetMethodID(c, "<init>", "(ILjava/lang/String;)V");
  jstring msg = env->NewStringUTF(message.c_str());
  if (ctor && msg) {
    if (jobject ex = env->NewObject(c, ctor, static_cast<jint>(code) + 1, msg)) env->Throw(static_cast<jthrowable>(ex));
  }
  if (msg) env->DeleteLocalRef(msg);
  env->DeleteLocalRef(c);
}

// Runs `body`, converting any C++ failure into a Java exception; returns a zero value then.
template <class F>
auto guarded(JNIEnv* env, F&& body) -> decltype(body()) {
  using R = decltype(body());
  try {
    return body();
  } catch (const NativeError& e) {
    throwJava(env, e.error.code, e.error.message);
  } catch (const JavaPending&) {
  } catch (const std::bad_alloc&) {
    throwJava(env, ErrorCode::OutOfMemory, "out of memory");
  } catch (const std::exception& e) {
    throwJava(env, ErrorCode::Internal, e.what());
  } catch (...) {
    throwJava(env, ErrorCode::Internal, "unknown error");
  }
  if constexpr (!std::is_void_v<R>) return R{};
}

// ---- JNI argument helpers ---------------------------------------------------------------------

// Read-only view of a jbyteArray for the lifetime of the object.
class Bytes {
 public:
  Bytes(JNIEnv* env, jbyteArray a) : env_(env), a_(a) {
    require(a != nullptr, "array is null");
    n_ = static_cast<size_t>(env->GetArrayLength(a));
    p_ = env->GetByteArrayElements(a, nullptr);
    if (!p_) throw JavaPending{};
  }
  ~Bytes() { env_->ReleaseByteArrayElements(a_, p_, JNI_ABORT); }
  Bytes(const Bytes&) = delete;
  Bytes& operator=(const Bytes&) = delete;
  const uint8_t* data() const { return reinterpret_cast<const uint8_t*>(p_); }
  size_t size() const { return n_; }

 private:
  JNIEnv* env_;
  jbyteArray a_;
  jbyte* p_ = nullptr;
  size_t n_ = 0;
};

std::string str(JNIEnv* env, jstring s, const char* what) {
  require(s != nullptr, what);
  const char* c = env->GetStringUTFChars(s, nullptr);
  if (!c) throw JavaPending{};
  std::string out(c);
  env->ReleaseStringUTFChars(s, c);
  return out;
}

jstring jstr(JNIEnv* env, const std::string& s) {
  jstring out = env->NewStringUTF(s.c_str());
  if (!out) throw JavaPending{};
  return out;
}

Asset& asset(jlong h) {
  require(h != 0, "image handle is 0");
  return *from<Asset>(h);
}
Renderer& renderer(jlong h) {
  require(h != 0, "engine handle is 0");
  return *from<Renderer>(h);
}
const Image& pixelsOf(const Asset& a) {
  require(a.pixels != nullptr, "a RAW image has no pixels until it is rendered");
  return *a.pixels;
}

ImageFormat formatOf(jint code) {
  switch (code) {
    case 1: return ImageFormat::Png;
    case 2: return ImageFormat::Jpeg;
    case 3: return ImageFormat::Ppm;
    default: fail(ErrorCode::InvalidArgument, "unknown image format");
  }
}

EditDocument parseDocument(JNIEnv* env, jstring json) { return must(EditDocument::parse(str(env, json, "editJson is null"))); }

// Copies a rendered image as sRGB RGBA8 into rows of `stride` bytes at dst.
void copyRgba8(const Image& img, uint8_t* dst, size_t stride) {
  auto px = must(toRgba8(img));
  for (int y = 0; y < px->height(); ++y)
    std::memcpy(dst + static_cast<size_t>(y) * stride, px->row<uint8_t>(y), static_cast<size_t>(px->width()) * 4);
}

}  // namespace

#define JNI_FN(ret, name) \
  extern "C" JNIEXPORT ret JNICALL Java_io_github_prateekthakur272_engine_NativeLib_##name

// ---- Build info, GPU, presets, catalogue

JNI_FN(jboolean, gpuAvailable)(JNIEnv*, jobject) { return lightspot::gpuAvailable() ? JNI_TRUE : JNI_FALSE; }
JNI_FN(jstring, gpuDeviceName)(JNIEnv* env, jobject) { return guarded(env, [&] { return jstr(env, lightspot::gpuDeviceName()); }); }

JNI_FN(jstring, buildInfo)(JNIEnv* env, jobject) { return guarded(env, [&] { return jstr(env, buildInfoJson()); }); }
JNI_FN(jstring, looksJson)(JNIEnv* env, jobject) { return guarded(env, [&] { return jstr(env, lightspot::looksJson()); }); }
JNI_FN(jstring, operationsJson)(JNIEnv* env, jobject) { return guarded(env, [&] { return jstr(env, lightspot::operationsJson()); }); }

// Merges a preset into an edit document at strength 0..1 and returns the new document.
JNI_FN(jstring, applyPreset)(JNIEnv* env, jobject, jstring editJson, jstring presetJson, jfloat amount) {
  return guarded(env, [&] {
    EditDocument doc = parseDocument(env, editJson);
    Preset preset = must(Preset::parse(str(env, presetJson, "presetJson is null")));
    return jstr(env, must(applyPreset(doc, preset, amount)).serialize());
  });
}

// ---- Engine and cancellation ------------------------------------------------------------------

JNI_FN(jlong, engineCreate)(JNIEnv* env, jobject, jlong cacheBytes) {
  return guarded(env, [&] {
    require(cacheBytes >= 0, "cacheBytes must be >= 0");
    return handle(new Renderer(cacheBytes ? static_cast<size_t>(cacheBytes) : (256ull << 20)));
  });
}
JNI_FN(void, engineDestroy)(JNIEnv*, jobject, jlong h) { delete from<Renderer>(h); }
JNI_FN(void, engineClearCache)(JNIEnv* env, jobject, jlong h) { guarded(env, [&] { renderer(h).cache().clear(); }); }

JNI_FN(jlong, cancelCreate)(JNIEnv* env, jobject) { return guarded(env, [&] { return handle(new CancellationToken()); }); }
JNI_FN(void, cancelTrigger)(JNIEnv*, jobject, jlong h) { if (h) from<CancellationToken>(h)->cancel(); }
JNI_FN(void, cancelRelease)(JNIEnv*, jobject, jlong h) { delete from<CancellationToken>(h); }

// ---- Images -----------------------------------------------------------------------------------

JNI_FN(jlong, imageFromRgba8)(JNIEnv* env, jobject, jbyteArray pixels, jint width, jint height, jint stride) {
  return guarded(env, [&] {
    Bytes in(env, pixels);
    require(width > 0 && height > 0 && stride >= width * 4, "invalid pixel buffer dimensions");
    require(in.size() >= static_cast<size_t>(height) * static_cast<size_t>(stride), "pixel array is smaller than height * stride");
    auto img = must(Image::create(width, height, PixelFormat::RGBA8, ColorSpace::SRGB));
    for (int y = 0; y < height; ++y)
      std::memcpy(img->row<uint8_t>(y), in.data() + static_cast<size_t>(y) * stride, static_cast<size_t>(width) * 4);
    return handle(Asset::ofImage(ImagePtr(img)));
  });
}

// PNG/JPEG/PPM as compiled in (see buildInfo). EXIF orientation is applied at render time.
JNI_FN(jlong, imageDecode)(JNIEnv* env, jobject, jbyteArray data) {
  return guarded(env, [&] {
    Bytes in(env, data);
    return handle(Asset::ofImage(ImagePtr(must(decodeImage(in.data(), in.size())))));
  });
}

JNI_FN(jlong, rawOpenBuffer)(JNIEnv* env, jobject, jbyteArray data) {
  return guarded(env, [&] {
    Bytes in(env, data);
    return handle(Asset::ofRaw(must(openRaw(in.data(), in.size()))));
  });
}

JNI_FN(jlong, rawOpenFile)(JNIEnv* env, jobject, jstring path) {
  return guarded(env, [&] { return handle(Asset::ofRaw(must(openRawFile(str(env, path, "path is null"))))); });
}

JNI_FN(void, imageRelease)(JNIEnv*, jobject, jlong h) { delete from<Asset>(h); }
JNI_FN(jint, imageWidth)(JNIEnv* env, jobject, jlong h) { return guarded(env, [&] { return asset(h).width(); }); }
JNI_FN(jint, imageHeight)(JNIEnv* env, jobject, jlong h) { return guarded(env, [&] { return asset(h).height(); }); }

// {"raw":bool,"width","height"} plus, for RAW, camera and exposure metadata.
JNI_FN(jstring, imageInfoJson)(JNIEnv* env, jobject, jlong h) {
  return guarded(env, [&] {
    const Asset& a = asset(h);
    Json j = a.raw ? a.raw->info().toJson() : Json::object();
    j.set("raw", a.raw != nullptr).set("width", a.width()).set("height", a.height());
    return jstr(env, j.dump());
  });
}

JNI_FN(void, imageCopyRgba8)(JNIEnv* env, jobject, jlong h, jbyteArray dst, jint stride) {
  guarded(env, [&] {
    const Image& img = pixelsOf(asset(h));
    require(dst != nullptr && stride >= img.width() * 4, "destination missing or stride too small");
    require(static_cast<size_t>(env->GetArrayLength(dst)) >= static_cast<size_t>(img.height()) * static_cast<size_t>(stride),
            "destination array too small");
    auto px = must(toRgba8(img));
    for (int y = 0; y < px->height(); ++y)
      env->SetByteArrayRegion(dst, static_cast<jsize>(static_cast<size_t>(y) * stride), px->width() * 4,
                              reinterpret_cast<const jbyte*>(px->row<uint8_t>(y)));
  });
}

// Copies straight into an ARGB_8888 Bitmap at least as large as the image.
JNI_FN(void, imageCopyToBitmap)(JNIEnv* env, jobject, jlong h, jobject bitmap) {
  guarded(env, [&] {
    const Image& img = pixelsOf(asset(h));
    require(bitmap != nullptr, "bitmap is null");
    AndroidBitmapInfo info;
    require(AndroidBitmap_getInfo(env, bitmap, &info) == ANDROID_BITMAP_RESULT_SUCCESS, "cannot read bitmap info");
    require(info.format == ANDROID_BITMAP_FORMAT_RGBA_8888, "bitmap must be ARGB_8888");
    require(static_cast<int>(info.width) >= img.width() && static_cast<int>(info.height) >= img.height(), "bitmap is smaller than the image");
    void* dst = nullptr;
    require(AndroidBitmap_lockPixels(env, bitmap, &dst) == ANDROID_BITMAP_RESULT_SUCCESS && dst, "cannot lock bitmap pixels");
    try {
      copyRgba8(img, static_cast<uint8_t*>(dst), info.stride);
    } catch (...) {
      AndroidBitmap_unlockPixels(env, bitmap);
      throw;
    }
    AndroidBitmap_unlockPixels(env, bitmap);
  });
}

JNI_FN(jbyteArray, imageEncode)(JNIEnv* env, jobject, jlong h, jint format, jint quality) {
  return guarded(env, [&] {
    auto bytes = must(encodeImage(pixelsOf(asset(h)), formatOf(format), quality));
    jbyteArray out = env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (!out) throw JavaPending{};
    env->SetByteArrayRegion(out, 0, static_cast<jsize>(bytes.size()), reinterpret_cast<const jbyte*>(bytes.data()));
    return out;
  });
}

// R, G, B, luma x 256 bins (index = channel * 256 + bin).
JNI_FN(jlongArray, imageHistogram)(JNIEnv* env, jobject, jlong h) {
  return guarded(env, [&] {
    const Histogram hist = computeHistogram(pixelsOf(asset(h)));
    jlong bins[1024];
    const std::array<uint32_t, 256>* ch[4] = {&hist.r, &hist.g, &hist.b, &hist.luma};
    for (int c = 0; c < 4; ++c)
      for (int i = 0; i < 256; ++i) bins[c * 256 + i] = static_cast<jlong>((*ch[c])[i]);
    jlongArray out = env->NewLongArray(1024);
    if (!out) throw JavaPending{};
    env->SetLongArrayRegion(out, 0, 1024, bins);
    return out;
  });
}

// ---- Rendering and export ---------------------------------------------------------------------

// Returns the rendered image handle. A non-null `warningsOut` array receives the '\n'-separated
// warnings (or null) in element 0.
JNI_FN(jlong, render)
(JNIEnv* env, jobject, jlong engine, jlong source, jstring editJson, jint maxDimension, jboolean useCache, jint gpuMode, jlong cancel, jobjectArray warningsOut, jintArray statsOut) {
  return guarded(env, [&] {
    require(maxDimension >= 0, "maxDimension must be >= 0");
    EditDocument doc = parseDocument(env, editJson);
    RenderOptions opt;
    opt.maxDimension = maxDimension;
    opt.useCache = useCache != JNI_FALSE;
    opt.gpu = gpuMode == 2 ? RenderOptions::Gpu::Always : gpuMode == 1 ? RenderOptions::Gpu::Auto : RenderOptions::Gpu::Off;
    if (cancel) opt.cancel = *from<CancellationToken>(cancel);
    RenderResult r = must(renderer(engine).render(asset(source).source, doc, opt));
    if (statsOut && env->GetArrayLength(statsOut) >= 3) {   // executed, from cache, on the GPU
      const jint st[3] = {r.operationsExecuted, r.operationsFromCache, r.gpuOperations};
      env->SetIntArrayRegion(statsOut, 0, 3, st);
    }
    if (warningsOut && env->GetArrayLength(warningsOut) > 0) {
      std::string joined;
      for (const std::string& w : r.warnings) joined += (joined.empty() ? "" : "\n") + w;
      jstring w = r.warnings.empty() ? nullptr : jstr(env, joined);
      env->SetObjectArrayElement(warningsOut, 0, w);
      if (w) env->DeleteLocalRef(w);
    }
    return handle(Asset::ofImage(r.image));
  });
}

// Tiled full-resolution export straight to a file (written via "<path>.part", renamed on success).
// `maxDimension` > 0 limits the longest output edge (0 = full resolution). Returns intArrayOf(width, height). `progress` (nullable) is called on this thread with 0..1.
JNI_FN(jintArray, exportFile)
(JNIEnv* env, jobject, jlong engine, jlong source, jstring editJson, jstring path, jint format, jint quality,
 jlong memoryBudgetBytes, jint maxDimension, jboolean keepMetadata, jboolean stripLocation, jboolean displayP3,
 jlong cancel, jobject progress) {
  return guarded(env, [&] {
    require(memoryBudgetBytes >= 0 && maxDimension >= 0, "memoryBudgetBytes and maxDimension must be >= 0");
    EditDocument doc = parseDocument(env, editJson);
    auto sink = must(createFileSink(str(env, path, "path is null"), formatOf(format), quality));
    ExportOptions opt;
    if (memoryBudgetBytes) opt.memoryBudgetBytes = static_cast<size_t>(memoryBudgetBytes);
    opt.maxDimension = maxDimension;
    opt.keepMetadata = keepMetadata != JNI_FALSE;
    opt.stripLocation = stripLocation != JNI_FALSE;
    if (displayP3) opt.outputSpace = ColorSpace::DisplayP3;
    if (cancel) opt.cancel = *from<CancellationToken>(cancel);
    if (progress) {
      jclass lc = env->GetObjectClass(progress);
      jmethodID onProgress = env->GetMethodID(lc, "onProgress", "(F)V");
      env->DeleteLocalRef(lc);
      if (!onProgress) throw JavaPending{};
      opt.progress = [=](float v) {
        if (!env->ExceptionCheck()) env->CallVoidMethod(progress, onProgress, v);
      };
    }
    ExportStats st = must(renderer(engine).exportTiled(asset(source).source, doc, *sink, opt));
    if (env->ExceptionCheck()) throw JavaPending{};  // the listener threw
    const jint dims[2] = {st.width, st.height};
    jintArray out = env->NewIntArray(2);
    if (!out) throw JavaPending{};
    env->SetIntArrayRegion(out, 0, 2, dims);
    return out;
  });
}

// 100% pixels of a window of the finished image (output coordinates). Returns an image handle.
JNI_FN(jlong, renderRegion)
(JNIEnv* env, jobject, jlong engine, jlong source, jstring editJson, jint x, jint y, jint w, jint h, jlong cancel) {
  return guarded(env, [&] {
    EditDocument doc = parseDocument(env, editJson);
    CancellationToken token;
    if (cancel) token = *from<CancellationToken>(cancel);
    return handle(Asset::ofImage(must(renderer(engine).renderRegion(asset(source).source, doc, Rect{x, y, w, h}, token))));
  });
}

// Size of the finished full-resolution image: intArrayOf(width, height).
JNI_FN(jintArray, outputSize)(JNIEnv* env, jobject, jlong engine, jlong source, jstring editJson) {
  return guarded(env, [&] {
    EditDocument doc = parseDocument(env, editJson);
    auto size = must(renderer(engine).outputSize(asset(source).source, doc));
    const jint dims[2] = {size.first, size.second};
    jintArray out = env->NewIntArray(2);
    if (!out) throw JavaPending{};
    env->SetIntArrayRegion(out, 0, 2, dims);
    return out;
  });
}

// ---- Assets (LUTs, overlay images) --------------------------------------------------------------

// Registers a .cube LUT (text); returns its asset id for the "lut" operation.
JNI_FN(jstring, assetPutLut)(JNIEnv* env, jobject, jstring cubeText) {
  return guarded(env, [&] { return jstr(env, must(AssetStore::global().putLut(str(env, cubeText, "cubeText is null")))); });
}

// Registers an image (e.g. a texture or a second photo); returns its asset id for the "overlay" operation.
JNI_FN(jstring, assetPutImage)(JNIEnv* env, jobject, jlong image) {
  return guarded(env, [&] { return jstr(env, must(AssetStore::global().putImage(pixelsOf(asset(image))))); });
}

JNI_FN(jboolean, assetRemove)(JNIEnv* env, jobject, jstring id) {
  return guarded(env, [&] { return static_cast<jboolean>(AssetStore::global().remove(str(env, id, "id is null"))); });
}

// ---- Analysis ---------------------------------------------------------------------------------

// A conservative "Auto" correction as a preset (JSON); merge it with applyPreset.
// `flags`: bit 0 tone, 1 white balance, 2 colour, 3 dehaze (Kotlin AutoAdjust).
JNI_FN(jstring, autoEnhanceJson)(JNIEnv* env, jobject, jlong image, jint flags) {
  return guarded(env, [&] {
    AutoOptions opt;
    opt.tone = (flags & 1) != 0; opt.whiteBalance = (flags & 2) != 0; opt.color = (flags & 4) != 0; opt.dehaze = (flags & 8) != 0;
    return jstr(env, must(suggestAutoEnhance(pixelsOf(asset(image)), opt)).toJson().dump());
  });
}

// floatArrayOf(found 0|1, straightenAngleDegrees, confidence).
JNI_FN(jfloatArray, detectHorizon)(JNIEnv* env, jobject, jlong image) {
  return guarded(env, [&] {
    const HorizonResult r = must(detectHorizon(pixelsOf(asset(image))));
    const jfloat v[3] = {r.found ? 1.0f : 0.0f, r.angleDegrees, r.confidence};
    jfloatArray out = env->NewFloatArray(3);
    if (!out) throw JavaPending{};
    env->SetFloatArrayRegion(out, 0, 3, v);
    return out;
  });
}
