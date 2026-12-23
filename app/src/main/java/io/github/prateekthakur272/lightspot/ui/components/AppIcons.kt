package io.github.prateekthakur272.lightspot.ui.components

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

/** Lightweight vector icons with zero external icon-pack dependency. */
object AppIcons {
    private fun icon(name: String, block: ImageVector.Builder.() -> Unit): ImageVector =
        ImageVector.Builder(
            name = name,
            defaultWidth = 24.dp,
            defaultHeight = 24.dp,
            viewportWidth = 24f,
            viewportHeight = 24f,
        ).apply(block).build()

    private fun ImageVector.Builder.stroke(d: String) {
        path(
            fill = null,
            stroke = SolidColor(Color.White),
            strokeLineWidth = 1.8f,
            strokeLineCap = StrokeCap.Round,
            strokeLineJoin = StrokeJoin.Round,
        ) {
            // parsed manually via specific helpers below
        }
    }

    val Add: ImageVector by lazy {
        icon("Add") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(12f, 5f); lineTo(12f, 19f)
                moveTo(5f, 12f); lineTo(19f, 12f)
            }
        }
    }

    val Back: ImageVector by lazy {
        icon("Back") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(15f, 6f); lineTo(9f, 12f); lineTo(15f, 18f)
            }
        }
    }

    val Undo: ImageVector by lazy {
        icon("Undo") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.9f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(8f, 9f); lineTo(4f, 13f); lineTo(8f, 17f)
                moveTo(4f, 13f); lineTo(15f, 13f)
                curveTo(18f, 13f, 20f, 15f, 20f, 17.5f)
            }
        }
    }

    val Redo: ImageVector by lazy {
        icon("Redo") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.9f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(16f, 9f); lineTo(20f, 13f); lineTo(16f, 17f)
                moveTo(20f, 13f); lineTo(9f, 13f)
                curveTo(6f, 13f, 4f, 15f, 4f, 17.5f)
            }
        }
    }

    val Layers: ImageVector by lazy {
        icon("Layers") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 4f); lineTo(21f, 8.5f); lineTo(12f, 13f); lineTo(3f, 8.5f); close()
                moveTo(3f, 12.5f); lineTo(12f, 17f); lineTo(21f, 12.5f)
                moveTo(3f, 16.5f); lineTo(12f, 21f); lineTo(21f, 16.5f)
            }
        }
    }

    val Export: ImageVector by lazy {
        icon("Export") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.9f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 15f); lineTo(12f, 4f)
                moveTo(8f, 8f); lineTo(12f, 4f); lineTo(16f, 8f)
                moveTo(5f, 14f); lineTo(5f, 19f); lineTo(19f, 19f); lineTo(19f, 14f)
            }
        }
    }

    val Compare: ImageVector by lazy {
        icon("Compare") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 3f); lineTo(12f, 21f)
                moveTo(9f, 6f); lineTo(5f, 6f); lineTo(5f, 18f); lineTo(9f, 18f)
                moveTo(15f, 6f); lineTo(19f, 6f); lineTo(19f, 18f); lineTo(15f, 18f)
            }
        }
    }

    val Histogram: ImageVector by lazy {
        icon("Histogram") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(3f, 19f); lineTo(21f, 19f)
                moveTo(5f, 19f); lineTo(5f, 14f)
                moveTo(9f, 19f); lineTo(9f, 9f)
                moveTo(13f, 19f); lineTo(13f, 6f)
                moveTo(17f, 19f); lineTo(17f, 11f)
                moveTo(20f, 19f); lineTo(20f, 15f)
            }
        }
    }

    val Delete: ImageVector by lazy {
        icon("Delete") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 7f); lineTo(20f, 7f)
                moveTo(9f, 7f); lineTo(9f, 4f); lineTo(15f, 4f); lineTo(15f, 7f)
                moveTo(6f, 7f); lineTo(7f, 20f); lineTo(17f, 20f); lineTo(18f, 7f)
            }
        }
    }

    val Check: ImageVector by lazy {
        icon("Check") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(5f, 12.5f); lineTo(9.5f, 17f); lineTo(19f, 7f)
            }
        }
    }

    val Close: ImageVector by lazy {
        icon("Close") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(6f, 6f); lineTo(18f, 18f)
                moveTo(18f, 6f); lineTo(6f, 18f)
            }
        }
    }

    val Eye: ImageVector by lazy {
        icon("Eye") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(2.5f, 12f)
                curveTo(5f, 7.5f, 8.5f, 5.5f, 12f, 5.5f)
                curveTo(15.5f, 5.5f, 19f, 7.5f, 21.5f, 12f)
                curveTo(19f, 16.5f, 15.5f, 18.5f, 12f, 18.5f)
                curveTo(8.5f, 18.5f, 5f, 16.5f, 2.5f, 12f)
                close()
                moveTo(12f, 9.5f)
                arcTo(2.5f, 2.5f, 0f, true, true, 11.99f, 9.5f)
            }
        }
    }

    val EyeOff: ImageVector by lazy {
        icon("EyeOff") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(3f, 3f); lineTo(21f, 21f)
                moveTo(9.8f, 5.9f)
                curveTo(10.5f, 5.6f, 11.2f, 5.5f, 12f, 5.5f)
                curveTo(15.5f, 5.5f, 19f, 7.5f, 21.5f, 12f)
                curveTo(20.6f, 13.6f, 19.4f, 15f, 18f, 16f)
                moveTo(6f, 8f)
                curveTo(4.6f, 9f, 3.4f, 10.4f, 2.5f, 12f)
                curveTo(5f, 16.5f, 8.5f, 18.5f, 12f, 18.5f)
                curveTo(13f, 18.5f, 14f, 18.3f, 15f, 17.9f)
            }
        }
    }

    val Auto: ImageVector by lazy {
        icon("Auto") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 3f); lineTo(13.8f, 8.6f); lineTo(19.5f, 10.5f)
                lineTo(13.8f, 12.4f); lineTo(12f, 18f); lineTo(10.2f, 12.4f)
                lineTo(4.5f, 10.5f); lineTo(10.2f, 8.6f); close()
                moveTo(19f, 16.5f); lineTo(19f, 20.5f)
                moveTo(17f, 18.5f); lineTo(21f, 18.5f)
            }
        }
    }

    val Folder: ImageVector by lazy {
        icon("Folder") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(3f, 7f); lineTo(9f, 7f); lineTo(11f, 9.5f)
                lineTo(21f, 9.5f); lineTo(21f, 19f); lineTo(3f, 19f); close()
            }
        }
    }

    val Reset: ImageVector by lazy {
        icon("Reset") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 12f)
                arcTo(8f, 8f, 0f, true, true, 6.3f, 17.7f)
                moveTo(4f, 7f); lineTo(4f, 12f); lineTo(9f, 12f)
            }
        }
    }

    val Settings: ImageVector by lazy {
        icon("Settings") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 9f); arcTo(3f, 3f, 0f, true, true, 11.99f, 9f)
                moveTo(12f, 3f); lineTo(12f, 5.2f)
                moveTo(12f, 18.8f); lineTo(12f, 21f)
                moveTo(3f, 12f); lineTo(5.2f, 12f)
                moveTo(18.8f, 12f); lineTo(21f, 12f)
                moveTo(5.6f, 5.6f); lineTo(7.2f, 7.2f)
                moveTo(16.8f, 16.8f); lineTo(18.4f, 18.4f)
                moveTo(18.4f, 5.6f); lineTo(16.8f, 7.2f)
                moveTo(7.2f, 16.8f); lineTo(5.6f, 18.4f)
                moveTo(12f, 5.5f); arcTo(6.5f, 6.5f, 0f, true, true, 11.99f, 5.5f)
            }
        }
    }

    val BugReport: ImageVector by lazy {
        icon("BugReport") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(9f, 7f); curveTo(9f, 5.3f, 10.3f, 4f, 12f, 4f); curveTo(13.7f, 4f, 15f, 5.3f, 15f, 7f)
                moveTo(7f, 9.5f); lineTo(17f, 9.5f); lineTo(16.5f, 15.5f)
                curveTo(16.3f, 18f, 14.3f, 20f, 12f, 20f)
                curveTo(9.7f, 20f, 7.7f, 18f, 7.5f, 15.5f); close()
                moveTo(12f, 9.5f); lineTo(12f, 20f)
                moveTo(4f, 9f); lineTo(7f, 10.5f)
                moveTo(20f, 9f); lineTo(17f, 10.5f)
                moveTo(3.5f, 14f); lineTo(7.2f, 14f)
                moveTo(20.5f, 14f); lineTo(16.8f, 14f)
                moveTo(4.5f, 19f); lineTo(7.8f, 17f)
                moveTo(19.5f, 19f); lineTo(16.2f, 17f)
            }
        }
    }

    val DragHandle: ImageVector by lazy {
        icon("DragHandle") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.9f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(5f, 8f); lineTo(19f, 8f)
                moveTo(5f, 12f); lineTo(19f, 12f)
                moveTo(5f, 16f); lineTo(19f, 16f)
            }
        }
    }

    val ChevronUp: ImageVector by lazy {
        icon("ChevronUp") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(6f, 15f); lineTo(12f, 9f); lineTo(18f, 15f)
            }
        }
    }

    val ChevronDown: ImageVector by lazy {
        icon("ChevronDown") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(6f, 9f); lineTo(12f, 15f); lineTo(18f, 9f)
            }
        }
    }

    // --- Tool Icons ---

    val Brightness: ImageVector by lazy {
        icon("Brightness") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(12f, 8f); arcTo(4f, 4f, 0f, true, true, 11.99f, 8f)
                moveTo(12f, 2.5f); lineTo(12f, 5f)
                moveTo(12f, 19f); lineTo(12f, 21.5f)
                moveTo(2.5f, 12f); lineTo(5f, 12f)
                moveTo(19f, 12f); lineTo(21.5f, 12f)
                moveTo(5.3f, 5.3f); lineTo(7.1f, 7.1f)
                moveTo(16.9f, 16.9f); lineTo(18.7f, 18.7f)
                moveTo(18.7f, 5.3f); lineTo(16.9f, 7.1f)
                moveTo(7.1f, 16.9f); lineTo(5.3f, 18.7f)
            }
        }
    }

    val Exposure: ImageVector by lazy {
        icon("Exposure") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                // Rounded square with diagonal and +/-
                moveTo(6f, 4f); lineTo(18f, 4f)
                curveTo(19.1f, 4f, 20f, 4.9f, 20f, 6f)
                lineTo(20f, 18f)
                curveTo(20f, 19.1f, 19.1f, 20f, 18f, 20f)
                lineTo(6f, 20f)
                curveTo(4.9f, 20f, 4f, 19.1f, 4f, 18f)
                lineTo(4f, 6f)
                curveTo(4f, 4.9f, 4.9f, 4f, 6f, 4f)
                close()
                moveTo(5f, 19f); lineTo(19f, 5f)
                // + in top-left
                moveTo(6.5f, 8.5f); lineTo(10.5f, 8.5f)
                moveTo(8.5f, 6.5f); lineTo(8.5f, 10.5f)
                // - in bottom-right
                moveTo(13.5f, 15.5f); lineTo(17.5f, 15.5f)
            }
        }
    }

    val Contrast: ImageVector by lazy {
        icon("Contrast") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
            ) {
                moveTo(12f, 3.5f); arcTo(8.5f, 8.5f, 0f, true, true, 11.99f, 3.5f)
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(12f, 3.5f); arcTo(8.5f, 8.5f, 0f, false, true, 12f, 20.5f); close()
            }
        }
    }

    val WhiteBalance: ImageVector by lazy {
        icon("WhiteBalance") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(10f, 5f)
                curveTo(10f, 3.9f, 10.9f, 3f, 12f, 3f)
                curveTo(13.1f, 3f, 14f, 3.9f, 14f, 5f)
                lineTo(14f, 13.5f)
                arcTo(3.5f, 3.5f, 0f, true, true, 10f, 13.5f)
                close()
                moveTo(12f, 9f); lineTo(12f, 16.5f)
            }
        }
    }

    val ColorPalette: ImageVector by lazy {
        icon("ColorPalette") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 3.5f)
                curveTo(12f, 3.5f, 6f, 10f, 6f, 14.5f)
                arcTo(6f, 6f, 0f, true, false, 18f, 14.5f)
                curveTo(18f, 10f, 12f, 3.5f, 12f, 3.5f)
                close()
            }
        }
    }

    val Sliders: ImageVector by lazy {
        icon("Sliders") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(4f, 7f); lineTo(8f, 7f); moveTo(12f, 7f); lineTo(20f, 7f)
                moveTo(10f, 5f); arcTo(2f, 2f, 0f, true, true, 9.99f, 5f)
                moveTo(4f, 12f); lineTo(13f, 12f); moveTo(17f, 12f); lineTo(20f, 12f)
                moveTo(15f, 10f); arcTo(2f, 2f, 0f, true, true, 14.99f, 10f)
                moveTo(4f, 17f); lineTo(7f, 17f); moveTo(11f, 17f); lineTo(20f, 17f)
                moveTo(9f, 15f); arcTo(2f, 2f, 0f, true, true, 8.99f, 15f)
            }
        }
    }

    val ColorGrading: ImageVector by lazy {
        icon("ColorGrading") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.6f,
            ) {
                moveTo(12f, 4.5f); arcTo(4.2f, 4.2f, 0f, true, true, 11.99f, 4.5f)
                moveTo(8.5f, 11f); arcTo(4.2f, 4.2f, 0f, true, true, 8.49f, 11f)
                moveTo(15.5f, 11f); arcTo(4.2f, 4.2f, 0f, true, true, 15.49f, 11f)
            }
        }
    }

    val Curve: ImageVector by lazy {
        icon("Curve") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(4f, 20f); lineTo(20f, 20f)
                moveTo(5f, 19f)
                curveTo(10f, 19f, 10f, 5f, 19f, 5f)
            }
        }
    }

    val Sharpen: ImageVector by lazy {
        icon("Sharpen") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 4f); lineTo(20.5f, 19f); lineTo(3.5f, 19f); close()
            }
        }
    }

    val Clarity: ImageVector by lazy {
        icon("Clarity") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 3f); lineTo(20f, 12f); lineTo(12f, 21f); lineTo(4f, 12f); close()
                moveTo(12f, 7f); lineTo(16f, 12f); lineTo(12f, 17f); lineTo(8f, 12f); close()
            }
        }
    }

    val Dehaze: ImageVector by lazy {
        icon("Dehaze") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(4f, 8f); lineTo(20f, 8f)
                moveTo(6f, 12f); lineTo(18f, 12f)
                moveTo(4f, 16f); lineTo(20f, 16f)
            }
        }
    }

    val Denoise: ImageVector by lazy {
        icon("Denoise") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2.4f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(6f, 6f); lineTo(6.01f, 6f)
                moveTo(12f, 6f); lineTo(12.01f, 6f)
                moveTo(18f, 6f); lineTo(18.01f, 6f)
                moveTo(9f, 12f); lineTo(9.01f, 12f)
                moveTo(15f, 12f); lineTo(15.01f, 12f)
                moveTo(6f, 18f); lineTo(6.01f, 18f)
                moveTo(12f, 18f); lineTo(12.01f, 18f)
                moveTo(18f, 18f); lineTo(18.01f, 18f)
            }
        }
    }

    val Vignette: ImageVector by lazy {
        icon("Vignette") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(3.5f, 5.5f); lineTo(20.5f, 5.5f); lineTo(20.5f, 18.5f); lineTo(3.5f, 18.5f); close()
                moveTo(12f, 8f); arcTo(5f, 4f, 0f, true, true, 11.99f, 8f)
            }
        }
    }

    val Film: ImageVector by lazy {
        icon("Film") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4.5f); lineTo(20f, 4.5f); lineTo(20f, 19.5f); lineTo(4f, 19.5f); close()
                moveTo(8f, 4.5f); lineTo(8f, 19.5f)
                moveTo(16f, 4.5f); lineTo(16f, 19.5f)
                moveTo(4f, 9.5f); lineTo(8f, 9.5f)
                moveTo(4f, 14.5f); lineTo(8f, 14.5f)
                moveTo(16f, 9.5f); lineTo(20f, 9.5f)
                moveTo(16f, 14.5f); lineTo(20f, 14.5f)
            }
        }
    }

    val Crop: ImageVector by lazy {
        icon("Crop") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.9f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(7f, 3f); lineTo(7f, 17f); lineTo(21f, 17f)
                moveTo(3f, 7f); lineTo(17f, 7f); lineTo(17f, 21f)
            }
        }
    }

    val Rotate: ImageVector by lazy {
        icon("Rotate") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(20f, 12f); arcTo(8f, 8f, 0f, true, false, 17.6f, 17.6f)
                moveTo(20f, 7f); lineTo(20f, 12f); lineTo(15f, 12f)
            }
        }
    }

    val Straighten: ImageVector by lazy {
        icon("Straighten") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(3f, 12f); lineTo(21f, 12f)
                moveTo(7f, 8.5f); lineTo(7f, 12f)
                moveTo(12f, 7f); lineTo(12f, 12f)
                moveTo(17f, 8.5f); lineTo(17f, 12f)
            }
        }
    }

    val Perspective: ImageVector by lazy {
        icon("Perspective") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(6.5f, 5f); lineTo(17.5f, 5f); lineTo(20.5f, 19f); lineTo(3.5f, 19f); close()
            }
        }
    }

    val Expand: ImageVector by lazy {
        icon("Expand") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(9f, 4f); lineTo(4f, 4f); lineTo(4f, 9f)
                moveTo(15f, 4f); lineTo(20f, 4f); lineTo(20f, 9f)
                moveTo(9f, 20f); lineTo(4f, 20f); lineTo(4f, 15f)
                moveTo(15f, 20f); lineTo(20f, 20f); lineTo(20f, 15f)
            }
        }
    }

    val Lens: ImageVector by lazy {
        icon("Lens") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(12f, 3.5f); arcTo(8.5f, 8.5f, 0f, true, true, 11.99f, 3.5f)
                moveTo(12f, 8f); arcTo(4f, 4f, 0f, true, true, 11.99f, 8f)
            }
        }
    }

    val Frame: ImageVector by lazy {
        icon("Frame") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(20f, 4f); lineTo(20f, 20f); lineTo(4f, 20f); close()
                moveTo(7.5f, 7.5f); lineTo(16.5f, 7.5f); lineTo(16.5f, 16.5f); lineTo(7.5f, 16.5f); close()
            }
        }
    }

    val Hdr: ImageVector by lazy {
        icon("Hdr") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(3f, 18f); lineTo(9f, 8f); lineTo(13.5f, 14f); lineTo(16.5f, 10.5f); lineTo(21f, 18f); close()
            }
        }
    }

    val Focus: ImageVector by lazy {
        icon("Focus") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 8f); lineTo(4f, 4f); lineTo(8f, 4f)
                moveTo(16f, 4f); lineTo(20f, 4f); lineTo(20f, 8f)
                moveTo(20f, 16f); lineTo(20f, 20f); lineTo(16f, 20f)
                moveTo(8f, 20f); lineTo(4f, 20f); lineTo(4f, 16f)
                moveTo(12f, 9f); arcTo(3f, 3f, 0f, true, true, 11.99f, 9f)
            }
        }
    }

    val ParametricCurve: ImageVector by lazy {
        icon("ParametricCurve") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(4f, 20f); lineTo(20f, 20f)
                moveTo(5f, 18.5f)
                curveTo(9f, 17f, 11f, 7f, 19f, 5.5f)
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(8f, 16.5f); arcTo(1.4f, 1.4f, 0f, true, true, 7.99f, 16.5f)
                moveTo(12f, 11f); arcTo(1.4f, 1.4f, 0f, true, true, 11.99f, 11f)
                moveTo(16f, 6.2f); arcTo(1.4f, 1.4f, 0f, true, true, 15.99f, 6.2f)
            }
        }
    }

    val Calibration: ImageVector by lazy {
        icon("Calibration") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.7f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(12f, 5.5f); arcTo(6.5f, 6.5f, 0f, true, true, 11.99f, 5.5f)
                moveTo(12f, 2.5f); lineTo(12f, 6.5f)
                moveTo(12f, 17.5f); lineTo(12f, 21.5f)
                moveTo(2.5f, 12f); lineTo(6.5f, 12f)
                moveTo(17.5f, 12f); lineTo(21.5f, 12f)
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(12f, 10.5f); arcTo(1.5f, 1.5f, 0f, true, true, 11.99f, 10.5f)
            }
        }
    }

    val BlackWhite: ImageVector by lazy {
        icon("BlackWhite") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
            ) {
                moveTo(12f, 3.5f); arcTo(8.5f, 8.5f, 0f, true, true, 11.99f, 3.5f)
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(12f, 3.5f); arcTo(8.5f, 8.5f, 0f, false, false, 12f, 20.5f); close()
            }
        }
    }

    val ChannelMixer: ImageVector by lazy {
        icon("ChannelMixer") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(6f, 4f); lineTo(6f, 20f)
                moveTo(12f, 4f); lineTo(12f, 20f)
                moveTo(18f, 4f); lineTo(18f, 20f)
                moveTo(4f, 8f); lineTo(8f, 8f)
                moveTo(10f, 15f); lineTo(14f, 15f)
                moveTo(16f, 10f); lineTo(20f, 10f)
            }
        }
    }

    val Structure: ImageVector by lazy {
        icon("Structure") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.7f,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 5f); lineTo(20f, 5f); lineTo(20f, 19f); lineTo(4f, 19f); close()
                moveTo(4f, 10f); lineTo(20f, 10f)
                moveTo(4f, 14.5f); lineTo(20f, 14.5f)
                moveTo(12f, 5f); lineTo(12f, 10f)
                moveTo(8f, 10f); lineTo(8f, 14.5f)
                moveTo(16f, 10f); lineTo(16f, 14.5f)
                moveTo(12f, 14.5f); lineTo(12f, 19f)
            }
        }
    }

    val Texture: ImageVector by lazy {
        icon("Texture") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.7f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(4f, 9f); lineTo(9f, 4f)
                moveTo(4f, 15f); lineTo(15f, 4f)
                moveTo(5f, 20f); lineTo(20f, 5f)
                moveTo(11f, 20f); lineTo(20f, 11f)
                moveTo(17f, 20f); lineTo(20f, 17f)
            }
        }
    }

    val Ambiance: ImageVector by lazy {
        icon("Ambiance") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(3f, 17f); lineTo(21f, 17f)
                moveTo(7f, 17f); arcTo(5f, 5f, 0f, true, true, 17f, 17f)
                moveTo(12f, 4.5f); lineTo(12f, 8f)
                moveTo(5.5f, 9f); lineTo(7.5f, 11f)
                moveTo(18.5f, 9f); lineTo(16.5f, 11f)
            }
        }
    }

    val Grain: ImageVector by lazy {
        icon("Grain") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.6f,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(20f, 4f); lineTo(20f, 20f); lineTo(4f, 20f); close()
            }
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(7.5f, 7.5f); lineTo(7.51f, 7.5f)
                moveTo(12.5f, 8.5f); lineTo(12.51f, 8.5f)
                moveTo(16.5f, 7.5f); lineTo(16.51f, 7.5f)
                moveTo(9f, 12f); lineTo(9.01f, 12f)
                moveTo(14.5f, 12.5f); lineTo(14.51f, 12.5f)
                moveTo(7.5f, 16f); lineTo(7.51f, 16f)
                moveTo(12f, 16.5f); lineTo(12.01f, 16.5f)
                moveTo(16.5f, 15.5f); lineTo(16.51f, 15.5f)
            }
        }
    }

    val Halation: ImageVector by lazy {
        icon("Halation") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.6f,
            ) {
                moveTo(12f, 3.5f); arcTo(8.5f, 8.5f, 0f, true, true, 11.99f, 3.5f)
            }
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 2.4f,
            ) {
                moveTo(12f, 8.2f); arcTo(3.8f, 3.8f, 0f, true, true, 11.99f, 8.2f)
            }
        }
    }

    val GlamourGlow: ImageVector by lazy {
        icon("GlamourGlow") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 4f); lineTo(13.8f, 9.2f); lineTo(19f, 11f); lineTo(13.8f, 12.8f)
                lineTo(12f, 18f); lineTo(10.2f, 12.8f); lineTo(5f, 11f); lineTo(10.2f, 9.2f); close()
                moveTo(18f, 4f); lineTo(18f, 6.5f); moveTo(16.75f, 5.25f); lineTo(19.25f, 5.25f)
            }
        }
    }

    val TonalContrast: ImageVector by lazy {
        icon("TonalContrast") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 19f); lineTo(20f, 19f)
                moveTo(6f, 19f); lineTo(6f, 12f); lineTo(9f, 12f); lineTo(9f, 19f)
                moveTo(10.5f, 19f); lineTo(10.5f, 6f); lineTo(13.5f, 6f); lineTo(13.5f, 19f)
                moveTo(15f, 19f); lineTo(15f, 10f); lineTo(18f, 10f); lineTo(18f, 19f)
            }
        }
    }

    val Drama: ImageVector by lazy {
        icon("Drama") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(6.5f, 15f)
                curveTo(4.6f, 15f, 3f, 13.5f, 3f, 11.6f)
                curveTo(3f, 9.9f, 4.3f, 8.5f, 6f, 8.2f)
                curveTo(6.8f, 5.8f, 9f, 4.2f, 11.5f, 4.2f)
                curveTo(14.7f, 4.2f, 17.3f, 6.7f, 17.5f, 9.8f)
                curveTo(19.5f, 10f, 21f, 11.6f, 21f, 13.5f)
                curveTo(21f, 14.3f, 20.4f, 15f, 19.5f, 15f)
                moveTo(12.5f, 11f); lineTo(9.5f, 16f); lineTo(12.5f, 16f); lineTo(10.5f, 20.5f)
            }
        }
    }

    val Grunge: ImageVector by lazy {
        icon("Grunge") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.7f,
                strokeLineJoin = StrokeJoin.Round,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(4f, 4f); lineTo(20f, 4f); lineTo(20f, 20f); lineTo(4f, 20f); close()
                moveTo(4f, 10f); lineTo(9f, 12f); lineTo(11f, 8f); lineTo(15f, 13f); lineTo(20f, 11f)
                moveTo(11f, 14f); lineTo(13f, 20f)
            }
        }
    }

    val Vintage: ImageVector by lazy {
        icon("Vintage") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineJoin = StrokeJoin.Round,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(3.5f, 7.5f); lineTo(7.5f, 7.5f); lineTo(9f, 5f); lineTo(15f, 5f)
                lineTo(16.5f, 7.5f); lineTo(20.5f, 7.5f); lineTo(20.5f, 18.5f); lineTo(3.5f, 18.5f); close()
                moveTo(12f, 9.5f); arcTo(3.5f, 3.5f, 0f, true, true, 11.99f, 9.5f)
            }
        }
    }

    val Retrolux: ImageVector by lazy {
        icon("Retrolux") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineJoin = StrokeJoin.Round,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(4f, 4f); lineTo(20f, 4f); lineTo(20f, 20f); lineTo(4f, 20f); close()
                moveTo(4f, 15f); lineTo(15f, 4f)
                moveTo(8f, 20f); lineTo(20f, 8f)
            }
        }
    }

    val Noir: ImageVector by lazy {
        icon("Noir") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(20f, 4f); lineTo(20f, 20f); lineTo(4f, 20f); close()
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(4f, 20f); lineTo(20f, 4f); lineTo(20f, 20f); close()
            }
        }
    }

    val LensBlur: ImageVector by lazy {
        icon("LensBlur") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
            ) {
                moveTo(12f, 4f); arcTo(8f, 8f, 0f, true, true, 11.99f, 4f)
            }
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.4f,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(12f, 8.5f); arcTo(3.5f, 3.5f, 0f, true, true, 11.99f, 8.5f)
                moveTo(12f, 4f); lineTo(14f, 9f)
                moveTo(20f, 12f); lineTo(15f, 14f)
                moveTo(12f, 20f); lineTo(10f, 15f)
                moveTo(4f, 12f); lineTo(9f, 10f)
            }
        }
    }

    val Detail: ImageVector by lazy {
        icon("Detail") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(10.5f, 4f); arcTo(6.5f, 6.5f, 0f, true, true, 10.49f, 4f)
                moveTo(15.5f, 15.5f); lineTo(20.5f, 20.5f)
                moveTo(8f, 10.5f); lineTo(13f, 10.5f)
                moveTo(10.5f, 8f); lineTo(10.5f, 13f)
            }
        }
    }

    val DenoiseNlm: ImageVector by lazy {
        icon("DenoiseNlm") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.7f,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(4f, 4f); lineTo(9f, 4f); lineTo(9f, 9f); lineTo(4f, 9f); close()
                moveTo(15f, 4f); lineTo(20f, 4f); lineTo(20f, 9f); lineTo(15f, 9f); close()
                moveTo(4f, 15f); lineTo(9f, 15f); lineTo(9f, 20f); lineTo(4f, 20f); close()
                moveTo(15f, 15f); lineTo(20f, 15f); lineTo(20f, 20f); lineTo(15f, 20f); close()
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(10.2f, 10.2f); lineTo(13.8f, 10.2f); lineTo(13.8f, 13.8f); lineTo(10.2f, 13.8f); close()
            }
        }
    }

    val SoftenSkin: ImageVector by lazy {
        icon("SoftenSkin") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            ) {
                moveTo(12f, 4.5f)
                curveTo(8.5f, 4.5f, 6.5f, 7.5f, 6.5f, 11f)
                curveTo(6.5f, 15.5f, 9f, 19.5f, 12f, 19.5f)
                curveTo(15f, 19.5f, 17.5f, 15.5f, 17.5f, 11f)
                curveTo(17.5f, 7.5f, 15.5f, 4.5f, 12f, 4.5f)
                close()
                moveTo(9.5f, 11f); lineTo(10.2f, 11f)
                moveTo(13.8f, 11f); lineTo(14.5f, 11f)
                moveTo(10f, 15f); curveTo(11f, 16f, 13f, 16f, 14f, 15f)
            }
        }
    }

    val RawDevelop: ImageVector by lazy {
        icon("RawDevelop") {
            path(
                stroke = SolidColor(Color.White),
                strokeLineWidth = 1.8f,
                strokeLineJoin = StrokeJoin.Round,
                strokeLineCap = StrokeCap.Round,
            ) {
                moveTo(6.5f, 6.5f); lineTo(17.5f, 6.5f); lineTo(17.5f, 17.5f); lineTo(6.5f, 17.5f); close()
                moveTo(9.5f, 3.5f); lineTo(9.5f, 6.5f)
                moveTo(14.5f, 3.5f); lineTo(14.5f, 6.5f)
                moveTo(9.5f, 17.5f); lineTo(9.5f, 20.5f)
                moveTo(14.5f, 17.5f); lineTo(14.5f, 20.5f)
                moveTo(3.5f, 9.5f); lineTo(6.5f, 9.5f)
                moveTo(3.5f, 14.5f); lineTo(6.5f, 14.5f)
                moveTo(17.5f, 9.5f); lineTo(20.5f, 9.5f)
                moveTo(17.5f, 14.5f); lineTo(20.5f, 14.5f)
            }
            path(fill = SolidColor(Color.White)) {
                moveTo(10f, 10f); lineTo(14f, 10f); lineTo(14f, 14f); lineTo(10f, 14f); close()
            }
        }
    }

    fun forTool(type: String): ImageVector = when (type) {
        "exposure" -> Exposure
        "brightness" -> Brightness
        "tone" -> Contrast
        "parametric-curve" -> ParametricCurve
        "curve" -> Curve
        "white-balance" -> WhiteBalance
        "color" -> ColorPalette
        "hsl" -> Sliders
        "color-grading" -> ColorGrading
        "calibration" -> Calibration
        "black-white" -> BlackWhite
        "channel-mixer" -> ChannelMixer
        "dehaze" -> Dehaze
        "clarity" -> Clarity
        "structure" -> Structure
        "texture" -> Texture
        "ambiance" -> Ambiance
        "vignette" -> Vignette
        "grain" -> Grain
        "halation" -> Halation
        "glamour-glow" -> GlamourGlow
        "tonal-contrast" -> TonalContrast
        "hdr-scape" -> Hdr
        "drama" -> Drama
        "grunge" -> Grunge
        "grainy-film" -> Film
        "vintage" -> Vintage
        "retrolux" -> Retrolux
        "noir" -> Noir
        "lens-blur" -> LensBlur
        "frame" -> Frame
        "detail" -> Detail
        "sharpen" -> Sharpen
        "denoise" -> Denoise
        "denoise-nlm" -> DenoiseNlm
        "deblur" -> Focus
        "soften-skin" -> SoftenSkin
        "lens-correction" -> Lens
        "orientation" -> Rotate
        "crop" -> Crop
        "straighten" -> Straighten
        "perspective" -> Perspective
        "expand" -> Expand
        "raw-develop" -> RawDevelop
        else -> Sliders
    }
}
