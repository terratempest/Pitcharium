# 00: System overview of PitchLab Pro 1.0.20 (the original)

This is a map of the original app, built from the decomp so PitchMaster can recreate it.

- Every node in the layer pages carries its original address, the evidence for it in the decomp (**R** = a local checkout of the decomp) and a certainty tag: **C** certain, **I** inferred, **O** open.
- The project rules are in [CLAUDE.md](../../CLAUDE.md).

| Page | Covers |
|---|---|
| [01 App structure](01-app-structure.md) | Java shell, JNI, engine, view tree, settings, resources |
| [02 Audio input](02-audio-input.md) | OpenSL capture, gain, decimation, framing, worker dispatch |
| [03 DSP front end](03-dsp-frontend.md) | normalization, Gaussian/Hann windows, FFT, reassignment, pitch-axis mapping |
| [04 Pitch detection](04-pitch-detection.md) | harmonic kernels, salience, octave fold, note tracker, sensitivity |
| [05 Rendering](05-rendering.md) | GLES2 renderer, Pitch Spectrogram in depth |
| [06 Threads and timing](06-threads-timing.md) | threads, lock-free handoff, frame timing |
| [open questions](open-questions.md) | everything not yet resolved |
| [clone mapping](clone-mapping.md) | each original stage, mapped to its planned PitchMaster equivalent |
| [decisions](decisions.md), [deviations](deviations.md) | settled project decisions and intentional differences |

## Mic to pixels

```mermaid
flowchart LR
    mic(["microphone"])
    subgraph AUD["audio thread, see 02"]
        sl["OpenSL ES<br/>44.1 kHz, 512-frame buffers"]
        g["halve: shift right 1"]
        d["decimate by 4, 2 or 1<br/>no anti-alias"]
        f["frame W = 8192/div<br/>hop W/4, 8 or 16<br/>swap halves"]
    end
    subgraph WRK["4 worker threads, see 03 and 04"]
        n["peak normalize"]
        w["Gaussian or Hann window<br/>Q15 real FFT"]
        r["reassigned frequency per bin"]
        m["map to 3072 pitch bins<br/>32 per semitone"]
        h["harmonic kernels<br/>sum, coprime minima, subharmonic removal"]
        o["octave fold to 384<br/>notes 96, chroma 12<br/>confidence"]
    end
    subgraph GL["GL thread, per vsync, see 05 and 06"]
        c["pop results FIFO"]
        t["note tracker<br/>latch, parabolic, stickiness"]
        sp["Pitch Spectrogram<br/>1 column per result<br/>256 x 384 ring texture"]
        v["tuner, strobe, chord views"]
        dr["batch renderer, GLES2"]
    end
    scr(["screen"])

    mic --> sl --> g --> d --> f
    f -- "drop if worker busy" --> n --> w --> r --> m --> h --> o
    o --> c
    c --> t --> v --> dr
    c --> sp --> dr
    dr --> scr
```

## Key numbers at the default settings (C)

| Setting | Value |
|---|---|
| Window | Gaussian, width 3.0 |
| Rate | 22050 Hz |
| Window length | W = 4096 (186 ms) |
| Hop | 256 samples (11.6 ms, 86 frames/s) |
| Pitch axis | MIDI 11.5–107.5 in 3072 bins (3.125 cents per bin) |
| Confidence gate | 30 dB |
| Spectrogram | 256 columns = 3.0 s of history, 384 rows = 12 pitch classes × 32 |
| Sensitivity | Normal, so the spectrogram is dimmed by confidence |
| Reference | A4 = 440 Hz, Equal Temperament |
