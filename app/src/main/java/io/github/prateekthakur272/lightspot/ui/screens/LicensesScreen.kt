package io.github.prateekthakur272.lightspot.ui.screens

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.expandVertically
import androidx.compose.animation.shrinkVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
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
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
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
import io.github.prateekthakur272.lightspot.ui.components.AppIcons
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextTertiary

private data class LicenseEntry(
    val name: String,
    val version: String,
    val license: String,
    val url: String,
    val notice: String,
)

private val nativeLicenses = listOf(
    LicenseEntry(
        name = "LibRaw",
        version = "0.21.4",
        license = "LGPL-2.1",
        url = "https://github.com/LibRaw/LibRaw",
        notice = "Dual-licensed under LGPL-2.1 or CDDL-1.0. LightSpot uses LibRaw under LGPL-2.1. " +
            "GPL demosaic packs and RawSpeed/DNG SDK glue are not included. " +
            "Copyright and bundled-code notices (dcraw, DCB/FBDD, X3F) are included in third_party/LibRaw/COPYRIGHT.",
    ),
    LicenseEntry(
        name = "libpng",
        version = "1.6.47",
        license = "libpng License",
        url = "https://github.com/pnggroup/libpng",
        notice = "Permissive libpng license. Full text is shipped in engine/src/main/cpp/third_party/libpng/LICENSE. " +
            "Uses zlib provided by the Android NDK.",
    ),
    LicenseEntry(
        name = "libjpeg-turbo",
        version = "3.1.0",
        license = "IJG / BSD-3-Clause / zlib",
        url = "https://github.com/libjpeg-turbo/libjpeg-turbo",
        notice = "This software is based in part on the work of the Independent JPEG Group. " +
            "Licensed under IJG, Modified (3-clause) BSD, and zlib licenses. " +
            "Full texts are in engine/src/main/cpp/third_party/libjpeg-turbo/LICENSE.md and README.ijg.",
    ),
    LicenseEntry(
        name = "OpenCV",
        version = "4.13.0",
        license = "Apache-2.0",
        url = "https://opencv.org",
        notice = "Optional dependency linked when lightspot.opencv=true. Licensed under the Apache License, Version 2.0.",
    ),
)

private val androidLicenses = listOf(
    LicenseEntry(
        name = "Kotlin & Standard Library",
        version = "2.2.10",
        license = "Apache-2.0",
        url = "https://kotlinlang.org",
        notice = "Copyright JetBrains s.r.o. and Kotlin Programming Language contributors. Licensed under Apache-2.0.",
    ),
    LicenseEntry(
        name = "Jetpack Compose & Material 3",
        version = "BOM 2026.02.01",
        license = "Apache-2.0",
        url = "https://developer.android.com/compose",
        notice = "Copyright The Android Open Source Project. Licensed under the Apache License, Version 2.0.",
    ),
    LicenseEntry(
        name = "AndroidX Libraries",
        version = "Core / Lifecycle / Activity / AppCompat",
        license = "Apache-2.0",
        url = "https://developer.android.com/jetpack/androidx",
        notice = "Copyright The Android Open Source Project. Licensed under the Apache License, Version 2.0.",
    ),
    LicenseEntry(
        name = "Material Components for Android",
        version = "1.10.0",
        license = "Apache-2.0",
        url = "https://github.com/material-components/material-components-android",
        notice = "Copyright Google LLC. Licensed under the Apache License, Version 2.0.",
    ),
)

@Composable
fun LicensesScreen(
    onBack: () -> Unit,
) {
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
                            text = "Open Source Licenses",
                            color = DarkroomTextPrimary,
                            fontSize = 16.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Text(
                            text = "Third-party libraries & notices",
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
                LicenseGroup(title = "NATIVE ENGINE (C++20)", entries = nativeLicenses)
                LicenseGroup(title = "ANDROID & UI", entries = androidLicenses)

                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(12.dp))
                        .background(DarkroomSurface)
                        .border(1.dp, DarkroomBorder, RoundedCornerShape(12.dp))
                        .padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Text(
                        text = "FILM & CAMERA LOOKS",
                        color = DarkroomTextTertiary,
                        fontSize = 10.sp,
                        fontWeight = FontWeight.SemiBold,
                        letterSpacing = 1.1.sp,
                    )
                    Text(
                        text = "Camera and film look names describe original approximations created with LightSpot's own " +
                            "engine operations. They are not manufacturer colour science, profiles or LUTs, and are " +
                            "not affiliated with or endorsed by their respective trademark owners.",
                        color = DarkroomTextSecondary,
                        fontSize = 12.sp,
                        lineHeight = 18.sp,
                    )
                }

                Spacer(Modifier.height(12.dp))
            }
        }
    }
}

@Composable
private fun LicenseGroup(title: String, entries: List<LicenseEntry>) {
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
                .border(1.dp, DarkroomBorder, RoundedCornerShape(12.dp)),
        ) {
            entries.forEachIndexed { index, entry ->
                LicenseRow(entry)
                if (index < entries.lastIndex) {
                    HorizontalDivider(color = DarkroomBorder.copy(alpha = 0.55f))
                }
            }
        }
    }
}

@Composable
private fun LicenseRow(entry: LicenseEntry) {
    var expanded by remember(entry.name) { mutableStateOf(false) }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clickable { expanded = !expanded }
            .padding(horizontal = 16.dp, vertical = 14.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = entry.name,
                    color = DarkroomTextPrimary,
                    fontSize = 13.5.sp,
                    fontWeight = FontWeight.SemiBold,
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = entry.version,
                    color = DarkroomTextTertiary,
                    fontSize = 10.5.sp,
                    fontFamily = FontFamily.Monospace,
                )
            }
            Text(
                text = entry.license,
                color = DarkroomAccent,
                fontSize = 10.5.sp,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Medium,
                modifier = Modifier
                    .clip(RoundedCornerShape(5.dp))
                    .background(DarkroomBackground)
                    .border(1.dp, DarkroomBorder, RoundedCornerShape(5.dp))
                    .padding(horizontal = 8.dp, vertical = 3.dp),
            )
            Spacer(Modifier.width(8.dp))
            Icon(
                imageVector = if (expanded) AppIcons.ChevronUp else AppIcons.ChevronDown,
                contentDescription = if (expanded) "Collapse" else "Expand",
                tint = DarkroomTextTertiary,
                modifier = Modifier.size(16.dp),
            )
        }

        AnimatedVisibility(
            visible = expanded,
            enter = expandVertically(),
            exit = shrinkVertically(),
        ) {
            Column(
                modifier = Modifier.padding(top = 10.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Text(
                    text = entry.notice,
                    color = DarkroomTextSecondary,
                    fontSize = 12.sp,
                    lineHeight = 17.sp,
                )
                Text(
                    text = entry.url,
                    color = DarkroomAccent.copy(alpha = 0.85f),
                    fontSize = 10.5.sp,
                    fontFamily = FontFamily.Monospace,
                )
            }
        }
    }
}
