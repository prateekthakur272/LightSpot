package io.github.prateekthakur272.lightspot.data

import android.content.Context
import androidx.compose.runtime.Immutable
import io.github.prateekthakur272.engine.GpuMode
import io.github.prateekthakur272.engine.ImageFormat
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

@Immutable
data class AppSettings(
    val gpuMode: GpuMode = GpuMode.AUTO,
    val interactivePreviewPx: Int = 640,
    val cacheBudgetMb: Int = 256,
    val showHistogramByDefault: Boolean = false,
    val defaultExportFormat: ImageFormat = ImageFormat.JPEG,
    val defaultJpegQuality: Int = 92,
    val defaultExportMaxDimension: Int = 0, // 0 = full resolution
    val defaultDisplayP3: Boolean = false,
    val defaultKeepMetadata: Boolean = true,
    val defaultStripLocation: Boolean = false,
) {
    val cacheBudgetBytes: Long get() = cacheBudgetMb.toLong() * 1024L * 1024L
}

class SettingsStore(context: Context) {
    private val prefs = context.getSharedPreferences("lightspot_settings", Context.MODE_PRIVATE)

    private val _settings = MutableStateFlow(load())
    val settings: StateFlow<AppSettings> = _settings.asStateFlow()

    private fun load(): AppSettings {
        val gpu = when (prefs.getString("gpu_mode", GpuMode.AUTO.name)) {
            GpuMode.OFF.name -> GpuMode.OFF
            GpuMode.ALWAYS.name -> GpuMode.ALWAYS
            else -> GpuMode.AUTO
        }
        val fmt = when (prefs.getString("export_format", ImageFormat.JPEG.name)) {
            ImageFormat.PNG.name -> ImageFormat.PNG
            else -> ImageFormat.JPEG
        }
        return AppSettings(
            gpuMode = gpu,
            interactivePreviewPx = prefs.getInt("interactive_preview_px", 640).coerceIn(512, 1024),
            cacheBudgetMb = prefs.getInt("cache_budget_mb", 256).coerceIn(64, 1024),
            showHistogramByDefault = prefs.getBoolean("show_histogram_default", false),
            defaultExportFormat = fmt,
            defaultJpegQuality = prefs.getInt("export_quality", 92).coerceIn(50, 100),
            defaultExportMaxDimension = prefs.getInt("export_max_dim", 0),
            defaultDisplayP3 = prefs.getBoolean("export_display_p3", false),
            defaultKeepMetadata = prefs.getBoolean("export_keep_metadata", true),
            defaultStripLocation = prefs.getBoolean("export_strip_location", false),
        )
    }

    fun update(transform: (AppSettings) -> AppSettings) {
        val next = transform(_settings.value)
        _settings.value = next
        prefs.edit()
            .putString("gpu_mode", next.gpuMode.name)
            .putInt("interactive_preview_px", next.interactivePreviewPx)
            .putInt("cache_budget_mb", next.cacheBudgetMb)
            .putBoolean("show_histogram_default", next.showHistogramByDefault)
            .putString("export_format", next.defaultExportFormat.name)
            .putInt("export_quality", next.defaultJpegQuality)
            .putInt("export_max_dim", next.defaultExportMaxDimension)
            .putBoolean("export_display_p3", next.defaultDisplayP3)
            .putBoolean("export_keep_metadata", next.defaultKeepMetadata)
            .putBoolean("export_strip_location", next.defaultStripLocation)
            .apply()
    }
}
