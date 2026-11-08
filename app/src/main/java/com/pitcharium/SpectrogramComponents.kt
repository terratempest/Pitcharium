package com.pitcharium

import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.viewinterop.AndroidView
import com.pitcharium.audio.AudioSettings
import com.pitcharium.audio.NativeEngine
import java.util.Locale
import kotlin.math.roundToInt
import androidx.compose.animation.core.*
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.isActive
import androidx.compose.ui.graphics.toArgb
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin

// Custom Palette for Elegant Dark design theme
val LabBackground = Color(0xFF0A0B0C) // Pure Elegant Dark background
val LabSurface = Color(0xFF151619) // Main canvas container background
val LabCardBg = Color(0xFF1E2024) // Metric card background / status components (slightly lighter for contrast)
val LabBottomPanel = Color(0xFF121316) // Controls container background
val LabAccentAmber = Color(0xFFD1E4FF) // Ice-blue elegant accent color
val LabButtonText = Color(0xFF003258) // Text/icon color on active accent background
val LabAccentGreen = Color(0xFF34D399) // Emerald-400 equivalent for pulsing
val LabAccentBlue = Color(0xFFD1E4FF) // Matching active selector
val LabAccentPink = Color(0xFFF43F5E) // Matching active delete/refresh/stop state
val LabGridDashed = Color(0x0DFFFFFF) // White/5 border equivalent
val LabTextPrimary = Color(0xFFE2E2E6) // Bright text for dark theme
val LabTextSecondary = Color(0xFF8E9299) // Soft muted labels

/**
 * The SurfaceView the native Vulkan renderer draws into. It stays composed under every screen,
 * because Android did not recreate its surface after it was removed or hidden. [viewMode] is one
 * of the NativeEngine.VIEW_ constants.
 */
@Composable
fun NativeViewSurface(viewMode: Int, modifier: Modifier = Modifier) {
    val density = LocalDensity.current.density
    AndroidView(
        modifier = modifier.fillMaxSize(),
        factory = { context ->
            SurfaceView(context).apply {
                holder.addCallback(object : SurfaceHolder.Callback {
                    override fun surfaceCreated(holder: SurfaceHolder) {
                        NativeEngine.setSurface(holder.surface)
                    }

                    override fun surfaceChanged(
                        holder: SurfaceHolder, format: Int, width: Int, height: Int,
                    ) {
                        NativeEngine.surfaceResized()
                    }

                    override fun surfaceDestroyed(holder: SurfaceHolder) {
                        NativeEngine.setSurface(null)
                    }
                })
            }
        },
        update = { NativeEngine.setViewMode(viewMode, density) },
    )
}

/**
 * The note names and readout over the Radial ring, which the native renderer draws underneath.
 * Nothing here runs per frame: it redraws only when the displayed values change.
 */
@Composable
fun RadialVisualizer(
    viewModel: SpectrogramViewModel,
    detectedNote: String,
    centsDeviation: Float,
    detectedOctave: Int,
    modifier: Modifier = Modifier
) {
    Box(
        modifier = modifier.fillMaxSize(),
        contentAlignment = Alignment.Center
    ) {
        Canvas(
            modifier = Modifier.fillMaxSize()
        ) {
            val cx = size.width / 2f
            val cy = size.height / 2f
            val minDim = minOf(size.width, size.height)
            val innerRadius = minDim * 0.22f
            val maxLineLength = minDim * 0.12f
            val radiusText = innerRadius + maxLineLength + 16.dp.toPx()
            val textPaint = android.graphics.Paint().apply {
                isAntiAlias = true
                textAlign = android.graphics.Paint.Align.CENTER
                typeface = android.graphics.Typeface.create("sans-serif-condensed", android.graphics.Typeface.BOLD)
            }

            for (s in 0 until 12) {
                val noteName = viewModel.noteNames[s]
                val isActive = noteName == detectedNote

                textPaint.textSize = if (isActive) 15.sp.toPx() else 11.sp.toPx()
                textPaint.color = if (isActive) LabAccentGreen.toArgb() else LabTextSecondary.copy(alpha = 0.4f).toArgb()

                val angleRad = (s * Math.PI / 6 - 5 * Math.PI / 12).toFloat()
                val tx = cx + radiusText * cos(angleRad)
                val ty = cy + radiusText * sin(angleRad) - ((textPaint.descent() + textPaint.ascent()) / 2)

                drawIntoCanvas { canvas ->
                    canvas.nativeCanvas.drawText(noteName, tx, ty, textPaint)
                }
            }
        }

        // Center overlay content containing elegant tuner typography
        Column(
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.Center
        ) {
            Row(
                verticalAlignment = Alignment.Bottom,
                horizontalArrangement = Arrangement.Center
            ) {
                Text(
                    text = if (detectedNote == "None") "--" else detectedNote,
                    style = MaterialTheme.typography.headlineLarge,
                    fontWeight = FontWeight.ExtraBold,
                    color = if (detectedNote == "None") LabTextSecondary else LabAccentGreen,
                    fontFamily = FontFamily.Monospace,
                    fontSize = 44.sp
                )
                if (detectedNote != "None" && detectedOctave >= 0) {
                    Text(
                        text = detectedOctave.toString(),
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold,
                        color = LabAccentGreen,
                        fontFamily = FontFamily.Monospace,
                        modifier = Modifier.padding(bottom = 6.dp, start = 2.dp)
                    )
                }
            }

            Spacer(modifier = Modifier.height(4.dp))

            if (detectedNote != "None") {
                Text(
                    text = "${if (centsDeviation >= 0) "+" else ""}${String.format("%.1f", centsDeviation)} c",
                    style = MaterialTheme.typography.bodyMedium,
                    fontWeight = FontWeight.Bold,
                    color = if (Math.abs(centsDeviation) < 5f) LabAccentGreen else LabTextPrimary,
                    fontFamily = FontFamily.Monospace
                )
            } else {
                Text(
                    text = "STANDBY",
                    style = MaterialTheme.typography.labelSmall,
                    fontWeight = FontWeight.Bold,
                    color = LabTextSecondary,
                    fontFamily = FontFamily.Monospace
                )
            }
        }
    }
}

/** The original app's analysis settings. */
@Composable
fun ControlsBoard(
    settings: AudioSettings,
    onChange: (AudioSettings) -> Unit,
    modifier: Modifier = Modifier
) {
    Column(modifier = modifier, verticalArrangement = Arrangement.spacedBy(16.dp)) {
        ChoiceRow(
            title = "Window",
            hint = "Hanning: better frequency resolution. Gaussian: better time resolution.",
            labels = listOf("Hanning", "Gaussian"),
            selected = settings.windowType,
        ) { onChange(settings.copy(windowType = it)) }
        ChoiceRow(
            title = "Sample rate",
            hint = AudioSettings.SAMPLE_RATE_HZ.joinToString(" / ") { "$it Hz" },
            labels = listOf("Low", "Medium", "High"),
            selected = settings.sampleRateCode,
        ) { onChange(settings.copy(sampleRateCode = it)) }
        ChoiceRow(
            title = "Analysis rate",
            hint = "How often the pitch is analysed; also the spectrogram scroll speed.",
            labels = listOf("Low", "Medium", "High"),
            selected = settings.analysisRateCode,
        ) { onChange(settings.copy(analysisRateCode = it)) }
        ChoiceRow(
            title = "Sensitivity",
            hint = "Maximum shows quiet sounds in the spectrogram at full brightness.",
            labels = listOf("Normal", "Maximum"),
            selected = settings.sensitivity,
        ) { onChange(settings.copy(sensitivity = it)) }
        CalibrationRow(settings, onChange)
    }
}

@Composable
private fun ChoiceRow(
    title: String,
    hint: String,
    labels: List<String>,
    selected: Int,
    onSelect: (Int) -> Unit,
) {
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Text(title, color = LabTextPrimary, fontWeight = FontWeight.Bold)
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            labels.forEachIndexed { index, label ->
                FilterChip(
                    selected = index == selected,
                    onClick = { onSelect(index) },
                    label = { Text(label, fontSize = 12.sp) },
                )
            }
        }
        Text(hint, color = LabTextSecondary, fontSize = 11.sp)
    }
}

@Composable
private fun CalibrationRow(settings: AudioSettings, onChange: (AudioSettings) -> Unit) {
    fun withHz(hz: Float) =
        settings.copy(calibrationHz = (hz.coerceIn(20f, 2000f) * 2f).roundToInt() / 2f)

    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Text("Calibration", color = LabTextPrimary, fontWeight = FontWeight.Bold)
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            TextButton(onClick = {
                onChange(settings.copy(calibrationPitchClass = (settings.calibrationPitchClass + 11) % 12))
            }) { Text("<") }
            Text(AudioSettings.PITCH_CLASS_NAMES[settings.calibrationPitchClass], color = LabTextPrimary)
            TextButton(onClick = {
                onChange(settings.copy(calibrationPitchClass = (settings.calibrationPitchClass + 1) % 12))
            }) { Text(">") }
            TextButton(onClick = { onChange(withHz(settings.calibrationHz - 0.5f)) }) { Text("-") }
            Text(String.format(Locale.US, "%.1f Hz", settings.calibrationHz), color = LabTextPrimary)
            TextButton(onClick = { onChange(withHz(settings.calibrationHz + 0.5f)) }) { Text("+") }
        }
    }
}
