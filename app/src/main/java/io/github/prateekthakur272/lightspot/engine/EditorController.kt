package io.github.prateekthakur272.lightspot.engine

import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import androidx.compose.runtime.Immutable
import io.github.prateekthakur272.engine.AutoAdjust
import io.github.prateekthakur272.engine.CancelToken
import io.github.prateekthakur272.engine.EditHistory
import io.github.prateekthakur272.engine.GpuMode
import io.github.prateekthakur272.engine.ImageFormat
import io.github.prateekthakur272.engine.LightSpotCatalog
import io.github.prateekthakur272.engine.LightSpotEngine
import io.github.prateekthakur272.engine.LightSpotImage
import io.github.prateekthakur272.engine.Look
import io.github.prateekthakur272.engine.OperationInfo
import io.github.prateekthakur272.lightspot.data.AppSettings
import io.github.prateekthakur272.lightspot.data.EditProject
import io.github.prateekthakur272.lightspot.data.ProjectStore
import io.github.prateekthakur272.lightspot.data.SettingsStore
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.Closeable
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicReference

@Immutable
data class ExportSettings(
    val format: ImageFormat = ImageFormat.JPEG,
    val quality: Int = 92,
    val maxDimension: Int = 0, // 0 = full resolution
    val displayP3: Boolean = false,
    val keepMetadata: Boolean = true,
    val stripLocation: Boolean = false,
)

@Immutable
data class EditorUiState(
    val project: EditProject? = null,
    val isLoading: Boolean = false,
    val isRendering: Boolean = false,
    val isExporting: Boolean = false,
    val exportProgress: Float = 0f,
    val exportStatus: String? = null,
    val errorMessage: String? = null,
    val previewBitmap: Bitmap? = null,
    val originalBitmap: Bitmap? = null,
    val histogram: LongArray? = null,
    val showHistogram: Boolean = false,
    val editJson: String = EditDocumentHelper.empty(),
    val canUndo: Boolean = false,
    val canRedo: Boolean = false,
    val warnings: List<String> = emptyList(),
    val lastRenderMs: Long = 0L,
    val usedGpuOps: Int = 0,
    val gpuAvailable: Boolean = false,
    val selectedTab: ToolTab = ToolTab.LIGHT,
    val selectedOpType: String? = null,
    val selectedLookBrand: String = "LightSpot",
    val selectedLook: Look? = null,
    val lookAmount: Float = 1f,
    val baseJsonBeforeLook: String? = null,
    val operationsByTab: Map<ToolTab, List<OperationInfo>> = emptyMap(),
    val looksByBrand: Map<String, List<Look>> = emptyMap(),
    val infoMessage: String? = null,
)

/**
 * Owns the native [LightSpotEngine], active [LightSpotImage] source, and [EditHistory].
 * Renders previews on a dedicated single worker thread with cancellation so dragging sliders stays responsive.
 */
class EditorController(
    private val context: Context,
    private val store: ProjectStore,
    private val settingsStore: SettingsStore,
) : Closeable {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val renderExecutor = Executors.newSingleThreadExecutor()
    private val engine = LightSpotEngine(settingsStore.settings.value.cacheBudgetBytes)

    private var source: LightSpotImage? = null
    private var history: EditHistory? = null
    private val activeCancel = AtomicReference<CancelToken?>(null)
    private data class RenderRequest(val editJson: String, val interactive: Boolean)
    private val pendingRender = AtomicReference<RenderRequest?>(null)
    private val renderWorkerRunning = AtomicBoolean(false)
    private var settleJob: Job? = null
    private var saveJob: Job? = null

    private val _state = MutableStateFlow(EditorUiState())
    val state: StateFlow<EditorUiState> = _state.asStateFlow()

    init {
        val ops = runCatching { LightSpotCatalog.operations() }.getOrDefault(emptyList())
        val grouped = ToolCatalogMapper.groupByTab(ops)
        val looks = runCatching { LightSpotCatalog.looksByBrand() }.getOrDefault(emptyMap())
        val firstBrand = looks.keys.firstOrNull() ?: "LightSpot"
        val gpuOk = runCatching { LightSpotEngine.gpuAvailable }.getOrDefault(false)
        _state.update {
            it.copy(
                operationsByTab = grouped,
                looksByBrand = looks,
                selectedLookBrand = firstBrand,
                selectedOpType = grouped[ToolTab.LIGHT]?.firstOrNull()?.type,
                gpuAvailable = gpuOk,
            )
        }
    }

    fun trimMemory(level: Int) {
        runCatching { engine.trimMemory(level) }
    }

    val cacheBytesUsed: Long get() = runCatching { engine.cacheBytes }.getOrDefault(0L)

    fun applySettings(settings: AppSettings) {
        runCatching { engine.setCacheBudget(settings.cacheBudgetBytes) }
    }

    fun clearCache() {
        runCatching { engine.clearCache() }
    }

    fun openFromUri(uri: Uri) {
        scope.launch {
            _state.update { it.copy(isLoading = true, errorMessage = null, infoMessage = null) }
            try {
                val (loadedProject, loadedSource, originalPreview) = withContext(Dispatchers.IO) {
                    val loaded = ImageSourceLoader.openFromUri(context, uri)
                    val id = store.createProjectId()
                    val savedFile = loaded.cachedBytes?.let { store.copySourceIntoProject(id, loaded.displayName, it) }
                    val emptyDoc = EditDocumentHelper.empty()
                    val rawPreview = renderPreviewInternal(loaded.image, emptyDoc, 1280, GpuMode.OFF)
                    val thumbPath = store.saveThumbnail(id, rawPreview.first)
                    val project = EditProject(
                        id = id,
                        displayName = loaded.displayName,
                        sourceUri = uri.toString(),
                        sourcePath = savedFile?.absolutePath,
                        isRaw = loaded.isRaw,
                        width = loaded.image.width,
                        height = loaded.image.height,
                        editJson = emptyDoc,
                        updatedAtMs = System.currentTimeMillis(),
                        thumbnailPath = thumbPath,
                    )
                    store.saveProject(project)
                    Triple(project, loaded.image, rawPreview)
                }
                attachSession(loadedProject, loadedSource, originalPreview.first, originalPreview.second)
            } catch (t: Throwable) {
                _state.update {
                    it.copy(isLoading = false, errorMessage = t.message ?: "Failed to open photo")
                }
            }
        }
    }

    fun openProject(project: EditProject) {
        scope.launch {
            _state.update { it.copy(isLoading = true, errorMessage = null, infoMessage = null) }
            try {
                val (migrated, loadedSource, origRes, currentRes) = withContext(Dispatchers.IO) {
                    val src = if (project.sourcePath != null && File(project.sourcePath).exists()) {
                        ImageSourceLoader.openFromFile(context, File(project.sourcePath), project.isRaw).image
                    } else {
                        ImageSourceLoader.openFromUri(context, Uri.parse(project.sourceUri)).image
                    }
                    val migratedJson = runCatching {
                        LightSpotCatalog.migrate(project.editJson).documentJson
                    }.getOrDefault(project.editJson)
                    val updatedProject = project.copy(editJson = migratedJson)
                    val orig = renderPreviewInternal(src, EditDocumentHelper.empty(), 1280, GpuMode.OFF)
                    val cur = if (migratedJson == EditDocumentHelper.empty()) orig
                    else renderPreviewInternal(src, migratedJson, 1280, GpuMode.AUTO)
                    Quad(updatedProject, src, orig, cur)
                }
                attachSession(migrated, loadedSource, origRes.first, origRes.second, curBitmap = currentRes.first, curHist = currentRes.second)
            } catch (t: Throwable) {
                _state.update {
                    it.copy(isLoading = false, errorMessage = t.message ?: "Failed to load project")
                }
            }
        }
    }

    private fun attachSession(
        project: EditProject,
        newSource: LightSpotImage,
        originalBitmap: Bitmap,
        originalHistogram: LongArray,
        curBitmap: Bitmap = originalBitmap,
        curHist: LongArray = originalHistogram,
    ) {
        cancelActiveRender()
        source?.close()
        history?.close()
        source = newSource
        history = EditHistory(project.editJson)
        val defaultTab = if (project.isRaw) ToolTab.RAW else ToolTab.LIGHT
        val ops = _state.value.operationsByTab[defaultTab].orEmpty()
        _state.update {
            it.copy(
                project = project,
                isLoading = false,
                previewBitmap = curBitmap,
                originalBitmap = originalBitmap,
                histogram = curHist,
                editJson = project.editJson,
                showHistogram = settingsStore.settings.value.showHistogramByDefault,
                canUndo = false,
                canRedo = false,
                warnings = emptyList(),
                selectedTab = defaultTab,
                selectedOpType = ops.firstOrNull()?.type,
                selectedLook = null,
                baseJsonBeforeLook = null,
                lookAmount = 1f,
            )
        }
    }

    fun selectTab(tab: ToolTab) {
        val ops = _state.value.operationsByTab[tab].orEmpty()
        _state.update {
            it.copy(
                selectedTab = tab,
                selectedOpType = ops.firstOrNull()?.type ?: it.selectedOpType,
            )
        }
    }

    fun selectOp(opType: String) {
        _state.update { it.copy(selectedOpType = opType) }
    }

    fun selectLookBrand(brand: String) {
        _state.update { it.copy(selectedLookBrand = brand) }
    }

    fun toggleHistogram() {
        _state.update { it.copy(showHistogram = !it.showHistogram) }
    }

    fun clearMessage() {
        _state.update { it.copy(errorMessage = null, infoMessage = null, exportStatus = null) }
    }

    fun updateParam(
        op: OperationInfo,
        paramName: String,
        value: Any,
        coalesceKey: String? = op.type,
        interactive: Boolean = false,
    ) {
        val curJson = _state.value.editJson
        val defaults = JSONObject().apply {
            for (p in op.params) put(p.name, p.default)
        }
        val (nextJson, opId) = EditDocumentHelper.upsertOperationParam(
            editJson = curJson,
            type = op.type,
            version = op.version,
            paramName = paramName,
            value = value,
            defaults = defaults,
        )
        applyEdit(nextJson, coalesceKey = coalesceKey ?: opId, clearLookDraft = true, interactive = interactive)
    }

    fun finishInteractiveEdit() {
        val src = source ?: return
        settleJob?.cancel()
        scheduleRender(_state.value.editJson, interactive = false)
        schedulePersist(_state.value.editJson)
    }

    fun resetOp(opType: String) {
        val next = EditDocumentHelper.resetOperation(_state.value.editJson, opType)
        applyEdit(next, coalesceKey = null, clearLookDraft = true)
    }

    fun toggleNode(nodeId: String) {
        val next = EditDocumentHelper.toggleNode(_state.value.editJson, nodeId)
        applyEdit(next, coalesceKey = null, clearLookDraft = true)
    }

    fun removeNode(nodeId: String) {
        val next = EditDocumentHelper.removeNode(_state.value.editJson, nodeId)
        applyEdit(next, coalesceKey = null, clearLookDraft = true)
    }

    fun moveNode(from: Int, to: Int) {
        val next = EditDocumentHelper.moveNode(_state.value.editJson, from, to)
        applyEdit(next, coalesceKey = null, clearLookDraft = true)
    }

    fun resetAllEdits() {
        applyEdit(EditDocumentHelper.empty(), coalesceKey = null, clearLookDraft = true)
    }

    fun restoreEditJson(json: String) {
        if (json == _state.value.editJson) return
        applyEdit(json, coalesceKey = null, clearLookDraft = true)
    }

    fun applyLook(look: Look, amount: Float = 1f, interactive: Boolean = false) {
        val base = if (_state.value.selectedLook?.name == look.name && _state.value.baseJsonBeforeLook != null) {
            _state.value.baseJsonBeforeLook!!
        } else {
            _state.value.editJson
        }
        val merged = runCatching { LightSpotCatalog.applyPreset(base, look.json, amount) }
            .getOrElse {
                _state.update { s -> s.copy(errorMessage = "Could not apply look: ${it.message}") }
                return
            }
        _state.update {
            it.copy(
                selectedLook = look,
                lookAmount = amount,
                baseJsonBeforeLook = base,
            )
        }
        applyEdit(merged, coalesceKey = "look-${look.name}", clearLookDraft = false, interactive = interactive)
    }

    fun updateLookAmount(amount: Float, interactive: Boolean = true) {
        val look = _state.value.selectedLook ?: return
        applyLook(look, amount, interactive = interactive)
    }

    fun applyAutoEnhance(adjust: Set<AutoAdjust>) {
        val src = source ?: return
        scope.launch {
            try {
                val baseJson = _state.value.editJson
                val nextJson = withContext(Dispatchers.IO) {
                    val presetJson = src.autoEnhanceJson(adjust)
                    LightSpotCatalog.applyPreset(baseJson, presetJson, 1f)
                }
                applyEdit(nextJson, coalesceKey = null, clearLookDraft = true)
                _state.update { it.copy(infoMessage = "Auto adjustment applied") }
            } catch (t: Throwable) {
                _state.update { it.copy(errorMessage = t.message ?: "Auto enhance failed") }
            }
        }
    }

    fun applyAutoHorizon() {
        val src = source ?: return
        scope.launch {
            try {
                val suggestion = withContext(Dispatchers.IO) { src.detectHorizon() }
                if (suggestion == null) {
                    _state.update { it.copy(infoMessage = "No clear horizon line detected") }
                    return@launch
                }
                val op = _state.value.operationsByTab[ToolTab.CROP]?.firstOrNull { it.type == "straighten" }
                    ?: return@launch
                updateParam(op, "angle", suggestion.angleDegrees.toDouble(), coalesceKey = null)
                _state.update {
                    it.copy(infoMessage = String.format("Straightened %.1f°", suggestion.angleDegrees))
                }
            } catch (t: Throwable) {
                _state.update { it.copy(errorMessage = t.message ?: "Horizon detection failed") }
            }
        }
    }

    fun undo() {
        val h = history ?: return
        if (h.undo()) {
            val json = h.current
            _state.update {
                it.copy(
                    editJson = json,
                    canUndo = h.canUndo,
                    canRedo = h.canRedo,
                    selectedLook = null,
                    baseJsonBeforeLook = null,
                )
            }
            scheduleRender(json)
            schedulePersist(json)
        }
    }

    fun redo() {
        val h = history ?: return
        if (h.redo()) {
            val json = h.current
            _state.update {
                it.copy(
                    editJson = json,
                    canUndo = h.canUndo,
                    canRedo = h.canRedo,
                    selectedLook = null,
                    baseJsonBeforeLook = null,
                )
            }
            scheduleRender(json)
            schedulePersist(json)
        }
    }

    private fun applyEdit(
        nextJson: String,
        coalesceKey: String?,
        clearLookDraft: Boolean,
        interactive: Boolean = false,
    ) {
        val h = history ?: return
        h.commit(nextJson, coalesceKey)
        _state.update {
            it.copy(
                editJson = nextJson,
                canUndo = h.canUndo,
                canRedo = h.canRedo,
                selectedLook = if (clearLookDraft) null else it.selectedLook,
                baseJsonBeforeLook = if (clearLookDraft) null else it.baseJsonBeforeLook,
            )
        }
        scheduleRender(nextJson, interactive = interactive)
        if (interactive) {
            settleJob?.cancel()
            settleJob = scope.launch {
                delay(180)
                scheduleRender(_state.value.editJson, interactive = false)
                schedulePersist(_state.value.editJson)
            }
        } else {
            settleJob?.cancel()
            schedulePersist(nextJson)
        }
    }

    private fun cancelActiveRender() {
        activeCancel.getAndSet(null)?.cancel()
    }

    private fun scheduleRender(editJson: String, interactive: Boolean = false) {
        if (source == null) return
        // Always keep only the latest request queued (no backlog), but do NOT cancel an in-flight
        // frame while dragging — cancelling every 16ms prevents any frame from ever finishing.
        pendingRender.set(RenderRequest(editJson = editJson, interactive = interactive))
        _state.update { it.copy(isRendering = true) }

        if (!renderWorkerRunning.compareAndSet(false, true)) return

        renderExecutor.execute {
            try {
                while (true) {
                    val req = pendingRender.getAndSet(null) ?: break
                    val src = source ?: break
                    val token = CancelToken()
                    activeCancel.set(token)
                    try {
                        val curSettings = settingsStore.settings.value
                        val maxDim = if (req.interactive) curSettings.interactivePreviewPx else 1280
                        val start = System.currentTimeMillis()
                        val res = engine.render(
                            source = src,
                            editJson = req.editJson,
                            maxDimension = maxDim,
                            useCache = true,
                            cancel = token,
                            gpu = curSettings.gpuMode,
                        )
                        val elapsed = System.currentTimeMillis() - start
                        // Always display every completed frame so the preview visibly updates live during drags.
                        val bmp = res.image.toBitmap()
                        val hist = if (!req.interactive || _state.value.showHistogram) {
                            res.image.histogram()
                        } else {
                            null
                        }
                        res.image.close()
                        if (activeCancel.compareAndSet(token, null)) {
                            scope.launch {
                                _state.update {
                                    it.copy(
                                        previewBitmap = bmp,
                                        histogram = hist ?: it.histogram,
                                        isRendering = pendingRender.get() != null,
                                        warnings = res.warnings,
                                        lastRenderMs = elapsed,
                                        usedGpuOps = res.gpuOperations,
                                    )
                                }
                            }
                        } else {
                            bmp.recycle()
                        }
                    } catch (_: Throwable) {
                        activeCancel.compareAndSet(token, null)
                    } finally {
                        token.close()
                    }
                }
            } finally {
                renderWorkerRunning.set(false)
                if (pendingRender.get() == null) {
                    scope.launch {
                        _state.update { it.copy(isRendering = false) }
                    }
                } else {
                    // Race safeguard: a new request arrived right as we exited the loop.
                    val next = pendingRender.getAndSet(null)
                    if (next != null) {
                        scheduleRender(next.editJson, next.interactive)
                    }
                }
            }
        }
    }

    private fun renderPreviewInternal(
        src: LightSpotImage,
        editJson: String,
        maxDimension: Int,
        gpuMode: GpuMode,
    ): Pair<Bitmap, LongArray> {
        val res = engine.render(
            source = src,
            editJson = editJson,
            maxDimension = maxDimension,
            useCache = true,
            gpu = gpuMode,
        )
        val bmp = res.image.toBitmap()
        val hist = res.image.histogram()
        res.image.close()
        return bmp to hist
    }

    private fun schedulePersist(editJson: String) {
        val proj = _state.value.project ?: return
        saveJob?.cancel()
        saveJob = scope.launch(Dispatchers.IO) {
            delay(450)
            val bmp = _state.value.previewBitmap
            val thumb = if (bmp != null && !bmp.isRecycled) {
                runCatching { store.saveThumbnail(proj.id, bmp) }.getOrNull()
            } else proj.thumbnailPath
            val updated = proj.copy(
                editJson = editJson,
                updatedAtMs = System.currentTimeMillis(),
                thumbnailPath = thumb,
            )
            store.saveProject(updated)
            _state.update { it.copy(project = updated) }
        }
    }

    fun exportPhoto(settings: ExportSettings) {
        val src = source ?: return
        val proj = _state.value.project ?: return
        val editJson = _state.value.editJson
        scope.launch {
            _state.update { it.copy(isExporting = true, exportProgress = 0f, exportStatus = "Rendering…", errorMessage = null) }
            try {
                val ext = if (settings.format == ImageFormat.PNG) "png" else "jpg"
                val mime = if (settings.format == ImageFormat.PNG) "image/png" else "image/jpeg"
                val baseName = proj.displayName.substringBeforeLast('.').ifBlank { "LightSpot" }
                val outName = "${baseName}_edit_${System.currentTimeMillis()}.$ext"

                val (w, h) = withContext(Dispatchers.IO) {
                    val tmpFile = File(context.cacheDir, outName)
                    if (tmpFile.exists()) tmpFile.delete()
                    val dims = engine.export(
                        source = src,
                        editJson = editJson,
                        path = tmpFile.absolutePath,
                        format = settings.format,
                        quality = settings.quality,
                        maxDimension = settings.maxDimension,
                        keepMetadata = settings.keepMetadata,
                        stripLocation = settings.stripLocation,
                        displayP3 = settings.displayP3,
                        progress = { p ->
                            scope.launch {
                                _state.update { it.copy(exportProgress = p.coerceIn(0f, 1f)) }
                            }
                            true
                        },
                    )
                    // Save into MediaStore Pictures/LightSpot
                    val resolver = context.contentResolver
                    val values = ContentValues().apply {
                        put(MediaStore.Images.Media.DISPLAY_NAME, outName)
                        put(MediaStore.Images.Media.MIME_TYPE, mime)
                        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                            put(MediaStore.Images.Media.RELATIVE_PATH, "${Environment.DIRECTORY_PICTURES}/LightSpot")
                            put(MediaStore.Images.Media.IS_PENDING, 1)
                        }
                    }
                    val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)
                        ?: error("Could not create MediaStore entry")
                    resolver.openOutputStream(uri)?.use { out ->
                        tmpFile.inputStream().use { inp -> inp.copyTo(out) }
                    } ?: error("Could not write exported file")
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                        values.clear()
                        values.put(MediaStore.Images.Media.IS_PENDING, 0)
                        resolver.update(uri, values, null, null)
                    }
                    tmpFile.delete()
                    dims
                }
                _state.update {
                    it.copy(
                        isExporting = false,
                        exportProgress = 1f,
                        exportStatus = "Saved ${w}×${h} to Pictures/LightSpot",
                    )
                }
            } catch (t: Throwable) {
                _state.update {
                    it.copy(
                        isExporting = false,
                        exportStatus = null,
                        errorMessage = t.message ?: "Export failed",
                    )
                }
            }
        }
    }

    fun clearExportStatus() {
        _state.update { it.copy(exportStatus = null) }
    }

    fun closeSession() {
        val proj = _state.value.project
        val bmp = _state.value.previewBitmap
        val json = _state.value.editJson
        if (proj != null) {
            runCatching {
                val thumb = if (bmp != null && !bmp.isRecycled) {
                    store.saveThumbnail(proj.id, bmp)
                } else proj.thumbnailPath
                store.saveProject(
                    proj.copy(
                        editJson = json,
                        updatedAtMs = System.currentTimeMillis(),
                        thumbnailPath = thumb,
                    ),
                )
            }
        }
        cancelActiveRender()
        pendingRender.set(null)
        settleJob?.cancel()
        saveJob?.cancel()
        source?.close()
        source = null
        history?.close()
        history = null
        _state.update {
            it.copy(
                project = null,
                previewBitmap = null,
                originalBitmap = null,
                histogram = null,
                exportStatus = null,
                errorMessage = null,
                infoMessage = null,
            )
        }
    }

    override fun close() {
        closeSession()
        renderExecutor.shutdownNow()
        engine.close()
        scope.cancel()
    }

    private data class Quad<A, B, C, D>(val a: A, val b: B, val c: C, val d: D)
}
