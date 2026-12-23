package io.github.prateekthakur272.lightspot.ui.screens

import android.graphics.Bitmap
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.github.prateekthakur272.lightspot.data.EditProject
import io.github.prateekthakur272.lightspot.data.ProjectStore
import io.github.prateekthakur272.lightspot.engine.EditDocumentHelper
import io.github.prateekthakur272.lightspot.ui.components.AppIcons
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomAccent
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBackground
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurface
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomSurfaceElevated
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextPrimary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextSecondary
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomTextTertiary
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

@Composable
fun HomeScreen(
    projects: List<EditProject>,
    store: ProjectStore,
    isLoading: Boolean,
    errorMessage: String?,
    onPickPhoto: () -> Unit,
    onOpenRawOrFile: () -> Unit,
    onOpenSettings: () -> Unit,
    onOpenProject: (EditProject) -> Unit,
    onDeleteProject: (EditProject) -> Unit,
    onDismissError: () -> Unit,
) {
    var showImportMenu by remember { mutableStateOf(false) }

    Scaffold(
        containerColor = DarkroomBackground,
        topBar = {
            Column(modifier = Modifier.fillMaxWidth().background(DarkroomSurface)) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(60.dp)
                        .padding(start = 18.dp, end = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(
                        modifier = Modifier
                            .weight(1f)
                            .padding(end = 8.dp),
                    ) {
                        Text(
                            text = "LIGHTSPOT",
                            color = DarkroomAccent,
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold,
                            letterSpacing = 1.8.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        Text(
                            text = "Offline Darkroom",
                            color = DarkroomTextTertiary,
                            fontSize = 11.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                    Box(
                        modifier = Modifier
                            .size(36.dp)
                            .clip(RoundedCornerShape(8.dp))
                            .background(DarkroomBackground)
                            .border(1.dp, DarkroomBorder, RoundedCornerShape(8.dp))
                            .clickable(onClick = onOpenSettings),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = AppIcons.Settings,
                            contentDescription = "Settings",
                            tint = DarkroomTextSecondary,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    Spacer(Modifier.width(8.dp))
                    Box {
                        Button(
                            onClick = { showImportMenu = true },
                            colors = ButtonDefaults.buttonColors(
                                containerColor = DarkroomAccent,
                                contentColor = DarkroomBackground,
                            ),
                            shape = RoundedCornerShape(8.dp),
                            contentPadding = PaddingValues(horizontal = 14.dp, vertical = 0.dp),
                            modifier = Modifier.height(36.dp),
                        ) {
                            Icon(
                                imageVector = AppIcons.Add,
                                contentDescription = null,
                                modifier = Modifier.size(16.dp),
                            )
                            Spacer(Modifier.width(5.dp))
                            Text("Import", fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                        }
                        DropdownMenu(
                            expanded = showImportMenu,
                            onDismissRequest = { showImportMenu = false },
                            containerColor = DarkroomSurfaceElevated,
                            border = BorderStroke(1.dp, DarkroomBorder),
                        ) {
                            DropdownMenuItem(
                                text = {
                                    Column {
                                        Text("Library", color = DarkroomTextPrimary, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
                                        Text("Photos & RAW from gallery", color = DarkroomTextTertiary, fontSize = 10.5.sp)
                                    }
                                },
                                leadingIcon = {
                                    Icon(AppIcons.Frame, contentDescription = null, tint = DarkroomAccent, modifier = Modifier.size(18.dp))
                                },
                                onClick = {
                                    showImportMenu = false
                                    onPickPhoto()
                                },
                            )
                            DropdownMenuItem(
                                text = {
                                    Column {
                                        Text("Files", color = DarkroomTextPrimary, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
                                        Text("Browse photos & RAW files", color = DarkroomTextTertiary, fontSize = 10.5.sp)
                                    }
                                },
                                leadingIcon = {
                                    Icon(AppIcons.Folder, contentDescription = null, tint = DarkroomAccent, modifier = Modifier.size(18.dp))
                                },
                                onClick = {
                                    showImportMenu = false
                                    onOpenRawOrFile()
                                },
                            )
                        }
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
        ) {
            Column(modifier = Modifier.fillMaxSize()) {
                if (errorMessage != null) {
                    Surface(
                        color = Color(0xFF3A1F1F),
                        shape = RoundedCornerShape(10.dp),
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 16.dp, vertical = 10.dp),
                    ) {
                        Row(
                            modifier = Modifier.padding(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = errorMessage,
                                color = DarkroomTextPrimary,
                                fontSize = 13.sp,
                                modifier = Modifier.weight(1f),
                            )
                            IconButton(onClick = onDismissError, modifier = Modifier.size(28.dp)) {
                                Icon(
                                    imageVector = AppIcons.Close,
                                    contentDescription = "Dismiss",
                                    tint = DarkroomTextSecondary,
                                    modifier = Modifier.size(16.dp),
                                )
                            }
                        }
                    }
                }

                if (projects.isEmpty()) {
                    EmptyGalleryState(
                        onPickPhoto = onPickPhoto,
                        onOpenRawOrFile = onOpenRawOrFile,
                    )
                } else {
                    // Clean gallery section header
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 18.dp, vertical = 14.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "RECENT EDITS",
                            color = DarkroomTextTertiary,
                            fontSize = 10.5.sp,
                            fontWeight = FontWeight.SemiBold,
                            letterSpacing = 1.2.sp,
                        )
                        Text(
                            text = "${projects.size} ${if (projects.size == 1) "project" else "projects"}",
                            color = DarkroomTextSecondary,
                            fontSize = 10.5.sp,
                            fontFamily = FontFamily.Monospace,
                            modifier = Modifier
                                .clip(RoundedCornerShape(5.dp))
                                .background(DarkroomSurface)
                                .border(1.dp, DarkroomBorder, RoundedCornerShape(5.dp))
                                .padding(horizontal = 8.dp, vertical = 2.dp),
                        )
                    }

                    // Editorial full-bleed 4:5 photo cards
                    LazyVerticalGrid(
                        columns = GridCells.Adaptive(minSize = 164.dp),
                        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 24.dp),
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                        verticalArrangement = Arrangement.spacedBy(12.dp),
                        modifier = Modifier.fillMaxSize(),
                    ) {
                        items(projects, key = { it.id }) { project ->
                            val thumb = remember(project.thumbnailPath, project.updatedAtMs) {
                                store.loadThumbnail(project.thumbnailPath)
                            }
                            ProjectCard(
                                project = project,
                                thumbnail = thumb,
                                onClick = { onOpenProject(project) },
                                onDelete = { onDeleteProject(project) },
                            )
                        }
                    }
                }
            }

            if (isLoading) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(Color.Black.copy(alpha = 0.65f)),
                    contentAlignment = Alignment.Center,
                ) {
                    Column(horizontalAlignment = Alignment.CenterHorizontally) {
                        CircularProgressIndicator(color = DarkroomAccent)
                        Spacer(Modifier.height(12.dp))
                        Text("Opening photo…", color = DarkroomTextPrimary, fontSize = 14.sp)
                    }
                }
            }
        }
    }
}

@Composable
private fun EmptyGalleryState(
    onPickPhoto: () -> Unit,
    onOpenRawOrFile: () -> Unit,
) {
    Box(
        modifier = Modifier
            .fillMaxSize()
            .padding(32.dp),
        contentAlignment = Alignment.Center,
    ) {
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Box(
                modifier = Modifier
                    .size(72.dp)
                    .clip(RoundedCornerShape(20.dp))
                    .background(DarkroomSurfaceElevated)
                    .border(1.dp, DarkroomBorder, RoundedCornerShape(20.dp)),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = AppIcons.Auto,
                    contentDescription = null,
                    tint = DarkroomAccent,
                    modifier = Modifier.size(30.dp),
                )
            }
            Spacer(Modifier.height(20.dp))
            Text(
                text = "Your offline darkroom",
                color = DarkroomTextPrimary,
                style = MaterialTheme.typography.titleLarge,
                fontWeight = FontWeight.SemiBold,
            )
            Spacer(Modifier.height(8.dp))
            Text(
                text = "Import JPEG, PNG, or camera RAW (DNG, CR2, NEF, ARW, RW2) to start editing non-destructively.",
                color = DarkroomTextSecondary,
                fontSize = 13.5.sp,
                lineHeight = 20.sp,
                textAlign = TextAlign.Center,
            )
            Spacer(Modifier.height(24.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Button(
                    onClick = onPickPhoto,
                    colors = ButtonDefaults.buttonColors(
                        containerColor = DarkroomAccent,
                        contentColor = DarkroomBackground,
                    ),
                    shape = RoundedCornerShape(9.dp),
                ) {
                    Icon(AppIcons.Frame, contentDescription = null, modifier = Modifier.size(17.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("Library", fontWeight = FontWeight.SemiBold)
                }
                OutlinedButton(
                    onClick = onOpenRawOrFile,
                    shape = RoundedCornerShape(9.dp),
                    border = BorderStroke(1.dp, DarkroomBorder),
                ) {
                    Icon(AppIcons.Folder, contentDescription = null, tint = DarkroomTextPrimary, modifier = Modifier.size(17.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("Files", color = DarkroomTextPrimary)
                }
            }
        }
    }
}

@Composable
private fun ProjectCard(
    project: EditProject,
    thumbnail: Bitmap?,
    onClick: () -> Unit,
    onDelete: () -> Unit,
) {
    val editCount = remember(project.editJson) {
        EditDocumentHelper.parseNodes(project.editJson).count { it.enabled }
    }
    val dateLabel = remember(project.updatedAtMs) {
        SimpleDateFormat("MMM d, HH:mm", Locale.getDefault()).format(Date(project.updatedAtMs))
    }

    Box(
        modifier = Modifier
            .fillMaxWidth()
            .aspectRatio(4f / 5f)
            .clip(RoundedCornerShape(12.dp))
            .background(DarkroomSurfaceElevated)
            .border(1.dp, DarkroomBorder, RoundedCornerShape(12.dp))
            .clickable(onClick = onClick),
    ) {
        // Full-bleed edge-to-edge photo
        if (thumbnail != null && !thumbnail.isRecycled) {
            Image(
                bitmap = thumbnail.asImageBitmap(),
                contentDescription = project.displayName,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize(),
            )
        }

        // Top badges (RAW left, active edits pill right)
        if (project.isRaw) {
            Text(
                text = "RAW",
                color = DarkroomBackground,
                fontSize = 9.sp,
                fontWeight = FontWeight.Bold,
                letterSpacing = 0.6.sp,
                modifier = Modifier
                    .align(Alignment.TopStart)
                    .padding(10.dp)
                    .clip(RoundedCornerShape(5.dp))
                    .background(DarkroomAccent)
                    .padding(horizontal = 6.dp, vertical = 2.dp),
            )
        }
        if (editCount > 0) {
            Row(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(10.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(Color.Black.copy(alpha = 0.62f))
                    .border(1.dp, Color.White.copy(alpha = 0.12f), RoundedCornerShape(12.dp))
                    .padding(horizontal = 7.dp, vertical = 3.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Box(
                    modifier = Modifier
                        .size(5.dp)
                        .clip(CircleShape)
                        .background(DarkroomAccent),
                )
                Text(
                    text = "$editCount",
                    color = Color.White,
                    fontSize = 10.sp,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.SemiBold,
                )
            }
        }

        // Bottom dark gradient overlay with crisp metadata & delete icon
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .align(Alignment.BottomCenter)
                .background(
                    Brush.verticalGradient(
                        colors = listOf(Color.Transparent, Color.Black.copy(alpha = 0.86f)),
                    ),
                )
                .padding(start = 11.dp, end = 4.dp, top = 28.dp, bottom = 8.dp),
            verticalAlignment = Alignment.Bottom,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = project.displayName.substringBeforeLast('.'),
                    color = Color.White,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Spacer(Modifier.height(1.dp))
                Text(
                    text = "$dateLabel • ${project.width}×${project.height}",
                    color = Color.White.copy(alpha = 0.72f),
                    fontSize = 9.5.sp,
                    fontFamily = FontFamily.Monospace,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            IconButton(onClick = onDelete, modifier = Modifier.size(30.dp)) {
                Icon(
                    imageVector = AppIcons.Delete,
                    contentDescription = "Delete project",
                    tint = Color.White.copy(alpha = 0.72f),
                    modifier = Modifier.size(15.dp),
                )
            }
        }
    }
}
