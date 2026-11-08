# Oracle: Pitcharium vs the original PitchLab Pro code

This folder compares Pitcharium's analysis with the **original** app's analysis code, stage by stage, on identical input frames.

- **The original side.** The original runs under [Unicorn](https://www.unicorn-engine.org/), executing the real ARM instructions of `orig/pitchlabpro1020.so` from the decomp folder.
  - The binary is read in place, after a SHA-1 check, and is never copied into this repository.
  - Calls into libc and libm are replaced with Python stubs, and so are the library's internal `operator new` and `operator delete`.
- **Our side.** Pitcharium's side is `stage_dump`, built from `native-tests/`.
- **Shared frames.** `stage_dump` builds the int16 analysis frames the way the original does: `>> 1`, sample-picking decimation, the W−H zero prefill, and the half swap. Both sides then analyse exactly those frames.

## Files

| File | Role |
|---|---|
| `arm_image.py` | Loads the ARM32 library into Unicorn (ELF segments, relocations, import stubs, softfp calls) |
| `run_original.py` | Runs the original. Setup: config record, maths tables (0x11E4C8), window factory, pipeline (0x1555D8), tracker (0x109DD8). Then, per frame: analysis (0x14FAA8), tracker update (0x106DC0) and smoothing (0x106088) |
| `stages.py` | The shared record format for frames and stage dumps |
| `compare.py` | Stage-by-stage comparison of two dumps (CLI and `summarize()`) |
| `make_signals.py` | The test signals |
| `run_suite.py` | Runs every signal and configuration through both sides and writes `REPORT.md`; `--check` enforces the tolerances |
| `REPORT.md` | The latest results |

## Running (WSL)

This needs a Python with the `unicorn` package, and your own copy of the original library with the matching SHA-1.

```bash
cmake -S native-tests -B ~/pm-oracle-work/build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build ~/pm-oracle-work/build
```

```bash
export PITCHLAB_ORIGINAL_SO=/path/to/pitchlabpro1020.so
cd oracle && python run_suite.py --stage-dump ~/pm-oracle-work/build/stage_dump --work ~/pm-oracle-work/suite --jobs 8 --check
```

The full suite (43 cases × 60 frames) takes about 3 minutes on 8 cores. The original analyses a frame in about 0.15 s under emulation, after an 8 s one-off maths-table setup.

## What the comparison measures

Each side's vectors are scaled to their own positive peak before comparing. The original stores Q15 integers with block-float scaling; Pitcharium stores floats.

- **Steady-state frames.** These are the frames whose window is completely filled with signal, and they carry the tolerances.
- **Onset frames.** These are the first W/H − 1 frames after a signal starts, and they are reported separately. The signal then sits only in the window's tail, where the original's Q15 window values are tiny integers (often 0), so its output is heavily quantized. Pitcharium's float output is not. The error falls from about 1.0 to about 0.01 as the window fills. Confidence is near zero in the first onset frames on both sides.
- **The tracker.** The original reads the wall clock for its 150 ms latches. The oracle drives that clock from the frame time, in integer milliseconds.

## Results (2026-11-08)

All 43 cases are within tolerance. Steady-state figures:

| Measure | Result |
|---|---|
| Stage error | ≤ 1% of peak in most cases. Worst cases: about 7% for a tone in noise (stage74) and 2–3% for chroma/notes on very quiet or sweeping input |
| Reassigned frequency | within 0.05 bins |
| Pitch-axis positions | within about 1 bin at low-energy FFT bins (0.01–0.1 bins at the peaks) |
| Confidence and energy | identical to < 1e-4. This confirms Pitcharium's FFT scaling assumption (open question 14) |
| Tracker | same note in 98–100% of frames; measured pitch within 0.021 cents |
