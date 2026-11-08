package com.pitcharium.audio

import android.view.Surface

/**
 * Kotlin side of the native engine (libpitcharium.so). Capture, analysis and the spectrogram all
 * run in C++. These calls are control-rate, except the two getters read once per display frame.
 */
object NativeEngine {
    /** Layout of the array filled by [getReadout]. */
    const val READOUT_SIZE = 7
    const val READOUT_HAS_NOTE = 0
    const val READOUT_MIDI_NOTE = 1
    const val READOUT_CENTS = 2
    const val READOUT_FREQUENCY_HZ = 3
    const val READOUT_SIGNAL_DB = 4
    const val READOUT_RENDER_FPS = 5
    const val READOUT_RENDER_MS = 6

    /** Rows in one spectrogram column: 32 per semitone over one octave. */
    const val COLUMN_SIZE = 384

    init {
        System.loadLibrary("pitcharium")
    }

    external fun versionInfo(): String

    /** Hands the drawing surface to the native renderer; null when it is destroyed. */
    external fun setSurface(surface: Surface?)

    external fun surfaceResized()

    /** Pauses drawing while another screen covers the spectrogram; analysis continues. */
    external fun setSpectrogramVisible(visible: Boolean)

    /** Starts or stops microphone capture. */
    external fun setCaptureActive(active: Boolean)

    /** Debug builds only: mixes a sine of [hz] into the mic signal (0 turns it off). */
    external fun setTestToneHz(hz: Float)

    external fun setSettings(
        windowType: Int,
        sampleRateCode: Int,
        analysisRateCode: Int,
        sensitivity: Int,
        calibrationPitchClass: Int,
        calibrationHz: Float,
    )

    /** Fills [out] ([READOUT_SIZE] values) with the current tracker readout and render stats. */
    external fun getReadout(out: FloatArray)

    /** Fills [out] ([COLUMN_SIZE] values, 0..1) with the newest spectrogram column. */
    external fun getLatestColumn(out: FloatArray)

    fun apply(settings: AudioSettings) = setSettings(
        settings.windowType,
        settings.sampleRateCode,
        settings.analysisRateCode,
        settings.sensitivity,
        settings.calibrationPitchClass,
        settings.calibrationHz,
    )
}
