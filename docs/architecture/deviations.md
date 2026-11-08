# Intentional deviations from the original

Each deviation needs a reason. Anything not listed here follows the original.

| # | Deviation | Reason | Status |
|---|---|---|---|
| D1 | Float/SIMD instead of Q15/Q16 fixed point (block-float steps: see D7) | User decision; float has the headroom. Measured effect (oracle, `oracle/REPORT.md`): steady-state stages within about 1% of the original (worst 7% on a noisy tone); in onset frames, where the signal only fills the window's tail, the original's Q15 window quantizes heavily and the two differ strongly until the window fills | implemented |
| D2 | Vulkan instead of GLES2; no continuous rendering | User decision; less CPU per frame and less battery when nothing changes | decided |
| D3 | Spectrogram column stored as 8-bit intensity (R8 texture, 256 × 384, no power-of-two padding), with palette shading done in the fragment shader instead of pre-shaded RGBA uploads | Smaller uploads, same visual formula `colour(row/32 − 0.5) × v` | implemented |
| D4 | Oboe instead of OpenSL ES, opened at 44.1 kHz with Oboe's built-in resampler (quality High) when the device runs at another rate (the emulator runs at 48 kHz) | Oboe is the modern path; the analysis still sees the original rates (11025/22050/44100) | implemented (user decision 2026-11-08) |
| D5 | No `static synchronized` global JNI lock | Performance: the original serializes all JNI calls | decided (architecture rule) |
| D6 | The note tracker takes the time as an argument; the app passes a steady clock read on the render thread, the tests pass frame time | The original reads the wall clock inside the tracker (gettimeofday). Same behaviour in the app; makes the 150 ms latches testable | implemented |
| D7 | Block-float rescaling (orig 0x18DE38) is kept as a power-of-two rescale in float, only where an absolute threshold follows (the harmonic mapper's "amp > 3" rule) | Preserves the original's noise floor; otherwise scale-free | implemented |
| D8 | stage8c (stage80 × confidence) is not computed | No consumer found in the original | implemented |
| D9 | Labels and readout use an original vector stroke font (not FreeType/Roboto); accidentals are drawn as ASCII `#`/`b` instead of U+266F/U+266D | No font dependency for the first build | implemented; revisit with real text rendering |
| D10 | A readout band (note, cents, Hz, cents meter) sits above the spectrogram, driven by the original needle view's readout logic (orig 0xBC87C: 250 ms hold, 1−0.01^s smoothing, 2/3-step hysteresis) | User asked for a simple note/cents readout in the first build | implemented |
| D11 | Debug and profile builds accept an intent extra `testToneHz` that mixes a sine into the mic signal | The emulator mic only delivers silence; needed to see the view working and to profile under steady load | debug/profile only |
| D12 | The FFT is PFFFT (float, SIMD) instead of the original's Q15 radix-2 | User decision 2026-11-08 | implemented |
| D13 | Sensitivity defaults to Maximum instead of Normal | User decision 2026-11-08: Normal leaves ordinary mic sound almost black on a fresh install | implemented |
