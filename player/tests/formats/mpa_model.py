"""MPEG-1/2 Layer I and II in double precision, straight from the standard."""
import re
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
KBPS = {(3, 1): list(range(0, 480, 32)), (3, 2): [0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384],
        (2, 1): [0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256],
        (2, 2): [0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160]}
LEVELS = [0, 3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767, 65535]
GROUPED = {1: 5, 2: 7, 4: 10}
LISTS = [[0, 1, 2, 17], [0, 1, 2, 3, 4, 5, 6, 17], [0, *range(1, 15), 17], [0, 1, 3, *range(5, 17), 17],
         [0, 1, 2, *range(4, 16), 17], list(range(16))]
HIGH = [(4, 3)] * 3 + [(4, 2)] * 8 + [(3, 1)] * 12 + [(2, 0)] * 7
LOW = [(4, 4)] * 2 + [(3, 4)] * 10
LSF = [(4, 5)] * 4 + [(3, 4)] * 7 + [(2, 4)] * 19


def window():
    """D[i] of table 3-B.3 from the shuffled copy in the MP3 decoder."""
    text = (HERE / "../../codecs/helix/trigtabs.c").read_text(encoding="latin-1").split("const int polyCoef[264] = {")[1]
    text = re.sub(r"/\*.*?\*/", "", text.split("};")[0], flags=re.S)
    v = np.array([int(x, 16) for x in re.findall(r"0x[0-9a-f]+", text)], "u4").astype("i4") / 2.0 ** 18
    d = np.zeros(513)
    for i in range(16):
        for k in range(8):
            d[i + 64 * k], d[i + 64 * (7 - k) + 32] = v[16 * i + 2 * k], v[16 * i + 2 * k + 1]
    d[48::64] = -v[256:264]         # The entries at 16, 80, ... meet a zero
    for i in range(1, 512):
        if i % 32 > 16:
            d[i] = -d[512 - i]
    return d


class Bits:
    def __init__(self, data):
        self.v, self.n = int.from_bytes(data, "big"), len(data) * 8

    def get(self, k):
        self.n -= k
        return self.v >> self.n & ((1 << k) - 1)


def decode(data):
    """Returns the samples and the rate."""
    at, frames, channels = 0, [], 0
    while at + 4 <= len(data):
        h = data[at:at + 4]
        version, layer = h[1] >> 3 & 3, 4 - (h[1] >> 1 & 3)
        rate = (44100, 48000, 32000)[h[2] >> 2 & 3] >> (version == 2)
        kbps = KBPS[version, layer][h[2] >> 4]
        size = (12000 * kbps // rate + (h[2] >> 1 & 1)) * 4 if layer == 1 else 144000 * kbps // rate + (h[2] >> 1 & 1)
        mode, ext = h[3] >> 6, h[3] >> 4 & 3
        channels = 1 if mode == 3 else 2
        b = Bits(data[at + (4 if h[1] & 1 else 6):at + size])
        at += size
        steps = 12 if layer == 1 else 36
        sub = np.zeros((channels, steps, 32))
        if layer == 1:
            table = [(4, None)] * 32
        elif version == 2:
            table = LSF
        else:
            each = kbps // channels
            table = LOW[:12 if rate == 32000 else 8] if each < 56 else HIGH[:27 if rate == 48000 or each < 96 else 30]
        bound = min(4 * (ext + 1), len(table)) if mode == 1 else len(table)
        alloc = [[0] * 32 for _ in range(channels)]
        for i, (n, row) in enumerate(table):
            for c in range(channels):
                if c and i >= bound:
                    alloc[1][i] = alloc[0][i]
                else:
                    a = b.get(n)
                    alloc[c][i] = LISTS[row][a] if layer == 2 else a
        used = [(i, c) for i in range(len(table)) for c in range(channels) if alloc[c][i]]
        scale = {}
        if layer == 2:
            select = {k: b.get(2) for k in used}
        for k in used:
            if layer == 1:
                scale[k] = [b.get(6)]
                continue
            s = select[k]
            one = b.get(6)
            two = b.get(6) if s in (0, 3) else one
            scale[k] = [one, two, b.get(6) if s < 2 else two]
        part = 1 if layer == 1 else 3
        for t in range(12):
            for i in range(len(table)):
                raw = None
                for c in range(channels):
                    a = alloc[c][i]
                    if not a:
                        continue
                    levels = (2 << a) - 1 if layer == 1 else LEVELS[a]
                    if c == 0 or i < bound:
                        if layer == 2 and a in GROUPED:
                            v = b.get(GROUPED[a])
                            raw = [v % levels, v // levels % levels, v // levels // levels]
                        else:
                            raw = [b.get(levels.bit_length()) for _ in range(part)]
                    f = 2 ** (1 - scale[i, c][t // 4 if layer == 2 else 0] / 3)
                    for k in range(part):
                        sub[c, t * part + k, i] = (2 * raw[k] - levels + 1) / levels * f
        frames.append(sub)
    sub = np.concatenate(frames, axis=1)
    n = sub.shape[1]
    v = np.einsum("ik,ctk->cti", np.cos((16 + np.arange(64)[:, None]) * (2 * np.arange(32)[None, :] + 1) * np.pi / 64), sub)
    v = np.concatenate([np.zeros((channels, 15, 64)), v], axis=1)
    d = window()[:512].reshape(16, 32)
    out = np.zeros((channels, n, 32))
    for k in range(16):
        part = v[:, 15 - k:15 - k + n, 32:] if k & 1 else v[:, 15 - k:15 - k + n, :32]
        out += part * d[k]
    return out.reshape(channels, -1).T, rate
