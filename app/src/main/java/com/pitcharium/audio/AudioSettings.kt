package com.pitcharium.audio

import android.content.Context

/**
 * The analysis settings the user can change. Codes and defaults follow the original app's
 * audio settings record (Gaussian window, sample rate code 1, analysis rate code 2, A = 440 Hz),
 * except sensitivity: the original defaults to Normal, which leaves ordinary mic sound almost black.
 */
data class AudioSettings(
    val windowType: Int = WINDOW_GAUSSIAN,
    val sampleRateCode: Int = 1,
    val analysisRateCode: Int = 2,
    val sensitivity: Int = SENSITIVITY_MAXIMUM,
    val calibrationPitchClass: Int = 9,
    val calibrationHz: Float = 440f,
) {
    companion object {
        const val WINDOW_HANN = 0
        const val WINDOW_GAUSSIAN = 1
        const val SENSITIVITY_NORMAL = 0
        const val SENSITIVITY_MAXIMUM = 1

        val PITCH_CLASS_NAMES =
            listOf("C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B")

        /** Analysis sample rate for each sample-rate code (44.1 kHz decimated by 4, 2, 1). */
        val SAMPLE_RATE_HZ = listOf(11025, 22050, 44100)
    }
}

/** Persists [AudioSettings] in SharedPreferences. */
class AudioSettingsStore(context: Context) {
    private val prefs = context.getSharedPreferences("audio_settings", Context.MODE_PRIVATE)

    fun load(): AudioSettings {
        val defaults = AudioSettings()
        return AudioSettings(
            windowType = prefs.getInt(KEY_WINDOW, defaults.windowType),
            sampleRateCode = prefs.getInt(KEY_SAMPLE_RATE, defaults.sampleRateCode),
            analysisRateCode = prefs.getInt(KEY_ANALYSIS_RATE, defaults.analysisRateCode),
            sensitivity = prefs.getInt(KEY_SENSITIVITY, defaults.sensitivity),
            calibrationPitchClass = prefs.getInt(KEY_CAL_PITCH, defaults.calibrationPitchClass),
            calibrationHz = prefs.getFloat(KEY_CAL_HZ, defaults.calibrationHz),
        )
    }

    fun save(settings: AudioSettings) {
        prefs.edit()
            .putInt(KEY_WINDOW, settings.windowType)
            .putInt(KEY_SAMPLE_RATE, settings.sampleRateCode)
            .putInt(KEY_ANALYSIS_RATE, settings.analysisRateCode)
            .putInt(KEY_SENSITIVITY, settings.sensitivity)
            .putInt(KEY_CAL_PITCH, settings.calibrationPitchClass)
            .putFloat(KEY_CAL_HZ, settings.calibrationHz)
            .apply()
    }

    private companion object {
        const val KEY_WINDOW = "windowType"
        const val KEY_SAMPLE_RATE = "sampleRate"
        const val KEY_ANALYSIS_RATE = "analysisRate"
        const val KEY_SENSITIVITY = "sensitivityType"
        const val KEY_CAL_PITCH = "calibrationPitch"
        const val KEY_CAL_HZ = "calibrationHz"
    }
}
