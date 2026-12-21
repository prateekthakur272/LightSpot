/* Stable C boundary of the engine. The Android JNI layer (native-bridge) wraps
 * this; it is coarse-grained and handle based. No pixel arrays cross it except
 * explicit copy-in (ls_image_from_rgba8) and copy-out (ls_image_copy_rgba8).
 *
 * Ownership: every ls_* object returned must be released with its matching
 * *_release/_destroy function. Releasing NULL is a no-op. Errors: functions
 * return LS_OK (0) or an error code; ls_last_error() gives a message for the
 * calling thread's most recent failure.
 */
#ifndef LIGHTSPOT_ENGINE_H
#define LIGHTSPOT_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  LS_OK = 0,
  LS_ERR_INVALID_ARGUMENT = 1,
  LS_ERR_UNSUPPORTED_FORMAT = 2,
  LS_ERR_DECODE_FAILED = 3,
  LS_ERR_ENCODE_FAILED = 4,
  LS_ERR_IO = 5,
  LS_ERR_OUT_OF_MEMORY = 6,
  LS_ERR_CANCELLED = 7,
  LS_ERR_NOT_FOUND = 8,
  LS_ERR_PARSE = 9,
  LS_ERR_INTERNAL = 10
} ls_status;

typedef struct ls_engine ls_engine;
typedef struct ls_image ls_image;
typedef struct ls_cancel ls_cancel;

typedef enum { LS_FORMAT_PNG = 1, LS_FORMAT_JPEG = 2, LS_FORMAT_PPM = 3 } ls_format;

const char* ls_last_error(void);
uint32_t ls_abi_version(void);

/* Engine owns the render cache. cache_bytes == 0 selects the default (256 MiB). */
ls_engine* ls_engine_create(size_t cache_bytes);
void ls_engine_destroy(ls_engine* engine);
void ls_engine_clear_cache(ls_engine* engine);

/* Cancellation tokens: pass to ls_render, trigger from any thread. */
ls_cancel* ls_cancel_create(void);
void ls_cancel_trigger(ls_cancel* token);
void ls_cancel_release(ls_cancel* token);

/* Images */
ls_status ls_image_from_rgba8(const uint8_t* pixels, int width, int height, int stride_bytes,
                              ls_image** out);
/* Decodes PNG/JPEG/PPM (as compiled in); applies EXIF orientation lazily at render time. */
ls_status ls_image_decode(const uint8_t* data, size_t size, ls_image** out);
/* RAW files (needs a build with LIGHTSPOT_WITH_RAW). The returned handle is a *source*: it
 * has a size (the sensor's active area, before orientation) and metadata, but no pixels
 * until it is rendered or exported - ls_image_copy_rgba8/_encode/_histogram on it fail
 * with LS_ERR_INVALID_ARGUMENT. Development settings (white balance, exposure, ...) are the
 * "raw-develop" operation of the edit document. */
ls_status ls_raw_open_buffer(const uint8_t* data, size_t size, ls_image** out);
ls_status ls_raw_open_file(const char* path, ls_image** out);
/* JSON description: {"raw":bool,"width","height"} plus, for RAW, camera make/model/lens, ISO,
 * exposure data, "cfa", black/white level, "asShotTemperature"/"asShotTint" (initial slider
 * values), "warnings"... Free with ls_buffer_free (NUL terminated). */
ls_status ls_image_info_json(const ls_image* image, char** out_json);

int ls_image_width(const ls_image* image);
int ls_image_height(const ls_image* image);
/* Copies sRGB RGBA8 into dst (height * stride_bytes bytes). */
ls_status ls_image_copy_rgba8(const ls_image* image, uint8_t* dst, int stride_bytes);
/* Encodes to a newly allocated buffer; free with ls_buffer_free. */
ls_status ls_image_encode(const ls_image* image, ls_format format, int quality, uint8_t** out_data,
                          size_t* out_size);
void ls_buffer_free(uint8_t* data);
void ls_image_release(ls_image* image);

/* Rendering. edit_json is an EditDocument (see docs). max_dimension 0 = full
 * resolution, otherwise the longest edge of the preview. cancel may be NULL.
 * Unsupported operations are skipped; the warnings are returned as a
 * '\n'-separated string (free with ls_buffer_free) if out_warnings != NULL. */
ls_status ls_render(ls_engine* engine, const ls_image* source, const char* edit_json,
                    int max_dimension, int use_cache, ls_cancel* cancel, ls_image** out,
                    char** out_warnings);

/* Tiled full-resolution export straight to a file, in bounded memory.
 * The result is written to "<path>.part" and renamed into place on success, so an
 * existing file at `path` survives a failed or cancelled export.
 * memory_budget_bytes: working-set limit per tile (0 = 256 MiB). The export
 * only exceeds it when the edit's blur radii make that impossible; it never
 * fails for that reason. progress may be NULL; it is called from the exporting
 * thread with a value in 0..1. out_width/out_height may be NULL.
 * Output is sRGB; PNG, JPEG (quality 1..100) and PPM are supported as compiled in. */
typedef void (*ls_progress_fn)(float fraction, void* user);
ls_status ls_export_file(ls_engine* engine, const ls_image* source, const char* edit_json,
                         const char* path, ls_format format, int quality,
                         size_t memory_budget_bytes, ls_cancel* cancel,
                         ls_progress_fn progress, void* progress_user,
                         int* out_width, int* out_height);

/* Histogram of an image: 4 channels (R,G,B,luma) x 256 bins, written to out[1024]. */
ls_status ls_image_histogram(const ls_image* image, uint32_t* out);

#ifdef __cplusplus
}
#endif
#endif
