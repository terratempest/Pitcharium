# Open questions

Each entry gives what was tried and where to look next. Items are grouped by how much they matter to the four priorities.

## Affects DSP, pitch detection or the spectrogram

| # | Question | Tried | Next |
|---|---|---|---|
| 1 | **Resolved 2026-11-08** (see `core/FrameAnalyzer.cpp`, `core/DetectorTables.cpp`). Arithmetic of the harmonic kernels (PositiveSum, WeightedMinima, NegativeWeightedSum) and their tables `D_00669224`, `D_006691A0`, `D_006692A8`: forward/backward harmonic counts per bin, the compensation curve | Formulas read from the recovered sources (`include/pcm_kernels.h`, `pcm_dispatch_tables.cpp`, `recovered_agent_0014df8c.cpp`, `0014e1f0.cpp`) | Walk the disassembly of one instance of each family; dump the tables from the `.so` or compute them from `detector_ctor` 0x151488 |
| 2 | **Resolved 2026-11-08**: A = (1−e^{jθ})/(8π), C = (1−e^{−jθ})/(8π), θ = 2π/N (`core/DetectorTables.cpp`). The Hann-path derivative coefficients `(a+jb)` and `(c+jd)` (ctx+8..+0xE in 0x14A840) | Their form is known | Read the constructor arithmetic and compute the values for W = 2048/4096/8192 |
| 3 | Consumer of tracker 2 (aux+0x24, pitch curve stage68) | No reader found | Scan views that handle tag `D_006697C4` (`text_00078274`, `text_0007e018`, `text_000c8e50`, `text_000e2bd0`, `text_000be7b4`, `text_00115f28`) for loads of `[event,#0x24]` |
| 4 | Consumers of stage44 and stage8c | None found; possibly vestigial | Search for loads at frame +0x44 and +0x8C |
| 5 | Other readers of `sensitivityType` (settings+0xC, tracker +0x10) | Only 0x7BBE8 found | Exhaustive scan for loads of +0xC from AudioSettingsRecord pointers |
| 6 | Sense of the landscape rotation of the spectrogram (newest column at the bottom versus the top) | Derived from matrix helpers, using an "a then b" convention | Confirm on the original app in an ARM emulator (screenshot), or trace `text_0019980c.cpp` multiply order |
| 7 | Exact Low/Medium/High labels for the `sampleRate` and `analysisRate` codes | Inferred from string adjacency in `res_05` | Find the settings-screen builder that maps codes to strings |
| 14 | **Resolved 2026-11-08 by the oracle**: energy and confidence match the original to < 1e-4, so X = DFT/N is right. Absolute scale of the original's integer FFT. It only affects `energy`, hence the confidence value and the 30 dB gate. The clone assumes X = DFT/N, which the gate test matches | Inferred from the per-stage halving and the 0.5 recombination tables | Confirm with the oracle on a known-level sine |

## Affects app structure only (lower priority)

| # | Question | Next |
|---|---|---|
| 8 | Which page widget (+0xDC, +0xE4, +0xEC, +0xF4, +0x104) is which view mode | Match widget ctors against view-name strings and `viewedPage*` keys |
| 9 | Run body of the context-builder thread (0xDEBBC) | Read `text_000deeac.cpp` around the builder |
| 10 | Target of the primary service's `->draw` (layerB, slot 2) | vtable dump |
| 11 | Where Breakpad is installed; the three small "Dlg" screens (engine slots 6–8) | Low priority |
| 12 | `res_09` font identity; whether `res_00`–`res_02` are demo audio | Decode WavPack headers; check font name table |
| 13 | Config +0x14 versus +0x18 (both 108) | Readers of each field |
