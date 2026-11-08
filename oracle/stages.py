"""Reading and writing the stage record files shared by stage_dump (C++) and the oracle.

File layout: repeated frames of
    b"FRAM", u32 index, then records [u8 name_len][name][u32 count][count float32], ended
    by a zero name_len byte.
frames.bin: 8 u32 header (magic "PMFR", W, frame count, window type, sample rate, hop,
calibration Hz as float bits, 0) followed by frame_count * W int16 samples.
"""

import array
import struct


def read_frames(path):
    data = open(path, "rb").read()
    magic, window, count, window_type, rate, hop, cal_bits, _ = struct.unpack_from("<8I", data, 0)
    if magic != 0x52464D50:
        raise ValueError("not a frames.bin file")
    calibration = struct.unpack("<f", struct.pack("<I", cal_bits))[0]
    frames = []
    offset = 32
    for _ in range(count):
        samples = array.array("h")
        samples.frombytes(data[offset:offset + 2 * window])
        frames.append(samples)
        offset += 2 * window
    return {"window": window, "window_type": window_type, "rate": rate, "hop": hop,
            "calibration_hz": calibration, "frames": frames}


def read_stages(path):
    data = open(path, "rb").read()
    frames = []
    offset = 0
    while offset < len(data):
        if data[offset:offset + 4] != b"FRAM":
            raise ValueError(f"bad record at {offset}")
        offset += 8
        stages = {}
        while True:
            length = data[offset]
            offset += 1
            if length == 0:
                break
            name = data[offset:offset + length].decode()
            offset += length
            count, = struct.unpack_from("<I", data, offset)
            offset += 4
            values = array.array("f")
            values.frombytes(data[offset:offset + 4 * count])
            offset += 4 * count
            stages[name] = values
        frames.append(stages)
    return frames


class StageWriter:
    def __init__(self, path):
        self.out = open(path, "wb")

    def begin(self, index):
        self.out.write(b"FRAM" + struct.pack("<I", index))

    def floats(self, name, values):
        encoded = name.encode()
        self.out.write(bytes([len(encoded)]) + encoded + struct.pack("<I", len(values)))
        self.out.write(array.array("f", values).tobytes())

    def end(self):
        self.out.write(b"\0")

    def close(self):
        self.out.close()
