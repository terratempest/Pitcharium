package com.pitcharium

import android.app.Application
import android.content.pm.PackageManager
import androidx.core.content.ContextCompat
import androidx.lifecycle.AndroidViewModel
import com.pitcharium.audio.AudioSettings
import com.pitcharium.audio.AudioSettingsStore
import com.pitcharium.audio.NativeEngine
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlin.math.log2
import kotlin.math.pow
import kotlin.concurrent.thread
import kotlin.math.round

/** Shell state for the screens. Capture and analysis live in the native engine. */
class SpectrogramViewModel(application: Application) : AndroidViewModel(application) {

    private val settingsStore = AudioSettingsStore(application)

    private val _settings = MutableStateFlow(settingsStore.load())
    val settings: StateFlow<AudioSettings> = _settings.asStateFlow()

    private val _a4Reference = MutableStateFlow(a4ReferenceHz(_settings.value))
    val a4Reference: StateFlow<Float> = _a4Reference.asStateFlow()

    private val _isRecording = MutableStateFlow(false)
    val isRecording: StateFlow<Boolean> = _isRecording.asStateFlow()

    private val _permissionGranted = MutableStateFlow(false)
    val permissionGranted: StateFlow<Boolean> = _permissionGranted.asStateFlow()

    private val _detectedNote = MutableStateFlow("None")
    val detectedNote: StateFlow<String> = _detectedNote.asStateFlow()

    private val _centsDeviation = MutableStateFlow(0f)
    val centsDeviation: StateFlow<Float> = _centsDeviation.asStateFlow()

    private val _signalDb = MutableStateFlow(-120f)
    val signalDb: StateFlow<Float> = _signalDb.asStateFlow()

    private val _detectedFrequency = MutableStateFlow(0f)
    val detectedFrequency: StateFlow<Float> = _detectedFrequency.asStateFlow()

    private val _detectedOctave = MutableStateFlow(-1)
    val detectedOctave: StateFlow<Int> = _detectedOctave.asStateFlow()

    private val _renderFps = MutableStateFlow(0f)
    val renderFps: StateFlow<Float> = _renderFps.asStateFlow()

    private val _renderMs = MutableStateFlow(0f)
    val renderMs: StateFlow<Float> = _renderMs.asStateFlow()

    val noteNames = listOf("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")

    private var readoutThread: Thread? = null
    @Volatile private var readoutRunning = false
    private var captureWanted = true
    private var inForeground = false

    init {
        NativeEngine.apply(_settings.value)
        checkPermission()
    }

    fun checkPermission() {
        setPermissionGranted(
            ContextCompat.checkSelfPermission(
                getApplication(),
                android.Manifest.permission.RECORD_AUDIO
            ) == PackageManager.PERMISSION_GRANTED
        )
    }

    fun setPermissionGranted(granted: Boolean) {
        _permissionGranted.value = granted
        syncCapture()
    }

    /** Android refuses mic access outside the foreground, and stopping saves battery. */
    fun setForeground(foreground: Boolean) {
        inForeground = foreground
        syncCapture()
    }

    fun toggleRecording() {
        captureWanted = !captureWanted
        syncCapture()
    }

    fun updateSettings(settings: AudioSettings) {
        _settings.value = settings
        _a4Reference.value = a4ReferenceHz(settings)
        settingsStore.save(settings)
        NativeEngine.apply(settings)
    }

    private fun startReadoutThread() {
        if (readoutThread != null) return
        readoutRunning = true
        readoutThread = thread(name = "PitchariumReadout", isDaemon = true) {
            val readout = FloatArray(NativeEngine.READOUT_SIZE)
            while (readoutRunning) {
                if (NativeEngine.waitForReadout(readout, READOUT_WAIT_MS)) applyReadout(readout)
            }
        }
    }

    private fun stopReadoutThread() {
        val running = readoutThread ?: return
        readoutRunning = false
        NativeEngine.cancelReadoutWait()
        running.join()
        readoutThread = null
    }

    private fun applyReadout(readout: FloatArray) {
        _signalDb.value = readout[NativeEngine.READOUT_SIGNAL_DB]
        _renderFps.value = readout[NativeEngine.READOUT_RENDER_FPS]
        _renderMs.value = readout[NativeEngine.READOUT_RENDER_MS]
        if (readout[NativeEngine.READOUT_HAS_NOTE] != 0f) {
            val midi = readout[NativeEngine.READOUT_MIDI_NOTE].toInt()
            _detectedNote.value = noteNames[Math.floorMod(midi, 12)]
            _detectedOctave.value = Math.floorDiv(midi, 12) - 1
            _centsDeviation.value = readout[NativeEngine.READOUT_CENTS]
            _detectedFrequency.value = readout[NativeEngine.READOUT_FREQUENCY_HZ]
        } else {
            clearDetection()
        }
    }

    private fun syncCapture() {
        val active = captureWanted && _permissionGranted.value && inForeground
        NativeEngine.setCaptureActive(active)
        _isRecording.value = active
        if (active) {
            startReadoutThread()
        } else {
            stopReadoutThread()
            clearDetection()
            _signalDb.value = -120f
        }
    }

    private fun clearDetection() {
        _detectedNote.value = "None"
        _centsDeviation.value = 0f
        _detectedFrequency.value = 0f
        _detectedOctave.value = -1
    }

    override fun onCleared() {
        super.onCleared()
        stopReadoutThread()
        NativeEngine.setCaptureActive(false)
    }

    private companion object {
        const val READOUT_WAIT_MS = 250

        /** The A4 implied by the calibration note, equal temperament (orig 0xD5630). */
        fun a4ReferenceHz(settings: AudioSettings): Float {
            val pitchClass = Math.floorMod(settings.calibrationPitchClass, 12)
            val reference = settings.calibrationHz * 2.0.pow((9 - pitchClass) / 12.0)
            if (reference <= 0.0) return 440f
            return (reference * 2.0.pow(round(log2(440.0 / reference)))).toFloat()
        }
    }
}
