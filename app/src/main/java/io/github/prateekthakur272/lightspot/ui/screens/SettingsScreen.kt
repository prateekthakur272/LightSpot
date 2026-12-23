package io.github.prateekthakur272.lightspot.ui.screens

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import androidx.browser.customtabs.CustomTabColorSchemeParams
import androidx.browser.customtabs.CustomTabsIntent
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.prateekthakur272.engine.GpuMode
import io.github.prateekthakur272.engine.ImageFormat
import io.github.prateekthakur272.engine.LightSpotEngine
import io.github.prateekthakur272.lightspot.data.AppSettings
import io.github.prateekthakur272.lightspot.ui.components.AppIcons
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextTertiary
import org.json.JSONObject

@Composable
fun SettingsScreen(
    settings: AppSettings,
    cacheBytesUsed: Long,
    onUpdate: ((AppSettings) -> AppSettings) -> Unit,
    onClearCache: () -> Unit,
    onOpenLicenses: () -> Unit,
    onBack: () -> Unit,
) {
    val context = LocalContext.current
    val gpuAvailable = remember { runCatching { LightSpotEngine.gpuAvailable }.getOrDefault(false) }
    val gpuName = remember { runCatching { LightSpotEngine.gpuDeviceName }.getOrDefault("") }
    val engineSummary = remember {
        runCatching {
            val o = JSONObject(LightSpotEngine.buildInfo)
            buildList {
                if (o.optBoolean("raw")) add("RAW")
                if (o.optBoolean("png")) add("PNG")
                if (o.optBoolean("jpeg")) add("JPEG")
                if (o.optBoolean("vulkan")) add("Vulkan")
                if (o.optBoolean("opencv")) add("OpenCV")
            }.joinToString(" • ").ifBlank { "C++20 Engine" }
        }.getOrDefault("C++20 Engine")
    }
    val cacheMbUsed = remember(cacheBytesUsed) {
        String.format("%.1f MB", cacheBytesUsed / (1024f * 1024f))
    }

    Scaffold(
        containerColor = DarkroomBackground,
        topBar = {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(DarkroomSurface),
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(56.dp)
                        .padding(horizontal = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    IconButton(onClick = onBack, modifier = Modifier.size(40.dp)) {
                        Icon(
                            imageVector = AppIcons.Back,
                            contentDescription = "Back",
                            tint = DarkroomTextPrimary,
                            modifier = Modifier.size(21.dp),
                        )
                    }
                    Spacer(Modifier.width(4.dp))
                    Column {
                        Text(
                            text = "Settings",
                            color = DarkroomTextPrimary,
                            fontSize = 16.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Text(
                            text = "Offline Darkroom Preferences",
                            color = DarkroomTextTertiary,
                            fontSize = 10.5.sp,
                        )
                    }
                }
                HorizontalDivider(color = DarkroomBorder, thickness = 1.dp)
            }
        },
    ) { innerPadding ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPadding),
            contentAlignment = Alignment.TopCenter,
        ) {
            Column(
                modifier = Modifier
                    .widthIn(max = 720.dp)
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 18.dp, vertical = 20.dp),
                verticalArrangement = Arrangement.spacedBy(20.dp),
            ) {
                SettingsCard(title = "PERFORMANCE & ENGINE") {
                    SettingsRow(label = "GPU Acceleration (Vulkan)") {
                        SettingsChip("Auto", settings.gpuMode == GpuMode.AUTO) { onUpdate { it.copy(gpuMode = GpuMode.AUTO) } }
                        SettingsChip("Always", settings.gpuMode == GpuMode.ALWAYS) { onUpdate { it.copy(gpuMode = GpuMode.ALWAYS) } }
                        SettingsChip("Off", settings.gpuMode == GpuMode.OFF) { onUpdate { it.copy(gpuMode = GpuMode.OFF) } }
                    }
                    Text(
                        text = if (gpuAvailable) {
                            "Device: ${gpuName.ifBlank { "Vulkan GPU" }}"
                        } else {
                            "Vulkan GPU unavailable — renders use CPU."
                        },
                        color = DarkroomTextTertiary,
                        fontSize = 10.5.sp,
                        fontFamily = FontFamily.Monospace,
                    )

                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                    SettingsRow(label = "Drag Preview Resolution") {
                        SettingsChip("640 px", settings.interactivePreviewPx == 640) { onUpdate { it.copy(interactivePreviewPx = 640) } }
                        SettingsChip("800 px", settings.interactivePreviewPx == 800) { onUpdate { it.copy(interactivePreviewPx = 800) } }
                        SettingsChip("1024 px", settings.interactivePreviewPx == 1024) { onUpdate { it.copy(interactivePreviewPx = 1024) } }
                    }

                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                    SettingsRow(label = "Render Cache Limit") {
                        SettingsChip("128 MB", settings.cacheBudgetMb == 128) { onUpdate { it.copy(cacheBudgetMb = 128) } }
                        SettingsChip("256 MB", settings.cacheBudgetMb == 256) { onUpdate { it.copy(cacheBudgetMb = 256) } }
                        SettingsChip("512 MB", settings.cacheBudgetMb == 512) { onUpdate { it.copy(cacheBudgetMb = 512) } }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "Cache used: $cacheMbUsed",
                            color = DarkroomTextSecondary,
                            fontSize = 12.sp,
                            fontFamily = FontFamily.Monospace,
                        )
                        TextButton(onClick = onClearCache) {
                            Text("Clear Cache", color = DarkroomAccent, fontSize = 12.5.sp, fontWeight = FontWeight.Medium)
                        }
                    }
                }

                SettingsCard(title = "EDITOR") {
                    SettingsToggle(
                        label = "Show histogram by default",
                        checked = settings.showHistogramByDefault,
                        onCheckedChange = { v -> onUpdate { it.copy(showHistogramByDefault = v) } },
                    )
                }

                SettingsCard(title = "EXPORT DEFAULTS") {
                    SettingsRow(label = "Format") {
                        SettingsChip("JPEG", settings.defaultExportFormat == ImageFormat.JPEG) {
                            onUpdate { it.copy(defaultExportFormat = ImageFormat.JPEG) }
                        }
                        SettingsChip("PNG", settings.defaultExportFormat == ImageFormat.PNG) {
                            onUpdate { it.copy(defaultExportFormat = ImageFormat.PNG) }
                        }
                    }

                    if (settings.defaultExportFormat == ImageFormat.JPEG) {
                        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                Text("Default JPEG Quality", color = DarkroomTextSecondary, fontSize = 13.sp)
                                Text(
                                    "${settings.defaultJpegQuality}%",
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
                                value = settings.defaultJpegQuality.toFloat(),
                                onValueChange = { q -> onUpdate { it.copy(defaultJpegQuality = q.toInt()) } },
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
                    SettingsRow(label = "Resolution") {
                        SettingsChip("Full", settings.defaultExportMaxDimension == 0) {
                            onUpdate { it.copy(defaultExportMaxDimension = 0) }
                        }
                        SettingsChip("4096 px", settings.defaultExportMaxDimension == 4096) {
                            onUpdate { it.copy(defaultExportMaxDimension = 4096) }
                        }
                        SettingsChip("2048 px", settings.defaultExportMaxDimension == 2048) {
                            onUpdate { it.copy(defaultExportMaxDimension = 2048) }
                        }
                    }

                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                    SettingsRow(label = "Color Space") {
                        SettingsChip("sRGB", !settings.defaultDisplayP3) { onUpdate { it.copy(defaultDisplayP3 = false) } }
                        SettingsChip("Display P3", settings.defaultDisplayP3) { onUpdate { it.copy(defaultDisplayP3 = true) } }
                    }

                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                    SettingsToggle(
                        label = "Keep EXIF metadata",
                        checked = settings.defaultKeepMetadata,
                        onCheckedChange = { v -> onUpdate { it.copy(defaultKeepMetadata = v) } },
                    )
                    if (settings.defaultKeepMetadata) {
                        SettingsToggle(
                            label = "Strip GPS location",
                            checked = settings.defaultStripLocation,
                            onCheckedChange = { v -> onUpdate { it.copy(defaultStripLocation = v) } },
                        )
                    }
                }

                SettingsCard(title = "REPORT ISSUE", padded = false) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable {
                                openGitHubIssueTab(
                                    context = context,
                                    engineSummary = engineSummary,
                                    gpuAvailable = gpuAvailable,
                                    gpuName = gpuName,
                                )
                            }
                            .padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(
                            imageVector = AppIcons.BugReport,
                            contentDescription = null,
                            tint = DarkroomAccent,
                            modifier = Modifier.size(19.dp),
                        )
                        Spacer(Modifier.width(12.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Report a bug on GitHub",
                                color = DarkroomTextPrimary,
                                fontSize = 13.5.sp,
                                fontWeight = FontWeight.Medium,
                            )
                            Text(
                                text = "Opens issue form with device & engine details pre-filled",
                                color = DarkroomTextTertiary,
                                fontSize = 11.sp,
                            )
                        }
                        Spacer(Modifier.width(8.dp))
                        Text("Open →", color = DarkroomAccent, fontSize = 12.sp, fontWeight = FontWeight.Medium)
                    }
                }

                SettingsCard(title = "ABOUT", padded = false) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text("LightSpot", color = DarkroomTextPrimary, fontSize = 14.sp, fontWeight = FontWeight.SemiBold)
                            Text("v1.0.0", color = DarkroomAccent, fontSize = 11.5.sp, fontFamily = FontFamily.Monospace)
                        }
                        Text(engineSummary, color = DarkroomTextSecondary, fontSize = 11.sp, fontFamily = FontFamily.Monospace)
                        Text(
                            "100% offline. No cloud, no accounts, no tracking.",
                            color = DarkroomTextTertiary,
                            fontSize = 12.sp,
                        )
                    }
                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable {
                                openInCustomTab(context, Uri.parse("https://github.com/prateekthakur272/LightSpot"))
                            }
                            .padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Source code",
                                color = DarkroomTextPrimary,
                                fontSize = 13.sp,
                                fontWeight = FontWeight.Medium,
                            )
                            Text(
                                text = "github.com/prateekthakur272/LightSpot",
                                color = DarkroomTextTertiary,
                                fontSize = 10.5.sp,
                                fontFamily = FontFamily.Monospace,
                            )
                        }
                        Text("Open →", color = DarkroomAccent, fontSize = 12.sp, fontWeight = FontWeight.Medium)
                    }
                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable(onClick = onOpenLicenses)
                            .padding(horizontal = 16.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "Open source licenses",
                            color = DarkroomTextPrimary,
                            fontSize = 13.sp,
                            fontWeight = FontWeight.Medium,
                        )
                        Text("View →", color = DarkroomAccent, fontSize = 12.sp, fontWeight = FontWeight.Medium)
                    }
                }

                Spacer(Modifier.height(12.dp))
            }
        }
    }
}

@Composable
private fun SettingsCard(
    title: String,
    padded: Boolean = true,
    content: @Composable ColumnScope.() -> Unit,
) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = title,
            color = DarkroomTextTertiary,
            fontSize = 10.sp,
            fontWeight = FontWeight.SemiBold,
            letterSpacing = 1.2.sp,
            modifier = Modifier.padding(start = 4.dp),
        )
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(DarkroomSurface)
                .border(1.dp, DarkroomBorder, RoundedCornerShape(12.dp))
                .then(
                    if (padded) Modifier.padding(horizontal = 16.dp, vertical = 14.dp) else Modifier,
                ),
            verticalArrangement = if (padded) Arrangement.spacedBy(12.dp) else Arrangement.Top,
            content = content,
        )
    }
}

@Composable
private fun SettingsRow(label: String, content: @Composable () -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(label, color = DarkroomTextSecondary, fontSize = 13.sp, modifier = Modifier.weight(1f))
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            content()
        }
    }
}

@Composable
private fun SettingsChip(text: String, selected: Boolean, onClick: () -> Unit) {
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
            .padding(horizontal = 10.dp, vertical = 6.dp),
    )
}

@Composable
private fun SettingsToggle(label: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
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
                uncheckedTrackColor = DarkroomBackground,
            ),
        )
    }
}

private fun openGitHubIssueTab(
    context: Context,
    engineSummary: String,
    gpuAvailable: Boolean,
    gpuName: String,
) {
    val gpuLine = if (gpuAvailable) gpuName.ifBlank { "Vulkan GPU" } else "Unavailable (CPU)"
    val body = buildString {
        appendLine("## What happened")
        appendLine("<!-- Describe the bug or issue clearly. -->")
        appendLine()
        appendLine("## Steps to reproduce")
        appendLine("1. ")
        appendLine("2. ")
        appendLine("3. ")
        appendLine()
        appendLine("## Expected behavior")
        appendLine("<!-- What did you expect to happen? -->")
        appendLine()
        appendLine("## Environment")
        appendLine("- **App:** LightSpot v1.0.0")
        appendLine("- **Device:** ${Build.MANUFACTURER} ${Build.MODEL}")
        appendLine("- **Android:** ${Build.VERSION.RELEASE} (SDK ${Build.VERSION.SDK_INT})")
        appendLine("- **Engine:** $engineSummary")
        appendLine("- **GPU:** $gpuLine")
        appendLine()
        appendLine("## Additional context")
        appendLine("<!-- Add screenshots, sample format (JPEG/PNG/DNG/RAW), or logs if relevant. -->")
    }

    val uri = Uri.parse("https://github.com/prateekthakur272/LightSpot/issues/new")
        .buildUpon()
        .appendQueryParameter("labels", "bug")
        .appendQueryParameter("title", "[Bug] ")
        .appendQueryParameter("body", body)
        .build()

    openInCustomTab(context, uri)
}

private fun openInCustomTab(context: Context, uri: Uri) {
    val colors = CustomTabColorSchemeParams.Builder()
        .setToolbarColor(DarkroomSurface.toArgb())
        .setNavigationBarColor(DarkroomBackground.toArgb())
        .build()

    val customTabsIntent = CustomTabsIntent.Builder()
        .setDefaultColorSchemeParams(colors)
        .setColorScheme(CustomTabsIntent.COLOR_SCHEME_DARK)
        .setShowTitle(true)
        .build()

    runCatching {
        customTabsIntent.launchUrl(context, uri)
    }.onFailure {
        runCatching {
            context.startActivity(Intent(Intent.ACTION_VIEW, uri))
        }
    }
}
