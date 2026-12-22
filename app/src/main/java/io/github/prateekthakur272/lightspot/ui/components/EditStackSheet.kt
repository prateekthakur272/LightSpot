package io.github.prateekthakur272.lightspot.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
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
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.zIndex
import io.github.prateekthakur272.lightspot.engine.EditDocumentHelper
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

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun EditStackSheet(
    editJson: String,
    opLabels: Map<String, String>,
    isRaw: Boolean = false,
    useDialog: Boolean = false,
    onToggle: (String) -> Unit,
    onDelete: (String) -> Unit,
    onMove: (fromIndex: Int, toIndex: Int) -> Unit,
    onSelectForEdit: (opType: String) -> Unit,
    onResetAll: () -> Unit,
    onDismiss: () -> Unit,
) {
    val nodes = remember(editJson) { EditDocumentHelper.parseNodes(editJson) }
    val displayNodes = remember(nodes) { nodes.asReversed() } // newest / top of pipeline first
    val activeCount = remember(nodes) { nodes.count { it.enabled } }

    var draggedId by remember { mutableStateOf<String?>(null) }
    var dragOffsetY by remember { mutableFloatStateOf(0f) }
    val density = LocalDensity.current
    val itemStridePx = remember(density) { with(density) { 68.dp.toPx() } } // ~card + connector height

    val currentDisplayNodes by rememberUpdatedState(displayNodes)
    val currentNodes by rememberUpdatedState(nodes)
    val currentOnMove by rememberUpdatedState(onMove)

    val content: @Composable () -> Unit = {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .then(
                    if (useDialog) {
                        Modifier.padding(20.dp)
                    } else {
                        Modifier.padding(start = 18.dp, end = 18.dp, bottom = 26.dp)
                    },
                ),
        ) {
            // Header
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Icon(
                    imageVector = AppIcons.Layers,
                    contentDescription = null,
                    tint = DarkroomAccent,
                    modifier = Modifier.size(18.dp),
                )
                Spacer(Modifier.width(8.dp))
                Text(
                    text = "Layers",
                    fontSize = 18.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = DarkroomTextPrimary,
                )
                Spacer(Modifier.width(8.dp))
                if (nodes.isNotEmpty()) {
                    Text(
                        text = "$activeCount/${nodes.size} active",
                        color = DarkroomAccent,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Medium,
                        modifier = Modifier
                            .clip(RoundedCornerShape(6.dp))
                            .background(DarkroomAccent.copy(alpha = 0.14f))
                            .padding(horizontal = 7.dp, vertical = 2.dp),
                    )
                }
                Spacer(Modifier.weight(1f))
                if (nodes.isNotEmpty()) {
                    TextButton(onClick = onResetAll) {
                        Text("Reset All", color = DarkroomDanger, fontSize = 12.sp, fontWeight = FontWeight.Medium)
                    }
                }
            }
            Text(
                text = if (nodes.isEmpty()) "Non-destructive stack" else "Tap to edit • drag handle to reorder",
                color = DarkroomTextTertiary,
                fontSize = 11.sp,
                modifier = Modifier.padding(top = 2.dp, bottom = 12.dp),
            )

            // Stack list with drag-to-reorder and Original base layer
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 380.dp)
                    .verticalScroll(rememberScrollState(), enabled = draggedId == null),
            ) {
                if (displayNodes.isEmpty()) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(12.dp))
                            .background(DarkroomSurfaceElevated)
                            .border(1.dp, DarkroomBorder, RoundedCornerShape(12.dp))
                            .padding(vertical = 22.dp, horizontal = 16.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(
                            text = "No adjustment layers yet.\nApply any look or tool and it will stack here.",
                            color = DarkroomTextSecondary,
                            fontSize = 13.sp,
                            lineHeight = 19.sp,
                        )
                    }
                } else {
                    displayNodes.forEachIndexed { revIndex, node ->
                        val docIndex = nodes.lastIndex - revIndex
                        val isDragged = draggedId == node.id
                        val label = opLabels[node.type]
                            ?: node.type.replace('-', ' ').replaceFirstChar { it.uppercase() }
                        val summary = remember(node.parameters) { summarizeParams(node.parameters) }

                        Box(
                            modifier = Modifier
                                .fillMaxWidth()
                                .zIndex(if (isDragged) 1f else 0f)
                                .graphicsLayer {
                                    if (isDragged) {
                                        translationY = dragOffsetY
                                        scaleX = 1.02f
                                        scaleY = 1.02f
                                    }
                                },
                        ) {
                            LayerCard(
                                stepNumber = docIndex + 1,
                                type = node.type,
                                label = label,
                                summary = summary,
                                enabled = node.enabled,
                                isDragged = isDragged,
                                dragModifier = Modifier.pointerInput(node.id) {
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
                                        onDrag = { change, dragAmount ->
                                            change.consume()
                                            dragOffsetY += dragAmount.y
                                            val list = currentDisplayNodes
                                            val total = currentNodes.size
                                            val curRevIdx = list.indexOfFirst { it.id == node.id }
                                            if (curRevIdx >= 0) {
                                                val threshold = itemStridePx * 0.55f
                                                if (dragOffsetY > threshold && curRevIdx < list.lastIndex) {
                                                    // Moving down in sheet == earlier in pipeline (lower docIndex)
                                                    val fromDoc = total - 1 - curRevIdx
                                                    val toDoc = fromDoc - 1
                                                    currentOnMove(fromDoc, toDoc)
                                                    dragOffsetY -= itemStridePx
                                                } else if (dragOffsetY < -threshold && curRevIdx > 0) {
                                                    // Moving up in sheet == later in pipeline (higher docIndex)
                                                    val fromDoc = total - 1 - curRevIdx
                                                    val toDoc = fromDoc + 1
                                                    currentOnMove(fromDoc, toDoc)
                                                    dragOffsetY += itemStridePx
                                                }
                                            }
                                        },
                                    )
                                },
                                onEdit = {
                                    onSelectForEdit(node.type)
                                    onDismiss()
                                },
                                onToggle = { onToggle(node.id) },
                                onDelete = { onDelete(node.id) },
                            )
                        }

                        // Vertical pipeline connector
                        Box(
                            modifier = Modifier
                                .padding(start = 51.dp)
                                .width(1.5.dp)
                                .height(8.dp)
                                .background(DarkroomBorder),
                        )
                    }
                }

                // Base "Original" layer anchored at the bottom (Snapseed style)
                if (displayNodes.isEmpty()) Spacer(Modifier.height(8.dp))
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(12.dp))
                        .background(DarkroomBackground)
                        .border(1.dp, DarkroomBorder.copy(alpha = 0.7f), RoundedCornerShape(12.dp))
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(
                        modifier = Modifier
                            .size(38.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(DarkroomSurfaceElevated)
                            .border(1.dp, DarkroomBorder.copy(alpha = 0.6f), RoundedCornerShape(10.dp)),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = if (isRaw) AppIcons.RawDevelop else AppIcons.Frame,
                            contentDescription = null,
                            tint = DarkroomTextSecondary,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    Spacer(Modifier.width(12.dp))
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = "Original",
                            color = DarkroomTextPrimary,
                            fontSize = 13.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Text(
                            text = if (isRaw) "RAW sensor source • immutable" else "Source image • immutable",
                            color = DarkroomTextTertiary,
                            fontSize = 11.sp,
                        )
                    }
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(5.dp))
                            .background(DarkroomSurfaceElevated)
                            .padding(horizontal = 7.dp, vertical = 3.dp),
                    ) {
                        Text("BASE", color = DarkroomTextTertiary, fontSize = 9.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp)
                    }
                }
            }

            Spacer(Modifier.height(16.dp))
            Button(
                onClick = onDismiss,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(44.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = DarkroomSurfaceElevated,
                    contentColor = DarkroomTextPrimary,
                ),
                shape = RoundedCornerShape(10.dp),
            ) {
                Text("Done", fontWeight = FontWeight.Medium)
            }
        }
    }

    if (useDialog) {
        Dialog(
            onDismissRequest = onDismiss,
            properties = DialogProperties(usePlatformDefaultWidth = false),
        ) {
            Column(
                modifier = Modifier
                    .padding(24.dp)
                    .widthIn(max = 440.dp)
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(16.dp))
                    .background(DarkroomSurface)
                    .border(1.dp, DarkroomBorder, RoundedCornerShape(16.dp)),
            ) {
                content()
            }
        }
    } else {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = onDismiss,
            sheetState = sheetState,
            containerColor = DarkroomSurface,
            contentColor = DarkroomTextPrimary,
        ) {
            content()
        }
    }
}

@Composable
private fun LayerCard(
    stepNumber: Int,
    type: String,
    label: String,
    summary: String,
    enabled: Boolean,
    isDragged: Boolean,
    dragModifier: Modifier,
    onEdit: () -> Unit,
    onToggle: () -> Unit,
    onDelete: () -> Unit,
) {
    val contentAlpha = if (enabled) 1f else 0.5f

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(if (isDragged) DarkroomSurface else DarkroomSurfaceElevated)
            .border(
                width = if (isDragged) 1.5.dp else 1.dp,
                color = when {
                    isDragged -> DarkroomAccent
                    enabled -> DarkroomBorder
                    else -> DarkroomBorder.copy(alpha = 0.35f)
                },
                shape = RoundedCornerShape(12.dp),
            )
            .clickable(enabled = !isDragged, onClick = onEdit)
            .padding(start = 4.dp, end = 6.dp, top = 8.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        // Drag handle (touch & drag up/down to reorder)
        Box(
            modifier = dragModifier
                .size(width = 28.dp, height = 40.dp),
            contentAlignment = Alignment.Center,
        ) {
            Icon(
                imageVector = AppIcons.DragHandle,
                contentDescription = "Drag to reorder",
                tint = if (isDragged) DarkroomAccent else DarkroomTextTertiary,
                modifier = Modifier.size(16.dp),
            )
        }

        // Tool icon badge
        Box(
            modifier = Modifier
                .size(40.dp)
                .clip(RoundedCornerShape(11.dp))
                .background(if (enabled) DarkroomAccent.copy(alpha = 0.16f) else DarkroomBackground)
                .border(
                    1.dp,
                    if (enabled) DarkroomAccent.copy(alpha = 0.65f) else DarkroomBorder.copy(alpha = 0.4f),
                    RoundedCornerShape(11.dp),
                ),
            contentAlignment = Alignment.Center,
        ) {
            Icon(
                imageVector = AppIcons.forTool(type),
                contentDescription = label,
                tint = if (enabled) DarkroomAccent else DarkroomTextTertiary,
                modifier = Modifier.size(19.dp),
            )
        }

        Spacer(Modifier.width(10.dp))

        // Layer title + readable param summary
        Column(
            modifier = Modifier
                .weight(1f)
                .alpha(contentAlpha),
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Text(
                    text = "#$stepNumber",
                    color = DarkroomTextTertiary,
                    fontSize = 10.sp,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.SemiBold,
                )
                Text(
                    text = label,
                    color = DarkroomTextPrimary,
                    fontSize = 13.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Spacer(Modifier.height(2.dp))
            Text(
                text = if (enabled) summary else "Bypassed • $summary",
                color = DarkroomTextSecondary,
                fontSize = 11.sp,
                fontFamily = FontFamily.Monospace,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }

        // Eye toggle
        IconButton(onClick = onToggle, modifier = Modifier.size(34.dp)) {
            Icon(
                imageVector = if (enabled) AppIcons.Eye else AppIcons.EyeOff,
                contentDescription = if (enabled) "Bypass layer" else "Enable layer",
                tint = if (enabled) DarkroomAccent else DarkroomTextTertiary,
                modifier = Modifier.size(17.dp),
            )
        }

        // Delete
        IconButton(onClick = onDelete, modifier = Modifier.size(32.dp)) {
            Icon(
                imageVector = AppIcons.Delete,
                contentDescription = "Delete layer",
                tint = DarkroomTextTertiary,
                modifier = Modifier.size(16.dp),
            )
        }
    }
}

private fun summarizeParams(params: JSONObject): String {
    val parts = mutableListOf<String>()
    val keys = params.keys()
    while (keys.hasNext()) {
        val k = keys.next()
        val v = params.opt(k) ?: continue
        val text = when (v) {
            is Number -> {
                val d = v.toDouble()
                if (abs(d) < 1e-4) continue
                if (d % 1.0 == 0.0) {
                    val i = d.toInt()
                    if (i > 0) "+$i" else "$i"
                } else {
                    String.format("%+.2f", d)
                }
            }
            is Boolean -> if (v) "on" else continue
            is String -> v.ifBlank { continue }
            else -> continue
        }
        parts.add("$k $text")
        if (parts.size >= 3) break
    }
    return if (parts.isEmpty()) "default" else parts.joinToString(" • ")
}
