package io.github.prateekthakur272.lightspot.engine

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.ImageDecoder
import android.net.Uri
import android.os.Build
import android.provider.OpenableColumns
import io.github.prateekthakur272.engine.LightSpotImage
import java.io.File
import java.nio.ByteBuffer

object ImageSourceLoader {
    private val rawExtensions = setOf(
        "dng", "cr2", "cr3", "crw", "nef", "nrw", "arw", "srf", "sr2",
        "rw2", "orf", "raf", "pef", "srw", "x3f", "erf", "mos", "kdc", "dcr",
    )

    data class LoadedSource(
        val image: LightSpotImage,
        val displayName: String,
        val isRaw: Boolean,
        val cachedBytes: ByteArray?,
    )

    fun isLikelyRaw(displayName: String, mimeType: String?): Boolean {
        val ext = displayName.substringAfterLast('.', "").lowercase()
        if (ext in rawExtensions) return true
        if (mimeType != null && (mimeType.contains("dng", true) || mimeType.contains("raw", true))) return true
        return false
    }

    fun queryDisplayName(context: Context, uri: Uri): String {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                val name = c.getString(0)
                if (!name.isNullOrBlank()) return name
            }
        }
        return uri.lastPathSegment?.substringAfterLast('/')?.ifBlank { "photo.jpg" } ?: "photo.jpg"
    }

    fun openFromUri(context: Context, uri: Uri): LoadedSource {
        val name = queryDisplayName(context, uri)
        val mime = context.contentResolver.getType(uri)
        val bytes = context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
            ?: error("Could not read selected file")
        val raw = isLikelyRaw(name, mime)
        val img = decodeBytes(context, bytes, raw)
        return LoadedSource(image = img, displayName = name, isRaw = raw, cachedBytes = bytes)
    }

    fun openFromFile(context: Context, file: File, isRaw: Boolean): LoadedSource {
        val image = if (isRaw) {
            LightSpotImage.openRaw(file.absolutePath)
        } else {
            val bytes = file.readBytes()
            decodeBytes(context, bytes, false)
        }
        return LoadedSource(
            image = image,
            displayName = file.name,
            isRaw = isRaw,
            cachedBytes = null,
        )
    }

    private fun decodeBytes(context: Context, bytes: ByteArray, isRaw: Boolean): LightSpotImage {
        if (isRaw) return LightSpotImage.openRaw(bytes)

        // First try native engine decoder (preserves EXIF, ICC, XMP, IPTC, 16-bit PNG, full JPEG).
        val nativeResult = runCatching { LightSpotImage.decode(bytes) }
        if (nativeResult.isSuccess) return nativeResult.getOrThrow()

        // Fallback to Android decoder for WebP, HEIC, GIF, BMP, etc.
        val bitmap = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            val src = ImageDecoder.createSource(ByteBuffer.wrap(bytes))
            ImageDecoder.decodeBitmap(src) { decoder, _, _ ->
                decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
                decoder.isMutableRequired = false
            }
        } else {
            BitmapFactory.decodeByteArray(bytes, 0, bytes.size)
                ?: error("Unsupported image format")
        }
        val argb = if (bitmap.config == Bitmap.Config.ARGB_8888) bitmap else bitmap.copy(Bitmap.Config.ARGB_8888, false)
        val buffer = ByteBuffer.allocateDirect(argb.byteCount)
        argb.copyPixelsToBuffer(buffer)
        val rgba = ByteArray(argb.byteCount)
        buffer.rewind()
        buffer.get(rgba)
        val out = LightSpotImage.fromRgba8(rgba, argb.width, argb.height, argb.rowBytes)
        if (argb !== bitmap) argb.recycle()
        bitmap.recycle()
        return out
    }
}
