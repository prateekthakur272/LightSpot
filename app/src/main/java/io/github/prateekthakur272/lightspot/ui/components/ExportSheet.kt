package io.github.prateekthakur272.lightspot.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import io.github.prateekthakur272.engine.ImageFormat
import io.github.prateekthakur272.lightspot.engine.ExportSettings
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSuccess
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurfaceElevated
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ExportSheet(
    isExporting: Boolean,
    exportProgress: Float,
    exportStatus: String?,
    useDialog: Boolean = false,
    onExport: (ExportSettings) -> Unit,
    onDismiss: () -> Unit,
) {
    var format by remember { mutableStateOf(ImageFormat.JPEG) }
    var quality by remember { mutableIntStateOf(92) }
    var maxDimension by remember { mutableIntStateOf(0) }
    var displayP3 by remember { mutableStateOf(false) }
    var keepMetadata by remember { mutableStateOf(true) }
    var stripLocation by remember { mutableStateOf(false) }

    val content: @Composable () -> Unit = {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .then(
                    if (useDialog) {
                        Modifier.padding(22.dp)
                    } else {
                        Modifier.padding(start = 20.dp, end = 20.dp, bottom = 28.dp)
                    },
                ),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = "Export Photo",
                    fontSize = 18.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = DarkroomTextPrimary,
                )
                if (useDialog) {
                    IconButton(
                        onClick = { if (!isExporting) onDismiss() },
                        enabled = !isExporting,
                        modifier = Modifier.size(30.dp),
                    ) {
                        Icon(AppIcons.Close, contentDescription = "Close", tint = DarkroomTextSecondary, modifier = Modifier.size(18.dp))
                    }
                }
            }

            // Format
            OptionRow(label = "Format") {
                SegmentChip("JPEG", format == ImageFormat.JPEG) { format = ImageFormat.JPEG }
                SegmentChip("PNG", format == ImageFormat.PNG) { format = ImageFormat.PNG }
            }

            // Quality (JPEG only)
            if (format == ImageFormat.JPEG) {
                Column {
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text("Quality", color = DarkroomTextSecondary, fontSize = 13.sp)
                        Text("$quality%", color = DarkroomAccent, fontSize = 13.sp, fontWeight = FontWeight.Medium)
                    }
                    Slider(
                        value = quality.toFloat(),
                        onValueChange = { quality = it.toInt() },
                        valueRange = 50f..100f,
                        colors = SliderDefaults.colors(
                            thumbColor = DarkroomAccent,
                            activeTrackColor = DarkroomAccent,
                            inactiveTrackColor = DarkroomBorder,
                        ),
                    )
                }
            }

            // Resolution
            OptionRow(label = "Size") {
                SegmentChip("Full", maxDimension == 0) { maxDimension = 0 }
                SegmentChip("4096", maxDimension == 4096) { maxDimension = 4096 }
                SegmentChip("2048", maxDimension == 2048) { maxDimension = 2048 }
            }

            // Color space
            OptionRow(label = "Color Space") {
                SegmentChip("sRGB", !displayP3) { displayP3 = false }
                SegmentChip("Display P3", displayP3) { displayP3 = true }
            }

            // Metadata toggles
            ToggleRow("Keep EXIF metadata", keepMetadata) { keepMetadata = it }
            if (keepMetadata) {
                ToggleRow("Strip GPS location", stripLocation) { stripLocation = it }
            }

            if (isExporting) {
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text(
                        text = "Exporting… ${(exportProgress * 100).toInt()}%",
                        color = DarkroomTextSecondary,
                        fontSize = 12.sp,
                    )
                    LinearProgressIndicator(
                        progress = { exportProgress },
                        modifier = Modifier.fillMaxWidth(),
                        color = DarkroomAccent,
                        trackColor = DarkroomBorder,
                    )
                }
            } else if (exportStatus != null) {
                Text(
                    text = exportStatus,
                    color = DarkroomSuccess,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Medium,
                )
            }

            Spacer(Modifier.height(4.dp))
            Button(
                onClick = {
                    onExport(
                        ExportSettings(
                            format = format,
                            quality = quality,
                            maxDimension = maxDimension,
                            displayP3 = displayP3,
                            keepMetadata = keepMetadata,
                            stripLocation = stripLocation,
                        ),
                    )
                },
                enabled = !isExporting,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(46.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = DarkroomAccent,
                    contentColor = DarkroomBackground,
                ),
                shape = RoundedCornerShape(10.dp),
            ) {
                Text(
                    text = if (isExporting) "Saving…" else "Save to Pictures/LightSpot",
                    fontWeight = FontWeight.SemiBold,
                )
            }
        }
    }

    if (useDialog) {
        Dialog(
            onDismissRequest = { if (!isExporting) onDismiss() },
            properties = DialogProperties(usePlatformDefaultWidth = false),
        ) {
            Column(
                modifier = Modifier
                    .padding(24.dp)
                    .widthIn(max = 420.dp)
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
            onDismissRequest = { if (!isExporting) onDismiss() },
            sheetState = sheetState,
            containerColor = DarkroomSurface,
            contentColor = DarkroomTextPrimary,
        ) {
            content()
        }
    }
}

@Composable
private fun OptionRow(label: String, content: @Composable () -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(label, color = DarkroomTextSecondary, fontSize = 13.sp)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            content()
        }
    }
}

@Composable
private fun SegmentChip(text: String, selected: Boolean, onClick: () -> Unit) {
    Text(
        text = text,
        color = if (selected) DarkroomBackground else DarkroomTextPrimary,
        fontSize = 12.sp,
        fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
        modifier = Modifier
            .clip(RoundedCornerShape(8.dp))
            .background(if (selected) DarkroomAccent else DarkroomSurfaceElevated)
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 6.dp),
    )
}

@Composable
private fun ToggleRow(label: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(label, color = DarkroomTextPrimary, fontSize = 13.sp)
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = DarkroomBackground,
                checkedTrackColor = DarkroomAccent,
                uncheckedThumbColor = DarkroomTextSecondary,
                uncheckedTrackColor = DarkroomSurfaceElevated,
            ),
        )
    }
}
