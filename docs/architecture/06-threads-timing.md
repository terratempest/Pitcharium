# 06: Threads, handoffs and timing

Certainty tags: **C** = certain, **I** = inferred, **O** = open. Paths are relative to R.

## Thread map

```mermaid
flowchart LR
    subgraph UIT["Android UI thread"]
        act["ActivityMain<br/>lifecycle, touch, billing"]
        inq["ConcurrentLinkedQueue<br/>touch, key and string Runnables"]
        handler["Handler<br/>native to Java events"]
    end
    subgraph GLT["GLSurfaceView thread, continuous, vsync"]
        frame["onDrawFrame<br/>drain queue, then JNIlvbksjk"]
        tick["analysis tick 0xDFE7C<br/>pop results, trackers, spectrogram"]
        render["draw and flush"]
    end
    subgraph AUD["OpenSL capture callback thread"]
        cap["capture_sink 0xDA918<br/>halve, decimate, frame"]
    end
    subgraph WK["4 analysis workers, 1 MiB stack, min priority"]
        w["worker_loop 0xD904C<br/>pipeline 0x14FAA8"]
    end
    subgraph BLD["context builder thread"]
        b["builds FFT, detector and workers<br/>on settings change"]
    end
    ring[("shared capture ring<br/>1 s, mutex")]
    pool[("analysis pool<br/>4 slots, CAS status")]

    act --> inq --> frame
    frame --> tick --> render
    tick --> handler
    cap -- "append, under mutex" --> ring
    tick -- "read rate/60 chunks" --> ring
    cap -- "push: try-lock, drop if busy" --> pool
    pool -- "sem_post" --> w
    w -- "Ready" --> pool
    tick -- "pop loop, FIFO" --> pool
    tick -- "create, poll each frame" --> b
```

## Nodes

| Node | Role | Address | Evidence | Constants | Cert |
|---|---|---|---|---|---|
| class_monitor | Every Java native is `static synchronized`, so UI-thread and GL-thread JNI calls are serialized on the class monitor and share the env at global+0 | | `jadx PitchLabNative.java` | | C |
| java_in_queue | `ConcurrentLinkedQueue<Runnable>`: `ar` (4 ints, touch), `ap` (String), `aq` (int key). Drained at the top of every `onDrawFrame` | | `jadx PitchLabNative.java`, `am.java` | touch kinds 1/2/3 = down/move/up; CANCEL dropped | C |
| native_out_queue | Linked list of jobjects at global+4, popped by `JNIsalwqvd` and posted to the main Handler | 0x1B228 | `docs/RECOVERY_JNI_*.md` | | C |
| capture_gate | The capture callback CAS-increments a user count at `D_00669DA4+4` (`usleep(0)` on contention) around the sink call. Playback uses +12 | 0x1AE304 | `recovered_agent_001ae304.cpp` | | C |
| capture_ring_mutex | Shared 1 s ring. The audio thread writes under a mutex (vtable slots 2/3); the GL thread reads it for the waveform and strobe views | | `text_000da918.cpp`, `text_000dfe7c.cpp` | | C |
| analysis_pool | 32 B: input_owner +4, result_owner +8, next_input +0xC, next_result +0x10. Push 0xD7828 and pop 0xDA668 are both **try-locks** (CAS owner 0 → pthread_self) | 0xD7828 / 0xDA668 | `text_000d7128.cpp`, `recovered_agent_000da668.cpp` | | C |
| analysis_worker | 80 B, status at +0x4C: 0 Idle, 1 Assigning, 2 Queued, 3 Ready, 4 Collecting, 5 Stopping. Holds at most one frame | run 0xD904C | `text_000d8d98.cpp`, `include/recovered_analysis_worker_layout.h` | | C |
| platform_thread | pthread with a 1 MiB stack and a completion semaphore. Priority argument 0 = `sched_get_priority_min`, a no-op under SCHED_OTHER | 0x131BD0, entry 0x131A34 | `recovered_agent_00131bd0.cpp`, `docs/RECOVERY_PLATFORM_THREAD_CONSTRUCTION.md` | | C |
| semaphores | `sem_init(0)`; post / wait / trywait | 0x132170 / 0x132158 / 0x13213C | `text_00131544.cpp` | | C |
| context_builder | Builds the 88 B analysis context off the GL thread when settings change. The GL thread polls it each frame and adopts the context when ready | 0xDEBBC | `text_000deeac.cpp` | | I (the run body was not read) |
| ms_clock | `gettimeofday` → sec·1000 + usec/1000 (u32); `usleep(ms·1000)` | 0x1318D0, 0x131914 | `text_00131544.cpp:66-70` | | C |
| frame_dt | Elapsed time is clamped to 30 ms in MessageManager drawA, then passed down the view tree | 0x1376FC | `text_001376fc.cpp` | 30 ms | C |
| smoothing | Pitch (needle) view: `1 − powf(base, dt)` with bases 0.01 (pitch), 1e-7 (visibility) and 1e-8 (ticks). Tracker display: 0.001 and 1e-8. The pager easing uses 1e-7 | 0xBC87C, 0x106088, 0x13C46C | `docs/RECOVERY_PITCH_VIEW_UPDATE_000BC87C.md`, `text_00105550.cpp` | | C |
| breakpad | Linked Breakpad crash handler | | `recovered_breakpad_*.cpp` | | O (the install point was not traced) |

## Handoff protocol, end to end (C)

1. **Audio thread.**
   - Gain, decimate, append to the ring, emit a frame.
   - Push it with `pool.push(frame)`. If the push try-lock is taken, or the next worker is not Idle, **the frame is dropped** and next_input does not advance.
   - Otherwise: status 0 → 1 → 2, then `sem_post(wake)`, then `next_input = (next_input+1) % 4`.
2. **Worker.** `sem_wait`, run the pipeline, swap `{frame, analysis}` into completed_result, CAS 2 → 3.
3. **GL thread, every frame.** Loop pop:
   - CAS 3 → 4, copy the shared pair, set 4 → 0, advance next_result.
   - Stop at the first slot that is not Ready.
   - Results are therefore **strictly FIFO**. A slow worker delays the ones behind it rather than reordering them.
4. **Per popped result, in the same frame.** The trackers update, the chord provider gets chroma, and the snapshot event fans out synchronously to the widget tree. The spectrogram appends one column.
5. **Barriers.** The CAS operations are full barriers; there are no other fences.

## Latency and frame-rate notes for the clone (I)

- **Capture-to-screen latency.** About one OpenSL buffer (11.6 ms) + analysis time + up to one display frame (16.7 ms at 60 Hz). On top of that comes the window's own group delay: half the window, 93 ms at defaults.
- **Frames per display frame.** At the defaults (86 frames/s) and 60 Hz, 1–2 results arrive per display frame, so the spectrogram can advance by 2 columns in one frame.
- **Rendering cost.** The original renders continuously, every vsync, even when nothing changes. That is the main battery cost the clone should avoid ([CLAUDE.md](../../CLAUDE.md) §6).
