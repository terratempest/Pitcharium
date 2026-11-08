"""Runs the ORIGINAL PitchLab Pro analysis code (under Unicorn) on the frames written by
stage_dump, and writes every stage in the same record format as PitchMaster's dump.

    python run_original.py frames.bin original.bin [--max-frames N]

Call sequence (orig analysis context ctor 0xDD164, done by hand without its thread pool):
config record D_00669740 -> math tables 0x11E4C8 -> window factory (0x14ABB0 Hann /
0x14CBE8 Gaussian) -> pipeline factory 0x1555D8 -> note tracker 0x109DD8; per frame:
pipeline vtable slot 5 (0x14FAA8), tracker slot 12 (0x106DC0), tracker slot 13 (0x106088).
"""

import argparse
import array
import math
import os
import struct
import sys
import time

from arm_image import ArmImage, BASE, f32_bits, bits_f32, f64_words
from stages import StageWriter, read_frames

ORIGINAL = os.environ.get("PITCHLAB_ORIGINAL_SO", "")

CONFIG = 0x669740
MATH_TABLES_INIT = 0x11E4C8
HANN_FACTORY, GAUSSIAN_FACTORY = 0x14ABB0, 0x14CBE8
PIPELINE_FACTORY = 0x1555D8
TRACKER_CTOR = 0x109DD8
OPERATOR_NEW, OPERATOR_DELETE = 0x2493CC, 0x24936C
ABORT_IF_HIT = (0x24954C, 0x24943C, 0x2493FC, 0x24940C, 0x24941C, 0x24939C)

FRAME_VECTORS = [  # (name, offset in AnalysisFrameState, element format)
    ("pitch_map", 0x08, "I"), ("stage14", 0x14, "h"), ("stage20", 0x20, "h"),
    ("stage2c", 0x2C, "h"), ("stage38", 0x38, "h"), ("stage44", 0x44, "h"),
    ("stage50", 0x50, "h"), ("stage5c", 0x5C, "h"), ("stage68", 0x68, "h"),
    ("stage74", 0x74, "h"), ("stage80", 0x80, "h"), ("periodic98", 0x98, "h"),
    ("periodicA4", 0xA4, "h"), ("notes", 0xB0, "h"), ("chroma", 0xBC, "h"),
]


def reference_hz(calibration_hz, pitch_class=9):
    reference = calibration_hz * 2 ** ((9 - pitch_class) / 12)
    return reference * 2 ** round(math.log2(440.0 / reference))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("frames")
    parser.add_argument("output")
    parser.add_argument("--max-frames", type=int, default=0)
    args = parser.parse_args()

    shared = read_frames(args.frames)
    window, rate, hop = shared["window"], shared["rate"], shared["hop"]
    frames = shared["frames"][:args.max_frames or None]
    started = time.time()

    if not ORIGINAL:
        raise SystemExit("set PITCHLAB_ORIGINAL_SO to the path of pitchlabpro1020.so")
    img = ArmImage(ORIGINAL)
    img.hook_function(OPERATOR_NEW, lambda: img.ret(img.alloc(img.args(1)[0], 8)))
    img.hook_function(OPERATOR_DELETE, lambda: img.ret(0))
    for address in ABORT_IF_HIT:
        img.hook_function(address, lambda a=address: (_ for _ in ()).throw(
            RuntimeError(f"exception path {a:#x} reached")))

    def lib(vaddr):
        return BASE + vaddr

    # Config record written by init 0x62F80.
    img.write(lib(CONFIG), struct.pack("<10I", 44100, f32_bits(1.0), 8, 4, 12, 108, 108,
                                       3072, 32, f32_bits(0.1)))
    img.write(lib(CONFIG + 0x28), b"\x01\x01")
    img.call(MATH_TABLES_INIT)
    print(f"math tables ready ({time.time() - started:.1f} s)", file=sys.stderr)

    scratch = img.alloc(0x1000, 8)
    window_pair = scratch
    if shared["window_type"] == 0:
        img.call(HANN_FACTORY, window_pair, window)
    else:
        img.call(GAUSSIAN_FACTORY, window_pair, window, f32_bits(3.0))

    ref = scratch + 0x100
    img.write(ref, struct.pack("<d", reference_hz(shared["calibration_hz"])))
    pipeline_pair = scratch + 0x200
    lo, hi = f64_words(float(rate))
    stack = [*f64_words(11.5), *f64_words(107.5), 3072, 32, ref]
    img.call(PIPELINE_FACTORY, pipeline_pair, window_pair, lo, hi, *stack)
    pipeline = img.u32(pipeline_pair)
    analyze = img.u32(img.u32(pipeline) + 5 * 4) - BASE

    # Tracker 1 (the one the views use: pitch curve stage38).
    calibration = scratch + 0x300
    img.make_vector(calibration, "f", [0.0] * 12)
    record = [int(shared["window_type"]), 1, 2, 0, 9, f32_bits(shared["calibration_hz"])]
    tracker_pair = scratch + 0x400
    img.call(TRACKER_CTOR, tracker_pair, *record[:3], *record[3:], calibration, pipeline_pair)
    tracker = img.u32(tracker_pair)
    tracker_vtable = img.u32(tracker)
    tracker_update = img.u32(tracker_vtable + 12 * 4) - BASE
    tracker_smooth = img.u32(tracker_vtable + 13 * 4) - BASE
    print(f"pipeline and tracker built ({time.time() - started:.1f} s)", file=sys.stderr)

    samples = img.alloc(2 * window, 8)
    input_vector = scratch + 0x500
    img.put_u32(input_vector, samples)
    img.put_u32(input_vector + 4, samples + 2 * window)
    img.put_u32(input_vector + 8, samples + 2 * window)
    out_pair = scratch + 0x600
    hop_ms = hop * 1000.0 / rate

    writer = StageWriter(args.output)
    for index, frame in enumerate(frames):
        img.write(samples, frame.tobytes())  # the pipeline normalizes its input in place
        img.call(analyze, out_pair, pipeline, input_vector)
        state = img.u32(out_pair)

        writer.begin(index)
        confidence_bits = img.u32(state + 0xC8)
        writer.floats("energy", [bits_f32(img.u32(state + 0xCC))])
        writer.floats("confidence", [bits_f32(confidence_bits)])
        transform = img.u32(state)
        power = img.vector(transform, "I")
        frequency = img.vector(transform + 0xC, "i")
        writer.floats("power", [float(p) for p in power])
        writer.floats("frequency", [f / 65536.0 for f in frequency])
        for name, offset, fmt in FRAME_VECTORS:
            values = img.vector(state + offset, fmt)
            if name == "pitch_map":
                values = [-1.0 if v == 0xFFFFFFFF else v / 65536.0 for v in values]
            else:
                values = [v / 32767.0 for v in values]
            writer.floats(name, values)

        # Tracker: the original reads the wall clock for its latches; drive it with frame time.
        img.now_ms = int((index + 1) * hop_ms)
        img.call(tracker_update, tracker, img.now_ms, state + 0x2C, state + 0x74,
                 state + 0x38, confidence_bits)
        note, _, measured, strength, frequency_hz, _, _ = struct.unpack(
            "<i4f2i", img.read(tracker + 0x60, 28))
        img.call(tracker_smooth, tracker, int(round(hop_ms)))
        writer.floats("tracker", [float(note), measured, strength, frequency_hz])
        writer.end()
        if index % 10 == 0:
            print(f"frame {index}/{len(frames)} ({time.time() - started:.0f} s)", file=sys.stderr)
    writer.close()
    print(f"done: {len(frames)} frames in {time.time() - started:.0f} s; imports used: "
          f"{sorted(img.calls)}", file=sys.stderr)


if __name__ == "__main__":
    main()
