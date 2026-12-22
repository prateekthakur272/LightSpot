package io.github.prateekthakur272.engine

import android.graphics.Bitmap

/** Called by [NativeLib.exportFile] on the exporting thread with a value in 0..1. */
fun interface ProgressListener {
    fun onProgress(fraction: Float)
}

/**
 * Raw JNI surface of the native engine (see `cpp/engine.cpp`). Objects are opaque `Long` handles;
 * every handle returned must be released with its matching `*Release`/`*Destroy` function, and
 * releasing 0 is a no-op. Native failures throw [LightSpotException].
 *
 * Prefer the safe wrappers [LightSpotEngine], [LightSpotImage] and [CancelToken].
 */
class NativeLib {
    /** JSON: `{"raw":true,"png":false,"jpeg":false,"opencv":true,"vulkan":true,...}`. */
    external fun buildInfo(): String

    external fun engineCreate(cacheBytes: Long): Long
    external fun engineDestroy(engine: Long)
    external fun engineClearCache(engine: Long)

    external fun cancelCreate(): Long
    external fun cancelTrigger(token: Long)
    external fun cancelRelease(token: Long)

    external fun imageFromRgba8(pixels: ByteArray, width: Int, height: Int, strideBytes: Int): Long
    external fun imageDecode(data: ByteArray): Long
    external fun rawOpenBuffer(data: ByteArray): Long
    external fun rawOpenFile(path: String): Long
    external fun imageInfoJson(image: Long): String
    external fun imageWidth(image: Long): Int
    external fun imageHeight(image: Long): Int
    external fun imageCopyRgba8(image: Long, dst: ByteArray, strideBytes: Int)
    external fun imageCopyToBitmap(image: Long, bitmap: Bitmap)
    external fun imageEncode(image: Long, format: Int, quality: Int): ByteArray
    external fun imageHistogram(image: Long): LongArray
    external fun imageRelease(image: Long)

    /** JSON array of the built-in "Looks" presets. */
    external fun looksJson(): String

    /** Merges [presetJson] into [editJson] at strength 0..1 and returns the new edit document. */
    external fun applyPreset(editJson: String, presetJson: String, amount: Float): String

    /** JSON array of every operation type with its default parameters. */
    external fun operationsJson(): String

    /** A Vulkan compute device is present and usable. */
    external fun gpuAvailable(): Boolean
    external fun gpuDeviceName(): String

    /**
     * [warningsOut], if non-null, receives the '\n'-separated warnings in element 0. [statsOut], if it has 3
     * elements, receives (operations executed, served from the cache, run on the GPU).
     */
    external fun render(
        engine: Long, source: Long, editJson: String, maxDimension: Int, useCache: Boolean,
        gpuMode: Int, cancel: Long, warningsOut: Array<String?>?, statsOut: IntArray?,
    ): Long

    /** A conservative "Auto" correction as a preset JSON (flags: bit 0 tone, 1 white balance, 2 colour, 3 dehaze); merge it with [applyPreset]. */
    external fun autoEnhanceJson(image: Long, flags: Int): String

    /** `floatArrayOf(found 0|1, straighten angle in degrees, confidence 0..1)`. */
    external fun detectHorizon(image: Long): FloatArray
    external fun fuseExposures(images: LongArray, flags: Int, contrast: Float, saturation: Float, exposure: Float): Long
    external fun detectBlemishes(image: Long, sensitivity: Float, maxRadius: Float, flags: Int, maxSpots: Int): String

    external fun engineTrimMemory(engine: Long, level: Int)
    external fun engineSetCacheBudget(engine: Long, bytes: Long)
    external fun engineCacheBytes(engine: Long): Long

    external fun migrateDocument(editJson: String): String

    external fun historyCreate(initialJson: String, maxEntries: Int): Long
    external fun historyDestroy(history: Long)
    external fun historyCommit(history: Long, json: String, coalesceKey: String?)
    external fun historyUndo(history: Long): Boolean
    external fun historyRedo(history: Long): Boolean
    external fun historyCanUndo(history: Long): Boolean
    external fun historyCanRedo(history: Long): Boolean
    external fun historySize(history: Long): Int
    external fun historyCurrent(history: Long): String

    /** Registers a .cube LUT; returns the asset id for the `lut` operation. */
    external fun assetPutLut(cubeText: String): String

    /** Registers an image; returns the asset id for the `overlay` operation. */
    external fun assetPutImage(image: Long): String

    external fun assetRemove(id: String): Boolean

    /** Pixels of a window of the finished image at 100% (output coordinates), as an image handle. */
    external fun renderRegion(
        engine: Long, source: Long, editJson: String, x: Int, y: Int, width: Int, height: Int, cancel: Long,
    ): Long

    /** `intArrayOf(width, height)` of the finished full-resolution image. */
    external fun outputSize(engine: Long, source: Long, editJson: String): IntArray

    /** Returns `intArrayOf(width, height)`. */
    external fun exportFile(
        engine: Long, source: Long, editJson: String, path: String, format: Int, quality: Int,
        memoryBudgetBytes: Long, maxDimension: Int, keepMetadata: Boolean, stripLocation: Boolean,
        displayP3: Boolean, cancel: Long, progress: ProgressListener?,
    ): IntArray

    companion object {
        init {
            System.loadLibrary("engine")
        }
    }
}
