package io.github.prateekthakur272.lightspot.ui.theme

import android.app.Activity
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.platform.LocalView
import androidx.core.view.WindowCompat

private val DarkroomColorScheme = darkColorScheme(
    primary = DarkroomAccent,
    onPrimary = DarkroomBackground,
    primaryContainer = DarkroomAccentDim,
    onPrimaryContainer = DarkroomTextPrimary,
    secondary = DarkroomTextSecondary,
    onSecondary = DarkroomBackground,
    secondaryContainer = DarkroomSurfaceElevated,
    onSecondaryContainer = DarkroomTextPrimary,
    tertiary = DarkroomSuccess,
    background = DarkroomBackground,
    onBackground = DarkroomTextPrimary,
    surface = DarkroomSurface,
    onSurface = DarkroomTextPrimary,
    surfaceVariant = DarkroomSurfaceElevated,
    onSurfaceVariant = DarkroomTextSecondary,
    outline = DarkroomBorder,
    outlineVariant = DarkroomSurfaceHover,
    error = DarkroomDanger,
    onError = DarkroomTextPrimary,
)

@Composable
fun LightSpotTheme(
    content: @Composable () -> Unit,
) {
    val view = LocalView.current
    if (!view.isInEditMode) {
        SideEffect {
            val window = (view.context as? Activity)?.window ?: return@SideEffect
            WindowCompat.getInsetsController(window, view).apply {
                isAppearanceLightStatusBars = false
                isAppearanceLightNavigationBars = false
            }
        }
    }

    MaterialTheme(
        colorScheme = DarkroomColorScheme,
        typography = Typography,
        content = content,
    )
}
