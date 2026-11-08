# 02: Audio input, from the microphone to analysis frames

**Paths and terms used on this page:**
- **R** is the decomp root. Paths below are relative to R.
- Addresses are virtual addresses in `orig/pitchlabpro1020.so`.
- Certainty tags: **C** = certain, **I** = inferred, **O** = open.
- **W** is the analysis window length in samples, **H** is the hop between windows in samples, and **div** is the decimation divisor.

## Graph

```mermaid
flowchart TD
    subgraph UI["GL thread (settings and session, per frame tick)"]
        cfg["startup_config<br/>0x62F80<br/>base rate 44100, 4 workers"]
        defs["default_settings<br/>0x39D84<br/>window=Gaussian, sampleRate=1, analysisRate=2"]
        load["settings_loader<br/>0x3CAD4<br/>SharedPreferences blob"]
        metrics["analysis_metrics<br/>0x6142C<br/>div {4,2,1}, W=8192/div, H=W/4,8,16"]
        sess["session_update<br/>0xDEEAC<br/>rebuild when settings change"]
    end
    subgraph SL["OpenSL ES audio thread"]
        factory["opensl_factory<br/>0x1AFF20<br/>512 frames per buffer"]
        init["opensl_init<br/>0x1AE510<br/>mono s16, 2-buffer queue"]
        cb["capture_cb<br/>0x1AE304<br/>flip buffer, re-enqueue"]
        take["recording_sink_take<br/>0xDA918"]
        gain["capture_gain_adapter<br/>0xD59A0<br/>sample shifted right 1, i.e. -6 dB"]
        dec["decimate_pick<br/>keep every div-th sample<br/>phase carried, no anti-alias"]
        shared["shared_capture_ring<br/>1 s, mutex<br/>waveform and strobe views"]
        pend["pending_ring<br/>prefilled W-H zeros"]
        emit["frame_emit<br/>copy W, swap halves<br/>advance H"]
        disp["pool_dispatch<br/>0xD7828<br/>round robin, DROP if busy"]
    end
    workers["analysis workers x4<br/>see 03 and 04"]

    cfg --> metrics
    defs --> load --> metrics
    metrics --> sess
    sess --> factory --> init --> cb
    cb -- "s16[512]" --> take
    take --> gain -- "s16[512]" --> dec
    dec -- "s16[512/div]" --> shared
    dec -- "s16[512/div]" --> pend --> emit
    emit -- "CaptureFrame: settings, ts ms, s16[W]" --> disp --> workers
```

## Nodes

| Node | Role | Address | Evidence | Constants | Cert |
|---|---|---|---|---|---|
| startup_config | Global config record at `D_00669740`; full field table in [01](01-app-structure.md#global-config) | 0x62F80 | `src/auto/text_00062484.cpp:250-273`, disassembly 0x62FD4-0x6301C | +0x00 = 44100, +0x0C = 4 workers | C |
| default_settings | Built-in defaults for the audio settings record | 0x39D84 | `src/auto/text_00039ac4.cpp:103-112` | window 1 (Gaussian), sampleRate 1, analysisRate 2, sensitivity 0, calibration pitch class 9 (A), 440.0 Hz | C |
| settings_loader | Reads the 6 audio fields from the saved settings, falling back to current values | 0x3CAD4 | `src/auto/text_0003cad4.cpp:222-232` | keys `windowType`, `sampleRate`, `analysisRate`, `sensitivityType`, `calibrationPitch`, `calibrationHz` | C |
| analysis_metrics | Settings to {rate_hz, W, H} | 0x6142C | `src/auto/recovered_audio_analysis_metrics.cpp` | divisor table at .so 0x27173C = {4,2,1}; rate = 44100/div; W = 8192/div; H = W/4, W/8, W/16 for analysisRate 0/1/2 | C |
| session_update | Rebuilds the analysis context when settings change (the cache key leaves out sensitivity). Applies a 0.1 s fade-in to **playback only** | 0xDEEAC | `src/auto/text_000deeac.cpp:65-72, 259-290` | Config+0x24 = 0.1 s | C |
| opensl_factory | Builds the OpenSL context; frames per buffer = (44100 << 9) / 44100 | 0x1AFF20 | `src/auto/recovered_voice_factory.cpp`, `docs/RECOVERY_OPENSL_AUDIO_FACTORY.md` | always 512 frames (base rate, not the analysis rate) | C |
| opensl_init | Engine, recorder (default mic, mono, 16-bit LE, rate×1000 mHz) and player; 2-deep simple buffer queue | 0x1AE510 | `src/auto/text_001ae510.cpp`, `docs/RECOVERY_OPENSL_AUDIO_INITIALIZATION.md` | 2 capture + 2 playback buffers | C |
| capture_cb | Queue callback: hands `buf[(idx-1)&1]`, 512 samples and the rate to the consumer, flips the buffer and re-enqueues | 0x1AE304 | `src/auto/recovered_agent_001ae304.cpp`, `docs/RECOVERY_AUDIO_CAPTURE_QUEUE_CALLBACK.md` | consumer at Recorder+0x70 | C |
| recording_sink_take | Capture consumer (0xA0-byte CaptureState): gain, decimate, append, emit | 0xDA918 | `src/auto/text_000da918.cpp`, ctor 0xDC858 `text_000dc858.cpp` | frame timestamp = Q32 ms | C |
| capture_gain_adapter | Stateless: `dst[i] = src[i] >> 1` (arithmetic shift). There is no fade and no AGC here | 0xD59A0 | disassembly; built at `text_000dc858.cpp:127-154` | shift 1 | C |
| decimate_pick | In-place `adj[k] = adj[off + k*step]`, with `off = (count+off) % step` carried between callbacks | inside 0xDA918 | `text_000da918.cpp:127-135` | step 4/2/1 | C |
| shared_capture_ring | 1 s of decimated audio under a mutex; read by the UI thread for waveform and strobe views | inside 0xDA918 / 0xDD164 | `text_000da918.cpp:72-88`, `text_000dd164.cpp` | capacity rate_hz | C |
| pending_ring | Private framing ring, prefilled with W−H zeros so the first frame arrives after one hop | inside 0xDA918 | `text_000da918.cpp:136-152` | capacity 44100 | C |
| frame_emit | While used ≥ W: copy W samples, swap halves (fftshift, which puts the window centre at index 0), then head += H | inside 0xDA918 | `text_000da918.cpp:153-181` | CaptureFrame 40 B: settings 24 B, ts at +0x18, `vector<u16>` at +0x1C | C |
| pool_dispatch | Round-robin hand-off to 4 workers. **If the next worker is not idle, the frame is dropped** | 0xD7828 | `src/auto/text_000d7128.cpp:127-151` | status enum in `include/recovered_analysis_worker_layout.h` | C |

## Facts that matter for the clone

- **No front-end filtering.** There is no anti-alias filter before decimation and no time-domain DC removal (C). The LCG table seeded `0xAC1DCAFE` in 0xDC858 is never read, so it is not dither (C). The only low-cut is the spectral bin weighting in [03](03-dsp-frontend.md).
- **At default settings,** 22050 Hz, W = 4096 (186 ms) and H = 256 (11.6 ms, about 86 frames/s). Each 512-sample callback decimates to 256 samples, exactly one hop, so every callback emits one frame (C).

| sampleRate code | div | rate (Hz) | W | H at Low / Med / High |
|---|---|---|---|---|
| 0 | 4 | 11025 | 2048 | 512 / 256 / 128 |
| 1 (default) | 2 | 22050 | 4096 | 1024 / 512 / 256 |
| 2 | 1 | 44100 | 8192 | 2048 / 1024 / 512 |

The Low/Medium/High labels for the codes are **I**: they are inferred from where the strings sit in `res_05`.
