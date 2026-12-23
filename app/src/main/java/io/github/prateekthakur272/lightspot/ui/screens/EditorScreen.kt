package io.github.prateekthakur272.lightspot.ui.screens

import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.prateekthakur272.engine.AutoAdjust
import io.github.prateekthakur272.engine.Look
import io.github.prateekthakur272.engine.OperationInfo
import io.github.prateekthakur272.engine.ParamInfo
import io.github.prateekthakur272.lightspot.data.AppSettings
import io.github.prateekthakur272.lightspot.engine.EditDocumentHelper
import io.github.prateekthakur272.lightspot.engine.EditorUiState
import io.github.prateekthakur272.lightspot.engine.ExportSettings
import io.github.prateekthakur272.lightspot.engine.ToolTab
import io.github.prateekthakur272.lightspot.ui.components.AppIcons
import io.github.prateekthakur272.lightspot.ui.components.EditStackSheet
import io.github.prateekthakur272.lightspot.ui.components.ExportSheet
import io.github.prateekthakur272.lightspot.ui.components.HistogramOverlay
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurfaceElevated
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextTertiary
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.round

private enum class SnapseedTab(val label: String) {
    LOOKS("LOOKS"),
    TOOLS("TOOLS"),
    EXPORT("EXPORT"),
}

// Strict fixed heights so the photo preview never moves or resizes across tabs/tools.
private val TOP_BAR_HEIGHT = 54.dp
private val DECK_CONTENT_HEIGHT = 132.dp
private val BOTTOM_BAR_HEIGHT = 56.dp
private val CanvasMatte = Color(0xFF080809)

@Composable
fun EditorScreen(
    state: EditorUiState,
    settings: AppSettings = AppSettings(),
    onBack: () -> Unit,
    onUndo: () -> Unit,
    onRedo: () -> Unit,
    onToggleHistogram: () -> Unit,
    onSelectTab: (ToolTab) -> Unit,
    onSelectOp: (String) -> Unit,
    onParamChange: (OperationInfo, String, Any, Boolean) -> Unit,
    onFinishInteractive: () -> Unit,
    onResetOp: (String) -> Unit,
    onToggleNode: (String) -> Unit,
    onDeleteNode: (String) -> Unit,
    onMoveNode: (Int, Int) -> Unit,
    onResetAll: () -> Unit,
    onRestoreJson: (String) -> Unit,
    onSelectLookBrand: (String) -> Unit,
    onApplyLook: (Look) -> Unit,
    onLookAmountChange: (Float, Boolean) -> Unit,
    onAutoEnhance: (Set<AutoAdjust>) -> Unit,
    onAutoHorizon: () -> Unit,
    onExport: (ExportSettings) -> Unit,
    onClearExportStatus: () -> Unit,
    onDismissMessage: () -> Unit,
) {
    var activeTab by remember { mutableStateOf(SnapseedTab.TOOLS) }
    var activeTool by remember { mutableStateOf<OperationInfo?>(null) }
    var activeParamName by remember { mutableStateOf<String?>(null) }
    var toolSnapshotJson by remember { mutableStateOf<String?>(null) }
    var showAutoStrip by remember { mutableStateOf(false) }

    var showOriginal by remember { mutableStateOf(false) }
    var showStackSheet by remember { mutableStateOf(false) }
    var showExportSheet by remember { mutableStateOf(false) }

    androidx.compose.runtime.LaunchedEffect(state.isExporting, state.exportStatus) {
        if (!state.isExporting && state.exportStatus != null && showExportSheet) {
            showExportSheet = false
        }
    }

    // Auto-dismiss info and export-complete banners after 3 seconds; errors stay until tapped.
    androidx.compose.runtime.LaunchedEffect(state.infoMessage, state.exportStatus) {
        if ((state.infoMessage != null || state.exportStatus != null) && state.errorMessage == null) {
            kotlinx.coroutines.delay(3000)
            onDismissMessage()
        }
    }
    var zoomScale by remember { mutableFloatStateOf(1f) }
    var panOffset by remember { mutableStateOf(Offset.Zero) }

    val editCount = remember(state.editJson) {
        EditDocumentHelper.parseNodes(state.editJson).count { it.enabled }
    }
    val allOps = remember(state.operationsByTab, state.project?.isRaw) {
        val orderedTabs = buildList {
            if (state.project?.isRaw == true) add(ToolTab.RAW)
            addAll(listOf(ToolTab.LIGHT, ToolTab.COLOR, ToolTab.EFFECTS, ToolTab.DETAIL, ToolTab.OPTICS, ToolTab.CROP))
        }
        orderedTabs.flatMap { state.operationsByTab[it].orEmpty() }
    }
    val opLabels = remember(allOps) {
        allOps.associate { it.type to it.label }
    }

    fun openTool(op: OperationInfo) {
        toolSnapshotJson = state.editJson
        activeTool = op
        activeParamName = op.params.firstOrNull { it.kind != "array" && it.kind != "object" }?.name
        showAutoStrip = false
        onSelectOp(op.type)
    }

    fun closeTool(apply: Boolean) {
        if (!apply) {
            toolSnapshotJson?.let { onRestoreJson(it) }
        }
        activeTool = null
        activeParamName = null
        toolSnapshotJson = null
    }

    var isWideScreen by remember { mutableStateOf(false) }

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val wide = maxWidth >= 600.dp
        if (isWideScreen != wide) isWideScreen = wide
        if (wide) {
            StudioEditorLayout(
                isDesktop = maxWidth >= 1024.dp,
                state = state,
                allOps = allOps,
                opLabels = opLabels,
                onBack = onBack,
                onUndo = onUndo,
                onRedo = onRedo,
                onSelectOp = onSelectOp,
                onParamChange = onParamChange,
                onFinishInteractive = onFinishInteractive,
                onResetOp = onResetOp,
                onToggleNode = onToggleNode,
                onDeleteNode = onDeleteNode,
                onMoveNode = onMoveNode,
                onResetAll = onResetAll,
                onSelectLookBrand = onSelectLookBrand,
                onApplyLook = onApplyLook,
                onLookAmountChange = onLookAmountChange,
                onAutoEnhance = onAutoEnhance,
                onAutoHorizon = onAutoHorizon,
                onOpenExport = { showExportSheet = true },
                onDismissMessage = onDismissMessage,
            )
        } else {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .background(CanvasMatte),
            ) {
        // Upgraded darkroom top toolbar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .height(TOP_BAR_HEIGHT)
                .background(DarkroomSurface)
                .padding(horizontal = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            IconButton(onClick = onBack, modifier = Modifier.size(42.dp)) {
                Icon(AppIcons.Back, contentDescription = "Back", tint = DarkroomTextPrimary, modifier = Modifier.size(21.dp))
            }

            // Compact file title + RAW pill
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(horizontal = 2.dp),
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Text(
                        text = state.project?.displayName?.substringBeforeLast('.') ?: "Photo",
                        color = DarkroomTextPrimary,
                        fontSize = 14.sp,
                        fontWeight = FontWeight.Medium,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f, fill = false),
                    )
                    if (state.project?.isRaw == true) {
                        Text(
                            text = "RAW",
                            color = DarkroomBackground,
                            fontSize = 9.sp,
                            fontWeight = FontWeight.Bold,
                            letterSpacing = 0.5.sp,
                            modifier = Modifier
                                .clip(RoundedCornerShape(4.dp))
                                .background(DarkroomAccent)
                                .padding(horizontal = 4.dp, vertical = 1.dp),
                        )
                    }
                }
                val dims = state.project?.let { "${it.width}×${it.height}" }.orEmpty()
                if (dims.isNotEmpty()) {
                    Text(
                        text = if (editCount > 0) "$dims • $editCount edits" else dims,
                        color = DarkroomTextTertiary,
                        fontSize = 10.sp,
                        maxLines = 1,
                    )
                }
            }

            // Grouped Undo / Redo capsule (matching desktop pro toolbar)
            Row(
                modifier = Modifier
                    .clip(RoundedCornerShape(8.dp))
                    .background(DarkroomBackground)
                    .border(1.dp, DarkroomBorder.copy(alpha = 0.7f), RoundedCornerShape(8.dp))
                    .padding(horizontal = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                IconButton(onClick = onUndo, enabled = state.canUndo, modifier = Modifier.size(34.dp)) {
                    Icon(
                        AppIcons.Undo,
                        contentDescription = "Undo",
                        tint = if (state.canUndo) DarkroomTextPrimary else DarkroomTextTertiary.copy(alpha = 0.35f),
                        modifier = Modifier.size(16.dp),
                    )
                }
                Box(modifier = Modifier.width(1.dp).height(16.dp).background(DarkroomBorder.copy(alpha = 0.5f)))
                IconButton(onClick = onRedo, enabled = state.canRedo, modifier = Modifier.size(34.dp)) {
                    Icon(
                        AppIcons.Redo,
                        contentDescription = "Redo",
                        tint = if (state.canRedo) DarkroomTextPrimary else DarkroomTextTertiary.copy(alpha = 0.35f),
                        modifier = Modifier.size(16.dp),
                    )
                }
            }
            Spacer(Modifier.width(4.dp))
            IconButton(onClick = onToggleHistogram, modifier = Modifier.size(38.dp)) {
                Icon(
                    AppIcons.Histogram,
                    contentDescription = "Histogram",
                    tint = if (state.showHistogram) DarkroomAccent else DarkroomTextSecondary,
                    modifier = Modifier.size(18.dp),
                )
            }
            Box(contentAlignment = Alignment.Center, modifier = Modifier.size(40.dp)) {
                IconButton(onClick = { showStackSheet = true }, modifier = Modifier.size(38.dp)) {
                    Icon(
                        AppIcons.Layers,
                        contentDescription = "Edit stack",
                        tint = if (editCount > 0) DarkroomAccent else DarkroomTextSecondary,
                        modifier = Modifier.size(18.dp),
                    )
                }
                if (editCount > 0) {
                    Box(
                        modifier = Modifier
                            .align(Alignment.TopEnd)
                            .padding(top = 6.dp, end = 5.dp)
                            .clip(CircleShape)
                            .background(DarkroomAccent)
                            .padding(horizontal = 4.dp, vertical = 0.5.dp),
                    ) {
                        Text(
                            text = "$editCount",
                            color = DarkroomBackground,
                            fontSize = 8.sp,
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            }
        }
        HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.7f), thickness = 1.dp)

        // Strictly fixed photo preview canvas
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f)
                .background(CanvasMatte)
                .pointerInput(Unit) {
                    detectTransformGestures { _, pan, zoom, _ ->
                        val nextScale = (zoomScale * zoom).coerceIn(1f, 5f)
                        zoomScale = nextScale
                        panOffset = if (nextScale <= 1.01f) {
                            Offset.Zero
                        } else {
                            Offset(
                                x = (panOffset.x + pan.x).coerceIn(-900f, 900f),
                                y = (panOffset.y + pan.y).coerceIn(-900f, 900f),
                            )
                        }
                    }
                }
                .pointerInput(Unit) {
                    detectTapGestures(
                        onDoubleTap = {
                            if (zoomScale > 1.05f) {
                                zoomScale = 1f
                                panOffset = Offset.Zero
                            } else {
                                zoomScale = 2.5f
                            }
                        },
                        onLongPress = { showOriginal = true },
                        onPress = {
                            tryAwaitRelease()
                            showOriginal = false
                        },
                    )
                },
            contentAlignment = Alignment.Center,
        ) {
            val activeBitmap = if (showOriginal) state.originalBitmap else state.previewBitmap
            if (activeBitmap != null && !activeBitmap.isRecycled) {
                Image(
                    bitmap = activeBitmap.asImageBitmap(),
                    contentDescription = "Photo preview",
                    contentScale = ContentScale.Fit,
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(horizontal = 8.dp, vertical = 10.dp)
                        .graphicsLayer {
                            scaleX = zoomScale
                            scaleY = zoomScale
                            translationX = panOffset.x
                            translationY = panOffset.y
                        },
                )
            } else if (state.isLoading) {
                CircularProgressIndicator(color = DarkroomAccent)
            }

            // BEFORE pill while holding
            if (showOriginal) {
                Text(
                    text = "BEFORE",
                    color = DarkroomBackground,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 1.4.sp,
                    modifier = Modifier
                        .align(Alignment.TopCenter)
                        .padding(top = 12.dp)
                        .clip(RoundedCornerShape(6.dp))
                        .background(DarkroomAccent)
                        .padding(horizontal = 12.dp, vertical = 4.dp),
                )
            }

            // Histogram overlay
            androidx.compose.animation.AnimatedVisibility(
                visible = state.showHistogram && state.histogram != null,
                enter = fadeIn(),
                exit = fadeOut(),
                modifier = Modifier
                    .align(Alignment.TopStart)
                    .padding(12.dp),
            ) {
                state.histogram?.let { HistogramOverlay(histogram = it) }
            }

            // Zoom badge (tap to reset)
            if (zoomScale > 1.05f) {
                Row(
                    modifier = Modifier
                        .align(Alignment.BottomStart)
                        .padding(12.dp)
                        .clip(RoundedCornerShape(20.dp))
                        .background(Color.Black.copy(alpha = 0.7f))
                        .border(1.dp, DarkroomBorder.copy(alpha = 0.8f), RoundedCornerShape(20.dp))
                        .clickable {
                            zoomScale = 1f
                            panOffset = Offset.Zero
                        }
                        .padding(horizontal = 10.dp, vertical = 5.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                    Text(
                        text = String.format("%.1f×", zoomScale),
                        color = DarkroomAccent,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold,
                        fontFamily = FontFamily.Monospace,
                    )
                    Text("Reset", color = DarkroomTextSecondary, fontSize = 10.sp)
                }
            } else if (state.showHistogram && state.lastRenderMs > 0) {
                val gpuTag = if (state.usedGpuOps > 0) " • GPU" else ""
                Text(
                    text = "${state.lastRenderMs} ms$gpuTag",
                    color = DarkroomTextSecondary,
                    fontSize = 10.sp,
                    fontFamily = FontFamily.Monospace,
                    modifier = Modifier
                        .align(Alignment.BottomStart)
                        .padding(12.dp)
                        .clip(RoundedCornerShape(6.dp))
                        .background(Color.Black.copy(alpha = 0.65f))
                        .border(1.dp, DarkroomBorder.copy(alpha = 0.6f), RoundedCornerShape(6.dp))
                        .padding(horizontal = 8.dp, vertical = 4.dp),
                )
            }

            // Hold-to-compare button
            Box(
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .padding(12.dp)
                    .clip(CircleShape)
                    .background(if (showOriginal) DarkroomAccent else Color.Black.copy(alpha = 0.68f))
                    .border(1.dp, if (showOriginal) DarkroomAccent else DarkroomBorder.copy(alpha = 0.8f), CircleShape)
                    .pointerInput(Unit) {
                        detectTapGestures(
                            onPress = {
                                showOriginal = true
                                tryAwaitRelease()
                                showOriginal = false
                            },
                        )
                    }
                    .padding(10.dp),
            ) {
                Icon(
                    imageVector = AppIcons.Compare,
                    contentDescription = "Hold to compare",
                    tint = if (showOriginal) DarkroomBackground else DarkroomTextPrimary,
                    modifier = Modifier.size(18.dp),
                )
            }

            // Subtle rendering dot
            if (state.isRendering) {
                Box(
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .padding(14.dp)
                        .clip(CircleShape)
                        .background(Color.Black.copy(alpha = 0.6f))
                        .padding(6.dp),
                ) {
                    CircularProgressIndicator(
                        color = DarkroomAccent,
                        strokeWidth = 2.dp,
                        modifier = Modifier.size(14.dp),
                    )
                }
            }

            // Transient toast banner
            val banner = state.errorMessage ?: state.exportStatus ?: state.infoMessage
            if (banner != null) {
                Text(
                    text = banner,
                    color = DarkroomTextPrimary,
                    fontSize = 12.sp,
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .padding(bottom = 14.dp, start = 24.dp, end = 24.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(
                            if (state.errorMessage != null) Color(0xDD5A2222) else Color.Black.copy(alpha = 0.84f),
                        )
                        .border(1.dp, if (state.errorMessage != null) Color(0xFF8A3333) else DarkroomBorder, RoundedCornerShape(8.dp))
                        .clickable { onDismissMessage() }
                        .padding(horizontal = 14.dp, vertical = 8.dp),
                )
            }
        }

        // Fixed-height bottom deck
        HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .background(DarkroomSurface),
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(DECK_CONTENT_HEIGHT),
                contentAlignment = Alignment.Center,
            ) {
                when {
                    activeTool != null -> ActiveToolDeck(
                        op = activeTool!!,
                        editJson = state.editJson,
                        activeParamName = activeParamName,
                        onSelectParam = { activeParamName = it },
                        onParamChange = { name, value, interactive ->
                            onParamChange(activeTool!!, name, value, interactive)
                        },
                        onFinishInteractive = onFinishInteractive,
                        onResetOp = { onResetOp(activeTool!!.type) },
                    )
                    showAutoStrip -> AutoDeck(
                        onAutoEnhance = onAutoEnhance,
                        onAutoHorizon = onAutoHorizon,
                    )
                    activeTab == SnapseedTab.LOOKS -> LooksDeck(
                        looksByBrand = state.looksByBrand,
                        selectedBrand = state.selectedLookBrand,
                        selectedLook = state.selectedLook,
                        lookAmount = state.lookAmount,
                        onSelectBrand = onSelectLookBrand,
                        onApplyLook = onApplyLook,
                        onAmountChange = onLookAmountChange,
                    )
                    else -> ToolsRailDeck(
                        ops = allOps,
                        editJson = state.editJson,
                        onOpenAuto = { showAutoStrip = true },
                        onOpenTool = { openTool(it) },
                    )
                }
            }

            HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.65f), thickness = 1.dp)

            // Bottom Snapseed action bar (strictly fixed height)
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(BOTTOM_BAR_HEIGHT)
                    .background(DarkroomSurface),
                contentAlignment = Alignment.Center,
            ) {
                when {
                    activeTool != null -> {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            IconButton(onClick = { closeTool(apply = false) }) {
                                Icon(AppIcons.Close, contentDescription = "Cancel", tint = DarkroomTextSecondary)
                            }
                            Row(
                                modifier = Modifier.weight(1f),
                                horizontalArrangement = Arrangement.Center,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Icon(
                                    imageVector = AppIcons.forTool(activeTool!!.type),
                                    contentDescription = null,
                                    tint = DarkroomAccent,
                                    modifier = Modifier.size(16.dp),
                                )
                                Spacer(Modifier.width(7.dp))
                                Text(
                                    text = activeTool!!.label.uppercase(),
                                    color = DarkroomTextPrimary,
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.SemiBold,
                                    letterSpacing = 1.3.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                            IconButton(onClick = { closeTool(apply = true) }) {
                                Icon(AppIcons.Check, contentDescription = "Apply", tint = DarkroomAccent)
                            }
                        }
                    }
                    showAutoStrip -> {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            IconButton(onClick = { showAutoStrip = false }) {
                                Icon(AppIcons.Close, contentDescription = "Close", tint = DarkroomTextSecondary)
                            }
                            Row(
                                modifier = Modifier.weight(1f),
                                horizontalArrangement = Arrangement.Center,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Icon(AppIcons.Auto, contentDescription = null, tint = DarkroomAccent, modifier = Modifier.size(16.dp))
                                Spacer(Modifier.width(7.dp))
                                Text(
                                    text = "AUTO ADJUST",
                                    color = DarkroomTextPrimary,
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.SemiBold,
                                    letterSpacing = 1.3.sp,
                                )
                            }
                            IconButton(onClick = { showAutoStrip = false }) {
                                Icon(AppIcons.Check, contentDescription = "Done", tint = DarkroomAccent)
                            }
                        }
                    }
                    else -> {
                        Row(modifier = Modifier.fillMaxSize()) {
                            SnapseedTab.entries.forEach { tab ->
                                val selected = tab == activeTab && tab != SnapseedTab.EXPORT
                                Column(
                                    modifier = Modifier
                                        .weight(1f)
                                        .fillMaxSize()
                                        .clickable {
                                            if (tab == SnapseedTab.EXPORT) {
                                                showExportSheet = true
                                            } else {
                                                activeTab = tab
                                                if (tab == SnapseedTab.LOOKS) onSelectTab(ToolTab.LOOKS)
                                            }
                                        },
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.Center,
                                ) {
                                    Text(
                                        text = tab.label,
                                        color = when {
                                            tab == SnapseedTab.EXPORT -> DarkroomAccent
                                            selected -> DarkroomTextPrimary
                                            else -> DarkroomTextTertiary
                                        },
                                        fontSize = 12.sp,
                                        fontWeight = if (selected || tab == SnapseedTab.EXPORT) FontWeight.SemiBold else FontWeight.Medium,
                                        letterSpacing = 1.4.sp,
                                    )
                                    Spacer(Modifier.height(5.dp))
                                    Box(
                                        modifier = Modifier
                                            .width(24.dp)
                                            .height(2.5.dp)
                                            .clip(RoundedCornerShape(2.dp))
                                            .background(if (selected) DarkroomAccent else Color.Transparent),
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
        }
        }
    }

    if (showStackSheet) {
        EditStackSheet(
            editJson = state.editJson,
            opLabels = opLabels,
            isRaw = state.project?.isRaw == true,
            useDialog = isWideScreen,
            onToggle = onToggleNode,
            onDelete = onDeleteNode,
            onMove = onMoveNode,
            onSelectForEdit = { opType ->
                allOps.firstOrNull { it.type == opType }?.let { openTool(it) }
            },
            onResetAll = {
                onResetAll()
                showStackSheet = false
            },
            onDismiss = { showStackSheet = false },
        )
    }

    if (showExportSheet) {
        ExportSheet(
            isExporting = state.isExporting,
            exportProgress = state.exportProgress,
            exportStatus = state.exportStatus,
            defaults = settings,
            useDialog = isWideScreen,
            onExport = onExport,
            onDismiss = {
                showExportSheet = false
                onClearExportStatus()
            },
        )
    }
}

@Composable
private fun ToolsRailDeck(
    ops: List<OperationInfo>,
    editJson: String,
    onOpenAuto: () -> Unit,
    onOpenTool: (OperationInfo) -> Unit,
) {
    val activeTypes = remember(editJson) {
        EditDocumentHelper.parseNodes(editJson).filter { it.enabled }.map { it.type }.toSet()
    }
    LazyRow(
        contentPadding = PaddingValues(horizontal = 14.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier.fillMaxSize(),
    ) {
        item {
            ToolTile(
                label = "Auto",
                icon = AppIcons.Auto,
                active = false,
                highlighted = true,
                onClick = onOpenAuto,
            )
        }
        items(ops, key = { it.type }) { op ->
            ToolTile(
                label = op.label,
                icon = AppIcons.forTool(op.type),
                active = op.type in activeTypes,
                highlighted = false,
                onClick = { onOpenTool(op) },
            )
        }
    }
}

@Composable
private fun ToolTile(
    label: String,
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    active: Boolean,
    highlighted: Boolean,
    onClick: () -> Unit,
) {
    Column(
        modifier = Modifier
            .width(72.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(
                when {
                    highlighted -> DarkroomAccent.copy(alpha = 0.14f)
                    active -> DarkroomSurfaceElevated
                    else -> Color.Transparent
                },
            )
            .clickable(onClick = onClick)
            .padding(vertical = 9.dp, horizontal = 4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        Box(
            modifier = Modifier
                .size(42.dp)
                .clip(RoundedCornerShape(11.dp))
                .background(
                    when {
                        highlighted -> DarkroomAccent
                        active -> DarkroomAccent.copy(alpha = 0.14f)
                        else -> DarkroomBackground
                    },
                )
                .border(
                    width = 1.dp,
                    color = when {
                        highlighted -> DarkroomAccent
                        active -> DarkroomAccent.copy(alpha = 0.65f)
                        else -> DarkroomBorder.copy(alpha = 0.65f)
                    },
                    shape = RoundedCornerShape(11.dp),
                ),
            contentAlignment = Alignment.Center,
        ) {
            Icon(
                imageVector = icon,
                contentDescription = label,
                tint = when {
                    highlighted -> DarkroomBackground
                    active -> DarkroomAccent
                    else -> DarkroomTextPrimary
                },
                modifier = Modifier.size(20.dp),
            )
        }
        Spacer(Modifier.height(6.dp))
        Text(
            text = label,
            color = if (active || highlighted) DarkroomTextPrimary else DarkroomTextSecondary,
            fontSize = 10.sp,
            fontWeight = if (active || highlighted) FontWeight.Medium else FontWeight.Normal,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            textAlign = TextAlign.Center,
        )
        Spacer(Modifier.height(4.dp))
        Box(
            modifier = Modifier
                .width(16.dp)
                .height(2.dp)
                .clip(RoundedCornerShape(1.dp))
                .background(if (active && !highlighted) DarkroomAccent else Color.Transparent),
        )
    }
}

@Composable
private fun ActiveToolDeck(
    op: OperationInfo,
    editJson: String,
    activeParamName: String?,
    onSelectParam: (String) -> Unit,
    onParamChange: (String, Any, Boolean) -> Unit,
    onFinishInteractive: () -> Unit,
    onResetOp: () -> Unit,
) {
    val params = remember(op.type) {
        op.params.filter { it.kind != "array" && it.kind != "object" }
    }
    val selectedParam = params.firstOrNull { it.name == activeParamName } ?: params.firstOrNull()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(horizontal = 14.dp, vertical = 10.dp),
        verticalArrangement = Arrangement.SpaceBetween,
    ) {
        // Horizontal parameter chips with modified-indicator dots
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            LazyRow(
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                modifier = Modifier.weight(1f),
            ) {
                items(params, key = { it.name }) { p ->
                    val isSelected = p.name == selectedParam?.name
                    val curVal = EditDocumentHelper.currentParam(editJson, op.type, p.name)
                    val modified = curVal != null && !valuesRoughlyEqual(curVal, p.default)
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(7.dp))
                            .background(if (isSelected) DarkroomAccent else DarkroomSurfaceElevated)
                            .border(
                                1.dp,
                                when {
                                    isSelected -> DarkroomAccent
                                    modified -> DarkroomAccent.copy(alpha = 0.45f)
                                    else -> DarkroomBorder.copy(alpha = 0.6f)
                                },
                                RoundedCornerShape(7.dp),
                            )
                            .clickable { onSelectParam(p.name) }
                            .padding(horizontal = 10.dp, vertical = 5.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                    ) {
                        if (modified && !isSelected) {
                            Box(
                                modifier = Modifier
                                    .size(5.dp)
                                    .clip(CircleShape)
                                    .background(DarkroomAccent),
                            )
                        }
                        Text(
                            text = p.label,
                            color = if (isSelected) DarkroomBackground else DarkroomTextPrimary,
                            fontSize = 11.sp,
                            fontWeight = if (isSelected) FontWeight.SemiBold else FontWeight.Normal,
                        )
                    }
                }
            }
            Spacer(Modifier.width(6.dp))
            IconButton(onClick = onResetOp, modifier = Modifier.size(30.dp)) {
                Icon(
                    AppIcons.Reset,
                    contentDescription = "Reset tool",
                    tint = DarkroomTextSecondary,
                    modifier = Modifier.size(16.dp),
                )
            }
        }

        // Focused precision control
        if (selectedParam != null) {
            val currentValue = EditDocumentHelper.currentParam(editJson, op.type, selectedParam.name) ?: selectedParam.default
            FocusedParamControl(
                paramKey = "${op.type}-${selectedParam.name}",
                param = selectedParam,
                currentValue = currentValue,
                onChange = { v, interactive -> onParamChange(selectedParam.name, v, interactive) },
                onFinishInteractive = onFinishInteractive,
            )
        }
    }
}

private fun valuesRoughlyEqual(a: Any, b: Any): Boolean =
    if (a is Number && b is Number) abs(a.toDouble() - b.toDouble()) < 1e-4 else a.toString() == b.toString()

@Composable
private fun FocusedParamControl(
    paramKey: String,
    param: ParamInfo,
    currentValue: Any,
    onChange: (Any, Boolean) -> Unit,
    onFinishInteractive: () -> Unit,
) {
    when {
        param.choices != null && param.choices!!.isNotEmpty() -> {
            LazyRow(
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(bottom = 10.dp),
            ) {
                items(param.choices!!, key = { it }) { choice ->
                    val selected = currentValue.toString() == choice
                    Text(
                        text = choice.replace('-', ' ').replaceFirstChar { it.uppercase() },
                        color = if (selected) DarkroomBackground else DarkroomTextPrimary,
                        fontSize = 12.sp,
                        fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                        modifier = Modifier
                            .clip(RoundedCornerShape(8.dp))
                            .background(if (selected) DarkroomAccent else DarkroomSurfaceElevated)
                            .border(1.dp, if (selected) DarkroomAccent else DarkroomBorder, RoundedCornerShape(8.dp))
                            .clickable { onChange(choice, false) }
                            .padding(horizontal = 12.dp, vertical = 7.dp),
                    )
                }
            }
        }
        param.kind == "bool" || currentValue is Boolean -> {
            val checked = (currentValue as? Boolean) ?: false
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(bottom = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(param.label, color = DarkroomTextPrimary, fontSize = 13.sp)
                Switch(
                    checked = checked,
                    onCheckedChange = { onChange(it, false) },
                    colors = SwitchDefaults.colors(
                        checkedThumbColor = DarkroomBackground,
                        checkedTrackColor = DarkroomAccent,
                        uncheckedThumbColor = DarkroomTextSecondary,
                        uncheckedTrackColor = DarkroomSurfaceElevated,
                    ),
                )
            }
        }
        param.min != null && param.max != null -> {
            val minV = param.min!!.toFloat()
            val maxV = param.max!!.toFloat()
            val defaultV = (param.default as? Number)?.toFloat() ?: minV
            val externalVal = when (currentValue) {
                is Number -> currentValue.toFloat()
                else -> defaultV
            }.coerceIn(minV, maxV)

            var isDragging by remember(paramKey) { mutableStateOf(false) }
            var dragVal by remember(paramKey, externalVal) { mutableFloatStateOf(externalVal) }
            val shownVal = if (isDragging) dragVal else externalVal

            val display = when {
                param.integer -> shownVal.toInt().toString()
                abs(maxV - minV) <= 10f -> String.format("%+.2f", shownVal).let {
                    if (minV >= 0f) String.format("%.2f", shownVal) else it
                }
                else -> if (minV < 0f && shownVal > 0f) String.format("+%.0f", shownVal) else String.format("%.0f", shownVal)
            }

            Column(modifier = Modifier.fillMaxWidth()) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(bottom = 4.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(param.label, color = DarkroomTextSecondary, fontSize = 12.sp)
                    Text(
                        text = display,
                        color = DarkroomAccent,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                        fontFamily = FontFamily.Monospace,
                        modifier = Modifier
                            .clip(RoundedCornerShape(5.dp))
                            .background(DarkroomSurfaceElevated)
                            .clickable {
                                isDragging = false
                                onChange(param.default, false)
                            }
                            .padding(horizontal = 8.dp, vertical = 2.dp),
                    )
                }

                PrecisionDarkroomSlider(
                    value = shownVal,
                    min = minV,
                    max = maxV,
                    origin = if (minV < 0f && maxV > 0f) 0f else minV,
                    isDragging = isDragging,
                    onValueChange = { raw ->
                        isDragging = true
                        val quantized = if (param.integer) {
                            round(raw)
                        } else {
                            val step = param.step?.toFloat()
                            if (step != null && step > 0f) {
                                round((raw - minV) / step) * step + minV
                            } else {
                                raw
                            }
                        }
                        dragVal = quantized.coerceIn(minV, maxV)
                        val next: Any = if (param.integer) dragVal.toInt() else dragVal.toDouble()
                        onChange(next, true)
                    },
                    onValueChangeFinished = {
                        isDragging = false
                        onFinishInteractive()
                    },
                )
            }
        }
    }
}

/**
 * Custom Snapseed/Lightroom-inspired bipolar slider with center zero tick and smooth touch tracking.
 */
@Composable
private fun PrecisionDarkroomSlider(
    value: Float,
    min: Float,
    max: Float,
    origin: Float,
    isDragging: Boolean,
    onValueChange: (Float) -> Unit,
    onValueChangeFinished: () -> Unit,
) {
    var widthPx by remember { mutableFloatStateOf(1f) }
    val thumbPadPx = 28f
    val span = (max - min).coerceAtLeast(1e-5f)
    val frac = ((value - min) / span).coerceIn(0f, 1f)
    val originFrac = ((origin - min) / span).coerceIn(0f, 1f)

    fun pxToValue(x: Float): Float {
        val usable = (widthPx - thumbPadPx * 2f).coerceAtLeast(1f)
        val f = ((x - thumbPadPx) / usable).coerceIn(0f, 1f)
        return min + f * span
    }

    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(34.dp)
            .onSizeChanged { widthPx = it.width.toFloat() }
            .pointerInput(min, max) {
                detectTapGestures { offset ->
                    onValueChange(pxToValue(offset.x))
                    onValueChangeFinished()
                }
            }
            .pointerInput(min, max) {
                detectHorizontalDragGestures(
                    onDragStart = { offset -> onValueChange(pxToValue(offset.x)) },
                    onHorizontalDrag = { change, _ ->
                        change.consume()
                        onValueChange(pxToValue(change.position.x))
                    },
                    onDragEnd = { onValueChangeFinished() },
                    onDragCancel = { onValueChangeFinished() },
                )
            },
        contentAlignment = Alignment.Center,
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val cy = size.height / 2f
            val startX = thumbPadPx
            val endX = size.width - thumbPadPx
            val usable = (endX - startX).coerceAtLeast(1f)
            val trackH = 3.dp.toPx()

            // Base track
            drawRoundRect(
                color = DarkroomBorder,
                topLeft = Offset(startX, cy - trackH / 2f),
                size = Size(usable, trackH),
                cornerRadius = CornerRadius(trackH, trackH),
            )

            // Active fill from origin (0 for bipolar, min for unipolar)
            val ox = startX + originFrac * usable
            val vx = startX + frac * usable
            val activeLeft = min(ox, vx)
            val activeW = max(ox, vx) - activeLeft
            if (activeW > 1f) {
                drawRoundRect(
                    color = DarkroomAccent,
                    topLeft = Offset(activeLeft, cy - trackH / 2f),
                    size = Size(activeW, trackH),
                    cornerRadius = CornerRadius(trackH, trackH),
                )
            }

            // Origin tick mark (only for bipolar sliders)
            if (originFrac > 0.01f && originFrac < 0.99f) {
                drawLine(
                    color = DarkroomTextSecondary.copy(alpha = 0.7f),
                    start = Offset(ox, cy - 7.dp.toPx()),
                    end = Offset(ox, cy + 7.dp.toPx()),
                    strokeWidth = 1.5.dp.toPx(),
                )
            }

            // Thumb halo while dragging
            if (isDragging) {
                drawCircle(
                    color = DarkroomAccent.copy(alpha = 0.24f),
                    radius = 15.dp.toPx(),
                    center = Offset(vx, cy),
                )
            }

            // Thumb
            drawCircle(
                color = DarkroomAccent,
                radius = 8.dp.toPx(),
                center = Offset(vx, cy),
            )
            drawCircle(
                color = DarkroomSurface,
                radius = 3.5.dp.toPx(),
                center = Offset(vx, cy),
            )
        }
    }
}

@Composable
private fun AutoDeck(
    onAutoEnhance: (Set<AutoAdjust>) -> Unit,
    onAutoHorizon: () -> Unit,
) {
    LazyRow(
        contentPadding = PaddingValues(horizontal = 14.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier.fillMaxSize(),
    ) {
        item { AutoPill("Auto All", highlighted = true) { onAutoEnhance(AutoAdjust.entries.toSet()) } }
        item { AutoPill("Auto Tone") { onAutoEnhance(setOf(AutoAdjust.TONE)) } }
        item { AutoPill("Auto WB") { onAutoEnhance(setOf(AutoAdjust.WHITE_BALANCE)) } }
        item { AutoPill("Auto Color") { onAutoEnhance(setOf(AutoAdjust.COLOR)) } }
        item { AutoPill("Auto Dehaze") { onAutoEnhance(setOf(AutoAdjust.DEHAZE)) } }
        item { AutoPill("Level Horizon") { onAutoHorizon() } }
    }
}

@Composable
private fun AutoPill(text: String, highlighted: Boolean = false, onClick: () -> Unit) {
    Text(
        text = text,
        color = if (highlighted) DarkroomBackground else DarkroomTextPrimary,
        fontSize = 13.sp,
        fontWeight = FontWeight.SemiBold,
        modifier = Modifier
            .clip(RoundedCornerShape(10.dp))
            .background(if (highlighted) DarkroomAccent else DarkroomSurfaceElevated)
            .border(1.dp, if (highlighted) DarkroomAccent else DarkroomBorder, RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 12.dp),
    )
}

@Composable
private fun LooksDeck(
    looksByBrand: Map<String, List<Look>>,
    selectedBrand: String,
    selectedLook: Look?,
    lookAmount: Float,
    onSelectBrand: (String) -> Unit,
    onApplyLook: (Look) -> Unit,
    onAmountChange: (Float, Boolean) -> Unit,
) {
    val brands = remember(looksByBrand) { looksByBrand.keys.toList() }
    val looks = looksByBrand[selectedBrand].orEmpty()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .padding(vertical = 7.dp),
        verticalArrangement = Arrangement.SpaceBetween,
    ) {
        // Brand chips OR compact strength slider when a look is selected
        if (selectedLook != null) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = selectedLook.name,
                    color = DarkroomTextPrimary,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.width(86.dp),
                )
                Box(modifier = Modifier.weight(1f)) {
                    PrecisionDarkroomSlider(
                        value = lookAmount,
                        min = 0f,
                        max = 1f,
                        origin = 0f,
                        isDragging = false,
                        onValueChange = { onAmountChange(it, true) },
                        onValueChangeFinished = { onAmountChange(lookAmount, false) },
                    )
                }
                Text(
                    text = "${(lookAmount * 100).toInt()}%",
                    color = DarkroomAccent,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.SemiBold,
                    fontFamily = FontFamily.Monospace,
                    textAlign = TextAlign.End,
                    modifier = Modifier.width(38.dp),
                )
            }
        } else {
            LazyRow(
                contentPadding = PaddingValues(horizontal = 14.dp),
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                items(brands, key = { it }) { brand ->
                    val selected = brand == selectedBrand
                    Text(
                        text = brand,
                        color = if (selected) DarkroomAccent else DarkroomTextSecondary,
                        fontSize = 11.sp,
                        fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                        modifier = Modifier
                            .clip(RoundedCornerShape(6.dp))
                            .background(if (selected) DarkroomSurfaceElevated else Color.Transparent)
                            .border(
                                1.dp,
                                if (selected) DarkroomAccent.copy(alpha = 0.65f) else DarkroomBorder.copy(alpha = 0.4f),
                                RoundedCornerShape(6.dp),
                            )
                            .clickable { onSelectBrand(brand) }
                            .padding(horizontal = 10.dp, vertical = 4.dp),
                    )
                }
            }
        }

        // Filmstrip look cards with subtle color mood bar
        LazyRow(
            contentPadding = PaddingValues(horizontal = 14.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            items(looks, key = { "${it.brand}-${it.name}" }) { look ->
                val selected = selectedLook?.name == look.name && selectedLook.brand == look.brand
                val accentBrush = remember(look.brand, look.monochrome) {
                    lookSwatchBrush(look.brand, look.monochrome)
                }
                Column(
                    modifier = Modifier
                        .width(114.dp)
                        .height(74.dp)
                        .clip(RoundedCornerShape(10.dp))
                        .background(if (selected) DarkroomAccent.copy(alpha = 0.14f) else DarkroomSurfaceElevated)
                        .border(1.dp, if (selected) DarkroomAccent else DarkroomBorder, RoundedCornerShape(10.dp))
                        .clickable { onApplyLook(look) },
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(5.dp)
                            .background(accentBrush),
                    )
                    Column(
                        modifier = Modifier
                            .fillMaxSize()
                            .padding(horizontal = 9.dp, vertical = 7.dp),
                        verticalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(
                                text = look.name,
                                color = DarkroomTextPrimary,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.weight(1f),
                            )
                            if (look.monochrome) {
                                Text("B&W", color = DarkroomTextTertiary, fontSize = 8.sp, fontWeight = FontWeight.Bold)
                            }
                        }
                        Text(
                            text = look.description.ifBlank { look.brand },
                            color = DarkroomTextTertiary,
                            fontSize = 9.sp,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                            lineHeight = 12.sp,
                        )
                    }
                }
            }
        }
    }
}

private fun lookSwatchBrush(brand: String, monochrome: Boolean): Brush {
    if (monochrome) {
        return Brush.horizontalGradient(listOf(Color(0xFF2B2B2E), Color(0xFF8C8C94), Color(0xFFD8D8DC)))
    }
    val colors = when (brand.lowercase()) {
        "kodak" -> listOf(Color(0xFFE5A93C), Color(0xFFD97236))
        "fujifilm" -> listOf(Color(0xFF3E9E7A), Color(0xFF69B58C))
        "cinestill" -> listOf(Color(0xFF2C7DA0), Color(0xFFE05D5D))
        "polaroid" -> listOf(Color(0xFFE8C49A), Color(0xFF9C7B5C))
        "ilford" -> listOf(Color(0xFF55555C), Color(0xFFBBBBBF))
        "leica" -> listOf(Color(0xFFB83B3B), Color(0xFF4A4A50))
        "canon" -> listOf(Color(0xFFD45A47), Color(0xFFE89B62))
        "nikon" -> listOf(Color(0xFFE2B72D), Color(0xFF7D6B2A))
        "sony" -> listOf(Color(0xFF4F87C4), Color(0xFF84A9D4))
        "hasselblad" -> listOf(Color(0xFF7C8B99), Color(0xFFC9A86A))
        "lomography" -> listOf(Color(0xFF7B4EC2), Color(0xFFE05D8E))
        "agfa" -> listOf(Color(0xFFC95A42), Color(0xFF4B7C7E))
        else -> listOf(DarkroomAccent.copy(alpha = 0.85f), Color(0xFF8F6B2E))
    }
    return Brush.horizontalGradient(colors)
}
