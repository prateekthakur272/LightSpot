package io.github.prateekthakur272.lightspot.ui.screens

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.VerticalDivider
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.isCtrlPressed
import androidx.compose.ui.input.key.isMetaPressed
import androidx.compose.ui.input.key.isShiftPressed
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.zIndex
import io.github.prateekthakur272.engine.AutoAdjust
import io.github.prateekthakur272.engine.Look
import io.github.prateekthakur272.engine.OperationInfo
import io.github.prateekthakur272.engine.ParamInfo
import io.github.prateekthakur272.lightspot.engine.EditDocumentHelper
import io.github.prateekthakur272.lightspot.engine.EditorUiState
import io.github.prateekthakur272.lightspot.engine.ToolCatalogMapper
import io.github.prateekthakur272.lightspot.engine.ToolTab
import io.github.prateekthakur272.lightspot.ui.components.AppIcons
import io.github.prateekthakur272.lightspot.ui.components.HistogramOverlay
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomDanger
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurfaceElevated
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextTertiary
import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.round

private val StudioMatte = Color(0xFF070708)

private enum class StudioPanelTab(val label: String) {
    EDIT("EDIT"),
    LOOKS("LOOKS"),
    LAYERS("LAYERS"),
}

/**
 * Refined professional TWO-PANEL workstation layout for Tablet & Desktop:
 * - Left Panel (weight 1f): Unobstructed matte photo canvas (zoom/pan, before/after).
 * - Right Panel: Histogram + segmented EDIT / LOOKS / LAYERS controls with category chips,
 *   compact tool picker, and custom bipolar precision sliders.
 */
@Composable
fun StudioEditorLayout(
    isDesktop: Boolean,
    state: EditorUiState,
    allOps: List<OperationInfo>,
    opLabels: Map<String, String>,
    onBack: () -> Unit,
    onUndo: () -> Unit,
    onRedo: () -> Unit,
    onSelectOp: (String) -> Unit,
    onParamChange: (OperationInfo, String, Any, Boolean) -> Unit,
    onFinishInteractive: () -> Unit,
    onResetOp: (String) -> Unit,
    onToggleNode: (String) -> Unit,
    onDeleteNode: (String) -> Unit,
    onMoveNode: (Int, Int) -> Unit,
    onResetAll: () -> Unit,
    onSelectLookBrand: (String) -> Unit,
    onApplyLook: (Look) -> Unit,
    onLookAmountChange: (Float, Boolean) -> Unit,
    onAutoEnhance: (Set<AutoAdjust>) -> Unit,
    onAutoHorizon: () -> Unit,
    onOpenExport: () -> Unit,
    onDismissMessage: () -> Unit,
) {
    val orderedCategories = remember(state.project?.isRaw, state.operationsByTab) {
        buildList {
            if (state.project?.isRaw == true && state.operationsByTab[ToolTab.RAW].orEmpty().isNotEmpty()) add(ToolTab.RAW)
            listOf(ToolTab.LIGHT, ToolTab.COLOR, ToolTab.EFFECTS, ToolTab.DETAIL, ToolTab.OPTICS, ToolTab.CROP)
                .forEach { if (state.operationsByTab[it].orEmpty().isNotEmpty()) add(it) }
        }
    }

    var panelTab by remember { mutableStateOf(StudioPanelTab.EDIT) }
    var selectedCategory by remember(orderedCategories) {
        mutableStateOf(orderedCategories.firstOrNull() ?: ToolTab.LIGHT)
    }
    var selectedOpType by remember(allOps) {
        mutableStateOf(state.selectedOpType ?: state.operationsByTab[selectedCategory]?.firstOrNull()?.type ?: allOps.firstOrNull()?.type)
    }
    var showOriginal by remember { mutableStateOf(false) }
    var zoomScale by remember { mutableFloatStateOf(1f) }
    var panOffset by remember { mutableStateOf(Offset.Zero) }

    val categoryOps = state.operationsByTab[selectedCategory].orEmpty()
    val selectedOp = categoryOps.firstOrNull { it.type == selectedOpType }
        ?: categoryOps.firstOrNull()
        ?: allOps.firstOrNull { it.type == selectedOpType }
        ?: allOps.firstOrNull()
    val editNodes = remember(state.editJson) { EditDocumentHelper.parseNodes(state.editJson) }
    val activeTypes = remember(editNodes) { editNodes.filter { it.enabled }.map { it.type }.toSet() }
    val editCount = remember(editNodes) { editNodes.count { it.enabled } }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(StudioMatte)
            .onPreviewKeyEvent { event ->
                if (event.type != KeyEventType.KeyDown) return@onPreviewKeyEvent false
                val mod = event.isCtrlPressed || event.isMetaPressed
                when {
                    mod && event.key == Key.Z && event.isShiftPressed -> {
                        if (state.canRedo) onRedo(); true
                    }
                    mod && event.key == Key.Z -> {
                        if (state.canUndo) onUndo(); true
                    }
                    mod && event.key == Key.Y -> {
                        if (state.canRedo) onRedo(); true
                    }
                    mod && event.key == Key.E -> {
                        onOpenExport(); true
                    }
                    event.key == Key.Backslash -> {
                        showOriginal = !showOriginal; true
                    }
                    event.key == Key.Zero && !mod -> {
                        zoomScale = 1f; panOffset = Offset.Zero; true
                    }
                    else -> false
                }
            },
    ) {
        // Professional workstation top bar (expanded metadata & grouped controls on Desktop)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .height(if (isDesktop) 54.dp else 50.dp)
                .background(DarkroomSurface)
                .padding(horizontal = if (isDesktop) 16.dp else 12.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            // Single weighted left group so trailing actions are ALWAYS pinned flush to the right end.
            Row(
                modifier = Modifier
                    .weight(1f)
                    .padding(end = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                if (isDesktop) {
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(7.dp))
                            .clickable(onClick = onBack)
                            .padding(horizontal = 8.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        Icon(AppIcons.Back, contentDescription = "Back to library", tint = DarkroomTextSecondary, modifier = Modifier.size(16.dp))
                        Text("Library", color = DarkroomTextSecondary, fontSize = 12.sp, fontWeight = FontWeight.Medium)
                    }
                } else {
                    IconButton(onClick = onBack, modifier = Modifier.size(36.dp)) {
                        Icon(AppIcons.Back, contentDescription = "Back", tint = DarkroomTextPrimary, modifier = Modifier.size(20.dp))
                    }
                }

                Spacer(Modifier.width(if (isDesktop) 10.dp else 4.dp))
                Box(modifier = Modifier.width(1.dp).height(18.dp).background(DarkroomBorder))
                Spacer(Modifier.width(if (isDesktop) 12.dp else 10.dp))

                Text(
                    text = "LIGHTSPOT",
                    color = DarkroomAccent,
                    fontSize = 11.5.sp,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 1.6.sp,
                )

                Spacer(Modifier.width(12.dp))
                Box(modifier = Modifier.width(1.dp).height(16.dp).background(DarkroomBorder.copy(alpha = 0.7f)))
                Spacer(Modifier.width(12.dp))

                Text(
                    text = state.project?.displayName ?: "Untitled",
                    color = DarkroomTextPrimary,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (state.project?.isRaw == true) {
                    Spacer(Modifier.width(8.dp))
                    Text(
                        text = "RAW",
                        color = DarkroomBackground,
                        fontSize = 8.5.sp,
                        fontWeight = FontWeight.Bold,
                        letterSpacing = 0.6.sp,
                        modifier = Modifier
                            .clip(RoundedCornerShape(4.dp))
                            .background(DarkroomAccent)
                            .padding(horizontal = 5.dp, vertical = 1.5.dp),
                    )
                }
                if (isDesktop && state.project != null) {
                    Spacer(Modifier.width(8.dp))
                    val dims = "${state.project.width}×${state.project.height}"
                    val editsLabel = if (editCount > 0) " • $editCount edit${if (editCount == 1) "" else "s"}" else ""
                    Text(
                        text = "$dims$editsLabel",
                        color = DarkroomTextTertiary,
                        fontSize = 10.5.sp,
                        fontFamily = FontFamily.Monospace,
                        maxLines = 1,
                        modifier = Modifier
                            .clip(RoundedCornerShape(5.dp))
                            .background(DarkroomBackground)
                            .border(1.dp, DarkroomBorder.copy(alpha = 0.6f), RoundedCornerShape(5.dp))
                            .padding(horizontal = 7.dp, vertical = 2.dp),
                    )
                }

                // Live render status pill sits beside document metadata
                if (isDesktop) {
                    Spacer(Modifier.width(10.dp))
                    val statusText = when {
                        showOriginal -> "BEFORE"
                        state.isRendering -> "Rendering…"
                        state.lastRenderMs > 0 -> {
                            val gpu = if (state.usedGpuOps > 0) " • GPU" else ""
                            "${state.lastRenderMs} ms$gpu"
                        }
                        else -> "Ready"
                    }
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(6.dp))
                            .background(if (showOriginal) DarkroomAccent.copy(alpha = 0.2f) else DarkroomBackground)
                            .border(1.dp, if (showOriginal) DarkroomAccent.copy(alpha = 0.6f) else DarkroomBorder.copy(alpha = 0.55f), RoundedCornerShape(6.dp))
                            .padding(horizontal = 9.dp, vertical = 4.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(6.dp)
                                .clip(CircleShape)
                                .background(
                                    when {
                                        showOriginal || state.isRendering -> DarkroomAccent
                                        else -> Color(0xFF56B87A)
                                    },
                                ),
                        )
                        Text(
                            text = statusText,
                            color = if (showOriginal) DarkroomAccent else DarkroomTextSecondary,
                            fontSize = 10.5.sp,
                            fontFamily = FontFamily.Monospace,
                            fontWeight = if (showOriginal) FontWeight.SemiBold else FontWeight.Normal,
                        )
                    }
                }
            }

            // All actions anchored tightly at the far end (Undo/Redo, Reset, Compare, Export)
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                // Grouped Undo / Redo capsule
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(DarkroomBackground)
                        .border(1.dp, DarkroomBorder.copy(alpha = 0.7f), RoundedCornerShape(8.dp))
                        .padding(horizontal = 2.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    IconButton(onClick = onUndo, enabled = state.canUndo, modifier = Modifier.size(32.dp)) {
                        Icon(
                            AppIcons.Undo,
                            contentDescription = "Undo",
                            tint = if (state.canUndo) DarkroomTextPrimary else DarkroomTextTertiary.copy(alpha = 0.35f),
                            modifier = Modifier.size(16.dp),
                        )
                    }
                    Box(modifier = Modifier.width(1.dp).height(16.dp).background(DarkroomBorder.copy(alpha = 0.5f)))
                    IconButton(onClick = onRedo, enabled = state.canRedo, modifier = Modifier.size(32.dp)) {
                        Icon(
                            AppIcons.Redo,
                            contentDescription = "Redo",
                            tint = if (state.canRedo) DarkroomTextPrimary else DarkroomTextTertiary.copy(alpha = 0.35f),
                            modifier = Modifier.size(16.dp),
                        )
                    }
                }

                if (isDesktop) {
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(8.dp))
                            .background(DarkroomBackground)
                            .border(1.dp, DarkroomBorder.copy(alpha = if (editCount > 0) 0.7f else 0.35f), RoundedCornerShape(8.dp))
                            .clickable(enabled = editCount > 0, onClick = onResetAll)
                            .padding(horizontal = 10.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        Icon(
                            imageVector = AppIcons.Reset,
                            contentDescription = "Reset all edits",
                            tint = if (editCount > 0) DarkroomTextSecondary else DarkroomTextTertiary.copy(alpha = 0.35f),
                            modifier = Modifier.size(14.dp),
                        )
                        Text(
                            text = "Reset",
                            color = if (editCount > 0) DarkroomTextSecondary else DarkroomTextTertiary.copy(alpha = 0.35f),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Medium,
                        )
                    }
                }

                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(if (showOriginal) DarkroomAccent else DarkroomSurfaceElevated)
                        .border(1.dp, if (showOriginal) DarkroomAccent else DarkroomBorder, RoundedCornerShape(8.dp))
                        .clickable { showOriginal = !showOriginal }
                        .padding(horizontal = 11.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                    Icon(
                        imageVector = AppIcons.Compare,
                        contentDescription = "Compare",
                        tint = if (showOriginal) DarkroomBackground else DarkroomTextPrimary,
                        modifier = Modifier.size(14.dp),
                    )
                    Text(
                        text = if (showOriginal) "Original" else "Compare",
                        color = if (showOriginal) DarkroomBackground else DarkroomTextPrimary,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Medium,
                    )
                }

                Button(
                    onClick = onOpenExport,
                    colors = ButtonDefaults.buttonColors(
                        containerColor = DarkroomAccent,
                        contentColor = DarkroomBackground,
                    ),
                    shape = RoundedCornerShape(8.dp),
                    contentPadding = PaddingValues(horizontal = if (isDesktop) 16.dp else 14.dp, vertical = 0.dp),
                    modifier = Modifier.height(if (isDesktop) 34.dp else 32.dp),
                ) {
                    Icon(AppIcons.Export, contentDescription = null, modifier = Modifier.size(14.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("Export", fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                }
            }
        }
        HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)

        // Strictly TWO PANELS: Canvas | Right Studio Panel
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f),
        ) {
            // PANEL 1: Large Matte Photo Viewport + Desktop Bottom Status Strip
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight(),
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f)
                        .background(StudioMatte)
                        .pointerInput(Unit) {
                            detectTransformGestures { _, pan, zoom, _ ->
                                val nextScale = (zoomScale * zoom).coerceIn(1f, 5f)
                                zoomScale = nextScale
                                panOffset = if (nextScale <= 1.01f) {
                                    Offset.Zero
                                } else {
                                    Offset(
                                        x = (panOffset.x + pan.x).coerceIn(-1200f, 1200f),
                                        y = (panOffset.y + pan.y).coerceIn(-1200f, 1200f),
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
                                .padding(26.dp)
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

                    if (showOriginal) {
                        Text(
                            text = "BEFORE",
                            color = DarkroomBackground,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold,
                            letterSpacing = 1.4.sp,
                            modifier = Modifier
                                .align(Alignment.TopCenter)
                                .padding(top = 16.dp)
                                .clip(RoundedCornerShape(6.dp))
                                .background(DarkroomAccent)
                                .padding(horizontal = 12.dp, vertical = 4.dp),
                        )
                    }

                    if (zoomScale > 1.05f) {
                        Row(
                            modifier = Modifier
                                .align(Alignment.BottomStart)
                                .padding(16.dp)
                                .clip(RoundedCornerShape(20.dp))
                                .background(Color.Black.copy(alpha = 0.72f))
                                .border(1.dp, DarkroomBorder, RoundedCornerShape(20.dp))
                                .clickable {
                                    zoomScale = 1f
                                    panOffset = Offset.Zero
                                }
                                .padding(horizontal = 11.dp, vertical = 5.dp),
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                String.format("%.1f×", zoomScale),
                                color = DarkroomAccent,
                                fontSize = 11.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.SemiBold,
                            )
                            Text("Reset", color = DarkroomTextSecondary, fontSize = 10.sp)
                        }
                    }

                    if (state.isRendering) {
                        Box(
                            modifier = Modifier
                                .align(Alignment.TopEnd)
                                .padding(16.dp)
                                .clip(CircleShape)
                                .background(Color.Black.copy(alpha = 0.65f))
                                .padding(6.dp),
                        ) {
                            CircularProgressIndicator(color = DarkroomAccent, strokeWidth = 2.dp, modifier = Modifier.size(14.dp))
                        }
                    }

                    val banner = state.errorMessage ?: state.exportStatus ?: state.infoMessage
                    if (banner != null) {
                        Text(
                            text = banner,
                            color = DarkroomTextPrimary,
                            fontSize = 12.sp,
                            modifier = Modifier
                                .align(Alignment.BottomCenter)
                                .padding(bottom = 16.dp)
                                .clip(RoundedCornerShape(8.dp))
                                .background(if (state.errorMessage != null) Color(0xDD5A2222) else Color.Black.copy(alpha = 0.86f))
                                .border(1.dp, DarkroomBorder, RoundedCornerShape(8.dp))
                                .clickable { onDismissMessage() }
                                .padding(horizontal = 14.dp, vertical = 8.dp),
                        )
                    }
                }

                // Sleek bottom status / shortcut strip (Desktop)
                if (isDesktop) {
                    HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(28.dp)
                            .background(DarkroomSurface)
                            .padding(horizontal = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Row(
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = if (zoomScale > 1.05f) String.format("ZOOM %.1f×", zoomScale) else "FIT",
                                color = if (zoomScale > 1.05f) DarkroomAccent else DarkroomTextTertiary,
                                fontSize = 9.5.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.Medium,
                                modifier = Modifier.clickable {
                                    if (zoomScale > 1.05f) {
                                        zoomScale = 1f
                                        panOffset = Offset.Zero
                                    } else {
                                        zoomScale = 2.5f
                                    }
                                },
                            )
                            val activeColorSpace = if (state.project?.isRaw == true) "LINEAR RAW • 32F" else "LINEAR sRGB • 32F"
                            Text(
                                text = activeColorSpace,
                                color = DarkroomTextTertiary,
                                fontSize = 9.5.sp,
                                fontFamily = FontFamily.Monospace,
                            )
                        }
                        Text(
                            text = "⌘Z Undo  •  \\ Compare  •  0 Fit  •  ⌘E Export",
                            color = DarkroomTextTertiary,
                            fontSize = 9.5.sp,
                            fontFamily = FontFamily.Monospace,
                        )
                    }
                }
            }

            // PANEL 2: Single Cohesive Studio Right Panel
            VerticalDivider(color = DarkroomBorder, thickness = 1.dp)
            Column(
                modifier = Modifier
                    .width(if (isDesktop) 392.dp else 336.dp)
                    .fillMaxHeight()
                    .background(DarkroomSurface),
            ) {
                // Live Histogram Card with RGBL legend header
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp, vertical = 12.dp),
                    verticalArrangement = Arrangement.spacedBy(7.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = "HISTOGRAM",
                            color = DarkroomTextTertiary,
                            fontSize = 9.5.sp,
                            fontWeight = FontWeight.SemiBold,
                            letterSpacing = 1.1.sp,
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                            HistogramLegendDot(Color(0xFFFF4B4B))
                            HistogramLegendDot(Color(0xFF4BE86A))
                            HistogramLegendDot(Color(0xFF4B8BFF))
                            HistogramLegendDot(Color(0xFFDCDCE0))
                        }
                    }
                    state.histogram?.let { hist ->
                        HistogramOverlay(
                            histogram = hist,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(72.dp),
                        )
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        val dims = state.project?.let { "${it.width} × ${it.height}" }.orEmpty()
                        Text(
                            text = dims,
                            color = DarkroomTextTertiary,
                            fontSize = 9.5.sp,
                            fontFamily = FontFamily.Monospace,
                        )
                        val gpuTag = if (state.usedGpuOps > 0) " • GPU" else ""
                        val speed = if (state.lastRenderMs > 0) "${state.lastRenderMs} ms$gpuTag" else ""
                        Text(
                            text = speed,
                            color = DarkroomTextTertiary,
                            fontSize = 9.5.sp,
                            fontFamily = FontFamily.Monospace,
                        )
                    }
                }
                HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)

                // Segmented bar removed — switching now lives in the separate Tools Panel on the right edge.

                // Panel body
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f),
                ) {
                    when (panelTab) {
                        StudioPanelTab.EDIT -> TwoPanelEditBody(
                            categories = orderedCategories,
                            selectedCategory = selectedCategory,
                            categoryOps = categoryOps,
                            selectedOp = selectedOp,
                            activeTypes = activeTypes,
                            editJson = state.editJson,
                            onSelectCategory = { cat ->
                                selectedCategory = cat
                                val first = state.operationsByTab[cat]?.firstOrNull()
                                if (first != null) {
                                    selectedOpType = first.type
                                    onSelectOp(first.type)
                                }
                            },
                            onSelectOp = { op ->
                                selectedOpType = op.type
                                onSelectOp(op.type)
                            },
                            onParamChange = onParamChange,
                            onFinishInteractive = onFinishInteractive,
                            onResetOp = onResetOp,
                            onAutoEnhance = onAutoEnhance,
                            onAutoHorizon = onAutoHorizon,
                        )
                        StudioPanelTab.LOOKS -> TwoPanelLooksBody(
                            looksByBrand = state.looksByBrand,
                            selectedBrand = state.selectedLookBrand,
                            selectedLook = state.selectedLook,
                            lookAmount = state.lookAmount,
                            onSelectBrand = onSelectLookBrand,
                            onApplyLook = onApplyLook,
                            onAmountChange = onLookAmountChange,
                        )
                        StudioPanelTab.LAYERS -> TwoPanelLayersBody(
                            editJson = state.editJson,
                            opLabels = opLabels,
                            isRaw = state.project?.isRaw == true,
                            onToggle = onToggleNode,
                            onDelete = onDeleteNode,
                            onMove = onMoveNode,
                            onEditLayer = { opType ->
                                val op = allOps.firstOrNull { it.type == opType }
                                if (op != null) {
                                    ToolCatalogMapper.tabForOperation(op)?.let { selectedCategory = it }
                                    selectedOpType = op.type
                                    onSelectOp(op.type)
                                    panelTab = StudioPanelTab.EDIT
                                }
                            },
                            onResetAll = onResetAll,
                        )
                    }
                }
            }

            // SEPARATE TOOLS PANEL — lists ALL tools directly (like the phone's tools rail)
            VerticalDivider(color = DarkroomBorder, thickness = 1.dp)
            StudioToolsRailPanel(
                width = if (isDesktop) 112.dp else 96.dp,
                allOps = allOps,
                panelTab = panelTab,
                selectedOpType = selectedOp?.type,
                activeTypes = activeTypes,
                editCount = editCount,
                onAutoAll = { onAutoEnhance(AutoAdjust.entries.toSet()) },
                onSelectOp = { op ->
                    ToolCatalogMapper.tabForOperation(op)?.let { selectedCategory = it }
                    selectedOpType = op.type
                    onSelectOp(op.type)
                    panelTab = StudioPanelTab.EDIT
                },
                onSelectLooks = { panelTab = StudioPanelTab.LOOKS },
                onSelectLayers = { panelTab = StudioPanelTab.LAYERS },
            )
        }
    }
}

@Composable
private fun StudioToolsRailPanel(
    width: androidx.compose.ui.unit.Dp,
    allOps: List<OperationInfo>,
    panelTab: StudioPanelTab,
    selectedOpType: String?,
    activeTypes: Set<String>,
    editCount: Int,
    onAutoAll: () -> Unit,
    onSelectOp: (OperationInfo) -> Unit,
    onSelectLooks: () -> Unit,
    onSelectLayers: () -> Unit,
) {
    Column(
        modifier = Modifier
            .width(width)
            .fillMaxHeight()
            .background(DarkroomBackground)
            .padding(vertical = 8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        // Pinned top shortcuts: Auto, Looks, Layers
        StudioRailItem(
            label = "Auto",
            icon = AppIcons.Auto,
            selected = false,
            hasEdits = false,
            highlighted = true,
            badge = null,
            onClick = onAutoAll,
        )
        Spacer(Modifier.height(4.dp))
        StudioRailItem(
            label = "Looks",
            icon = AppIcons.Halation,
            selected = panelTab == StudioPanelTab.LOOKS,
            hasEdits = false,
            highlighted = false,
            badge = null,
            onClick = onSelectLooks,
        )
        Spacer(Modifier.height(4.dp))
        StudioRailItem(
            label = "Layers",
            icon = AppIcons.Layers,
            selected = panelTab == StudioPanelTab.LAYERS,
            hasEdits = editCount > 0,
            highlighted = false,
            badge = if (editCount > 0) "$editCount" else null,
            onClick = onSelectLayers,
        )
        HorizontalDivider(
            color = DarkroomBorder.copy(alpha = 0.7f),
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp),
        )

        // All tools directly (same as phone's tools rail, scrollable vertically)
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f)
                .verticalScroll(rememberScrollState()),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            allOps.forEach { op ->
                StudioRailItem(
                    label = op.label,
                    icon = AppIcons.forTool(op.type),
                    selected = panelTab == StudioPanelTab.EDIT && op.type == selectedOpType,
                    hasEdits = op.type in activeTypes,
                    highlighted = false,
                    badge = null,
                    onClick = { onSelectOp(op) },
                )
            }
        }
    }
}

@Composable
private fun HistogramLegendDot(color: Color) {
    Box(
        modifier = Modifier
            .size(5.dp)
            .clip(CircleShape)
            .background(color),
    )
}

@Composable
private fun StudioRailItem(
    label: String,
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    selected: Boolean,
    hasEdits: Boolean,
    highlighted: Boolean,
    badge: String?,
    onClick: () -> Unit,
) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick)
            .background(
                when {
                    selected -> DarkroomSurfaceElevated
                    highlighted -> DarkroomAccent.copy(alpha = 0.08f)
                    else -> Color.Transparent
                },
            )
            .padding(vertical = 8.dp, horizontal = 4.dp),
        contentAlignment = Alignment.Center,
    ) {
        // Crisp pro active indicator bar along the left edge (Capture One / VS Code style)
        if (selected) {
            Box(
                modifier = Modifier
                    .align(Alignment.CenterStart)
                    .width(2.5.dp)
                    .height(26.dp)
                    .clip(RoundedCornerShape(2.dp))
                    .background(DarkroomAccent),
            )
        }
        Column(
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            Icon(
                imageVector = icon,
                contentDescription = label,
                tint = when {
                    selected || highlighted -> DarkroomAccent
                    hasEdits -> DarkroomTextPrimary
                    else -> DarkroomTextSecondary
                },
                modifier = Modifier.size(18.dp),
            )
            Text(
                text = label,
                color = when {
                    selected || highlighted -> DarkroomAccent
                    hasEdits -> DarkroomTextPrimary
                    else -> DarkroomTextTertiary
                },
                fontSize = 8.5.sp,
                fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                textAlign = TextAlign.Center,
            )
        }
        if (badge != null) {
            Box(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(top = 3.dp, end = 4.dp)
                    .clip(CircleShape)
                    .background(DarkroomAccent)
                    .padding(horizontal = 3.5.dp),
            ) {
                Text(badge, color = DarkroomBackground, fontSize = 7.5.sp, fontWeight = FontWeight.Bold)
            }
        } else if (hasEdits && !selected) {
            Box(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(top = 5.dp, end = 6.dp)
                    .size(5.dp)
                    .clip(CircleShape)
                    .background(DarkroomAccent),
            )
        }
    }
}

@Composable
private fun TwoPanelEditBody(
    categories: List<ToolTab>,
    selectedCategory: ToolTab,
    categoryOps: List<OperationInfo>,
    selectedOp: OperationInfo?,
    activeTypes: Set<String>,
    editJson: String,
    onSelectCategory: (ToolTab) -> Unit,
    onSelectOp: (OperationInfo) -> Unit,
    onParamChange: (OperationInfo, String, Any, Boolean) -> Unit,
    onFinishInteractive: () -> Unit,
    onResetOp: (String) -> Unit,
    onAutoEnhance: (Set<AutoAdjust>) -> Unit,
    onAutoHorizon: () -> Unit,
) {
    Column(modifier = Modifier.fillMaxSize()) {
        // Active tool controls fill the entire Adjustments panel (all tools are in the Tools panel!)
        if (selectedOp != null) {
            val params = remember(selectedOp.type) {
                selectedOp.params.filter { it.kind != "array" && it.kind != "object" }
            }
            LazyColumn(
                contentPadding = PaddingValues(horizontal = 16.dp, vertical = 14.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp),
                modifier = Modifier.weight(1f),
            ) {
                item {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(
                            AppIcons.forTool(selectedOp.type),
                            contentDescription = null,
                            tint = DarkroomAccent,
                            modifier = Modifier.size(17.dp),
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            text = selectedOp.label,
                            color = DarkroomTextPrimary,
                            fontSize = 14.sp,
                            fontWeight = FontWeight.SemiBold,
                            modifier = Modifier.weight(1f),
                        )
                        Row(
                            modifier = Modifier
                                .clip(RoundedCornerShape(6.dp))
                                .clickable { onResetOp(selectedOp.type) }
                                .padding(horizontal = 8.dp, vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Icon(AppIcons.Reset, contentDescription = "Reset", tint = DarkroomTextSecondary, modifier = Modifier.size(13.dp))
                            Spacer(Modifier.width(4.dp))
                            Text("Reset", color = DarkroomTextSecondary, fontSize = 11.sp)
                        }
                    }
                }

                items(params, key = { "${selectedOp.type}-${it.name}" }) { param ->
                    val currentVal = EditDocumentHelper.currentParam(editJson, selectedOp.type, param.name) ?: param.default
                    ProParamControl(
                        paramKey = "${selectedOp.type}-${param.name}",
                        param = param,
                        currentValue = currentVal,
                        onChange = { v, interactive -> onParamChange(selectedOp, param.name, v, interactive) },
                        onFinishInteractive = onFinishInteractive,
                    )
                }

                item {
                    Spacer(Modifier.height(4.dp))
                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.5f))
                    Spacer(Modifier.height(10.dp))
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        QuickAutoButton("Auto Tone", Modifier.weight(1f)) { onAutoEnhance(setOf(AutoAdjust.TONE)) }
                        QuickAutoButton("Auto WB", Modifier.weight(1f)) { onAutoEnhance(setOf(AutoAdjust.WHITE_BALANCE)) }
                        QuickAutoButton("Level", Modifier.weight(0.8f)) { onAutoHorizon() }
                    }
                }
            }
        }
    }
}

@Composable
private fun QuickAutoButton(text: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    Text(
        text = text,
        color = DarkroomTextSecondary,
        fontSize = 11.sp,
        textAlign = TextAlign.Center,
        modifier = modifier
            .clip(RoundedCornerShape(7.dp))
            .background(DarkroomBackground)
            .border(1.dp, DarkroomBorder.copy(alpha = 0.7f), RoundedCornerShape(7.dp))
            .clickable(onClick = onClick)
            .padding(vertical = 7.dp),
    )
}

@Composable
private fun ProParamControl(
    paramKey: String,
    param: ParamInfo,
    currentValue: Any,
    onChange: (Any, Boolean) -> Unit,
    onFinishInteractive: () -> Unit,
) {
    when {
        param.choices != null && param.choices!!.isNotEmpty() -> {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(param.label, color = DarkroomTextSecondary, fontSize = 11.5.sp)
                LazyRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    items(param.choices!!, key = { it }) { choice ->
                        val selected = currentValue.toString() == choice
                        Text(
                            text = choice.replace('-', ' ').replaceFirstChar { it.uppercase() },
                            color = if (selected) DarkroomBackground else DarkroomTextPrimary,
                            fontSize = 11.sp,
                            fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                            modifier = Modifier
                                .clip(RoundedCornerShape(6.dp))
                                .background(if (selected) DarkroomAccent else DarkroomBackground)
                                .border(1.dp, if (selected) DarkroomAccent else DarkroomBorder, RoundedCornerShape(6.dp))
                                .clickable { onChange(choice, false) }
                                .padding(horizontal = 10.dp, vertical = 5.dp),
                        )
                    }
                }
            }
        }
        param.kind == "bool" || currentValue is Boolean -> {
            val checked = (currentValue as? Boolean) ?: false
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(param.label, color = DarkroomTextSecondary, fontSize = 12.sp)
                Switch(
                    checked = checked,
                    onCheckedChange = { onChange(it, false) },
                    colors = SwitchDefaults.colors(
                        checkedThumbColor = DarkroomBackground,
                        checkedTrackColor = DarkroomAccent,
                        uncheckedThumbColor = DarkroomTextSecondary,
                        uncheckedTrackColor = DarkroomBackground,
                    ),
                )
            }
        }
        param.min != null && param.max != null -> {
            val minV = param.min!!.toFloat()
            val maxV = param.max!!.toFloat()
            val defaultV = (param.default as? Number)?.toFloat() ?: minV
            val externalVal = (currentValue as? Number)?.toFloat()?.coerceIn(minV, maxV) ?: defaultV
            var isDragging by remember(paramKey) { mutableStateOf(false) }
            var dragVal by remember(paramKey, externalVal) { mutableFloatStateOf(externalVal) }
            val shownVal = if (isDragging) dragVal else externalVal
            val display = when {
                param.integer -> shownVal.toInt().toString()
                abs(maxV - minV) <= 10f -> if (minV < 0f) String.format("%+.2f", shownVal) else String.format("%.2f", shownVal)
                else -> if (minV < 0f && shownVal > 0f) String.format("+%.0f", shownVal) else String.format("%.0f", shownVal)
            }
            Column {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(bottom = 2.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(param.label, color = DarkroomTextSecondary, fontSize = 11.5.sp)
                    Text(
                        text = display,
                        color = DarkroomAccent,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold,
                        fontFamily = FontFamily.Monospace,
                        modifier = Modifier
                            .clip(RoundedCornerShape(4.dp))
                            .background(DarkroomBackground)
                            .clickable {
                                isDragging = false
                                onChange(param.default, false)
                            }
                            .padding(horizontal = 7.dp, vertical = 2.dp),
                    )
                }
                StudioPrecisionSlider(
                    value = shownVal,
                    min = minV,
                    max = maxV,
                    origin = if (minV < 0f && maxV > 0f) 0f else minV,
                    isDragging = isDragging,
                    onValueChange = { raw ->
                        isDragging = true
                        val quantized = if (param.integer) round(raw) else {
                            val step = param.step?.toFloat()
                            if (step != null && step > 0f) round((raw - minV) / step) * step + minV else raw
                        }
                        dragVal = quantized.coerceIn(minV, maxV)
                        onChange(if (param.integer) dragVal.toInt() else dragVal.toDouble(), true)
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

@Composable
private fun StudioPrecisionSlider(
    value: Float,
    min: Float,
    max: Float,
    origin: Float,
    isDragging: Boolean,
    onValueChange: (Float) -> Unit,
    onValueChangeFinished: () -> Unit,
) {
    var widthPx by remember { mutableFloatStateOf(1f) }
    val pad = 16f
    val span = (max - min).coerceAtLeast(1e-5f)
    val frac = ((value - min) / span).coerceIn(0f, 1f)
    val originFrac = ((origin - min) / span).coerceIn(0f, 1f)

    fun pxToVal(x: Float): Float {
        val usable = (widthPx - pad * 2f).coerceAtLeast(1f)
        return min + ((x - pad) / usable).coerceIn(0f, 1f) * span
    }

    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(26.dp)
            .onSizeChanged { widthPx = it.width.toFloat() }
            .pointerInput(min, max) {
                detectTapGestures { offset ->
                    onValueChange(pxToVal(offset.x))
                    onValueChangeFinished()
                }
            }
            .pointerInput(min, max) {
                detectHorizontalDragGestures(
                    onDragStart = { offset -> onValueChange(pxToVal(offset.x)) },
                    onHorizontalDrag = { change, _ ->
                        change.consume()
                        onValueChange(pxToVal(change.position.x))
                    },
                    onDragEnd = { onValueChangeFinished() },
                    onDragCancel = { onValueChangeFinished() },
                )
            },
        contentAlignment = Alignment.Center,
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val cy = size.height / 2f
            val startX = pad
            val usable = (size.width - pad * 2f).coerceAtLeast(1f)
            val trackH = 2.5.dp.toPx()

            drawRoundRect(
                color = DarkroomBorder,
                topLeft = Offset(startX, cy - trackH / 2f),
                size = Size(usable, trackH),
                cornerRadius = CornerRadius(trackH, trackH),
            )
            val ox = startX + originFrac * usable
            val vx = startX + frac * usable
            val left = min(ox, vx)
            val w = max(ox, vx) - left
            if (w > 1f) {
                drawRoundRect(
                    color = DarkroomAccent,
                    topLeft = Offset(left, cy - trackH / 2f),
                    size = Size(w, trackH),
                    cornerRadius = CornerRadius(trackH, trackH),
                )
            }
            if (originFrac > 0.01f && originFrac < 0.99f) {
                drawLine(
                    color = DarkroomTextSecondary.copy(alpha = 0.7f),
                    start = Offset(ox, cy - 5.5.dp.toPx()),
                    end = Offset(ox, cy + 5.5.dp.toPx()),
                    strokeWidth = 1.5.dp.toPx(),
                )
            }
            if (isDragging) {
                drawCircle(color = DarkroomAccent.copy(alpha = 0.22f), radius = 12.dp.toPx(), center = Offset(vx, cy))
            }
            drawCircle(color = DarkroomAccent, radius = 6.5.dp.toPx(), center = Offset(vx, cy))
            drawCircle(color = DarkroomSurface, radius = 2.8.dp.toPx(), center = Offset(vx, cy))
        }
    }
}

@Composable
private fun TwoPanelLooksBody(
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

    Column(modifier = Modifier.fillMaxSize()) {
        LazyRow(
            contentPadding = PaddingValues(horizontal = 16.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            items(brands, key = { it }) { brand ->
                val selected = brand == selectedBrand
                Text(
                    text = brand,
                    color = if (selected) DarkroomBackground else DarkroomTextSecondary,
                    fontSize = 11.sp,
                    fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                    modifier = Modifier
                        .clip(RoundedCornerShape(6.dp))
                        .background(if (selected) DarkroomAccent else DarkroomBackground)
                        .border(1.dp, if (selected) DarkroomAccent else DarkroomBorder.copy(alpha = 0.6f), RoundedCornerShape(6.dp))
                        .clickable { onSelectBrand(brand) }
                        .padding(horizontal = 10.dp, vertical = 5.dp),
                )
            }
        }

        if (selectedLook != null) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 8.dp),
            ) {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("${selectedLook.name} intensity", color = DarkroomTextSecondary, fontSize = 11.sp)
                    Text("${(lookAmount * 100).toInt()}%", color = DarkroomAccent, fontSize = 11.sp, fontFamily = FontFamily.Monospace)
                }
                StudioPrecisionSlider(
                    value = lookAmount,
                    min = 0f,
                    max = 1f,
                    origin = 0f,
                    isDragging = false,
                    onValueChange = { onAmountChange(it, true) },
                    onValueChangeFinished = { onAmountChange(lookAmount, false) },
                )
            }
            HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.5f))
        }

        LazyColumn(
            contentPadding = PaddingValues(horizontal = 16.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
            modifier = Modifier.weight(1f),
        ) {
            items(looks, key = { "${it.brand}-${it.name}" }) { look ->
                val selected = selectedLook?.name == look.name && selectedLook.brand == look.brand
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(if (selected) DarkroomAccent.copy(alpha = 0.14f) else DarkroomBackground.copy(alpha = 0.65f))
                        .border(1.dp, if (selected) DarkroomAccent else DarkroomBorder.copy(alpha = 0.65f), RoundedCornerShape(10.dp))
                        .clickable { onApplyLook(look) },
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(
                        modifier = Modifier
                            .width(5.dp)
                            .height(54.dp)
                            .background(
                                if (look.monochrome) {
                                    Brush.verticalGradient(listOf(Color(0xFF4A4A50), Color(0xFFD8D8DC)))
                                } else {
                                    Brush.verticalGradient(listOf(DarkroomAccent, Color(0xFF7B5720)))
                                },
                            ),
                    )
                    Column(
                        modifier = Modifier
                            .weight(1f)
                            .padding(horizontal = 11.dp, vertical = 8.dp),
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(
                                text = look.name,
                                color = DarkroomTextPrimary,
                                fontSize = 12.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.weight(1f),
                            )
                            if (look.monochrome) {
                                Text("B&W", color = DarkroomTextTertiary, fontSize = 9.sp, fontWeight = FontWeight.Bold)
                            }
                        }
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = look.description.ifBlank { look.brand },
                            color = DarkroomTextTertiary,
                            fontSize = 10.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun TwoPanelLayersBody(
    editJson: String,
    opLabels: Map<String, String>,
    isRaw: Boolean,
    onToggle: (String) -> Unit,
    onDelete: (String) -> Unit,
    onMove: (Int, Int) -> Unit,
    onEditLayer: (String) -> Unit,
    onResetAll: () -> Unit,
) {
    val nodes = remember(editJson) { EditDocumentHelper.parseNodes(editJson) }
    val displayNodes = remember(nodes) { nodes.asReversed() }
    var draggedId by remember { mutableStateOf<String?>(null) }
    var dragOffsetY by remember { mutableFloatStateOf(0f) }
    val density = LocalDensity.current
    val itemStridePx = remember(density) { with(density) { 62.dp.toPx() } }
    val curDisplay by rememberUpdatedState(displayNodes)
    val curNodes by rememberUpdatedState(nodes)
    val curMove by rememberUpdatedState(onMove)

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState(), enabled = draggedId == null)
            .padding(horizontal = 16.dp, vertical = 10.dp),
    ) {
        if (nodes.isNotEmpty()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(bottom = 10.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("Tap to edit • drag ≡ to reorder", color = DarkroomTextTertiary, fontSize = 10.5.sp)
                Text(
                    text = "Reset All",
                    color = DarkroomDanger,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Medium,
                    modifier = Modifier.clickable(onClick = onResetAll),
                )
            }
        }

        displayNodes.forEachIndexed { revIndex, node ->
            val docIndex = nodes.lastIndex - revIndex
            val isDragged = draggedId == node.id
            val label = opLabels[node.type] ?: node.type.replace('-', ' ').replaceFirstChar { it.uppercase() }
            val summary = remember(node.parameters) { studioParamSummary(node.parameters) }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .zIndex(if (isDragged) 1f else 0f)
                    .graphicsLayer {
                        if (isDragged) {
                            translationY = dragOffsetY
                            scaleX = 1.02f
                            scaleY = 1.02f
                        }
                    }
                    .clip(RoundedCornerShape(10.dp))
                    .background(if (isDragged) DarkroomSurfaceElevated else DarkroomBackground.copy(alpha = 0.72f))
                    .border(
                        1.dp,
                        if (isDragged) DarkroomAccent else DarkroomBorder.copy(alpha = if (node.enabled) 0.9f else 0.35f),
                        RoundedCornerShape(10.dp),
                    )
                    .clickable(enabled = !isDragged) { onEditLayer(node.type) }
                    .padding(start = 3.dp, end = 6.dp, top = 8.dp, bottom = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(
                    modifier = Modifier
                        .size(width = 24.dp, height = 34.dp)
                        .pointerInput(node.id) {
                            detectDragGestures(
                                onDragStart = {
                                    draggedId = node.id
                                    dragOffsetY = 0f
                                },
                                onDragEnd = {
                                    draggedId = null
                                    dragOffsetY = 0f
                                },
                                onDragCancel = {
                                    draggedId = null
                                    dragOffsetY = 0f
                                },
                                onDrag = { change, amt ->
                                    change.consume()
                                    dragOffsetY += amt.y
                                    val list = curDisplay
                                    val total = curNodes.size
                                    val idx = list.indexOfFirst { it.id == node.id }
                                    if (idx >= 0) {
                                        val th = itemStridePx * 0.55f
                                        if (dragOffsetY > th && idx < list.lastIndex) {
                                            val fromDoc = total - 1 - idx
                                            curMove(fromDoc, fromDoc - 1)
                                            dragOffsetY -= itemStridePx
                                        } else if (dragOffsetY < -th && idx > 0) {
                                            val fromDoc = total - 1 - idx
                                            curMove(fromDoc, fromDoc + 1)
                                            dragOffsetY += itemStridePx
                                        }
                                    }
                                },
                            )
                        },
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(AppIcons.DragHandle, contentDescription = "Drag", tint = if (isDragged) DarkroomAccent else DarkroomTextTertiary, modifier = Modifier.size(14.dp))
                }
                Box(
                    modifier = Modifier
                        .size(32.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(if (node.enabled) DarkroomAccent.copy(alpha = 0.14f) else DarkroomSurface)
                        .border(1.dp, if (node.enabled) DarkroomAccent.copy(alpha = 0.55f) else DarkroomBorder.copy(alpha = 0.3f), RoundedCornerShape(8.dp)),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        AppIcons.forTool(node.type),
                        contentDescription = label,
                        tint = if (node.enabled) DarkroomAccent else DarkroomTextTertiary,
                        modifier = Modifier.size(15.dp),
                    )
                }
                Spacer(Modifier.width(9.dp))
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .alpha(if (node.enabled) 1f else 0.5f),
                ) {
                    Text(label, color = DarkroomTextPrimary, fontSize = 12.5.sp, fontWeight = FontWeight.Medium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(summary, color = DarkroomTextTertiary, fontSize = 10.sp, fontFamily = FontFamily.Monospace, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                IconButton(onClick = { onToggle(node.id) }, modifier = Modifier.size(28.dp)) {
                    Icon(if (node.enabled) AppIcons.Eye else AppIcons.EyeOff, contentDescription = "Toggle", tint = if (node.enabled) DarkroomAccent else DarkroomTextTertiary, modifier = Modifier.size(15.dp))
                }
                IconButton(onClick = { onDelete(node.id) }, modifier = Modifier.size(28.dp)) {
                    Icon(AppIcons.Delete, contentDescription = "Delete", tint = DarkroomTextTertiary, modifier = Modifier.size(14.dp))
                }
            }
            Box(
                modifier = Modifier
                    .padding(start = 42.dp)
                    .width(1.5.dp)
                    .height(6.dp)
                    .background(DarkroomBorder.copy(alpha = 0.7f)),
            )
        }

        // Base Original layer
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(10.dp))
                .background(DarkroomBackground)
                .border(1.dp, DarkroomBorder.copy(alpha = 0.65f), RoundedCornerShape(10.dp))
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Icon(if (isRaw) AppIcons.RawDevelop else AppIcons.Frame, contentDescription = null, tint = DarkroomTextSecondary, modifier = Modifier.size(16.dp))
            Spacer(Modifier.width(10.dp))
            Text("Original", color = DarkroomTextPrimary, fontSize = 12.5.sp, fontWeight = FontWeight.Medium, modifier = Modifier.weight(1f))
            Text("BASE", color = DarkroomTextTertiary, fontSize = 8.5.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp)
        }
    }
}

private fun studioParamSummary(params: JSONObject): String {
    val parts = mutableListOf<String>()
    val keys = params.keys()
    while (keys.hasNext()) {
        val k = keys.next()
        val v = params.opt(k) ?: continue
        val text = when (v) {
            is Number -> {
                val d = v.toDouble()
                if (abs(d) < 1e-4) continue
                if (d % 1.0 == 0.0) (if (d > 0) "+${d.toInt()}" else "${d.toInt()}") else String.format("%+.2f", d)
            }
            is Boolean -> if (v) "on" else continue
            is String -> v.ifBlank { continue }
            else -> continue
        }
        parts.add("$k $text")
        if (parts.size >= 2) break
    }
    return if (parts.isEmpty()) "default" else parts.joinToString(" • ")
}
