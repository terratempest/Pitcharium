package com.pitcharium.audio

import android.view.Surface

/**
 * Kotlin side of the native engine (libpitcharium.so). Capture, analysis and the spectrogram all
 * run in C++. These calls are control-rate, except [waitForReadout], which returns once per changed result.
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

    /** What the native surface shows; see [setViewMode]. */
    const val VIEW_SPECTROGRAM = 0
    const val VIEW_RADIAL = 1
    const val VIEW_NONE = 2

    init {
        System.loadLibrary("pitcharium")
    }

    external fun versionInfo(): String

    /** Hands the drawing surface to the native renderer; null when it is destroyed. */
    external fun setSurface(surface: Surface?)

    external fun surfaceResized()

    /** Selects the native view. Analysis continues in every mode. [density] is pixels per dp. */
    external fun setViewMode(mode: Int, density: Float)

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

    /**
     * Blocks until the tracker readout or render stats change, then fills [out] ([READOUT_SIZE]
     * values). Returns false on timeout or after [cancelReadoutWait]. One waiter at a time.
     */
    external fun waitForReadout(out: FloatArray, timeoutMs: Int): Boolean

    external fun cancelReadoutWait()

    fun apply(settings: AudioSettings) = setSettings(
        settings.windowType,
        settings.sampleRateCode,
        settings.analysisRateCode,
        settings.sensitivity,
        settings.calibrationPitchClass,
        settings.calibrationHz,
    )
}
