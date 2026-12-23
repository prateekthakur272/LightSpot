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
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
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
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import io.github.prateekthakur272.engine.ImageFormat
import io.github.prateekthakur272.lightspot.data.AppSettings
import io.github.prateekthakur272.lightspot.engine.ExportSettings
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSuccess
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurfaceElevated
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextTertiary

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ExportSheet(
    isExporting: Boolean,
    exportProgress: Float,
    exportStatus: String?,
    defaults: AppSettings = AppSettings(),
    useDialog: Boolean = false,
    onExport: (ExportSettings) -> Unit,
    onDismiss: () -> Unit,
) {
    var format by remember { mutableStateOf(defaults.defaultExportFormat) }
    var quality by remember { mutableIntStateOf(defaults.defaultJpegQuality) }
    var maxDimension by remember { mutableIntStateOf(defaults.defaultExportMaxDimension) }
    var displayP3 by remember { mutableStateOf(defaults.defaultDisplayP3) }
    var keepMetadata by remember { mutableStateOf(defaults.defaultKeepMetadata) }
    var stripLocation by remember { mutableStateOf(defaults.defaultStripLocation) }

    val summary = buildString {
        append(if (format == ImageFormat.PNG) "PNG" else "JPEG $quality%")
        append(" • ")
        append(if (displayP3) "Display P3" else "sRGB")
        append(" • ")
        append(if (maxDimension == 0) "Full res" else "${maxDimension}px")
    }

    val body: @Composable () -> Unit = {
        Column(modifier = Modifier.fillMaxWidth()) {
            // Header strip
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(if (useDialog) DarkroomBackground.copy(alpha = 0.55f) else DarkroomSurface)
                    .padding(
                        horizontal = 22.dp,
                        vertical = if (useDialog) 16.dp else 4.dp,
                    ),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                if (useDialog) {
                    Icon(
                        imageVector = AppIcons.Export,
                        contentDescription = null,
                        tint = DarkroomAccent,
                        modifier = Modifier.size(18.dp),
                    )
                    Spacer(Modifier.width(10.dp))
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = "Export Photo",
                        fontSize = if (useDialog) 16.sp else 18.sp,
                        fontWeight = FontWeight.SemiBold,
                        color = DarkroomTextPrimary,
                    )
                    Text(
                        text = summary,
                        fontSize = 11.sp,
                        fontFamily = FontFamily.Monospace,
                        color = DarkroomTextTertiary,
                    )
                }
                if (useDialog) {
                    IconButton(
                        onClick = { if (!isExporting) onDismiss() },
                        enabled = !isExporting,
                        modifier = Modifier.size(30.dp),
                    ) {
                        Icon(AppIcons.Close, contentDescription = "Close", tint = DarkroomTextSecondary, modifier = Modifier.size(16.dp))
                    }
                }
            }
            if (useDialog) HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)

            // Controls body
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 22.dp, vertical = 18.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                SectionLabel("FILE")
                OptionRow(label = "Format") {
                    SegmentChip("JPEG", format == ImageFormat.JPEG) { format = ImageFormat.JPEG }
                    SegmentChip("PNG", format == ImageFormat.PNG) { format = ImageFormat.PNG }
                }

                if (format == ImageFormat.JPEG) {
                    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                            Text("Quality", color = DarkroomTextSecondary, fontSize = 12.5.sp)
                            Text(
                                "$quality%",
                                color = DarkroomAccent,
                                fontSize = 11.5.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.SemiBold,
                                modifier = Modifier
                                    .clip(RoundedCornerShape(4.dp))
                                    .background(DarkroomBackground)
                                    .padding(horizontal = 7.dp, vertical = 2.dp),
                            )
                        }
                        Slider(
                            value = quality.toFloat(),
                            onValueChange = { quality = it.toInt() },
                            valueRange = 50f..100f,
                            modifier = Modifier.height(28.dp),
                            colors = SliderDefaults.colors(
                                thumbColor = DarkroomAccent,
                                activeTrackColor = DarkroomAccent,
                                inactiveTrackColor = DarkroomBorder,
                            ),
                        )
                    }
                }

                HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                SectionLabel("OUTPUT")
                OptionRow(label = "Resolution") {
                    SegmentChip("Full", maxDimension == 0) { maxDimension = 0 }
                    SegmentChip("4096 px", maxDimension == 4096) { maxDimension = 4096 }
                    SegmentChip("2048 px", maxDimension == 2048) { maxDimension = 2048 }
                }
                OptionRow(label = "Color Space") {
                    SegmentChip("sRGB", !displayP3) { displayP3 = false }
                    SegmentChip("Display P3", displayP3) { displayP3 = true }
                }

                HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                SectionLabel("METADATA")
                ToggleRow("Keep EXIF metadata", keepMetadata) { keepMetadata = it }
                if (keepMetadata) {
                    ToggleRow("Strip GPS location", stripLocation) { stripLocation = it }
                }

                if (isExporting) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                            Text("Exporting…", color = DarkroomTextSecondary, fontSize = 12.sp)
                            Text("${(exportProgress * 100).toInt()}%", color = DarkroomAccent, fontSize = 11.5.sp, fontFamily = FontFamily.Monospace)
                        }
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
                        fontSize = 12.5.sp,
                        fontWeight = FontWeight.Medium,
                    )
                }
            }

            // Footer bar
            if (useDialog) {
                HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(DarkroomBackground.copy(alpha = 0.4f))
                        .padding(horizontal = 20.dp, vertical = 12.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        text = "Pictures/LightSpot",
                        color = DarkroomTextTertiary,
                        fontSize = 11.sp,
                        fontFamily = FontFamily.Monospace,
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                        TextButton(
                            onClick = onDismiss,
                            enabled = !isExporting,
                        ) {
                            Text("Cancel", color = DarkroomTextSecondary, fontSize = 12.5.sp)
                        }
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
                            colors = ButtonDefaults.buttonColors(
                                containerColor = DarkroomAccent,
                                contentColor = DarkroomBackground,
                            ),
                            shape = RoundedCornerShape(8.dp),
                            modifier = Modifier.height(36.dp),
                        ) {
                            Text(if (isExporting) "Saving…" else "Export", fontSize = 12.5.sp, fontWeight = FontWeight.SemiBold)
                        }
                    }
                }
            } else {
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
                        .padding(start = 20.dp, end = 20.dp, bottom = 28.dp)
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
    }

    if (useDialog) {
        Dialog(
            onDismissRequest = { if (!isExporting) onDismiss() },
            properties = DialogProperties(usePlatformDefaultWidth = false),
        ) {
            Column(
                modifier = Modifier
                    .padding(24.dp)
                    .widthIn(max = 450.dp)
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(DarkroomSurface)
                    .border(1.dp, DarkroomBorder, RoundedCornerShape(14.dp)),
            ) {
                body()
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
            body()
        }
    }
}

@Composable
private fun SectionLabel(text: String) {
    Text(
        text = text,
        color = DarkroomTextTertiary,
        fontSize = 9.5.sp,
        fontWeight = FontWeight.SemiBold,
        letterSpacing = 1.1.sp,
    )
}

@Composable
private fun OptionRow(label: String, content: @Composable () -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(label, color = DarkroomTextSecondary, fontSize = 12.5.sp)
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            content()
        }
    }
}

@Composable
private fun SegmentChip(text: String, selected: Boolean, onClick: () -> Unit) {
    Text(
        text = text,
        color = if (selected) DarkroomBackground else DarkroomTextPrimary,
        fontSize = 11.5.sp,
        fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
        modifier = Modifier
            .clip(RoundedCornerShape(7.dp))
            .background(if (selected) DarkroomAccent else DarkroomBackground)
            .border(1.dp, if (selected) DarkroomAccent else DarkroomBorder, RoundedCornerShape(7.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 11.dp, vertical = 6.dp),
    )
}

@Composable
private fun ToggleRow(label: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(label, color = DarkroomTextPrimary, fontSize = 12.5.sp)
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = DarkroomBackground,
                checkedTrackColor = DarkroomAccent,
                uncheckedThumbColor = DarkroomTextSecondary,
                uncheckedTrackColor = DarkroomBackground,
            ),
        )
    }
}
