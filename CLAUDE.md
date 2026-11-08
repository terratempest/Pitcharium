# Pitcharium: project rules

Pitcharium (`com.pitcharium`) is an Android tuner whose audio analysis and Pitch Spectrogram are a float port of PitchLab Pro 1.0.20. The Radial and Instrument Tuner screens are Pitcharium's own, fed by the same engine. The native core was copied from the PitchMaster project and evolves separately here.

## 1. Priorities, in order

1. The original's **DSP**.
2. The original's **pitch detection**.
3. The **Pitch Spectrogram** (`idOctaveSpectrogram` in the original; its "Waterfall" is a different strobe mode).
4. **Performance**: smooth frame rate and low battery/CPU use.

## 2. Project map

| Area | Path |
|---|---|
| Analysis core (host-testable, unchanged from PitchMaster) | `app/src/main/cpp/core/` |
| Oboe input, Vulkan renderer, engine, JNI | `app/src/main/cpp/android/` |
| JNI wrapper, settings | `app/src/main/java/com/pitcharium/audio/` |
| Shell state | `SpectrogramViewModel.kt` |
| Screens, activity, settings drawer | `TunerActivity.kt`, `SpectrogramComponents.kt`, `InstrumentTuningScreen.kt` |
| Host tests, original-code oracle | `native-tests/`, `oracle/` |
| Architecture of the original | `docs/architecture/` |

How the screens are fed:
- **Native surface:** one Vulkan SurfaceView stays composed under every screen because Android did not recreate its surface after it was removed or hidden. `setViewMode` selects Spectrogram, Radial or nothing.
- **Radial:** `RadialScene` draws the ring natively from the newest 384-bin spectrogram column; Compose only draws the text over it, when the values change.
- **Bottom panel and Instrument Tuner:** a background thread blocks in `waitForReadout` and updates the StateFlows only when the tracker's display values change.
- The render thread runs for the engine's lifetime, because it also collects analysis results and updates the tracker when no surface is drawn.

## 3. Sources of truth (read-only)

| Name | Path |
|---|---|
| **R**: the decomp | A local checkout, kept outside this repository (`src/auto`, `include`, `docs`, `orig/pitchlabpro1020.so`) |
| Decoded resources | A local folder, kept outside this repository |

Never modify anything in those locations from this project, and never copy the original library into this repository.

## 4. Reuse rule

- Port the original's structure, formulas, constants and tables; don't copy decomp text.
- Name everything for what it does. Decomp-generated names (`func_xxx`, `globalNNN`) must never appear.
- Every piece of ported logic cites its original address, e.g. `// orig 0x14B6D8: Gaussian window`.

## 5. Fidelity rule

- Same algorithm, parameters, stage order and bin layout as the original; output close, not bit-exact.
- 32-bit float with SIMD where it pays off, not the original's fixed point.
- Nothing may alter the signal before analysis. Structural deviations need a written reason in `docs/architecture/deviations.md`.

## 6. Architecture and performance rules

- DSP, pitch detection and the spectrogram live in C++; Kotlin/Compose is the shell and the Radial/Tuner drawing.
- Audio input goes through Oboe. JNI is control-rate or once per display frame, never per sample.
- The audio callback never allocates, locks, logs or blocks. UI getters hold `readoutMutex_` only for a copy, never while drawing.
- Draw only when visible and changing; capture only in the foreground. Measure before optimizing (`PitchariumPerf` log tag).

## 7. Validation rules

- Run the host tests and `oracle/run_suite.py --check` after any change to DSP, pitch detection or the tracker; it must stay within tolerance (`oracle/README.md`).
- App changes are checked on a real device. A debug or profile build accepts `--ef testToneHz <hz>` to mix in a test tone.

## 8. Subagent rule

Subagents run only on **Haiku or Sonnet**: always set `model: "haiku"` or `model: "sonnet"`. Never Opus or Fable, and no forks.

## 9. Process rules

- Docs claims carry a certainty tag (certain / inferred / open) plus evidence.
- Settled decisions go in `docs/architecture/decisions.md`.
- Ask when a requirement is unclear.
