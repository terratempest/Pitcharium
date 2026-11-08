# 03: DSP front end, from an analysis frame to the pitch-axis spectra

This page covers what each worker thread does to one frame before the harmonic analysis in [04](04-pitch-detection.md).

**Notation.**
- **W**: the window length in samples.
- **S = W/2+1**: the number of spectral bins.
- **P = 3072**: the number of pitch-axis bins.
- Certainty tags: **C** = certain, **I** = inferred, **O** = open.
- **Q15**: 16-bit fixed point, where 32767 means 1.0.
- **bf**: power-of-two block-float conversion from int32 to int16 (0x18DE38 / 0x18E37C). It returns its scale.
- **norm**: scale in place so the positive peak is 32767 (0x18C864).

The original runs this whole page in Q15/Q16 fixed point. The clone uses float; see [clone-mapping](clone-mapping.md).

## Graph

```mermaid
flowchart TD
    in["CaptureFrame s16[W]<br/>halves swapped"]
    clamp["worker_loop 0xD904C<br/>clamp -32768 to -32767"]
    agc["norm_absmax_inplace<br/>0x18CAEC<br/>peak to 32767<br/>input_scale = peak/32767"]
    subgraph WIN["window object, chosen by windowType"]
        gauss["Gaussian 0x14CD64<br/>ctor 0x14B6D8<br/>g and dg windows<br/>2 real FFTs"]
        hann["Hann 0x14AF1C<br/>ctor 0x14A840<br/>1 FFT, then 1-2-1 over 4<br/>in frequency"]
    end
    fft["fft_real 0x190198<br/>radix-2 Q15 0x18FE60<br/>real recombine 0x18E690"]
    reas["spectrum_estimator<br/>0x156068<br/>power and inst. frequency<br/>threshold 0"]
    pmap["pitch_mapper 0x156AD0<br/>Q16 freq to Q16 pitch-axis pos"]
    s14["stage14 = bf(power) x a[k]<br/>energy = clamp01(...)"]
    s20["stage20 = bf(sqrt power) x sqrt a[k]<br/>norm"]
    hm1["harmonic_mapper 0x15A2B8<br/>16-tap Gaussian splat"]
    hm2["harmonic_mapper 0x15A2B8"]
    s2c["stage2c P bins<br/>power on pitch axis"]
    s44["stage44 P bins<br/>magnitude on pitch axis"]
    conf["confidence_gate 0x18B4D4<br/>30 dB range"]
    pitch["to 04 pitch detection"]

    in --> clamp --> agc
    agc --> gauss & hann
    gauss --> fft
    hann --> fft
    fft -- "X and X' complex Q15, S bins" --> reas
    reas -- "freq Q16, S" --> pmap
    reas -- "power int32, S" --> s14 & s20
    pmap -- "pitch_map u32, S" --> hm1 & hm2
    s14 --> hm1 --> s2c
    s20 --> hm2 --> s44
    s14 -- "energy" --> conf
    s2c --> pitch
    s44 --> pitch
    conf --> pitch
```

## Nodes

| Node | Role | Address | Evidence | Constants | Cert |
|---|---|---|---|---|---|
| worker_loop | Waits on its semaphore, clamps samples, calls pipeline vtable slot 5, publishes the result | 0xD904C | `src/auto/text_000d8d98.cpp:92-200` | | C |
| frame_state_ctor | 208-byte AnalysisFrameState holding every stage buffer | 0x14E548 | `src/auto/text_0014e548.cpp` | pitch_map, stage14, stage20 have S; stage2c..8c have P; periodic98/a4 have 384; notes 96; chroma 12 | C |
| norm_absmax_inplace | Per-frame normalisation: scale so abs-peak = 32767. A silent frame becomes zeros with scale 1.0. Frames already at or above 0x7FFF are left alone | 0x18CAEC → 0x18C8BC → 0x18C3BC | `src/auto/text_0018c1b8.cpp`, disassembly | returns peak/32767 | C |
| window_gaussian | Two windowed FFTs: x·g and x·dg. `g[i] = exp(-((i-N/2)·3/(N/2))²)` and `dg[i] = (g[i]-g[i-1]) · 0.15915494309189535` (1/2π), both stored fftshifted, Q15 | 0x14CD64 (ctor 0x14B6D8, factory 0x14CBE8) | `src/auto/text_0014cbe8.cpp:38-70`, `docs/RECOVERY_GAUSSIAN_FFT_OWNER_0014B6D8.md` | width 3.0 | C |
| window_hann | FFT of the raw frame, then the Hann window applied in frequency: `X[k] = (X[k-1] + 2X[k] + X[k+1]) >> 2`, edges `(X0+X1) >> 1`. Plus signs, because the frame is half-rotated. Derivative spectrum `D[k] = (c+jd)·X[k-1] + (a+jb)·X[k+1]` with Q15 coefficients | 0x14AF1C (ctor 0x14A840, factory 0x14ABB0) | `src/auto/text_0014abb0.cpp:57-105`, `docs/RECOVERY_FILTER_FFT_OWNER_0014A840.md` | | C |
| fft_real | Real FFT of length N, done as an N/2 complex radix-2 FFT plus recombination. Bit-reverse swap table; the first stage is exact half-sums and later stages are Q15 twiddles with `>>16`, i.e. 1/2 per stage | 0x190198 → 0x18BEB4, 0x18FE60, 0x18E690 (ctor 0x18EA90) | `src/auto/text_0018fe60.cpp`, `docs/RECOVERY_FFT_CONSTRUCTOR_0018EA90.md`, `include/fft_types.h` | twiddles ×32767; recombine tables ×16383.5 | C |
| spectrum_estimator | Per bin: `power = re² + im²`. If power > 0, `freq = (k << 16) + ((im·dre − re·dim) << shift) / power`, in Q16 bins (reassignment, not phase-vocoder differencing). Otherwise freq = energy = 0 | 0x156068 | `src/auto/text_00156068.cpp:60-130` | threshold argument is the literal 0 (call at 0x14FE80-0x14FEA0) | C |
| pitch_mapper | `bin = (12·log2(f/ref) + 69 − 11.5) · 3072/96`, via a log2 table; −1 when out of range | 0x156AD0 (factory 0x156DE8) | `src/auto/text_00156068.cpp:162-214` | axis MIDI 11.5–107.5, 32 bins/semitone, ref MIDI 69 (.so 0x271F00) | C |
| bin_weights | `a[k] = 1 − exp(−(π·k / (W >> 8))²)` and `sqrt(a[k])`, Q15. Built in 0x151488, applied in 0x14FAA8. a[0] = 0, so DC is removed. Roll-off (a = 0.63) at Fs/(256π): 13.7, 27.4 or 54.8 Hz | 0x151488 | `src/auto/text_00151488.cpp` | | C |
| stage14 / energy | `stage14 = bf(power) × a[k]`. `energy = clamp01(input_scale² · 2⁻³⁰ · transform_scale · Σ stage14)`, stored at frame+0xCC | in 0x14FAA8 | `src/auto/text_0014faa8.cpp` | | C |
| stage20 | Table sqrt of power, then bf, then × sqrt(a), then norm | in 0x14FAA8 | `text_0014faa8.cpp:56-62` (sqrt table `D_0066980C`) | | C |
| harmonic_mapper | Splats each spectral bin onto the pitch axis with a 16-tap Gaussian kernel (12-bit phase, spread 2.0), skipping amp ≤ 3 or pos < 0, coeff = amp >> 2. Accumulates in int[P+32], then bf | 0x15A2B8 (+0x15A08C, builder 0x1575B8) | `src/auto/text_00159628.cpp:44-129`, `text_001575b8.cpp` | 16 taps | C |
| confidence_gate | `level = min(sqrt(energy)·100, 1)`. `conf = max(0, (20·log10(level) + 30) / 30)`. 0 below level 0.0316 (−30 dB) | 0x18B4D4 | `src/auto/recovered_agent_0018b4d4.cpp` | range 30 dB | C |

## Not present (C)

- No Hamming or Blackman window.
- No autocorrelation, YIN or cepstrum.
- No time-domain DC or high-pass filter.
- No anti-alias filter.
