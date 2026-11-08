# Settled decisions

These were decided with the user and are not asked again. The date is when each was decided.

| Date | Topic | Decision |
|---|---|---|
| 2026-11-07 | Project | `pitchlab-rebuild`, app ID `com.terraware.pitchmaster`, app name PitchMaster |
| 2026-11-07 | Stack | Kotlin + Jetpack Compose shell; C++17 core (NDK 30.0.16248370, CMake 4.1.2); Oboe 1.11.0 input |
| 2026-11-07 | SDK | minSdk 26, compileSdk 37.2, targetSdk 36; ABIs arm64-v8a, armeabi-v7a, x86_64; AGP 9.5.1, Gradle 9.9.0, Kotlin 2.4.21; use the latest stable tools |
| 2026-11-07 | Relationship to the decomp | Clean reimplementation. The decomp's structure, formulas and constants may be reused; its generated names never are |
| 2026-11-07 | Fidelity | Same algorithm and parameters; output close, not bit-exact |
| 2026-11-07 | Number format | 32-bit float with NEON/SIMD, not Q15/Q16 |
| 2026-11-07 | Rendering | C++ renderer on **Vulkan** in a SurfaceView; Compose only for menus and settings |
| 2026-11-07 | Priorities | 1 DSP, 2 pitch detection, 3 **Pitch Spectrogram** (not the strobe "waterfall"), 4 performance (smooth frame rate, low battery/CPU) |
| 2026-11-07 | Validation | Offline WAV harness, plus the original native code as an oracle; emulator only, no physical device |
| 2026-11-07 | Docs | Mermaid in Markdown, layered, every claim certainty-tagged |
| 2026-11-07 | Subagents | Haiku or Sonnet only |
| 2026-11-08 | First build scope | Mic → DSP → pitch detection → Pitch Spectrogram in Vulkan, plus a simple note/cents readout and the audio settings (window, sample rate, analysis rate, sensitivity, calibration). Other views later |
| 2026-11-08 | Validation order | Host WAV tests now; running the original .so as an oracle is the next task |
| 2026-11-08 | Non-44.1 kHz devices | Oboe's built-in resampler |
| 2026-11-08 | FFT | PFFFT (vendored in `app/src/main/cpp/third_party/pffft`, BSD-style licence) |
| 2026-11-08 | Other views | Not planned: the user does not care about the tuner, strobe, chord and tone-generator views. Scope is DSP, pitch detection, the Pitch Spectrogram and performance |
| 2026-11-08 | Oracle | The original `.so` runs under Unicorn in WSL (`oracle/`), compared stage by stage on identical int16 frames. Tolerances (steady-state frames) are in `oracle/run_suite.py`; 43/43 cases pass |
| 2026-11-08 | Spectrogram scrolling | Keep the original's behaviour: one column per analysis result, drawn when it arrives (86 fps at default settings, uneven cadence on 120 Hz screens); no time-based smooth scrolling |
| 2026-11-08 | Profiling | `profile` build type (release optimization, debug signing, profileable, test tone allowed) for on-device measurements; render stats logged every 5 s under the `PitchMasterPerf` tag |
