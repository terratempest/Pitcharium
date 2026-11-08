# 05: Rendering pipeline and the Pitch Spectrogram

All drawing runs in C++ on the GLSurfaceView thread. The original uses OpenGL ES 2; the clone uses Vulkan (see [clone-mapping](clone-mapping.md)).

Certainty tags: **C** = certain, **I** = inferred, **O** = open. Paths are relative to R (`src/auto/` unless the path starts with `docs/`).

## Layer 1: the frame

```mermaid
flowchart TD
    java["am.onDrawFrame, Java<br/>drain touch queue, then JNIlvbksjk"]
    jni["JNIlvbksjk 0x1B884<br/>lazy engine build, engine slot 5"]
    app["app_frame_render 0x35B58<br/>clear, viewport, ortho, top-left origin"]
    pumps["service pumps<br/>billing and ui owners"]
    upd["mm_update_drawA 0x1376FC<br/>dt = min(elapsed, 30 ms)<br/>tick screens, slot 22"]
    tick["analysis_controller tick 0xDFE7C<br/>collect results, push spectrogram columns"]
    lay["mm_relayout_drawB 0x1350A4"]
    draw["mm_draw_drawC 0x1358C8<br/>per screen: clip, matrix, slot 24"]
    wdraw["widget draw 0x435E4<br/>slot 46 paint, then children"]
    flush["batch flush, renderer slot 26<br/>glDrawArrays chunks"]
    font["font cache aging 0x1A6198"]

    java --> jni --> app --> pumps --> upd --> tick
    upd --> lay --> draw --> wdraw --> flush --> font
```

## Layer 2: renderer internals

| Node | Role | Address | Evidence | Constants | Cert |
|---|---|---|---|---|---|
| renderer_service | GL service singleton. Slots: 2/3 width/height, 14/15 matrix, 18/19 texture, 20 GL texture factory, 21 CPU staging-image factory, 23 submit mesh, 26 flush, 29 stop, 30 init. Created in `JNIhxzcjkl` (surface changed) | ctor 0x1AC0D4, vptr 0x2922E8 | `docs/RECOVERY_RENDERER_SERVICE_*.md` | | C |
| shaders | VS: `gl_Position = u_ProjectionMatrix·a_Position`, `v_Color = a_Color·u_Modulator`. FS-A: `v_Color·texture2D` (RGBA). FS-B: alpha-only, `alpha *= tex.a` (fonts). All mediump | strings at .so 0x26F354 / 0x26F46C / 0x26F510 | strings | spectrogram uses FS-A | C |
| batch_flush | One 36-byte vertex (pos3, col4, uv2 at offsets 0/12/28). Batches per state (texture, blend, clip, projection, colour); flushes on change and at end of frame | 0x1AC248, 0x1AC9D4 | `docs/RECOVERY_RENDERER_BATCH_FLUSH.md`, `docs/RECOVERY_RENDERER_GEOMETRY_SUBMISSION.md` | chunks of ≤ 0x6000; CPU-side model transforms | C |
| gl_texture_factory | Kind 0 = ALPHA, kind 1 = RGBA8. min/mag LINEAR, wrap S/T REPEAT. Keeps a CPU mirror | 0x1ABEB8 → 0x1AA270 | `text_001aa270.cpp:111-117, 290` | | C |
| staging_image_factory | CPU-only image used as the upload buffer. The docs call it the "palette texture", which is misleading | 0x1ABC9C → 0x1AA610 | `text_001aa270.cpp` | 4 B/px | C |
| texture_subimage_upload | Copies the staging image into the texture with `glTexSubImage2D`, updating the CPU mirror | 0x1AA8D4 | `text_001aa270.cpp` | | C |
| text | FreeType with Roboto (`res_07`/`res_08`) through FS-B. A stroke font (`res_10`, line segments) draws the large note letters | | `recovered_font_cache.cpp` | | C |

## Layer 3: the Pitch Spectrogram in depth

```mermaid
flowchart TD
    fold["fold_pipeline 0x14FAA8<br/>3072 to 384 by max over octaves"]
    sel{"sensitivityType == 1?"}
    a4["periodicA4<br/>full scale"]
    p98["periodic98<br/>x confidence"]
    evt["spectro_event_handler 0x7BBE8<br/>one call per analysis result"]
    ctor["tex_adapter_ctor 0xD481C<br/>256 x 384, padded to 512<br/>first event only"]
    pal["pitch_colour_fn 0x46BB4<br/>colour(row/32 - 0.5)"]
    hsv["pitch_palette<br/>hue (k+3)%12 / 12, s 0.7, v 1"]
    col["tex_adapter_update_column 0xD42B4<br/>rgb = colour x sample >> 15, alpha 255"]
    up["glTexSubImage2D<br/>1 x 512 at x = column<br/>column = column+1 mod 256"]
    paint["spectro_paint 0x7B974 / 0x7B2E4"]
    rot{"content rect w > h?"}
    rz["rotate +pi/2, swap w and h"]
    quad["tex_adapter_quad 0xD45DC<br/>u0 = column/256, u1 = u0+1<br/>v 0 to 0.75"]
    lines["12 note lines<br/>y shifted by temperament cents"]
    labels["note labels, e.g. G4<br/>outline then fill"]

    fold --> sel
    sel -- yes --> a4 --> evt
    sel -- "no, the default" --> p98 --> evt
    evt --> ctor
    hsv --> pal --> ctor
    evt -- "s16[384] Q15" --> col --> up
    paint --> rot
    rot -- yes --> rz --> quad
    rot -- no --> quad
    quad --> lines --> labels
```

| Node | Role | Address | Evidence | Constants | Cert |
|---|---|---|---|---|---|
| pitch_spectrogram_widget | The `idOctaveSpectrogram` page (0x100 B, vptr 0x28C860): slot 21 = event, slot 46 = paint. Fields: +0xDC texture adapter, +0xE4 snapshot event, +0xEC aux event, +0xF4 line mesh | ctor 0x7C240 | `text_0007c240.cpp`, `recovered_note_offset_display.cpp` | | C |
| spectro_event_handler | On a snapshot event (tag `D_006697C0`): lazily builds the adapter, then `update(analysis + (sensitivity==1 ? 0xA4 : 0x98))`. On the aux tags it stores the aux provider (tracker offsets for the overlay) | 0x7BBE8 | `text_0007b2e4.cpp:139-175`, `docs/RECOVERY_NOTE_OFFSET_BINDING_0007BBE8.md` | | C |
| tex_adapter_ctor | `Adapter(256, 12·N, &N)` with N = 32 (Config+0x20): 256 columns × 384 rows, texture 256 × 512 RGBA8 (power of two for ES2 REPEAT; rows 384–511 stay 0). Per-row colour = `colour(i/N − 0.5)` | 0xD481C (factory 0x7BAD8) | `text_000d45dc.cpp:70-110`, `docs/RECOVERY_OFFSET_TEXTURE_CONSTRUCTOR_000D481C.md` | 512 KiB texture | C |
| pitch_palette | 12 hues: `hue = ((k+3) % 12)/12`, s = 0.7, v = 1, so C is green, E blue, G magenta, A red and B yellow | startup stage 0x54B10, stored at app_state+0x58 | `docs/RECOVERY_STARTUP_PALETTE_STAGE.md` | | C |
| pitch_colour_fn | Wraps p into [0,12) and blends linearly between `palette[floor p]` and `palette[floor p + 1]` | 0x46BB4 | `recovered_pitch_colour.cpp` | | C |
| tex_adapter_update_column | For each of the 384 rows, `rgb = (colour·sample) >> 15`, alpha 255, no clamp, no dB. Uploads a 1×512 column at x = column, then `column = (column+1) % 256` | 0xD42B4 | `recovered_agent_000d42b4.cpp`, `docs/RECOVERY_OFFSET_TEXTURE_UPDATE_000D42B4.md` | | C |
| tex_adapter_rect_draw / quad | rect → quad with white vertex colour. Vertex UVs, corner by corner: `(u0, .75)`, `(u1, .75)`, `(u1, 0)`, `(u0, 0)`, with u0 = column/256 and u1 = u0+1. GL_REPEAT does the scrolling | 0xD44D4 / 0xD45DC | `recovered_agent_000d44d4.cpp`, `recovered_agent_000d45dc.cpp` | v_top = 384/512 | C |
| spectro_rotation | When the widget's own rect is wider than tall: `T(−h/2,−w/2)·Rz(+π/2)·T(w/2,h/2)`, then swap w and h. This is keyed on the widget rect, not the device orientation | 0x7B974 | `text_0007b2e4.cpp`, matrix helpers `text_0019980c.cpp` | π/2 = 0x3FC90FDB | C (rotation sense I) |
| spectro_overlay | 12 rows, drawn top to bottom as note 11 down to note 0. Line y = `floor((r+0.5)·h/12 − off·0.01·h/12)`, where off is the per-class cents from the tracker (temperament). Black and white passes at alpha 0.3, width = dimension/180, 8 px cap for thin lines. Labels show note + octave from tracker slot 8 (strongest octave per class), outline pass then fill pass | 0x7B2E4 | `docs/RECOVERY_NOTE_OFFSET_DISPLAY_0007B2E4.md` | | C (the temperament reading of off is I) |

### Geometry and timing facts (C unless marked)

- **Scrolling direction.** In portrait, new columns enter on the **right** and the image scrolls left. Pitch runs bottom to top: row 0 is C − 50 cents, row 16 is C exactly, row 16 + 32n is pitch class n, and each row is 3.125 cents.
- **Landscape.** The view is rotated so the newest column is at the bottom and pitch runs left to right (I: this depends on the matrix-convention check).
- **Ring seam.** LINEAR filtering blends the first and last columns at the ring seam, roughly 50/50 (a minor artifact).
- **Columns per second.** One column per analysis result, so the scroll speed follows the **Analysis Rate** setting:

| analysisRate | ms per column | columns/s | 256 columns span |
|---|---|---|---|
| 0 Low | 46.4 | 21.5 | 11.9 s |
| 1 Medium | 23.2 | 43.1 | 5.9 s |
| 2 High (default) | 11.6 | 86.1 | 3.0 s |

  This holds at every sample-rate setting, because hop/rate = 8192/(44100·k).
- **No temporal smoothing** of the spectrogram data, other than texture filtering.
- **Dropped frames leave no gap.** A dropped frame (busy worker) produces no column, so time compresses slightly instead of leaving a gap.

## Other views (for later; see [01](01-app-structure.md#views))

- The Stage Tuner (radial, big strobe, waterfall), Strobe Tuner (6 bands, ribbon and waveform modes, optional waterfall strip), Instrument, Chord Matrix, Tone Generator, Chromatic Dials and Split Screen.
- The strobe waveforms (`recovered_agent_00112e08.cpp`) are built from a complex correlation using a 4096-entry Q15 cosine table.
- They read the 1 s shared capture ring in sample_rate/60 chunks.

## Corrections found during implementation (2026-11-08, C)

- Overlay `dimension` is **min(width, height)**. Lines: u = dim/180, thin = min(2u, 8), thick = 2·thin; a black thick pass then a white thin pass, both alpha 0.3; lines start at x = margin + 12u (bending at margin + 20u when the temperament offsets the note).
- Label text is letter + octave + accidental (e.g. "C4♯"), at x = margin, fill (0.7, 0.7, 0.7) over a black outline pass. In silence the labels fall back to octave 0 after 150 ms.
