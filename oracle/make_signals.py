"""Writes the oracle test signals as 44.1 kHz mono PCM16 WAV files.

    python make_signals.py outDir
"""

import math
import random
import struct
import sys
import wave

RATE = 44100


def midi_hz(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


def tone(partials, seconds, amplitude):
    """partials: list of (hz, relative amplitude)."""
    n = int(seconds * RATE)
    out = [sum(a * math.sin(2 * math.pi * f * i / RATE) for f, a in partials) for i in range(n)]
    peak = max(abs(v) for v in out) or 1.0
    return [v / peak * amplitude for v in out]


def sweep(f0, f1, seconds, amplitude):
    n = int(seconds * RATE)
    phase, out = 0.0, []
    for i in range(n):
        f = f0 * (f1 / f0) ** (i / n)
        phase += 2 * math.pi * f / RATE
        out.append(amplitude * math.sin(phase))
    return out


def noise(seconds, amplitude, seed=7):
    rng = random.Random(seed)
    return [amplitude * rng.uniform(-1, 1) for _ in range(int(seconds * RATE))]


def write(path, samples):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", max(-32768, min(32767, round(s * 32768))))
                               for s in samples))


SIGNALS = {
    "sine_a4": lambda: tone([(440.0, 1)], 1.2, 0.5),
    "sine_e2": lambda: tone([(midi_hz(40), 1)], 1.2, 0.5),
    "sine_1k": lambda: tone([(1000.0, 1)], 1.2, 0.5),
    "detuned_a4_plus33": lambda: tone([(midi_hz(69.33), 1)], 1.2, 0.5),
    "harmonic_a2": lambda: tone([(110.0 * h, 1 / h) for h in range(1, 13)], 1.2, 0.5),
    "chord_cmaj": lambda: tone([(midi_hz(60), 1), (midi_hz(64), 1), (midi_hz(67), 1)], 1.2, 0.5),
    "noisy_a3": lambda: [a + b for a, b in zip(tone([(220.0, 1)], 1.2, 0.3), noise(1.2, 0.05))],
    "quiet_a4": lambda: tone([(440.0, 1)], 1.2, 0.002),
    "silence": lambda: [0.0] * int(1.2 * RATE),
    "sweep": lambda: sweep(100.0, 1000.0, 1.2, 0.5),
}

if __name__ == "__main__":
    out = sys.argv[1]
    for name, make in SIGNALS.items():
        write(f"{out}/{name}.wav", make())
        print(name)
