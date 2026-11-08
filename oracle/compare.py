"""Compares PitchMaster's stage dump with the original's, stage by stage.

    python compare.py ours.bin original.bin [--frames 20:]

Vector stages are compared after scaling each side to its own positive peak (the original
stores Q15 integers with block-float scaling; PitchMaster stores floats). Reported per stage,
over frames:
  err      max |a - b| as a fraction of the peak (median and worst frame)
  rms      RMS difference as a fraction of the peak (median)
  argmax   share of frames where both peaks are at the same index (+-1)
  corr     median Pearson correlation
"""

import argparse
import math
import statistics

from stages import read_stages

VECTOR_STAGES = ["power", "stage14", "stage20", "stage2c", "stage38", "stage44", "stage50",
                 "stage5c", "stage68", "stage74", "stage80", "periodicA4", "periodic98",
                 "notes", "chroma"]


def scaled(values):
    peak = max(values) if values else 0.0
    if peak <= 0:
        return [0.0] * len(values), 0.0
    return [v / peak for v in values], peak


def correlation(a, b):
    n = len(a)
    ma, mb = sum(a) / n, sum(b) / n
    va = sum((x - ma) ** 2 for x in a)
    vb = sum((y - mb) ** 2 for y in b)
    if va == 0 or vb == 0:
        return 1.0 if va == vb else 0.0
    return sum((x - ma) * (y - mb) for x, y in zip(a, b)) / math.sqrt(va * vb)


def compare_vector(ours, original):
    n = min(len(ours), len(original))
    a, peak_a = scaled(list(ours[:n]))
    b, peak_b = scaled(list(original[:n]))
    if peak_a == 0 and peak_b == 0:
        return {"err": 0.0, "rms": 0.0, "argmax": True, "corr": 1.0}
    diff = [x - y for x, y in zip(a, b)]
    argmax_a = max(range(n), key=a.__getitem__)
    argmax_b = max(range(n), key=b.__getitem__)
    return {"err": max(abs(d) for d in diff),
            "rms": math.sqrt(sum(d * d for d in diff) / n),
            "argmax": abs(argmax_a - argmax_b) <= 1,
            "corr": correlation(a, b)}


def compare_positions(ours, original, weights):
    """Pitch-map / frequency comparison in bins over bins that carry real energy."""
    if not weights:
        return None
    cutoff = max(weights) * 1e-3
    diffs, validity = [], 0
    for x, y, w in zip(ours, original, weights):
        if w < cutoff:
            continue
        if (x < 0) != (y < 0):
            validity += 1
            continue
        if x >= 0:
            diffs.append(abs(x - y))
    if not diffs:
        return {"max": 0.0, "median": 0.0, "validity": validity}
    return {"max": max(diffs), "median": statistics.median(diffs), "validity": validity}


def summarize(ours_path, original_path, steady_from=0, tracker_from=20):
    """Returns a summary dict. Stage, position and confidence figures cover the steady-state
    frames (index >= steady_from: the window is completely filled with signal); the onset
    frames before that are summarized separately as `onset_err`."""
    ours, original = read_stages(ours_path), read_stages(original_path)
    count = min(len(ours), len(original))
    frames = list(range(steady_from, count))
    onset = list(range(0, min(steady_from, count)))
    result = {"frames": len(frames), "stages": {}}
    for name in VECTOR_STAGES:
        rows = [compare_vector(ours[i][name], original[i][name]) for i in frames]
        result["stages"][name] = {"err_max": max(r["err"] for r in rows),
                                  "argmax": sum(r["argmax"] for r in rows) / len(rows)}
    result["onset_err"] = max((compare_vector(ours[i][name], original[i][name])["err"]
                               for i in onset for name in VECTOR_STAGES), default=0.0)
    for name in ("pitch_map", "frequency"):
        rows = [r for r in (compare_positions(ours[i][name], original[i][name], original[i]["power"])
                            for i in frames) if r]
        result[name] = max((r["max"] for r in rows), default=0.0)
        result[name + "_validity"] = sum(r["validity"] for r in rows)
    result["confidence"] = max(abs(ours[i]["confidence"][0] - original[i]["confidence"][0])
                               for i in frames)
    later = [i for i in range(count) if i >= max(tracker_from, steady_from)]
    pairs = [(ours[i]["tracker"], original[i]["tracker"]) for i in later]
    result["tracker_agree"] = sum(int(a[0]) == int(b[0]) for a, b in pairs) / max(1, len(pairs))
    cents = [abs(a[1] - b[1]) * 100 for a, b in pairs if int(a[0]) == int(b[0]) >= 0]
    result["tracker_cents"] = max(cents, default=0.0)
    result["original_notes"] = sorted({int(b[0]) for _, b in pairs})
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("ours")
    parser.add_argument("original")
    parser.add_argument("--frames", default="0:", help="python slice of frames to compare")
    args = parser.parse_args()

    ours = read_stages(args.ours)
    original = read_stages(args.original)
    start, _, stop = args.frames.partition(":")
    frames = list(range(len(original)))[slice(int(start or 0), int(stop) if stop else None)]
    frames = [i for i in frames if i < len(ours)]
    print(f"{len(frames)} frames compared")

    print(f"\n{'stage':<12}{'err med':>9}{'err max':>9}{'rms med':>9}{'argmax':>8}{'corr':>8}")
    for name in VECTOR_STAGES:
        rows = [compare_vector(ours[i][name], original[i][name]) for i in frames
                if name in ours[i] and name in original[i]]
        if not rows:
            continue
        errs = [r["err"] for r in rows]
        print(f"{name:<12}{statistics.median(errs):>9.4f}{max(errs):>9.4f}"
              f"{statistics.median(r['rms'] for r in rows):>9.4f}"
              f"{100 * sum(r['argmax'] for r in rows) / len(rows):>7.0f}%"
              f"{statistics.median(r['corr'] for r in rows):>8.4f}")

    for name in ("pitch_map", "frequency"):
        rows = [compare_positions(ours[i][name], original[i][name], original[i]["power"])
                for i in frames if name in ours[i] and name in original[i]]
        rows = [r for r in rows if r]
        if rows:
            print(f"{name:<12} median {statistics.median(r['median'] for r in rows):.5f} bins,"
                  f" worst {max(r['max'] for r in rows):.5f} bins,"
                  f" validity mismatches {sum(r['validity'] for r in rows)}")

    for name in ("energy", "confidence"):
        diffs = [abs(ours[i][name][0] - original[i][name][0]) for i in frames
                 if name in ours[i] and name in original[i]]
        if diffs:
            print(f"{name:<12} median |diff| {statistics.median(diffs):.6f}, worst {max(diffs):.6f}")

    pairs = [(ours[i]["tracker"], original[i]["tracker"]) for i in frames
             if "tracker" in ours[i] and "tracker" in original[i]]
    if pairs:
        same = sum(1 for a, b in pairs if int(a[0]) == int(b[0]))
        cents = [abs(a[1] - b[1]) * 100 for a, b in pairs if int(a[0]) == int(b[0]) >= 0]
        print(f"tracker      note agrees {same}/{len(pairs)} frames"
              + (f", measured pitch diff median {statistics.median(cents):.3f} cents,"
                 f" worst {max(cents):.3f} cents" if cents else ""))


if __name__ == "__main__":
    main()
