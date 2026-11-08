# Clone mapping: original stage to planned PitchMaster equivalent

Implemented in the first build (2026-11-08) unless marked otherwise. All math is float ([decisions](decisions.md)); deviations are listed in [deviations](deviations.md).

| Original | PitchMaster source |
|---|---|
| startup config, settings, metrics | `core/PitchConstants.h`, `core/AnalysisSettings.*` |
| capture gain, decimation, framing | `core/CaptureFramer.*` |
| worker pool | `core/WorkerPool.*` |
| detector tables, windows, harmonic tables, compensation | `core/DetectorTables.*` |
| window + FFT + reassignment | `core/ReassignedSpectrum.*` (PFFFT) |
| per-frame pipeline 0x14FAA8 | `core/FrameAnalyzer.*` |
| note tracker, latches, display smoothing, needle readout | `core/NoteTracker.*` |
| spectrogram ring | `core/SpectrogramHistory.*` |
| OpenSL capture | `android/MicInput.*` (Oboe) |
| GLES2 renderer, spectrogram texture and quad | `android/VulkanRenderer.*`, `android/shaders/` |
| note lines and labels 0x7B2E4 | `android/SpectrogramOverlay.*`, `android/StrokeFont.*` |
| threads, frame loop | `android/Engine.*` |
| JNI | `android/JniBridge.cpp` |

The tables below were the plan; names in them may differ slightly from the code.

## Audio and framing

| Original | Planned PitchMaster | Notes |
|---|---|---|
| OpenSL recorder, 512-frame queue (0x1AE510, 0x1AE304) | `audio/MicInput`: an Oboe input stream, low-latency, mono, preferring 44.1 kHz | Oboe picks AAudio on API 27+. If the device rate is 48 kHz, see [deviations](deviations.md) D4 |
| gain `>> 1` (0xD59A0) | folded into the int16 → float conversion (× 0.5/32768) | the following peak normalization makes it irrelevant to analysis, but it is kept for fidelity |
| sample-pick decimation (in 0xDA918) | `audio/Decimator`: sample picking with a carried phase | kept as-is, no anti-alias filter, so aliasing behaviour matches |
| pending ring and half-swapped frames (in 0xDA918) | `audio/Framer`: SPSC ring, emits W-sample frames every H samples, halves swapped | |
| shared 1 s capture ring | `audio/HistoryRing`, lock-free SPSC | needed later for strobe and waveform views |
| pool dispatch, drop if busy (0xD7828) | `analysis/WorkerPool`: N workers, round-robin, drop if busy, FIFO collection | worker count chosen by measurement; 4 is the starting point |

## DSP front end (03)

| Original | Planned PitchMaster |
|---|---|
| abs-peak normalization (0x18CAEC) | `dsp/normalizePeak` |
| Gaussian g and dg windows, 2 real FFTs (0x14B6D8, 0x14CD64) | `dsp/GaussianReassignWindow` |
| Hann in frequency + derivative spectrum (0x14AF1C) | `dsp/HannReassignWindow` |
| Q15 radix-2 real FFT (0x190198…) | `dsp/RealFft`: float, a NEON-friendly split radix, or a vetted library such as PFFFT or KissFFT (choose by measurement) |
| reassigned frequency `k + Im(X·conj(X'))/\|X\|²` (0x156068) | `dsp/reassignFrequencies` |
| log-pitch mapping (0x156AD0) | `pitch/PitchAxis` (MIDI 11.5–107.5, 3072 bins) |
| bin weights a[k], sqrt a[k] (0x151488) | precomputed tables in `pitch/Detector` |
| block-float scaling (0x18DE38) | **removed**: float needs no block scaling. Peak normalization (0x18C864) is kept where the original applies it |
| 16-tap Gaussian splat (0x15A2B8) | `pitch/spreadOntoPitchAxis` |
| confidence gate (0x18B4D4) | `pitch/confidenceFromEnergy` |

## Pitch detection (04)

| Original buffer | Planned name |
|---|---|
| stage2c | `powerOnPitchAxis` |
| stage38 | `harmonicSumOfPower` |
| stage44 | `magnitudeOnPitchAxis` |
| stage50 | `magnitudeAboveBackground` |
| stage5c | `harmonicMinimaSalience` |
| stage68 | `salience` |
| stage74 | `salienceMinusSubharmonicsStrong` (×16) |
| stage80 | `salienceMinusSubharmonics` (×2) |
| periodic98 | `pitchClassProfileDimmed` |
| periodicA4 | `pitchClassProfile` |
| notes | `noteSalience[96]` |
| chroma | `chroma[12]` |
| tracker (0x109DD8, 0x106DC0, 0x106A10, 0x106088) | `pitch/NoteTracker`, with `PeakLatch` and `DisplaySmoother` |
| reference_hz (0xD5630) | `tuning/Calibration`; temperaments come from `res_03` data |

## Rendering (05)

| Original | Planned PitchMaster |
|---|---|
| GLSurfaceView + GLES2, continuous render | `render/VulkanRenderer` on a SurfaceView via ANativeWindow; frame pacing with Swappy/AChoreographer; **render only when new data has arrived or an animation is running** |
| batching renderer (36-byte vertex) | a minimal Vulkan batcher: one pipeline for coloured textured quads, one for alpha text |
| spectrogram 256 × 512 RGBA ring texture, `glTexSubImage2D` per column | `views/PitchSpectrogram`: a 256 × 384 ring image (R16 or RGBA8). Columns are written through a persistently mapped staging buffer and copied in batches once per frame; palette shading moves into the fragment shader (see [deviations](deviations.md) D3) |
| palette HSV hue `(k+3)%12/12` | same formula, in a uniform or a 384-entry lookup |
| note lines, labels (FreeType Roboto, stroke font) | `render/Text` (FreeType + Roboto) plus line batches |

## Threads (06)

| Original | Planned PitchMaster |
|---|---|
| OpenSL callback thread | Oboe callback: decimate and frame only, no allocation |
| 4 workers, semaphores, CAS status | `WorkerPool` with the same protocol, using `std::atomic` and a futex/semaphore; workers stay alive across settings changes when possible |
| GL thread pops results per vsync | render thread pops results per frame (SPSC); the tracker runs there as in the original, or on the analysis side if measurement favours that |
| `static synchronized` JNI | JNI only at control rate; no global JNI lock on the hot path |
