package io.github.prateekthakur272.engine

import android.graphics.Bitmap
import java.io.Closeable
import java.util.concurrent.atomic.AtomicLong

/**
 * Whether [LightSpotEngine.render] may use the GPU (Vulkan) for per-pixel operations.
 * [AUTO] uses it only where it beats the CPU after paying for the image transfer, [ALWAYS] for every supported
 * operation (benchmarks, tests).
 */
enum class GpuMode(internal val code: Int) { OFF(0), AUTO(1), ALWAYS(2) }

/** Which corrections [LightSpotImage.autoEnhanceJson] may propose (Lightroom has a button for each). */
enum class AutoAdjust(internal val bit: Int) { TONE(1), WHITE_BALANCE(2), COLOR(4), DEHAZE(8) }

enum class ImageFormat(internal val code: Int) { PNG(1), JPEG(2), PPM(3) }

/** [angleDegrees] is the value for the `straighten` operation; [confidence] is 0..1. */
class HorizonSuggestion(val angleDegrees: Float, val confidence: Float)

/**
 * Result of [LightSpotEngine.render]: the image, any "operation skipped" warnings, and how the work was done:
 * [gpuOperations] of the [executedOperations] ran on the GPU, [cachedOperations] were served from the render cache.
 */
class RenderResult(
    val image: LightSpotImage,
    val warnings: List<String>,
    val executedOperations: Int = 0,
    val cachedOperations: Int = 0,
    val gpuOperations: Int = 0,
)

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

    /**
     * A conservative "Auto" correction as preset JSON; apply it with [LightSpotCatalog.applyPreset]. [adjust] chooses what may
     * be proposed (all by default): pass `setOf(AutoAdjust.WHITE_BALANCE)` for an "auto white balance" button, and so on.
     */
    fun autoEnhanceJson(adjust: Set<AutoAdjust> = AutoAdjust.entries.toSet()): String =
        native.autoEnhanceJson(handle, adjust.fold(0) { acc, a -> acc or a.bit })

    /**
     * Looks for a tilted horizon / vertical structure. Returns the "straighten" angle (degrees, clockwise)
     * that levels the picture, or null when nothing stands out.
     */
    fun detectHorizon(): HorizonSuggestion? =
        native.detectHorizon(handle).let { if (it[0] > 0.5f) HorizonSuggestion(it[1], it[2]) else null }

    /**
     * Finds sensor dust and blemishes: small isolated spots that stand out from their surroundings. Returns the `spots` array of a
     * `heal` operation (each spot: x, y, radius as fractions of the picture, plus `strength`), strongest first, or "[]".
     * Use [dark]/[bright] to choose which polarity to look for; [sensitivity] 0..100 trades missed spots for false ones.
     */
    fun detectBlemishesJson(sensitivity: Float = 50f, maxRadius: Float = 0.012f, dark: Boolean = true, bright: Boolean = false, maxSpots: Int = 40): String =
        org.json.JSONObject(native.detectBlemishes(handle, sensitivity, maxRadius, (if (dark) 1 else 0) or (if (bright) 2 else 0), maxSpots))
            .getJSONArray("spots").toString()

    fun toBitmap(): Bitmap =
        Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).also { copyTo(it) }

    override fun close() = h.close()

    companion object {
        /**
         * Exposure fusion: merges a bracket (2 to 9 photos of the same size, any order) into one picture that keeps the detail of
         * the dark and the bright parts. No exposure metadata is needed. With [align] on, small hand-held shifts (up to about
         * 30 px) are corrected first. The weights favour contrast, saturation and well exposed pixels; raise one to emphasise it.
         */
        fun fuseExposures(
            images: List<LightSpotImage>, align: Boolean = true, contrast: Float = 1f, saturation: Float = 1f, exposure: Float = 1f,
        ): LightSpotImage = LightSpotImage(
            native.fuseExposures(LongArray(images.size) { images[it].handle }, if (align) 1 else 0, contrast, saturation, exposure),
        )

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

    /**
     * Call from `onTrimMemory(level)` (`ComponentCallbacks2`): cuts back the render cache according to the pressure, e.g. half of it
     * at `TRIM_MEMORY_RUNNING_LOW` (10), all of it from `TRIM_MEMORY_RUNNING_CRITICAL` (15) and `TRIM_MEMORY_UI_HIDDEN` (20), and
     * also the region-render plane cache from `TRIM_MEMORY_BACKGROUND` (40). Nothing is lost but time: results are recomputed.
     */
    fun trimMemory(androidTrimLevel: Int) =
        native.engineTrimMemory(h.handle, if (androidTrimLevel >= 40) 2 else if (androidTrimLevel >= 15) 1 else 0)

    /** Bytes currently held by the render cache. */
    val cacheBytes: Long get() = native.engineCacheBytes(h.handle)

    /** Changes the render-cache budget (default 256 MiB); shrinking evicts immediately. */
    fun setCacheBudget(bytes: Long) = native.engineSetCacheBudget(h.handle, bytes)

    /**
     * [maxDimension] 0 = full resolution, otherwise the longest edge of the preview. [gpu] lets per-pixel operations
     * (exposure, white balance, tone, color, curves, brightness, vignette, black and white) run on the GPU through
     * Vulkan; results then agree with the CPU to within a few 8-bit levels, and exports never use it. Without a
     * Vulkan device this silently stays on the CPU (see [RenderResult.gpuOperations]).
     */
    fun render(
        source: LightSpotImage, editJson: String, maxDimension: Int = 0,
        useCache: Boolean = true, cancel: CancelToken? = null, gpu: GpuMode = GpuMode.OFF,
    ): RenderResult {
        val warnings = arrayOfNulls<String>(1)
        val stats = IntArray(3)
        val img = native.render(
            h.handle, source.handle, editJson, maxDimension, useCache, gpu.code,
            cancel?.handle ?: 0L, warnings, stats,
        )
        return RenderResult(
            LightSpotImage(img),
            warnings[0]?.split('\n')?.filter { it.isNotEmpty() } ?: emptyList(),
            stats[0], stats[1], stats[2],
        )
    }

    /**
     * Full-resolution pixels of the window ([x], [y], [width] x [height]) of the finished image, for a 100% zoom
     * view. Only the part of the source it depends on is read. The window is clipped to the image.
     */
    fun renderRegion(
        source: LightSpotImage, editJson: String, x: Int, y: Int, width: Int, height: Int,
        cancel: CancelToken? = null,
    ): LightSpotImage = LightSpotImage(
        native.renderRegion(h.handle, source.handle, editJson, x, y, width, height, cancel?.handle ?: 0L),
    )

    /** (width, height) of the finished full-resolution image, i.e. the bounds for [renderRegion]. */
    fun outputSize(source: LightSpotImage, editJson: String): Pair<Int, Int> =
        native.outputSize(h.handle, source.handle, editJson).let { it[0] to it[1] }

    /**
     * Export to [path]. Full resolution is tiled in bounded memory; [maxDimension] > 0 limits the longest
     * output edge (rendered from a downscaled source). A JPEG source's EXIF is carried over (orientation, size
     * and thumbnail corrected) unless [keepMetadata] is false; [stripLocation] also removes the GPS position. [displayP3] writes the wide
     * Display P3 gamut with its ICC profile embedded (JPEG and PNG); the default is sRGB.
     * Returns (width, height).
     */
    fun export(
        source: LightSpotImage, editJson: String, path: String, format: ImageFormat,
        quality: Int = 90, memoryBudgetBytes: Long = 0, maxDimension: Int = 0,
        keepMetadata: Boolean = true, stripLocation: Boolean = false, displayP3: Boolean = false,
        cancel: CancelToken? = null, progress: ProgressListener? = null,
    ): Pair<Int, Int> {
        val d = native.exportFile(
            h.handle, source.handle, editJson, path, format.code, quality,
            memoryBudgetBytes, maxDimension, keepMetadata, stripLocation, displayP3, cancel?.handle ?: 0L, progress,
        )
        return d[0] to d[1]
    }

    override fun close() = h.close()

    companion object {
        val buildInfo: String get() = native.buildInfo()

        /** A Vulkan compute device is usable, so `render(gpu = GpuMode.AUTO)` can run on it. */
        val gpuAvailable: Boolean get() = native.gpuAvailable()
        val gpuDeviceName: String get() = native.gpuDeviceName()
    }
}

/**
 * A built-in look (preset). [brand] groups them ("Kodak", "Fujifilm", "Nikon", ... and "LightSpot" for the general looks),
 * [monochrome] marks black-and-white looks, and [json] is what to hand to [LightSpotCatalog.applyPreset].
 * Camera and film looks are original approximations of a stock's or picture control's character, not the manufacturers' own.
 */
/** One adjustable parameter of an operation. [min]/[max]/[step] are set for numbers, [choices] for fixed lists of strings. */
class ParamInfo(
    val name: String, val label: String, val kind: String, val min: Double?, val max: Double?, val step: Double?,
    val integer: Boolean, val default: Any, val choices: List<String>?,
)

/** One operation of the catalogue, ready to build a UI from. */
class OperationInfo(val type: String, val label: String, val category: String, val version: Int, val imageSpecific: Boolean, val params: List<ParamInfo>)

class MigrationResult(val documentJson: String, val changed: Boolean, val notes: List<String>)

class Look(val name: String, val brand: String, val description: String, val monochrome: Boolean, val json: String)

/** Operation catalogue and presets ("Looks"); JSON in, JSON out. */
object LightSpotCatalog {
    /** Every built-in look, in catalogue order. */
    fun looks(): List<Look> {
        val arr = org.json.JSONArray(looksJson())
        return (0 until arr.length()).map {
            val o = arr.getJSONObject(it)
            Look(o.getString("name"), o.optString("brand", "LightSpot"), o.optString("description", ""), o.optBoolean("monochrome", false), o.toString())
        }
    }

    /** The looks grouped by brand, brands in catalogue order. */
    fun looksByBrand(): Map<String, List<Look>> = looks().groupBy { it.brand }

    /** `[{"name":..., "operations":[{"type":..., "parameters":{...}}]}]` */
    fun looksJson(): String = native.looksJson()

    /** Every operation: `[{"type","version","tileable","imageSpecific","defaults":{...}}]`. */
    fun operationsJson(): String = native.operationsJson()

    /**
     * The operations as typed objects, with everything needed to build the editing UI: label, category and, for each parameter,
     * its range, step, default and (for fixed lists) the allowed choices. Ranges are what the engine really clamps to.
     */
    fun operations(): List<OperationInfo> {
        val arr = org.json.JSONArray(operationsJson())
        return List(arr.length()) { i ->
            val o = arr.getJSONObject(i)
            val ps = o.getJSONArray("params")
            OperationInfo(
                type = o.getString("type"), label = o.getString("label"), category = o.getString("category"),
                version = o.getInt("version"), imageSpecific = o.getBoolean("imageSpecific"),
                params = List(ps.length()) { j ->
                    val p = ps.getJSONObject(j)
                    val choices = p.optJSONArray("choices")
                    ParamInfo(
                        name = p.getString("name"), label = p.getString("label"), kind = p.getString("kind"),
                        min = if (p.has("min")) p.getDouble("min") else null, max = if (p.has("max")) p.getDouble("max") else null,
                        step = if (p.has("step")) p.getDouble("step") else null, integer = p.optBoolean("integer"),
                        default = p.get("default"),
                        choices = choices?.let { c -> List(c.length()) { k -> c.getString(k) } },
                    )
                },
            )
        }
    }

    /**
     * Brings an edit document saved by an older engine up to the current operation versions. Rendering does this on the fly,
     * so old documents always render; call this to rewrite what you store. Returns the new document.
     */
    fun migrate(editJson: String): MigrationResult {
        val o = org.json.JSONObject(native.migrateDocument(editJson))
        val notes = o.getJSONArray("notes")
        return MigrationResult(o.getJSONObject("document").toString(), o.getBoolean("changed"), List(notes.length()) { notes.getString(it) })
    }

    /** Merges one preset (an element of [looksJson]) into an edit document at [amount] 0..1. */
    fun applyPreset(editJson: String, presetJson: String, amount: Float = 1f): String =
        native.applyPreset(editJson, presetJson, amount)
}

/**
 * Binary assets that operations refer to by id: `{"type":"lut","parameters":{"asset":<id>}}` and
 * `{"type":"overlay","parameters":{"asset":<id>}}`. Ids are derived from the content, so registering the same
 * file twice gives the same id. Assets live for the process until [remove]d.
 */
object LightSpotAssets {
    /** Registers the text of a `.cube` 3D LUT. */
    fun putLut(cubeText: String): String = native.assetPutLut(cubeText)

    /** Registers an image (texture, second photo for double exposure, frame with alpha). */
    fun putImage(image: LightSpotImage): String = native.assetPutImage(image.handle)

    fun remove(id: String): Boolean = native.assetRemove(id)
}

/**
 * Undo / redo over edit-document snapshots (parameters only, so each step is a few kilobytes at most). Thread safe.
 *
 * Call [commit] after each user change. During a slider drag pass the same [coalesceKey] (for example the operation id) so the
 * whole drag is one undo step. After [undo] or [redo], render [current].
 */
class EditHistory(initialJson: String, maxEntries: Int = 200) : Closeable {
    private val h = object : Handle(native.historyCreate(initialJson, maxEntries)) {
        override fun release(h: Long) = native.historyDestroy(h)
    }

    /** The edit document at the current point of the history. */
    val current: String @Synchronized get() = native.historyCurrent(h.handle)
    val canUndo: Boolean @Synchronized get() = native.historyCanUndo(h.handle)
    val canRedo: Boolean @Synchronized get() = native.historyCanRedo(h.handle)
    /** Number of states kept (the initial one included). */
    val size: Int @Synchronized get() = native.historySize(h.handle)

    /** Records [json] as the new state and drops the redo branch. */
    @Synchronized fun commit(json: String, coalesceKey: String? = null) = native.historyCommit(h.handle, json, coalesceKey)
    /** Steps back; false when there is nothing to undo. */
    @Synchronized fun undo(): Boolean = native.historyUndo(h.handle)
    @Synchronized fun redo(): Boolean = native.historyRedo(h.handle)

    override fun close() = h.close()
}
