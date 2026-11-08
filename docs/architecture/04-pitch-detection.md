# 04: Pitch detection, from pitch-axis spectra to note, cents, chroma and spectrogram data

Notation follows [03](03-dsp-frontend.md):
- **P = 3072**: pitch bins covering MIDI 11.5–107.5, at **N = 32** bins per semitone (3.125 cents per bin).
- **bf**: block-float conversion; **norm**: peak-normalize to 32767.
- `stageXX` names are byte offsets into the 208-byte AnalysisFrameState. They are used here only to tie back to the decomp; the clone gives them descriptive names (see [clone-mapping](clone-mapping.md)).
- Certainty tags: **C** certain, **I** inferred, **O** open.

## Layer 1: the per-frame analysis driver, 0x14FAA8 (worker thread)

```mermaid
flowchart TD
    s2c["stage2c<br/>power on pitch axis"]
    s44["stage44<br/>magnitude on pitch axis"]
    conf["confidence<br/>frame+0xC8"]
    pos["positive_sum 0x14DF8C<br/>sum of harmonics"]
    s38["stage38<br/>harmonic sum of power"]
    bg1["bg_subtract 0x18CB18<br/>minus 256-bin moving mean, clamp 0<br/>norm"]
    s50["stage50"]
    wmin["weighted_minima 0x14E004<br/>coprime-capped harmonics x64 + input<br/>x compensation curve"]
    s5c["stage5c"]
    bg2["bg_subtract 0x18CB18<br/>norm"]
    s68["stage68<br/>main salience curve"]
    neg4["neg_weighted_sum 0x14E1F0<br/>minus subharmonics x16, clamp 0"]
    neg1["neg_weighted_sum 0x14E1F0<br/>minus subharmonics x2, clamp 0"]
    s74["stage74<br/>tracker strength curve"]
    s80["stage80"]
    fold["octave fold<br/>max over 8 octaves to 384 bins<br/>bf, norm"]
    pa4["periodicA4 384<br/>full scale"]
    p98["periodic98 384<br/>x confidence"]
    s8c["stage8c<br/>stage80 x confidence<br/>no consumer found"]
    notes["note_salience 0x14D814<br/>96 notes, triangular kernel"]
    chroma["chroma 12<br/>sum over octaves, norm"]

    s2c --> pos --> s38
    s44 --> bg1 --> s50 --> wmin --> s5c --> bg2 --> s68
    s68 --> neg4 --> s74
    s68 --> neg1 --> s80
    s80 --> fold
    fold --> pa4
    fold --> p98
    conf --> p98
    s80 --> s8c
    conf --> s8c
    s68 --> notes --> chroma
```

### Exact stage order inside 0x14FAA8 (C, `src/auto/text_0014faa8.cpp`)

| # | Output (offset) | Operation |
|---|---|---|
| 0 | frame | allocate the AnalysisFrameState (0x14E548); scratch int[S], int[P], int[P+32] |
| 1 | input_scale | 0x18CAEC abs-max normalize of the PCM ([03](03-dsp-frontend.md)) |
| 2 | transform | 0x156068: power and frequency, S bins each |
| 3 | pitch_map (+0x08) | 0x156AD0 |
| 4 | stage14 (+0x14) | bf(power) × a[k] |
| 5 | energy (+0xCC) | `clamp01(input_scale² · 2⁻³⁰ · scale · Σ stage14)` |
| 6 | stage20 (+0x20) | sqrt, then bf, then × sqrt a, then norm |
| 7 | stage2c (+0x2C) | harmonic_mapper(pitch_map, stage14), bf |
| 8 | stage38 (+0x38) | PositiveSum (table `D_00669224`) on stage2c, bf, **not** normalized |
| 9 | stage44 (+0x44) | harmonic_mapper(pitch_map, stage20), bf |
| 10 | stage50 (+0x50) | bg_subtract(stage44, 256), norm |
| 11 | confidence (+0xC8) | 0x18B4D4(min(1, sqrt(energy)·100), 30) |
| 12 | stage5c (+0x5C) | `stage50 + (WeightedMinima(stage50) << 6)` (table `D_006691A0`), bf, × compensation (Q15, detector+0x80) |
| 13 | stage68 (+0x68) | bg_subtract(stage5c, 256), norm |
| 14 | stage74 (+0x74) | `max(0, stage68 − (NegWeightedSum(stage68) << 4))` (table `D_006692A8`), bf, norm |
| 15 | stage80 (+0x80) | same with `<< 1`, bf, norm |
| 16 | periodic98 (+0x98) | `max over octaves of stage80[oct·384 + i]`, bf, norm |
| 17 | periodicA4 (+0xA4) | copy of periodic98 **before** confidence scaling |
| 18 | stage8c, periodic98 | `× (short)(conf · 32767)` (Q15 multiply) |
| 19 | notes (+0xB0) | 0x14D814(stage68), 96 values, abs-normalized |
| 20 | chroma (+0xBC) | `chroma[pc] = Σk notes[pc + 12k]`, bf, norm |

### Detector tables (built in `detector_ctor` 0x151488, `src/auto/text_00151488.cpp`, C)

- **Harmonic offsets.** 32 harmonics, each at `round(65536 · 12·log2(h) · 32)` (Q16 pitch bins).
- **Harmonic weights.** `1/h`, normalized to **unit sum** (0x18B1DC), stored as Q15.
- **Harmonic counts and compensation.** Forward and backward harmonic counts per bin, the compensation curve (Q15), and the triangular note windows (`+0x8C` tri, `+0x98` (1−tri)/2, both unit-sum).
- **Kernels.** The kernel families are in `include/pcm_kernels.h` and `src/auto/pcm_dispatch_tables.cpp`:

| Kernel | What it computes |
|---|---|
| PositiveSum | sum over harmonics |
| WeightedMinima | each weighted harmonic is capped by the sum of the later harmonics whose index is coprime with its own; this counters octave errors |
| NegativeWeightedSum | weighted sum at subharmonic positions, used to suppress candidates that are really harmonics of a lower note |

The per-kernel arithmetic was taken from the recovered sources. It has not been verified instruction by instruction (I).

### note_salience (0x14D814, `src/auto/text_0014d814.cpp:55-85`, C)

For each note k from 0 to 95 (a non-overlapping 32-bin block of stage68, centred on MIDI 12+k):
- `dot = Σ x·c >> 15`
- `val = Σ max(x − dot, 0)·tri >> 15`

The 96 results are then abs-normalized. Notes and chroma are **not** scaled by confidence.

## Layer 2: publication and the note tracker (GL thread, per frame)

```mermaid
flowchart TD
    worker["worker_loop 0xD904C<br/>Payload = frame and analysis<br/>status Ready"]
    collect["analysis_pool_collect 0xDA668<br/>FIFO pop, round-robin order"]
    tick["ui_update_collect 0xDFE7C<br/>per GL frame, loops over all ready results"]
    t1["tracker 1, aux+0x1C<br/>pitch curve = stage38"]
    t2["tracker 2, aux+0x24<br/>pitch curve = stage68<br/>no consumer found"]
    upd["tracker_update 0x106DC0<br/>vtable slot 12"]
    latch["peak_latch 0x106A10<br/>radius 16, over 150 ms, x1.5"]
    snap["nearest note<br/>stickiness 0.5"]
    smooth["tracker_display_smooth 0x106088<br/>per-note blend 1-0.001^dt<br/>selected 1-1e-8^dt"]
    chord["chord_provider 0x11265C<br/>chroma/32767"]
    ev1["snapshot event, tag D_006697C0<br/>source provider: all payloads"]
    ev2["snapshot event, tag D_006697C4<br/>aux: trackers and chords"]
    spec["Pitch Spectrogram<br/>see 05"]
    tuner["tuner and strobe views<br/>0xBC87C and others"]

    worker --> collect --> tick
    tick -- "ts, stage2c, stage74, stage38, conf" --> t1 --> upd
    tick -- "ts, stage2c, stage74, stage68, conf" --> t2 --> upd
    upd --> latch --> snap --> smooth
    tick -- "chroma" --> chord
    tick --> ev1 --> spec
    smooth --> ev2
    chord --> ev2
    ev2 --> tuner
    ev2 --> spec
```

| Node | Role | Address | Evidence | Constants | Cert |
|---|---|---|---|---|---|
| analysis_pool_collect | Pops completed results in round-robin (therefore time) order: CAS Ready→Collecting, copy into SourceProvider.result | 0xDA668 | `src/auto/recovered_agent_000da668.cpp` | | I (slot mapping from vtable dump 0x28FA18) |
| ui_update_collect | Per GL frame (analysis_controller tick, slot 22), for each collected result: `deliver_analysis` to both trackers, chroma to chords, snapshot events, then `update_auxiliary` | 0xDFE7C | `src/auto/text_000dfe7c.cpp:140-285` | | C |
| tracker_ctor | 208-byte note tracker. Copies settings, the 12 calibration cent offsets (+0x1C), and 96 NoteRecords (28 B each) at +0x48: {note, calibrated = note + off[note%12]·0.01, measured, strength, freq = 2^((cal−69)/12)·ref, first_bin, last_bin}. Also 12 per-class latches at +0xA8 | 0x109DD8 | `src/auto/text_00109dd8.cpp` | vtable 0x290B68 | C |
| tracker_update | Peak search on **stage74** (via peak_latch), then parabolic refinement on **log amplitude** of the pitch curve: `δ = 0.5(a−c)/(a+c−2b)`. Hz from pipeline slot 4 (bin→Hz). Nearest note by \|calibrated − measured\|, weighted 0.5 for the currently selected note. Per-note strength = `mean(stage74[first..last)) / 32768`, normalized to max, × 1/conf | 0x106DC0 | `src/auto/text_00106dc0.cpp` | | C |
| peak_latch | Follows the local max within ±16 bins. A challenger must persist more than 150 ms and be at least 1.5× the current peak, otherwise it is dropped | 0x106A10 | `src/auto/recovered_values_getter_0010652c.cpp` (the file name is misleading; it holds 0x106A10) | 150 ms, ×1.5, radius = N/2 = 16 | C |
| tracker_freq_query | Amplitude and Hz of the strongest peak in [lowHz, highHz], using the same parabolic step | 0x1065D8 | `src/auto/text_0010652c.cpp` | | C |
| tracker_display_smooth | Display smoothing. `pitch_steps = (measured − calibrated)·200`, so cents = steps × 0.5. `freq_steps = Hz·10`. Hysteresis of 2/3 step | 0x106088 | `src/auto/text_00105550.cpp:313-345` | 0.001 and 1e-8 bases | C |
| tracker getters | Slot 4: note record by MIDI. Slot 5: selected note. Slot 6: smoothed selected note. Slot 7: strongest note. Slot 8: strongest octave per pitch class. Slots 9 and 10: Hz×0.1 and cents×0.5. Slots 1 and 3: the 12 calibration offsets (0x10652C) | 0x105D74-0x106014 | `src/auto/text_00105550.cpp:153-310` | | C (slots 9 and 10 are I) |
| reference_hz | `ref = calHz · 2^((9 − pc − cents/100)/12)`, then folded by whole octaves to the octave nearest 440 Hz | 0xD5630 | `src/auto/recovered_agent_000d5630.cpp` | default 440 Hz, pc 9 | C |
| chord_provider | 12 floats (chroma/32767) matched against 6 templates × 12 roots | 0x11265C | `src/auto/text_000dfe7c.cpp:195-202` | | C |

## Sensitivity setting (C)

- **Display only.** `sensitivityType` does not affect detection. It is excluded from the analysis cache key (`text_000deeac.cpp:70`) and is never read by 0x14FAA8 or 0x106DC0.
- **Its only consumer is the Pitch Spectrogram** (0x7BBE8, `text_0007b2e4.cpp:162-165`):

| sensitivityType | Spectrogram source |
|---|---|
| Normal (0, the default) | periodic98 (dimmed by confidence) |
| Maximum (1) | periodicA4 (always full scale) |

**I**: no other readers exist. The search was not exhaustive.

## Temperaments and calibration

- **Temperament data.** `res_03` holds about 50 temperaments, each 12 cent offsets per pitch class. They feed `calibrated = note + off·0.01` in the tracker and the bent note lines in the spectrogram overlay (C).
- **Default temperament name.** "Equal Temperament" (Config+0x2C).

## Corrections found during implementation (2026-11-08, C)

- The tracker's 150 ms latches read the **wall clock**, not the frame timestamp (the timestamp argument is only stored).
- Getters slot 4, 7 and 8 return records from the **smoothed** note vector.
- There is no confidence or strength gate on the selected note; confidence only scales per-note strengths (all 0 when confidence is 0). Digital silence clears the selection because no strict local maximum exists.
- The parabolic refinement starts from the stage74 peak, then hill-climbs on the pitch curve (stage38 for tracker 1) before the log-parabola step.
- WeightedMinima: M(i) = Σ_{r<N−1} min(w_r, Σ_{j>r, gcd(r+1,j+1)=1} w_j) with w_k = c_k·x(i+off_k). NegativeWeightedSum reads **below** the pitch (i − off_h, h ≥ 2).
- Compensation curve: comp[j] = min(T)/T[j], with T[j] the weighted sum of the bin-weight curve at the harmonic positions of j.
- bg_subtract window is x[i−128 .. i+127]; the first and last 128 bins use the first/last full window.
- Harmonic mapper kernel: Gaussian with σ = 8/π bins over 16 taps (l = −7..8), positions quantized to 1/4096 bin.
