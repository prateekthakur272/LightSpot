package io.github.prateekthakur272.lightspot.ui.components

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Fill
import androidx.compose.ui.unit.dp
import io.github.prateekthakur272.lightspot.ui.theme.DarkroomBorder

/** Live RGB + Luminance histogram overlay matching the engine's `4 * 256` layout. */
@Composable
fun HistogramOverlay(
    histogram: LongArray,
    modifier: Modifier = Modifier,
) {
    if (histogram.size < 1024) return

    Box(
        modifier = modifier
            .width(156.dp)
            .height(64.dp)
            .clip(RoundedCornerShape(8.dp))
            .background(Color.Black.copy(alpha = 0.72f))
            .border(1.dp, DarkroomBorder.copy(alpha = 0.8f), RoundedCornerShape(8.dp))
            .padding(6.dp),
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            var maxVal = 1L
            for (ch in 0..3) {
                val base = ch * 256
                for (i in 1 until 255) {
                    val v = histogram[base + i]
                    if (v > maxVal) maxVal = v
                }
            }
            val w = size.width
            val h = size.height

            val channels = listOf(
                0 to Color(0x88FF4B4B),
                1 to Color(0x884BE86A),
                2 to Color(0x884B8BFF),
                3 to Color(0x66FFFFFF),
            )
            for ((ch, color) in channels) {
                val base = ch * 256
                val path = Path().apply {
                    moveTo(0f, h)
                    for (i in 0 until 256) {
                        val x = (i / 255f) * w
                        val ratio = (histogram[base + i].toFloat() / maxVal.toFloat()).coerceIn(0f, 1f)
                        val y = h - ratio * h
                        lineTo(x, y)
                    }
                    lineTo(w, h)
                    close()
                }
                drawPath(path = path, color = color, style = Fill)
            }
        }
    }
}
