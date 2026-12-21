package io.github.prateekthakur272.engine

import android.graphics.Bitmap
import java.io.Closeable
import java.util.concurrent.atomic.AtomicLong

enum class ImageFormat(internal val code: Int) { PNG(1), JPEG(2), PPM(3) }

/** Result of [LightSpotEngine.render]: the image plus any "operation skipped" warnings. */
class RenderResult(val image: LightSpotImage, val warnings: List<String>)

private val native = NativeLib()

/** Owns a native handle; [close] is idempotent and thread-safe. */
private abstract class Handle(initial: Long) : Closeable {
    private val ref = AtomicLong(initial)
    val handle: Long
        get() = ref.get().also { check(it != 0L) { "${javaClass.simpleName} is closed" } }

    protected abstract fun release(h: Long)
    override fun close() {
        val h = ref.getAndSet(0)
        if (h != 0L) release(h)
    }
}

/** Cancellation token: pass to render/export, call [cancel] from any thread. */
class CancelToken : Closeable {
    private val h = object : Handle(native.cancelCreate()) {
        override fun release(h: Long) = native.cancelRelease(h)
    }
    internal val handle: Long get() = h.handle
    fun cancel() = native.cancelTrigger(h.handle)
    override fun close() = h.close()
}

/** A decoded image, or (for RAW) a source that only renders/exports. */
class LightSpotImage internal constructor(handle: Long) : Closeable {
    private val h = object : Handle(handle) {
        override fun release(h: Long) = native.imageRelease(h)
    }
    internal val handle: Long get() = h.handle

    val width: Int get() = native.imageWidth(handle)
    val height: Int get() = native.imageHeight(handle)

    /** JSON description (size, and camera/exposure metadata for RAW). */
    fun infoJson(): String = native.imageInfoJson(handle)

    /** R,G,B,luma x 256 bins (index = channel * 256 + bin). */
    fun histogram(): LongArray = native.imageHistogram(handle)

    fun encode(format: ImageFormat, quality: Int = 90): ByteArray =
        native.imageEncode(handle, format.code, quality)

    /** RGBA8 bytes, tightly packed (stride = width * 4). */
    fun toRgba8(): ByteArray = ByteArray(width * height * 4).also {
        native.imageCopyRgba8(handle, it, width * 4)
    }

    /** Copies into an ARGB_8888 bitmap at least as large as the image. */
    fun copyTo(bitmap: Bitmap) = native.imageCopyToBitmap(handle, bitmap)

    fun toBitmap(): Bitmap =
        Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).also { copyTo(it) }

    override fun close() = h.close()

    companion object {
        fun fromRgba8(pixels: ByteArray, width: Int, height: Int, strideBytes: Int = width * 4) =
            LightSpotImage(native.imageFromRgba8(pixels, width, height, strideBytes))

        /** Decodes PNG/JPEG/PPM, as compiled in (see [LightSpotEngine.buildInfo]). */
        fun decode(data: ByteArray) = LightSpotImage(native.imageDecode(data))
        fun openRaw(data: ByteArray) = LightSpotImage(native.rawOpenBuffer(data))
        fun openRaw(path: String) = LightSpotImage(native.rawOpenFile(path))
    }
}

/** Editing engine; owns the render cache. [cacheBytes] = 0 selects the default (256 MiB). */
class LightSpotEngine(cacheBytes: Long = 0) : Closeable {
    private val h = object : Handle(native.engineCreate(cacheBytes)) {
        override fun release(h: Long) = native.engineDestroy(h)
    }

    fun clearCache() = native.engineClearCache(h.handle)

    /** [maxDimension] 0 = full resolution, otherwise the longest edge of the preview. */
    fun render(
        source: LightSpotImage, editJson: String, maxDimension: Int = 0,
        useCache: Boolean = true, cancel: CancelToken? = null,
    ): RenderResult {
        val warnings = arrayOfNulls<String>(1)
        val img = native.render(
            h.handle, source.handle, editJson, maxDimension, useCache,
            cancel?.handle ?: 0L, warnings,
        )
        return RenderResult(
            LightSpotImage(img),
            warnings[0]?.split('\n')?.filter { it.isNotEmpty() } ?: emptyList(),
        )
    }

    /** Tiled full-resolution export to [path] in bounded memory. Returns (width, height). */
    fun export(
        source: LightSpotImage, editJson: String, path: String, format: ImageFormat,
        quality: Int = 90, memoryBudgetBytes: Long = 0, cancel: CancelToken? = null,
        progress: ProgressListener? = null,
    ): Pair<Int, Int> {
        val d = native.exportFile(
            h.handle, source.handle, editJson, path, format.code, quality,
            memoryBudgetBytes, cancel?.handle ?: 0L, progress,
        )
        return d[0] to d[1]
    }

    override fun close() = h.close()

    companion object {
        val buildInfo: String get() = native.buildInfo()
    }
}

/** Operation catalogue and presets ("Looks"); JSON in, JSON out. */
object LightSpotCatalog {
    /** `[{"name":..., "operations":[{"type":..., "parameters":{...}}]}]` */
    fun looksJson(): String = native.looksJson()

    /** Every operation: `[{"type","version","tileable","imageSpecific","defaults":{...}}]`. */
    fun operationsJson(): String = native.operationsJson()

    /** Merges one preset (an element of [looksJson]) into an edit document at [amount] 0..1. */
    fun applyPreset(editJson: String, presetJson: String, amount: Float = 1f): String =
        native.applyPreset(editJson, presetJson, amount)
}
