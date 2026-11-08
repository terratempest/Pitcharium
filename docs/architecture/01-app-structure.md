# 01: App structure

Certainty tags: **C** = certain, **I** = inferred, **O** = open.

Where the evidence lives:
- **Java**: `sources\com\musician\tuner` in the decompiled shell. Names are ProGuard-obfuscated.
- **Native**: R (`src/auto` unless a `docs/` path is given).
- **Resources**: the decoded resource folder.

## Layer 1: Java shell, JNI and the native engine

```mermaid
flowchart TD
    subgraph JAVA["Java shell (thin)"]
        act["ActivityMain<br/>lifecycle, dialogs, wake lock"]
        glv["ak: GLSurfaceView, ES2<br/>continuous render"]
        ren["am: Renderer"]
        nat["PitchLabNative<br/>18 static synchronized natives<br/>+ Runnable queue"]
        prefs["af: settings blob<br/>SharedPreferences"]
        bill["t: in-app billing v3<br/>8 SKUs"]
        evts["event classes aa z y ab ad ae ac<br/>dialogs, sound, purchase"]
    end
    subgraph NATIVE["libPitchLab.so (C++)"]
        jni["20 JNI exports"]
        eng["app_engine 0x3E50C<br/>root App, slot 5 = frame"]
        rsvc["renderer_service 0x1AC0D4"]
        mm["message_manager 0x138464<br/>screen stack, input, update, draw"]
        root["main_controller 0x733E8<br/>root screen"]
        ac["analysis_controller 0xD9454<br/>audio and analysis owner"]
        panes["2 pane widgets<br/>split screen A and B"]
        pager["view pager<br/>6 pages, swipe and snap"]
        pages["page views<br/>spectrogram = page 0xFC"]
        owners["ui owner and billing owner<br/>native to Java events"]
    end

    act --> glv --> ren --> nat
    act --> nat
    act --> prefs
    bill --> nat
    nat --> jni
    jni --> eng --> mm --> root --> ac --> panes --> pager --> pages
    jni --> rsvc
    owners -- "jobject list, popped per frame" --> evts
    evts --> act
```

| Node | Role | Address / class | Evidence | Cert |
|---|---|---|---|---|
| ActivityMain | Calls `JNIasdfjhv(…, densityDpi, min(w,h), settings bytes)` in onCreate. Also handles onResume/onPause/onDestroy, Back/Menu, and the text and number dialogs (ids 100/101) | Java `ActivityMain` | `ActivityMain.java` | C |
| GL view and renderer | ES 2 GLSurfaceView in continuous mode (`setRenderMode` is never called). Surface events go to `JNIkhajkld` (a no-op) and `JNIhxzcjkl(w,h)` | `ak`, `am` | `ak.java`, `am.java` | C |
| PitchLabNative | Declares the natives and holds the Java→native Runnable queue | Java | `PitchLabNative.java` | C |
| settings blob | Settings bytes come from `JNIxcklkld()` in onPause and are stored as ints (keys `length` and `_i`) in prefs `com.musician.tuner` | `af` | `af.java` | C |
| app_engine | Root object at global+0xC, created lazily by the first frame. Slots: 2 resize, 3 touch, 4 key, 5 frame, 9 orientation, 10 serialize settings | 0x3E50C + 0x3DDAC, vptr 0x28B2F8 | `text_0003ddac.cpp`, `recovered_agent_00035b58.cpp` | C (slots 6–10 are I) |
| app_state | 0x1BC-byte state: fonts, clear colour, palette (+0x58), themes, settings (+0x198) | ctor 0x3A24C, `D_00669558` | `docs/RECOVERY_APPLICATION_STATE_CONSTRUCTOR.md` | C |
| message_manager | Screen stack, input router, update (drawA), relayout (drawB), draw (drawC), toasts | 0x138464, singleton `D_00669C50` | `text_001376fc.cpp`, `docs/RECOVERY_MESSAGE_MANAGER_*.md` | C |
| analysis_controller | Owns the audio session, analysis context and trackers. Slot 21 fans out events; slot 22 is the per-frame tick (0xDFE7C) | 0xD9454, vptr 0x28F830 | `text_000dfe7c.cpp` | C |
| pane widgets | Two 0x114-byte panes, which probably match `viewConfigA`/`viewConfigB` and split screen | `text_00071844.cpp` | | I |
| view pager | 6 pages. Swipe uses a drag threshold (0x13C730), `1−powf(1e-7,dt)` easing and velocity snap. Tap cycles sub-modes (0x133DEC) | 0xF55F4, `docs/RECOVERY_SELECTION_*.md` | | I |
| pages | +0xDC 0xEE570, +0xE4 0xC0044 (pitch/needle), +0xEC 0x80E24 (analyzer), +0xF4 0xE91E8, **+0xFC 0x7C240 (Pitch Spectrogram)**, +0x104 0x79D9C | `text_00071844.cpp` | | C for the spectrogram; O for the other page↔mode mapping |

## JNI entry points (C, Java names are obfuscated)

| Native | Address | Purpose | Thread / queued |
|---|---|---|---|
| JNIasdfjhv | 0x1DEBC | init: services, density, settings bytes | UI, direct |
| JNIhxzcjkl(w,h) | 0x1BB28 | surface changed: create or restart the renderer service; engine resize | GL |
| JNIkhajkld | 0x1AE24 | surface created: only clears env | GL |
| JNIlvbksjk | 0x1B884 | **per-frame entry**: lazy engine build, engine slot 5 | GL |
| JNIsalwqvd | 0x1B228 | pop one native→Java event object | GL |
| JNIjkcsasd | 0x1B1BC | requested orientation (1 landscape, 2 portrait, else sensor) | GL |
| JNIxkjklwv(id,kind,x,y) | 0x1D9E0 | touch → engine slot 3 | queued (`ar`) |
| JNIbvclpfv(String) | 0x1B030 | dialog text result | queued (`ap`) |
| JNIxcfdsjk(int) | 0x1B14C | key (2 Back, 1 Menu); false → `finish()` | queued (`aq`) |
| JNIklfopvs | 0x1AFCC | onResume | UI |
| JNIxcklkld → byte[] | 0x1AE4C | onPause: stop renderer, serialize settings | UI |
| JNIkxcvosd | 0x1B9AC | onDestroy | UI |
| JNIdwefjnz, JNIkjdsdfh, JNIswcjigs, JNIdhgflqd, JNIkcaiofg | 0x1C33C, 0x1C680, 0x1BF0C, 0x1BD94, 0x1C9C4 | billing messages | caller's thread |
| JNIsdsdsdw, JNIksaklwf, JNIiodflkv | 0x1ADCC, 0x1ADF8, 0x1C124 | no Java caller (Config+0x28/+0x29 setters, string dispatch) | — |

## Global config

`D_00669740`, written by init_array[3] at 0x62F80 (C).

The field names in `text_00062484.cpp` are wrong; the roles below come from the code that reads each field.

| Offset | Value | Meaning |
|---|---|---|
| +0x00 | 44100 | base capture/OpenSL rate |
| +0x04 | 1.0f | rate scale |
| +0x08 | 8 | tone-generator interpolation factor |
| +0x0C | 4 | analysis worker count |
| +0x10 | 12 | first MIDI note (axis low = 11.5) |
| +0x14 | 108 | axis high end (107.5) (I) |
| +0x18 | 108 | last note: 96 notes, 8 octaves (I) |
| +0x1C | 3072 | pitch bins |
| +0x20 | 32 | bins per semitone (spectrogram N; tracker peak radius N/2 = 16) |
| +0x24 | 0.1f | playback fade-in seconds |
| +0x28, +0x29 | 1, 1 | UI flags |
| +0x2C | "Equal Temperament" | default temperament name |

## Settings

The keys come from `res_06`; the default audio values come from 0x39D84.

| Key | Options | Default | Effect | Cert |
|---|---|---|---|---|
| `windowType` | Hanning / Gaussian | Gaussian (1) | window object, [03](03-dsp-frontend.md) | C |
| `sampleRate` | 3 codes | 1 (22050 Hz) | divisor {4,2,1}, W | C (labels I) |
| `analysisRate` | Low / Medium / High | 2 | hop W/4, W/8, W/16; spectrogram scroll speed | C (labels I) |
| `sensitivityType` | Normal / Maximum | Normal (0) | spectrogram source only | C |
| `calibrationPitch`, `calibrationHz` | | 9 (A), 440 Hz | reference_hz | C |
| `temperamentID` | about 50 (`res_03`) | Equal | per-class cents | C |
| `inTuneThreshold` | 5 / 10 / 15 cents | | tuner views | C |
| `noteNamesV2`, `noteTranspose` | 3#/2b, 2#/3b; transpose | | labels | C |
| `screenOrientation` | Automatic / Landscape / Portrait | | `JNIjkcsasd` | C |
| `splitScreenActive`, `viewConfigA`/`B`, `viewedMode*`, `viewedPage*` | | | view layout memory | C |
| `strobeWaterfallActive`, `strobeStyle2`, `stageStyle`, `polyphonicStyle` | | | other views | C |

There is no user setting for colour scheme, zoom, frequency range or scroll speed (C).

## Views

From the `res_05` strings, the `res_06` settings keys and `t.java` (C).

| View | Modes |
|---|---|
| Instrument | ribbon tuner and string display (fisheye `delta + atan(delta)·amp·3.8197`) |
| Stage Tuner | Radial, BigStrobe, Waterfall (strobe) |
| Strobe Tuner | HarmonicRibbon, HarmonicWaveform, OctaveRibbon, OctaveWaveform; optional waterfall strip |
| **Pitch Spectrogram** | `idOctaveSpectrogram`: the priority view |
| Chord Matrix | 12 roots × {maj, maj7, dom7, min, min7, dim7} |
| Tone Generator | 8-octave keyboard, waveform buttons |
| Chromatic Dials | Dials, Tiles. Possibly affected by the 1.0.20 removals made over patent concerns (I) |
| Split Screen | any two views |

Other screens: Instrument Editor/Selection, Temperament Editor/Selection, Settings, Upgrades, Help.

## Resources (26 RC4-encrypted blobs, decoded locally, C)

| Resources | Content |
|---|---|
| `res_00`–`res_02` | WavPack audio (demo audio?) (I) |
| `res_03` | temperaments |
| `res_04` | instrument tunings (about 30) |
| `res_05` | UI strings |
| `res_06` | settings schema |
| `res_07`, `res_08` | Roboto Regular and Roboto Bold |
| `res_09` | 2.8 MB fallback TTF (O) |
| `res_10` | stroke font |
| `res_11`–`res_25` | upgrade-page screenshots, not textures; the pitch-view screenshots are useful visual references, e.g. `res_17` for the spectrogram |

Colours are procedural; there are no colour-map images.

Libraries named in the credits: Novocaine and GBDeviceInfo (iOS, so the C++ core is cross-platform), LodePNG, FreeType, WavPack Tiny Decoder. Breakpad is also linked.
