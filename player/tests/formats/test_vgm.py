"""VGM and GYM logs. A small writer makes one song for every sound chip, played
notes are checked for pitch, level and length."""
import gzip
import struct
import subprocess
import zlib
from functools import partial

import numpy as np

import test_stream
from common import DECODE, SAMPLES, SAN, WORK, check, decode, fuzz, info, stress

RATE = 47605
FULL = 2.0 ** 31
# Header offset of the clock and a usual value.
CLOCKS = {
    "sn": (0x0c, 3579545), "opll": (0x10, 3579545), "opn2": (0x2c, 7670454), "opm": (0x30, 3579545),
    "sega": (0x38, 4000000), "rf5c68": (0x40, 12500000), "opn": (0x44, 3993600), "opna": (0x48, 7987200),
    "opnb": (0x4c, 8000000), "opl2": (0x50, 3579545), "opl": (0x54, 3579545), "y8950": (0x58, 3579545),
    "opl3": (0x5c, 14318180), "rf5c164": (0x6c, 12500000), "pwm": (0x70, 23011361), "ay": (0x74, 1789772),
    "dmg": (0x80, 4194304), "nes": (0x84, 1789772), "upd7759": (0x8c, 640000), "oki6258": (0x90, 8000000),
    "oki6295": (0x98, 1056000), "scc": (0x9c, 1789772), "k054539": (0xa0, 18432000), "huc": (0xa4, 3579545),
    "c140": (0xa8, 12288000), "k053260": (0xac, 3579545), "pokey": (0xb0, 1789772), "qsound": (0xb4, 60000000),
    "wswan": (0xc0, 3072000), "saa": (0xc8, 8000000),
}


def gd3(*fields):
    text = b"".join(f.encode("utf-16-le") + b"\0\0" for f in fields)
    return b"Gd3 " + struct.pack("<II", 0x100, len(text)) + text


class Vgm:
    """A VGM file under construction. Time is in samples of 44100 Hz."""

    def __init__(self, *chips, version=0x172, header=0x100, **fields):
        self.head = bytearray(header)
        self.version = version
        self.body = bytearray()
        self.ticks = 0
        self.loop = None
        for chip in chips:
            name, _, second = chip.partition("+")
            at, clock = CLOCKS[name]
            self.set(at, clock | (0x40000000 if second else 0))
        if "sn" in "".join(chips):
            self.set(0x28, 9, "H"), self.set(0x2a, 16, "B")
        for key, value in fields.items():
            at, kind = {"ay_type": (0x78, "B"), "ay_flags": (0x79, "B"), "volume": (0x7c, "B"), "oki_flags": (0x94, "B"),
                        "c140_type": (0x96, "B"), "sega_bank": (0x3c, "I"), "loop_base": (0x7e, "b"),
                        "loop_mod": (0x7f, "B"), "sn_clock": (0x0c, "I"), "opnb_clock": (0x4c, "I"), "opl2_clock": (0x50, "I"),
                        "opll_clock": (0x10, "I"), "nes_clock": (0x84, "I"), "k539_flags": (0x95, "B"),
                        "c140_clock": (0xa8, "I"), "upd_clock": (0x8c, "I")}[key]
            self.set(at, value, kind)

    def set(self, at, value, kind="I"):
        struct.pack_into("<" + kind, self.head, at, value)

    def cmd(self, *data):
        self.body += bytes(data)
        return self

    def wait(self, n):
        self.ticks += n
        while n > 0:
            k = min(n, 65535)
            self.body += b"\x70" if k == 1 else struct.pack("<BH", 0x61, k)
            n -= k
        return self

    def ms(self, n):
        return self.wait(n * 441 // 10)

    def mark(self):
        self.loop = (len(self.body), self.ticks)
        return self

    def block(self, kind, data, second=0):
        self.body += struct.pack("<BBBI", 0x67, 0x66, kind, len(data) | second << 31) + data
        return self

    def rom(self, kind, data, start=0, size=None, second=0):
        return self.block(kind, struct.pack("<II", size or start + len(data), start) + data, second)

    def extra(self, clocks=(), volumes=()):
        """The extra header behind the normal one: (chip, clock), (chip, flags, volume)."""
        at = 12
        lists = b""
        offsets = []
        for entries, form in ((clocks, "<BI"), (volumes, "<BBH")):
            offsets.append(at + len(lists) - 4 - 4 * len(offsets) if entries else 0)
            if entries:
                lists += bytes([len(entries)]) + b"".join(struct.pack(form, *e) for e in entries)
        self.set(0xbc, len(self.head) - 0xbc)
        self.head += struct.pack("<III", 12, *offsets) + lists
        return self

    def bytes(self, tags=None):
        head = bytearray(self.head)
        body = bytes(self.body) + b"\x66"
        head[:4] = b"Vgm "
        put = lambda at, v: struct.pack_into("<I", head, at, v)
        put(8, self.version)
        put(0x18, self.ticks)
        put(0x34, len(head) - 0x34)
        if self.loop:
            put(0x1c, len(head) + self.loop[0] - 0x1c)
            put(0x20, self.ticks - self.loop[1])
        end = tags or b""
        if tags:
            put(0x14, len(head) + len(body) - 0x14)
        put(4, len(head) + len(body) + len(end) - 4)
        return bytes(head) + body + end


# --- One song for each chip ---------------------------------------------------------------------

def sine8(n, period, level=100):
    return np.round(level * np.sin(2 * np.pi * np.arange(n) / period)).astype(int)


def fm_patch(v, port_cmd, ch, algorithm=7, tl=(16, 16, 16, 16), stereo=0xc0, mul=1):
    """OPN registers of one channel, plain sines for algorithm 7."""
    for slot in range(4):
        r = ch + slot * 4
        for base, value in ((0x30, mul), (0x40, tl[slot]), (0x50, 31), (0x60, 0), (0x70, 0), (0x80, 15), (0x90, 0)):
            v.cmd(port_cmd, base + r, value)
    v.cmd(port_cmd, 0xb0 + ch, algorithm)
    if stereo is not None:
        v.cmd(port_cmd, 0xb4 + ch, stereo)


def opn_pitch(hz, clock, divide):
    block = 4
    f = round(hz * (1 << (21 - block)) * divide / clock)
    return block << 3 | f >> 8, f & 255


def song_opn2(v=None, tones=(440, 660)):
    v = v or Vgm("opn2")
    for ch, hz in enumerate(tones):
        fm_patch(v, 0x52, ch, tl=(127, 127, 127, 8), stereo=(0x80, 0x40)[ch])
        high, low = opn_pitch(hz, 7670454, 144)
        v.cmd(0x52, 0xa4 + ch, high).cmd(0x52, 0xa0 + ch, low).cmd(0x52, 0x28, 0xf0 | ch)
    return v.ms(900).cmd(0x52, 0x28, 0).cmd(0x52, 0x28, 1).ms(100)


def song_opn(port=0x55, chip="opn", clock=3993600, divide=72):
    v = Vgm(chip)
    fm_patch(v, port, 1, tl=(127, 127, 127, 8))
    high, low = opn_pitch(440, clock, divide)
    v.cmd(port, 0xa5, high).cmd(port, 0xa1, low).cmd(port, 0x28, 0xf1).ms(500).cmd(port, 0x28, 1).ms(20)
    # The square waves count at 1/64 or 1/32 of the clock.
    period = round(clock / (32 if chip == "opn" else 64) / 660)
    for r, d in ((0, period & 255), (1, period >> 8), (7, 0x3e), (8, 15)):
        v.cmd(port, r, d)
    return v.ms(480)


def song_opm():
    v = Vgm("opm")
    v.cmd(0x54, 0x20, 0xc7)
    for slot in range(4):
        for base, value in ((0x40, 1), (0x60, 8 if slot == 3 else 127), (0x80, 31), (0xa0, 0), (0xc0, 0), (0xe0, 15)):
            v.cmd(0x54, base + slot * 8, value)
    # Octave 4, note A.
    return v.cmd(0x54, 0x28, 0x4a).cmd(0x54, 0x08, 0x78).ms(900).cmd(0x54, 0x08, 0).ms(100)


def song_opl(cmd, chip, clock, divide=72):
    v = Vgm(chip)
    if chip == "opl3":
        v.cmd(0x5f, 5, 1)
    for r, d in ((0x20, 0x21), (0x23, 0x21), (0x40, 63), (0x43, 4), (0x60, 0xf0), (0x63, 0xf0), (0x80, 15), (0x83, 15),
                 (0xc0, 0x30)):
        v.cmd(cmd, r, d)
    f = round(440 * (1 << 16) * divide / clock)
    return v.cmd(cmd, 0xa0, f & 255).cmd(cmd, 0xb0, 0x30 | f >> 8).ms(900).cmd(cmd, 0xb0, 0x10 | f >> 8).ms(100)


def song_opll(**k):
    v = Vgm("opll", **k)
    f = round(440 * (1 << 15) * 72 / 3579545)
    # The flute is close to a sine.
    return v.cmd(0x51, 0x30, 0x40).cmd(0x51, 0x10, f & 255).cmd(0x51, 0x20, 0x18 | f >> 8).ms(900).cmd(0x51, 0x20, 0).ms(100)


def song_sn(second=False, noise=False, **k):
    v = Vgm("sn", **k)
    op = 0x30 if second else 0x50
    n = round(3579545 / 32 / 440)
    if second:
        v.set(0x0c, 3579545 | 0x40000000)
    for d in (0x9f, 0xbf, 0xdf, 0xff, 0x80 | n & 15, n >> 4, 0x90):
        v.cmd(op, d)
    v.ms(500).cmd(op, 0x9f)
    if noise:
        v.cmd(op, 0xe4).cmd(op, 0xf0)
    return v.ms(500)


def song_ay(**k):
    v = Vgm("ay", **k)
    n = round(1789772 / 16 / 440)
    for r, d in ((7, 0x3e), (0, n & 255), (1, n >> 8), (8, 15)):
        v.cmd(0xa0, r, d)
    v.ms(400)
    # Then noise, then the envelope as a saw of 100 Hz.
    v.cmd(0xa0, 7, 0x37).cmd(0xa0, 6, 8).ms(300)
    n = round(1789772 / 256 / 100)
    return v.cmd(0xa0, 7, 0x3f).cmd(0xa0, 11, n).cmd(0xa0, 12, 0).cmd(0xa0, 13, 8).cmd(0xa0, 8, 16).ms(300).cmd(0xa0, 8, 0)


def song_pair(a, b):
    """Two chips, one after the other, for their levels in one file."""
    one, two = SONGS[a](), SONGS[b]()
    for at, _ in CLOCKS.values():
        value = struct.unpack_from("<I", two.head, at)[0]
        if value:
            one.set(at, value)
    if a != "sn" and b == "sn":
        one.head[0x28:0x2c] = two.head[0x28:0x2c]
    one.body += two.body
    one.ticks += two.ticks
    return one


def song_scc():
    v = Vgm("scc")
    for i, d in enumerate(sine8(32, 32)):
        v.cmd(0xd2, 0, i, int(d) & 255)
    n = round(1789772 / 16 / 440) - 1
    return v.cmd(0xd2, 1, 0, n & 255).cmd(0xd2, 1, 1, n >> 8).cmd(0xd2, 2, 0, 15).cmd(0xd2, 3, 0, 1).ms(900).cmd(0xd2, 3, 0, 0).ms(100)


def song_saa():
    v = Vgm("saa")
    n = 511 - round(8000000 / 512 * 2 ** 3 / 440)
    for r, d in ((0x1c, 1), (0x00, 0xff), (0x08, n & 255), (0x10, 3), (0x14, 1)):
        v.cmd(0xbd, r, d)
    return v.ms(900).cmd(0xbd, 0, 0).ms(100)


def song_nes(fds=False):
    v = Vgm("nes")
    if fds:
        v.set(0x84, 1789772 | 0x80000000)
        v.cmd(0xb4, 0x3f, 2).cmd(0xb4, 0x29, 128)
        for i, d in enumerate(sine8(64, 64, 31)):
            v.cmd(0xb4, 0x40 + i, 32 + int(d))
        n = round(440 * 64 * 65536 / 1789772)
        for r, d in ((0x20, 0xa0), (0x22, n & 255), (0x27, 128), (0x29, 0), (0x23, n >> 8)):
            v.cmd(0xb4, r, d)
        return v.ms(500)
    n = round(1789772 / 16 / 440) - 1
    v.cmd(0xb4, 0x15, 15).cmd(0xb4, 0, 0xbf).cmd(0xb4, 1, 8).cmd(0xb4, 2, n & 255).cmd(0xb4, 3, n >> 8).ms(300)
    v.cmd(0xb4, 0, 0xb0)
    n = round(1789772 / 32 / 440) - 1
    v.cmd(0xb4, 0x17, 0x80).cmd(0xb4, 8, 0xff).cmd(0xb4, 10, n & 255).cmd(0xb4, 11, n >> 8).cmd(0xb4, 0x17, 0x80).ms(300)
    v.cmd(0xb4, 8, 0x80).cmd(0xb4, 0x15, 8).cmd(0xb4, 12, 0x3f).cmd(0xb4, 14, 4).cmd(0xb4, 15, 0).ms(200)
    return v.cmd(0xb4, 0x15, 0)


def song_nes_dmc():
    v = Vgm("nes")
    # One-bit slopes: a triangle of 16 bytes, 128 bits at 33143 Hz.
    v.block(0xc2, struct.pack("<H", 0xc000) + b"\xff" * 8 + b"\x00" * 8 + b"\xff")
    return v.cmd(0xb4, 0x11, 0).cmd(0xb4, 0x10, 0x4f).cmd(0xb4, 0x12, 0).cmd(0xb4, 0x13, 1).cmd(0xb4, 0x15, 16).ms(500)


def song_dmg():
    v = Vgm("dmg")
    for r, d in ((0x16, 0x80), (0x14, 0x77), (0x15, 0xf3)):
        v.cmd(0xb3, r, d)
    n = 2048 - round(4194304 / 32 / 440)
    v.cmd(0xb3, 1, 0x80).cmd(0xb3, 2, 0xf0).cmd(0xb3, 3, n & 255).cmd(0xb3, 4, 0x80 | n >> 8).ms(300).cmd(0xb3, 2, 0)
    for i in range(16):
        a, b = (int(7.5 + 7.4 * np.sin(2 * np.pi * (i * 2 + k) / 32)) for k in (0, 1))
        v.cmd(0xb3, 0x20 + i, a << 4 | b)
    n = 2048 - round(4194304 / 64 / 440)
    v.cmd(0xb3, 10, 128).cmd(0xb3, 12, 32).cmd(0xb3, 13, n & 255).cmd(0xb3, 0x15, 0x44).cmd(0xb3, 14, 0x80 | n >> 8).ms(300)
    v.cmd(0xb3, 10, 0).cmd(0xb3, 0x15, 0x88).cmd(0xb3, 0x11, 0xf0).cmd(0xb3, 0x12, 0x34).cmd(0xb3, 0x13, 0x80).ms(300)
    return v


def song_huc():
    v = Vgm("huc")
    v.cmd(0xb9, 1, 0xff).cmd(0xb9, 0, 0).cmd(0xb9, 4, 0)
    for d in sine8(32, 32, 15):
        v.cmd(0xb9, 6, 16 + int(d))
    n = round(3579545 / 32 / 440)
    v.cmd(0xb9, 2, n & 255).cmd(0xb9, 3, n >> 8).cmd(0xb9, 5, 0xff).cmd(0xb9, 4, 0x9f).ms(500).cmd(0xb9, 4, 0)
    return v.cmd(0xb9, 0, 4).cmd(0xb9, 5, 0xff).cmd(0xb9, 7, 0x9c).cmd(0xb9, 4, 0x9f).ms(500)


def song_wswan():
    v = Vgm("wswan")
    v.cmd(0xbc, 0x0f, 0).cmd(0xbc, 0x11, 0x0f)
    wave = [int(7.5 + 7.4 * np.sin(2 * np.pi * i / 32)) for i in range(32)]
    for i in range(16):
        v.cmd(0xc6, 0, i, wave[i * 2] | wave[i * 2 + 1] << 4)
    n = 2048 - round(3072000 / 32 / 440)
    return v.cmd(0xbc, 0, n & 255).cmd(0xbc, 1, n >> 8).cmd(0xbc, 8, 0xff).cmd(0xbc, 0x10, 1).ms(900)


def song_pokey():
    v = Vgm("pokey")
    n = round(1789772 / 28 / 2 / 440) - 1
    v.cmd(0xbb, 15, 3).cmd(0xbb, 8, 0).cmd(0xbb, 0, n).cmd(0xbb, 1, 0xaf).ms(500)
    return v.cmd(0xbb, 1, 0x8f).ms(500)


def song_pwm():
    v = Vgm("pwm")
    v.cmd(0xb2, 0x14, 0x17)
    for i in range(11025):
        d = int(523 + 200 * np.sin(2 * np.pi * 440 * i / 22050))
        v.cmd(0xb2, 0x40 | d >> 8, d & 255).wait(2)
    return v


def song_dac(stream=False):
    v = Vgm("opn2")
    wave = bytes((128 + sine8(8000, 8000 / 440)).astype("u1"))
    v.block(0, wave).cmd(0x52, 0x2b, 128).cmd(0x53, 0xb6, 0xc0)
    if stream:
        v.cmd(0x90, 0, 2, 0, 0x2a).cmd(0x91, 0, 0, 1, 0).cmd(0x92, 0, *struct.pack("<I", 8000))
        return v.cmd(0x95, 0, 0, 0, 0).ms(1000)
    v.cmd(0xe0, 0, 0, 0, 0)
    for i in range(8000):
        v.cmd(0x80 | (6 if i & 1 else 5)), setattr(v, "ticks", v.ticks + (6 if i & 1 else 5))
    return v


def song_sega():
    # Sample rate 31250: 100 samples of a sine at 71 steps are 0.277 of the rate.
    v = Vgm("sega")
    wave = bytes((128 + sine8(256, 256)).astype("u1"))
    v.rom(0x80, wave * 256)
    step = round(440 * 256 / 31250 * 256)
    for ch, (l, r) in enumerate(((100, 0), (0, 50))):
        for reg, d in ((2, l), (3, r), (4, 0), (5, 0), (6, 0x7f), (7, min(step * (ch + 1) // 4, 255)), (0x84, 0), (0x85, 0), (0x86, 0)):
            v.cmd(0xc0, reg + ch * 8, 0, d)
    return v.ms(900)


def song_rf5c(cmd, mem, kind, chip):
    v = Vgm(chip)
    wave = bytes(int(128 | d if d >= 0 else -d) for d in sine8(4096, 64)) + b"\xff" * 16
    v.block(kind, struct.pack("<H", 0) + wave)
    step = round(440 * 64 * 2048 / (12500000 / 384))
    for r, d in ((7, 0xc0), (0, 200), (1, 0xff), (2, step & 255), (3, step >> 8), (4, 0), (5, 0), (6, 0), (8, 0xfe)):
        v.cmd(cmd, r, d)
    return v.ms(900)


def oki_encode(pcm, move, wide, wrap=False):
    """4-bit ADPCM of 12-bit samples, high nibble first."""
    steps = [16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
             209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552]
    value = index = 0
    out = []
    for want in pcm:
        step, best = steps[index], None
        for n in range(16):
            diff = (2 * (n & 7) + 1) * step // 8
            v = min(2047, max(-2048, value - diff if n & 8 else value + diff))
            if best is None or abs(v - want) < abs(best[1] - want):
                best = n, v
        value = best[1]
        index = min(48, max(0, index + move[best[0] & 7]))
        out.append(best[0])
    return bytes(a << 4 | b for a, b in zip(out[::2], out[1::2]))


OKI_MOVE, A_MOVE = (-1, -1, -1, -1, 2, 4, 6, 8), (-1, -1, -1, -1, 2, 5, 7, 9)


def b_encode(pcm):
    """ADPCM-B of 16-bit samples."""
    scale = (57, 57, 57, 57, 77, 102, 128, 153)
    value, step, out = 0, 127, []
    for want in pcm:
        diff = int(want) - value
        n = min(7, abs(diff) * 4 // step)
        value = min(32767, max(-32768, value + (-1 if diff < 0 else 1) * ((2 * n + 1) * step >> 3)))
        step = min(24576, max(127, step * scale[n] >> 6))
        out.append(n | (8 if diff < 0 else 0))
    return bytes(a << 4 | b for a, b in zip(out[::2], out[1::2]))


def song_oki6295():
    v = Vgm("oki6295")
    v.set(0x98, 1056000 | 0x80000000)        # 8000 Hz
    data = oki_encode(sine8(8000, 8000 / 440, 1500), OKI_MOVE, True)
    table = bytearray(1024)
    table[8:14] = (1024).to_bytes(3, "big") + (1024 + len(data) - 1).to_bytes(3, "big")
    v.rom(0x8b, bytes(table) + data, size=0x40000)
    return v.cmd(0xb8, 0, 0x81).cmd(0xb8, 0, 0x10).ms(1000)


def song_oki6258():
    v = Vgm("oki6258", oki_flags=2)          # 15625 Hz
    data = oki_encode(sine8(15600, 15625 / 440, 1500), OKI_MOVE, True)
    v.block(4, bytes(b >> 4 | (b & 15) << 4 for b in data))
    v.cmd(0xb7, 0, 2).cmd(0xb7, 2, 0)
    v.cmd(0x90, 0, 0x17, 0, 1).cmd(0x91, 0, 4, 1, 0).cmd(0x92, 0, *struct.pack("<I", 7813)).cmd(0x95, 0, 0, 0, 0)
    return v.ms(950).cmd(0xb7, 0, 1).ms(50)


def song_opnb():
    v = Vgm("opnb")
    rate = 8000000 / 432
    a = oki_encode(sine8(int(rate / 2) & ~511, rate / 440, 1500), A_MOVE, False, True)
    b = b_encode(sine8(27776, 55555 / 2 / 660, 24000))
    a += b"\x80" * (-len(a) % 256)
    b += b"\x80" * (-len(b) % 256)
    v.rom(0x82, a).rom(0x83, b)
    v.cmd(0x59, 1, 63).cmd(0x59, 8, 0xdf).cmd(0x59, 0x10, 0).cmd(0x59, 0x18, 0)
    v.cmd(0x59, 0x20, len(a) // 256 - 1).cmd(0x59, 0x28, 0).cmd(0x59, 0, 1).ms(500)
    n = len(b) // 256 - 1
    for r, d in ((0x10, 0), (0x11, 0xc0), (0x12, 0), (0x13, 0), (0x14, n & 255), (0x15, n >> 8), (0x19, 0), (0x1a, 0x80), (0x1b, 200),
                 (0x10, 0x80)):
        v.cmd(0x58, r, d)
    return v.ms(500)


def song_opna_b():
    v = Vgm("opna")
    b = b_encode(sine8(27776, 55466 / 2 / 660, 24000))
    v.rom(0x81, b + b"\x80" * (-len(b) % 32), size=0x40000)
    n = (len(b) + 31) // 32 - 1
    for r, d in ((0, 1), (1, 0xc2), (2, 0), (3, 0), (4, n & 255), (5, n >> 8), (9, 0), (10, 0x80), (11, 200), (0, 0xa0)):
        v.cmd(0x57, r, d)
    v.ms(500)
    # All six drums.
    v.cmd(0x56, 0x11, 63)
    for i in range(6):
        v.cmd(0x56, 0x18 + i, 0xdf).cmd(0x56, 0x10, 1 << i).ms(120)
    return v


def song_y8950():
    v = Vgm("y8950")
    b = b_encode(sine8(24832, 49716 / 2 / 660, 24000))
    v.rom(0x88, b + b"\x80" * (-len(b) % 32), size=0x40000)
    n = (len(b) + 31) // 32 - 1
    for r, d in ((7, 1), (8, 2), (9, 0), (10, 0), (11, n & 255), (12, n >> 8), (0x10, 0), (0x11, 0x80), (0x12, 200), (7, 0xa0)):
        v.cmd(0x5c, r, d)
    return v.ms(500)


def song_c140(kind=0, packed=False):
    v = Vgm("c140", c140_type=kind)
    wave = sine8(1024, 64)
    if packed:
        # Exponent in the low bits: 5-bit mantissas with a shift of 3.
        v.rom(0x8d, bytes(((int(d) >> 4) << 3 | 3) & 255 for d in wave), size=0x80000)
    else:
        v.rom(0x8d, bytes(int(d) & 255 for d in wave), size=0x80000)
    step = round(440 * 64 * 65536 / (12288000 / 576) / 2)
    end = 512 if kind == 2 else 1024
    for r, d in ((0, 100), (1, 200), (2, step >> 8), (3, step & 255), (4, 0), (6, 0), (7, 0), (8, end >> 8), (9, 0), (10, 0), (11, 0),
                 (5, 0x98 if packed else 0x90)):
        v.cmd(0xd4, 0, r, d)
    return v.ms(900).cmd(0xd4, 0, 5, 0).ms(100)


def song_k054539(kind=0):
    v = Vgm("k054539", k539_flags=0)
    wave = sine8(6400, 64)
    if kind == 0:
        data = bytes(int(d) & 255 for d in wave) + b"\x80"
    else:
        data = b"".join(struct.pack("<h", int(d) * 256) for d in wave) + b"\x00\x80"
    v.rom(0x8c, data, size=0x100000)
    step = round(440 * 64 * 65536 / 48000)
    for r, d in ((0, step & 255), (1, step >> 8 & 255), (2, step >> 16), (3, 0), (4, 255), (5, 0x18), (6, 0), (7, 0), (8, 0), (9, 0),
                 (10, 0), (12, 0), (13, 0), (14, 0)):
        v.cmd(0xd3, 0, r, d)
    v.cmd(0xd3, 2, 0, kind * 4).cmd(0xd3, 2, 1, 1).cmd(0xd3, 2, 0x2f, 1).cmd(0xd3, 2, 0x14, 1)
    return v.ms(900).cmd(0xd3, 2, 0x15, 1).ms(100)


def song_k053260():
    v = Vgm("k053260")
    wave = bytes(int(d) & 255 for d in sine8(1600, 16))
    v.rom(0x8e, wave, size=0x40000)
    rate = 0x1000 - round(3579545 / 440 / 16)
    for r, d in ((0x2f, 2), (0x2c, 4), (8, rate & 255), (9, rate >> 8), (10, len(wave) & 255), (11, len(wave) >> 8), (12, 0), (13, 0),
                 (14, 0), (15, 100), (0x2a, 1), (0x28, 1)):
        v.cmd(0xba, r, d)
    return v.ms(900).cmd(0xba, 0x28, 0).ms(100)


def song_qsound():
    v = Vgm("qsound")
    wave = bytes(int(d) & 255 for d in sine8(4096, 64))
    v.rom(0x8f, wave, size=0x10000)
    q = lambda r, d: v.cmd(0xc4, d >> 8, d & 255, r)
    step = round(440 * 64 * 4096 / (60000000 / 2 / 1248))
    for r, d in ((0x80, 0x120), (0x78, 0x8000), (1, 0), (2, step), (3, 0), (4, 4096), (5, 4096), (6, 0x2000)):
        q(r, d)
    v.ms(900)
    q(6, 0)
    return v.ms(100)


def song_upd():
    v = Vgm("upd7759")
    # One sample at 160000 / 20 Hz: a square of 16 nibbles.
    table = bytes([0, 0x5a, 0xaa, 0x69, 0x55]) + struct.pack(">H", 4)
    body = b"\0" + b"".join(bytes([0x40 | 19]) + bytes([0x44, 0x44, 0x44, 0x44, 0xcc, 0xcc, 0xcc, 0xcc]) * 16 for _ in range(20)) + b"\0"
    v.rom(0x8a, table + b"\0" + body, size=0x20000)
    v.cmd(0xb6, 0, 1).cmd(0xb6, 2, 0).cmd(0xb6, 1, 0).cmd(0xb6, 1, 1)
    return v.ms(700)


SONGS = {
    "sn": song_sn, "sn_noise": partial(song_sn, noise=True), "opn2": song_opn2, "dac": song_dac, "dac_stream": partial(song_dac, True),
    "opn": song_opn, "opna": partial(song_opn, 0x56, "opna", 7987200, 144), "opna_b": song_opna_b, "opnb": song_opnb,
    "opm": song_opm, "opll": song_opll, "opl": partial(song_opl, 0x5b, "opl", 3579545),
    "opl2": partial(song_opl, 0x5a, "opl2", 3579545), "opl3": partial(song_opl, 0x5e, "opl3", 14318180, 288),
    "y8950": song_y8950, "ay": song_ay, "ym2149": partial(song_ay, ay_type=0x10), "scc": song_scc, "saa": song_saa,
    "nes": song_nes, "nes_dmc": song_nes_dmc, "fds": partial(song_nes, True), "dmg": song_dmg, "huc": song_huc, "wswan": song_wswan,
    "pokey": song_pokey, "pwm": song_pwm, "sega": song_sega,
    "rf5c68": partial(song_rf5c, 0xb0, 0xc1, 0xc0, "rf5c68"), "rf5c164": partial(song_rf5c, 0xb1, 0xc2, 0xc1, "rf5c164"),
    "oki6295": song_oki6295, "oki6258": song_oki6258, "c140": song_c140, "c140_packed": partial(song_c140, 0, True),
    "c219": partial(song_c140, 2), "k054539": song_k054539, "k054539_16": partial(song_k054539, 1), "k053260": song_k053260,
    "qsound": song_qsound, "upd7759": song_upd,
}
PAIRS = [("opn2", "sn"), ("opm", "sega"), ("opm", "oki6295"), ("opm", "oki6258"), ("opm", "k054539"), ("opm", "c140"), ("ay", "scc"),
         ("ay", "opll"), ("opl", "ay"), ("opn2", "pwm"), ("opl2", "oki6295"), ("opnb", "sn"), ("nes", "opll")]
SONGS |= {f"{a}+{b}": partial(song_pair, a, b) for a, b in PAIRS}


# From, to in ms, pitch, level (RMS of 16 bits); pitch and level again if the right side
# differs. Pitch 0 is noise. Levels were measured in the output of libvgm, those marked *
# follow from the hardware instead. ** are 3/4 of it, as those chips alone would clip.
TONES = {
    "sn": [(60, 460, 440.4, 6106)],                                     # **
    "sn_noise": [(560, 960, 0, 5980)],                                  # **
    "opn2": [(60, 860, 440.1, 5775, 660.0, 5773)],
    "dac": [(60, 900, 441.0, 9039)],
    "dac_stream": [(60, 900, 440.0, 9039)],
    "opn": [(60, 460, 440.1, 5775), (560, 960, 660.3, 4042)],
    "opna": [(60, 460, 440.1, 2887), (560, 960, 660.3, 4042)],
    "opna_b": [(60, 440, 660.0, 13237)],
    "opnb": [(60, 440, 440.0, 15886), (540, 940, 660.0, 13234)],
    "opm": [(60, 860, 439.9, 5775)],
    "opll": [(200, 860, 440.0, 2773)],
    "opl": [(60, 860, 440.0, 2036)],
    "opl2": [(60, 860, 440.0, 2041)],
    "opl3": [(60, 860, 440.0, 2041)],
    "y8950": [(60, 440, 660.0, 1654)],
    "ay": [(60, 360, 440.4, 4055), (460, 660, 0, 3990), (760, 960, 99.9, 2495)],
    "ym2149": [(60, 360, 440.4, 4055), (760, 960, 99.9, 2150)],         # * 32 steps
    "scc": [(60, 860, 440.4, 4229)],
    "saa": [(60, 860, 440.1, 5088)],
    "nes": [(60, 260, 440.4, 2380), (360, 560, 440.4, 2492), (640, 780, 0, 2660)],      # * the mixer of the chip
    "nes_dmc": [(60, 460, 243.7, 5331)],
    "fds": [(60, 460, 439.9, 3995)],
    "dmg": [(60, 260, 439.8, 5719), (360, 560, 439.8, 3915), (660, 860, 0, 5600)],
    "huc": [(60, 460, 440.4, 5448), (560, 960, 0, 8033)],               # * noise as loud as a full square
    "wswan": [(60, 860, 440.4, 4901)],
    "pokey": [(60, 460, 437.8, 11092), (560, 960, 0, 11036)],
    "pwm": [(60, 460, 440.0, 15452)],
    "sega": [(60, 860, 109.7, 21221, 121.6, 10604)],
    "rf5c68": [(60, 860, 440.0, 13661)],                                # **
    "rf5c164": [(60, 860, 440.0, 6571)],
    "oki6295": [(60, 960, 440.0, 16950)],
    "oki6258": [(60, 900, 440.0, 14653)],
    "c140": [(60, 860, 440.0, 9435, 440.0, 4717)],
    "c140_packed": [(60, 860, 440.0, 663, 440.0, 332)],
    "c219": [(60, 860, 440.0, 9397, 440.0, 4699)],
    "k054539": [(60, 860, 440.1, 6396)],
    "k054539_16": [(60, 860, 440.1, 6396)],
    "k053260": [(60, 860, 440.3, 19934)],
    "qsound": [(60, 860, 440.1, 10848)],                                # * centre
    "upd7759": [(60, 660, 499.1, 28061)],
    "opn2+sn": [(60, 860, 440.1, 5775, 660.0, 5773), (1060, 1460, 440.4, 4071)],
    "opm+sega": [(60, 860, 439.9, 2888), (1060, 1860, 109.7, 10611, 121.6, 5302)],
    "opm+oki6295": [(60, 860, 439.9, 2888), (1060, 1960, 440.0, 16950)],
    "opm+oki6258": [(60, 860, 439.9, 1444), (1060, 1900, 440.0, 14192)],
    "opm+k054539": [(60, 860, 439.9, 2888), (1060, 1860, 440.1, 3198)],
    "opm+c140": [(60, 860, 439.9, 2888), (1060, 1860, 440.0, 4717, 440.0, 2359)],
    "ay+scc": [(60, 360, 440.4, 4055), (1060, 1860, 440.4, 2114)],
    "ay+opll": [(60, 360, 440.4, 4055), (1200, 1860, 440.0, 1382)],
    "opl+ay": [(60, 860, 440.0, 1018), (1060, 1360, 440.4, 2027)],
    "opn2+pwm": [(60, 860, 440.1, 2887, 660.0, 2887), (1060, 1460, 440.0, 7726)],
    "opl2+oki6295": [(60, 860, 440.0, 1021), (1060, 1960, 440.0, 8475)],
    "opnb+sn": [(60, 440, 440.0, 15886), (1060, 1460, 660.0, 13853)],
    "nes+opll": [(60, 260, 440.4, 2380), (1000, 1660, 440.0, 1389)],
}


# --- Checks -----------------------------------------------------------------------------------------

def save(name, data, folder="vgm"):
    path = WORK / folder / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def play(name, data):
    pcm, fields = decode(save(name, data))
    check(int(fields["frames"]) == len(pcm), f"frames {fields['frames']} but {len(pcm)} decoded")
    return pcm.astype("f8") / 65536, fields


def pitch(x):
    n = 1 << 19
    s = np.abs(np.fft.rfft((x - x.mean()) * np.hanning(len(x)), n))
    s[:30 * n // RATE] = 0
    return np.argmax(s) * RATE / n


def rms(x):
    return float(np.sqrt(np.var(x)))


def tone(pcm, start, end, hz, level, *right, tolerance=0.035):
    part = pcm[start * RATE // 1000:end * RATE // 1000]
    for side, (want, loud) in enumerate([(hz, level), right or (hz, level)]):
        got = rms(part[:, side])
        slack = tolerance if want else 0.06
        check(abs(got / loud - 1) < slack, f"{start} ms side {side}: level {got:.0f}, expected {loud}")
        if want:
            got = pitch(part[:, side])
            check(abs(got / want - 1) < 0.0012, f"{start} ms side {side}: {got:.2f} Hz, expected {want}")


def chip(name):
    """Pitch, level, length, seeking and damaged copies of one song."""
    song = SONGS[name]()
    pcm, fields = play(f"{name}.vgm", song.bytes())
    check(abs(len(pcm) - song.ticks * RATE / 44100) <= 2, f"length {len(pcm)}")
    check(np.abs(pcm[0]).max() < 400, f"click at the start {pcm[0]}")
    # The end of the file may cut a note, but not to a step.
    check(np.abs(pcm[-1]).max() < 400, f"click at the end {pcm[-1]}")
    for row in TONES[name]:
        tone(pcm, *row)
    path = WORK / "vgm" / f"{name}.vgm"
    seek = stress(path, 3)
    check(seek["moved"] == 0 and seek["ratio"] < SEEK.get(name, 1e-3), f"seek {seek}")
    fuzz(path, 8 if "+" in name else 24, len(song.head) + len(song.body))
    return f"{len(TONES[name])} notes, seek {seek['ratio']:.0e}"


# Noise goes on with other numbers after a seek, and vibrato is not counted.
SEEK = {name: 1 for name in TONES if {"sn_noise", "ay", "ym2149", "nes", "nes_dmc", "dmg", "huc", "pokey", "opll"} & set(name.split("+"))}


def sizes(body):
    """(position, bytes) of the commands."""
    at = 0
    while at < len(body):
        op = body[at]
        n = {0x61: 3, 0x62: 1, 0x63: 1, 0x66: 1, 0x67: 7, 0x68: 12, 0x90: 5, 0x91: 5, 0x92: 6, 0x93: 11, 0x94: 2, 0x95: 5}.get(op)
        if n is None:
            n = 1 if 0x70 <= op < 0x90 else 2 if op < 0x51 else 3 if op < 0xc0 else 4 if op < 0xe0 else 5
        if op == 0x67:
            n += struct.unpack_from("<I", body, at + 3)[0] & 0x7fffffff
        yield at, n
        at += n


def second_chip(name):
    """The same notes on the second chip sound the same."""
    song = SONGS[name]()
    one, _ = play(f"{name}-1.vgm", song.bytes())
    body = song.body
    for at, n in sizes(body):
        op = body[at]
        if op == 0x50:
            body[at] = 0x30
        elif 0x51 <= op < 0x60:
            body[at] += 0x50
        elif op == 0xa0 or 0xb0 <= op < 0xc0 or 0xc6 <= op < 0xe0:
            body[at + 1] |= 0x80
        elif 0xc0 <= op < 0xc3:
            body[at + 2] |= 0x80
        elif op == 0x67:
            body[at + 6] |= 0x80
        elif op == 0x90:
            body[at + 2] |= 0x80
    for at, _ in CLOCKS.values():
        value = struct.unpack_from("<I", song.head, at)[0]
        if value:
            song.set(at, value | 0x40000000)
    two, _ = play(f"{name}-2.vgm", song.bytes())
    n = min(len(one), len(two))
    a, b = one[:n].ravel(), two[:n].ravel()
    gain = a @ b / (b @ b)
    error = 10 * np.log10((a @ a) / max(1e-9, np.sum((a - gain * b) ** 2)))
    check(error > 45 and 0.4 < gain < 4.1, f"{error:.1f} dB, gain {gain:.3f}")
    return f"{error:.0f} dB, gain {gain:.2f}"


def tags():
    english = gd3("Song", "曲", "Game", "ゲーム", "System", "機種", "Someone", "誰か", "1999", "me", "notes")
    japanese = gd3("", "曲", "", "ゲーム", "", "機種", "", "誰か", "1999", "me", "notes")
    song = SONGS["sn"]()
    for tag, want in ((english, ("Song", "Someone", "Game")), (japanese, ("曲", "誰か", "ゲーム"))):
        plain = song.bytes(tag)
        for name, data in (("tag.vgm", plain), ("tag.vgz", gzip.compress(plain)), ("gz.vgm", gzip.compress(plain))):
            for mode in ("info", "probe"):
                f = info(save(name, data), mode)
                check((f["title"], f["artist"], f["album"]) == want, f"{name} {mode} {f}")
                check(f["codec"] == "VGM" and f["rate"] == str(RATE) and abs(int(f["frames"]) - RATE) < 3, f"{name} {mode} {f}")
    a, _ = play("tag.vgm", plain)
    b, _ = play("tag.vgz", gzip.compress(plain))
    check(np.array_equal(a, b), "gzip changes the sound")
    # A damaged tag costs the title, not the song.
    check(info(save("cut.vgm", plain[:-30]))["title"] == "曲", "cut tag")


def looped(base=0, factor=0):
    """Intro 0.5 s, loop 2 s."""
    v = Vgm("sn", loop_base=base, loop_mod=factor)
    v.cmd(0x50, 0x9f), v.cmd(0x50, 0xbf), v.cmd(0x50, 0xdf), v.cmd(0x50, 0xff)
    note = lambda hz: [v.cmd(0x50, 0x80 | round(3579545 / 32 / hz) & 15), v.cmd(0x50, round(3579545 / 32 / hz) >> 4), v.cmd(0x50, 0x90)]
    note(1000), v.ms(500).mark()
    note(500), v.ms(1000), note(700), v.ms(1000)
    return v


def loops():
    pcm, _ = play("loop.vgm", looped().bytes())
    check(abs(len(pcm) - (0.5 + 2 * 2 + 8) * RATE) < 4, f"length {len(pcm) / RATE:.3f} s")
    for at, hz in ((100, 998.8), (600, 499.4), (1600, 699.1), (2600, 499.4), (3600, 699.1), (4600, 499.4), (5600, 699.1), (8600, 499.4)):
        got = pitch(pcm[at * RATE // 1000:(at + 800 if at > 500 else 450) * RATE // 1000, 0])
        check(abs(got / hz - 1) < 0.002, f"{at} ms: {got:.1f} Hz, expected {hz}")
    level = [rms(pcm[int(s * RATE):int((s + 0.5) * RATE), 0]) for s in (1, 4, 6.5, 8.5, 10.5, 11.9)]
    check(level[0] * 0.98 < level[1] and all(a > b * 1.15 for a, b in zip(level[1:], level[2:])) and level[5] < level[0] / 100, f"fade {level}")
    check(np.abs(pcm[-20:]).max() < 3, "end of the fade")
    seek = stress(WORK / "vgm/loop.vgm", 12)
    check(seek["moved"] == 0 and seek["ratio"] < 1e-5, f"seek {seek}")
    # The header can ask for more or fewer loops.
    for base, factor, count in ((1, 0, 1), (-1, 0, 3), (0, 0x20, 4)):
        got = int(info(save("loop2.vgm", looped(base, factor).bytes()))["frames"]) / RATE
        check(abs(got - (0.5 + 2 * count + 8)) < 0.001, f"base {base} factor {factor}: {got:.2f} s")
    # A loop without time must not hang.
    v = looped()
    v.mark()
    fuzz(save("nothing.vgm", v.bytes()), 12, 256)
    return "3 loop counts"


def volumes():
    # A chip alone always gets a good level, so there are two.
    def balance(v):
        pcm, _ = play("vol.vgm", v.bytes())
        return rms(pcm[5000:40000, 0]), rms(pcm[52000:69000, 0])

    base = balance(SONGS["opn2+sn"]())
    for what, change, want in (
            ("absolute", lambda v: v.extra(volumes=[(2, 0, 0x80)]), 0.5),
            ("relative", lambda v: v.extra(volumes=[(2, 0, 0x8040)]), 0.25),
            ("other chip", lambda v: v.extra(volumes=[(6, 0, 0x20)]), 1)):
        v = SONGS["opn2+sn"]()
        change(v)
        got = balance(v)
        got = got[0] / got[1] / (base[0] / base[1])
        check(abs(got / want - 1) < 0.02, f"{what}: {got:.3f}, expected {want}")
    for modifier, want in ((0xe0, 0.5), (0x20, 2)):
        v = SONGS["opn2+sn"]()
        v.set(0x7c, modifier, "B")
        got = balance(v)[0] / base[0]
        check(abs(got / want - 1) < 0.02, f"modifier {modifier:x}: {got:.3f}, expected {want}")
    # Clocks of the extra header are for the second chips.
    v = SONGS["ay"]()
    for at, _ in sizes(v.body):
        if v.body[at] == 0xa0:
            v.body[at + 1] |= 0x80
    v.set(0x74, 1789772 | 0x40000000)
    v.extra(clocks=[(0x12, 1789772 * 2)])
    pcm, _ = play("clock.vgm", v.bytes())
    got = pitch(pcm[3000:16000, 0])
    check(abs(got / 880.8 - 1) < 0.002, f"second clock: {got:.1f} Hz")


def bits(values, width):
    text = "".join(f"{int(v):0{width}b}" for v in values)
    return bytes(int(text[i:i + 8].ljust(8, "0"), 2) for i in range(0, len(text), 8))


def packed():
    """Compressed streams: copy, shift, table and deltas, as 8 and 16 bits."""
    wave = np.round(7.5 + 7.4 * np.sin(2 * np.pi * np.arange(8000) / 20)).astype(int)
    table = [(i * 13 + 40) & 255 for i in range(16)]
    delta = [0, 1, 2, 3, 5, 8, 12, 20, -1, -2, -3, -5, -8, -12, -20, 30]
    codes = [int(i) for i in np.random.default_rng(5).integers(0, 15, 8000)]
    walk = np.cumsum([delta[c] for c in codes]) + 128

    def song(kinds, plain=None):
        v = Vgm("opn2")
        for kind, data in kinds:
            v.block(kind, data)
        if plain is not None:
            v.block(0, bytes(int(d) & 255 for d in plain))
        v.cmd(0x52, 0x2b, 128).cmd(0x90, 0, 2, 0, 0x2a).cmd(0x91, 0, 0, 1, 0).cmd(0x92, 0, *struct.pack("<I", 8000)).cmd(0x95, 0, 0, 0, 0)
        return v.ms(990)

    head = lambda how, mode, add, width=4: struct.pack("<BIBBBH", how, 8000, 8, width, mode, add)
    known = lambda how, entries: (0x7f, struct.pack("<BBBBH", how, 2 if not how else 0, 8, 4, len(entries)) + bytes(e & 255 for e in entries))
    tests = {
        "copy": ([(0x40, head(0, 0, 100) + bits(wave, 4))], wave + 100),
        "shift": ([(0x40, head(0, 1, 3) + bits(wave, 4))], wave * 16 + 3),
        "table": ([known(0, table), (0x40, head(0, 2, 0) + bits(wave, 4))], [table[i] for i in wave]),
        "delta": ([known(1, delta), (0x40, head(1, 0, 128) + bits(codes, 4))], walk),
        "copy 3": ([(0x40, head(0, 0, 60, 3) + bits(wave // 2, 3))], wave // 2 + 60),
    }
    for name, (blocks, plain) in tests.items():
        a, _ = play("packed.vgm", song(blocks).bytes())
        b, _ = play("plain.vgm", song((), plain).bytes())
        check(rms(b[5000:40000, 0]) > 100, f"{name}: silent")
        check(np.array_equal(a, b), f"{name}: differs")
    # 12 of 16 bits, for the PWM.
    def pwm(block):
        v = Vgm("pwm")
        v.block(*block).cmd(0xb2, 0x14, 0x17)
        v.cmd(0x90, 0, 17, 0, 4).cmd(0x91, 0, 3, 1, 0).cmd(0x92, 0, *struct.pack("<I", 22050)).cmd(0x95, 0, 0, 0, 0)
        return v.ms(400).bytes()

    wave = (523 + 200 * np.sin(2 * np.pi * np.arange(8820) / 50)).astype(int)
    a, _ = play("packed.vgm", pwm((0x43, struct.pack("<BIBBBH", 0, 17640, 12, 10, 0, 0) + bits(wave, 10))))
    b, _ = play("plain.vgm", pwm((3, struct.pack("<8820H", *wave))))
    check(np.array_equal(a, b), "16 bits: differs")
    tone(b, 50, 350, 441.0, 15460)
    fuzz(save("packed_table.vgm", song(tests["table"][0]).bytes()), 40, 400)
    fuzz(save("packed_delta.vgm", song(tests["delta"][0]).bytes()), 40, 400)
    return f"{len(tests) + 1} kinds"


def streams():
    """The ways to start, stop, loop and turn around a stream."""
    period = 20
    wave = bytes((128 + sine8(period * 100, period)).astype("u1"))
    ramp = bytes(range(28, 228)) * 10

    def song(data, *commands, wait=500):
        v = Vgm("opn2")
        v.block(0, data).block(0, data[:period * 10]).cmd(0x52, 0x2b, 128)
        v.cmd(0x90, 7, 2, 0, 0x2a).cmd(0x91, 7, 0, 1, 0).cmd(0x92, 7, *struct.pack("<I", 8000))
        for c in commands:
            v.ms(c) if isinstance(c, int) else v.cmd(*c)
        return play("stream.vgm", v.ms(wait).bytes())[0]

    start = lambda at, mode, n: (0x93, 7, *struct.pack("<IBI", at, mode, n))
    sounding = lambda pcm: float(np.flatnonzero(np.abs(np.diff(pcm[:, 0])) > 100)[-1] / RATE * 1000)
    full = 2000 / 8
    for name, commands, length in (
            ("samples", [start(0, 1, 800)], 100), ("time", [start(0, 2, 150)], 150), ("to the end", [start(1000, 3, 0)], 1200 / 8),
            ("bytes", [start(0, 15, 1600)], 200), ("looped, then stopped", [start(0, 0x81, 400), 400, (0x94, 7)], 400),
            ("block 0", [(0x95, 7, 0, 0, 0)], full), ("block 1", [(0x95, 7, 1, 0, 0)], 25), ("block looped, all stopped", [
                (0x95, 7, 1, 0, 1), 300, (0x94, 255)], 300)):
        pcm = song(wave, *commands)
        check(abs(sounding(pcm) - length) < 4, f"{name}: {sounding(pcm):.1f} ms, expected {length}")
        if length > 90:
            got = pitch(pcm[1000:int((length - 10) * RATE / 1000), 0])
            check(abs(got / 400 - 1) < 0.01, f"{name}: {got:.1f} Hz")
    forward, back = (song(ramp, start(0, mode, 2000))[2000:11000, 0] for mode in (1, 0x11))
    slope = [float(np.median(np.diff(x[::60]))) for x in (forward, back)]
    check(slope[0] > 900 and slope[1] < -900, f"backwards {slope}")
    # Every second sample of two mixed channels.
    pair = bytes(b for i in range(1000) for b in (wave[i], 128))
    v = Vgm("opn2")
    v.block(0, pair).cmd(0x52, 0x2b, 128).cmd(0x90, 0, 2, 0, 0x2a)
    for base in (0, 1):
        v.cmd(0x91, 0, 0, 2, base).cmd(0x92, 0, *struct.pack("<I", 8000)).cmd(0x95, 0, 0, 0, 0).ms(150)
    pcm, _ = play("steps.vgm", v.bytes())
    check(rms(pcm[1000:5000, 0]) > 5000 and np.abs(np.diff(pcm[9000:13000, 0])).max() < 60, "step and base")


def prescaler():
    """The YM2203 divides its clock by 6, 3 or 2: the pitch follows."""
    plain = song_opn()
    for reg, fm, ssg in ((0x2d, 1, 1), (0x2e, 2, 2), (0x2f, 3, 4)):
        v = Vgm("opn")
        v.cmd(0x55, reg, 0)
        v.body += plain.body
        v.ticks = plain.ticks
        pcm, _ = play("prescaler.vgm", v.bytes())
        for at, hz in ((60, 440.1 * fm), (560, 660.3 * ssg)):
            got = pitch(pcm[at * RATE // 1000:(at + 390) * RATE // 1000, 0])
            check(abs(got / hz - 1) < 0.002, f"{reg:x}: {got:.1f} Hz, expected {hz:.1f}")


def noises():
    """The SN76489 has 15, 16 or 17 bits of noise: one of them goes round, or the taps mix them."""
    level = []
    for bits, taps in ((15, 3), (16, 9), (17, 12)):
        v = Vgm("sn")
        v.set(0x28, taps, "H"), v.set(0x2a, bits, "B")
        for d in (0x9f, 0xbf, 0xdf, 0xff, 0xe0, 0xf0):
            v.cmd(0x50, d)
        v.ms(500).cmd(0x50, 0xe4).ms(1500)
        pcm, _ = play(f"noise{bits}.vgm", v.bytes())
        got, want = pitch(pcm[RATE // 20:RATE * 45 // 100, 0]), 3579545 / 512 / bits
        check(abs(got / want - 1) < 0.002, f"{bits} bits: {got:.1f} Hz, expected {want:.1f}")
        level.append(rms(pcm[RATE * 6 // 10:RATE * 19 // 10, 0]))
    check(max(level) / min(level) < 1.06, f"white noise {level}")
    # Nonsense in the header.
    v.set(0x2a, 255, "B")
    play("noise255.vgm", v.bytes())


def pure():
    """No aliases: only harmonics of a high square, triangle or saw."""
    def sn():
        v = Vgm("sn")
        v.cmd(0x50, 0x9f).cmd(0x50, 0xbf).cmd(0x50, 0xdf).cmd(0x50, 0xff).cmd(0x50, 0x80 | 25 & 15).cmd(0x50, 25 >> 4).cmd(0x50, 0x90)
        return v.ms(900), 3579545 / 32 / 25

    def ay():
        v = Vgm("ay")
        return v.cmd(0xa0, 7, 0x3e).cmd(0xa0, 0, 31).cmd(0xa0, 1, 0).cmd(0xa0, 8, 15).ms(900), 1789772 / 16 / 31

    def dmg():
        v = Vgm("dmg")
        for r, d in ((0x16, 0x80), (0x14, 0x77), (0x15, 0x11), (1, 0x80), (2, 0xf0), (3, 2048 - 37 & 255), (4, 0x87)):
            v.cmd(0xb3, r, d)
        return v.ms(900), 4194304 / 32 / 37

    def huc():
        v = Vgm("huc")
        v.cmd(0xb9, 1, 0xff).cmd(0xb9, 0, 0).cmd(0xb9, 4, 0)
        for i in range(32):
            v.cmd(0xb9, 6, i)
        return v.cmd(0xb9, 2, 29).cmd(0xb9, 3, 0).cmd(0xb9, 5, 0xff).cmd(0xb9, 4, 0x9f).ms(900), 3579545 / 32 / 29

    def scc():
        v = Vgm("scc")
        for i in range(32):
            v.cmd(0xd2, 0, i, i * 8 - 124 & 255)
        return v.cmd(0xd2, 1, 0, 30).cmd(0xd2, 1, 1, 0).cmd(0xd2, 2, 0, 15).cmd(0xd2, 3, 0, 1).ms(900), 1789772 / 32 / 31

    worst = {}
    for make in (sn, ay, dmg, huc, scc):
        v, hz = make()
        pcm, _ = play(f"pure_{make.__name__}.vgm", v.bytes())
        x = pcm[4000:4000 + 32768, 0]
        s = np.abs(np.fft.rfft((x - x.mean()) * np.blackman(len(x)))) ** 2
        f = np.arange(len(s)) * RATE / len(x)
        near = np.abs(f - np.round(f / hz) * hz) < 12
        band = f < 20000
        dirt = 10 * np.log10(np.sum(s[band & ~near]) / np.sum(s[band]))
        check(dirt < -50, f"{make.__name__}: {dirt:.1f} dB besides the harmonics of {hz:.0f} Hz")
        worst[make.__name__] = dirt
    return ", ".join(f"{k} {v:.0f} dB" for k, v in worst.items())


# --- GYM --------------------------------------------------------------------------------------------

def gym_body():
    """One second of two FM notes, one of the DAC, one of the PSG, 60 frames each."""
    out = bytearray()
    for at, n in sizes(song := song_opn2().body):
        if song[at] == 0x52:
            out += bytes([1, song[at + 1], song[at + 2]])
        elif out and song[at] == 0x61:
            out += b"\0" * (54 if song[at + 1] | song[at + 2] << 8 > 10000 else 6)
    out += bytes([1, 0x2b, 128])
    for i in range(60):
        for k in range(133):
            out += bytes([1, 0x2a, 128 + int(100 * np.sin(2 * np.pi * 7 * k / 133))])
        out += b"\0"
    out += bytes([1, 0x2b, 0])
    n = round(3579545 / 32 / 440)
    for d in (0x9f, 0xbf, 0xdf, 0xff, 0x80 | n & 15, n >> 4, 0x90):
        out += bytes([3, d])
    return bytes(out + b"\0" * 60)


def gym():
    body = gym_body()
    head = lambda size: (b"GYMX" + b"".join(t.encode().ljust(32, b"\0") for t in ("Song", "Game", "Someone", "emulator", "me")) +
                         b"comment".ljust(256, b"\0") + struct.pack("<II", 0, size))
    files = {"raw.gym": body, "head.gym": head(0) + body, "packed.gym": head(len(body)) + zlib.compress(body)}
    first = None
    for name, data in files.items():
        pcm, fields = play(name, data)
        check(fields["codec"] == "GYM" and abs(len(pcm) - 3 * RATE) < 4, f"{name}: {fields} {len(pcm)}")
        if name != "raw.gym":
            for mode in ("info", "probe"):
                f = info(WORK / "vgm" / name, mode)
                check((f["title"], f["album"]) == ("Song", "Game"), f"{name} {mode} {f}")
        first = pcm if first is None else first
        check(np.array_equal(pcm, first), f"{name} differs")
        seek = stress(WORK / "vgm" / name, 3)
        check(seek["moved"] == 0 and seek["ratio"] < 1e-4, f"seek {seek}")
        fuzz(WORK / "vgm" / name, 24, 1200)
    tone(first, 60, 860, 440.1, 5775, 660.0, 5773)
    tone(first, 1060, 1940, 420.0, 9039)
    tone(first, 2060, 2960, 440.4, 4071)
    return "raw, with header, packed"


# --- Whole player -----------------------------------------------------------------------------------

def on_arm():
    """The assembly gives the same samples as the C of the host."""
    program = test_stream.arm_program("vgm", "vgm_ops", ["vgm"], "size_t music_inflate_work(void) { return 0; }\n"
                                      "size_t music_inflate(void *w, const uint8_t *s, size_t n, uint8_t *d, size_t c, bool z) { return 0; }\n"
                                      "uint8_t *dio_load(decoder_t *d, uint32_t max, uint32_t *size)\n"
                                      "{ uint8_t *p = malloc(d->file_size + 16); d->io_pos = 0; *size = dio_read(d, p, d->file_size); return p; }")
    if not program:
        return "SKIPPED, no ARM compiler or qemu-arm"
    total = 0
    for name in SONGS:
        if "+" not in name:
            total += test_stream.arm_equal(program, save(f"arm_{name}.vgm", SONGS[name]().bytes()))
    return f"{len(TONES) - len(PAIRS)} songs, {total} samples"


def odd():
    """Headers of old versions, commands without a chip, unknown ones, no length."""
    song = SONGS["sn"]()
    data = bytearray(song.bytes())
    # 1.00: no data offset, commands at 0x40.
    old = data[:0x40] + data[0x100:]
    struct.pack_into("<I", old, 8, 0x100)
    struct.pack_into("<I", old, 0x34, 0)
    struct.pack_into("<I", old, 0x28, 0)
    pcm, _ = play("old.vgm", bytes(old))
    tone(pcm, 60, 460, 440.4, 6106)
    # The length in the header is wrong.
    struct.pack_into("<I", data, 0x18, 5)
    check(abs(int(info(save("short.vgm", bytes(data)))["frames"]) - RATE) < 3, "length from the commands")
    # Reserved commands have known sizes.
    v = SONGS["sn"]()
    v.body = bytearray(b"\x31\x00\x4f\xff\xa1\x00\x00\xc9\x00\x00\x00\xe1\x00\x00\x00\x00\x68\x66\x00" + b"\0" * 9) + v.body
    pcm, _ = play("reserved.vgm", v.bytes())
    tone(pcm, 60, 460, 440.4, 6106)
    for name, bad in (("empty.vgm", b""), ("magic.vgm", b"Vgm "), ("text.vgm", b"hello" * 100), ("nochip.vgm", Vgm().bytes())):
        run = subprocess.run([SAN, "info", str(save(name, bad))], capture_output=True, text=True, errors="replace")
        check(run.returncode == 2 and "open failed: " in run.stderr, f"{name}: {run.returncode} {run.stderr[:300]}")


def samples():
    files = sorted(p for p in (SAMPLES / "chip").glob("*") if p.suffix.lower() in (".vgm", ".vgz", ".gym"))
    if not files:
        return "SKIPPED, no files in samples/chip"
    for path in files:
        pcm, f = decode(path, DECODE)
        check(len(pcm) == int(f["frames"]) and rms(pcm) > 2e7, f"{path.name}: {f}")
        check(np.abs(pcm[:, :]).max() < 2 ** 31 - 65537 or np.mean(np.abs(pcm) > 2 ** 31 - 65537) < 1e-3, f"{path.name}: clips")
        seek = stress(path, 20)
        check(seek["moved"] == 0, f"{path.name}: {seek}")
    return f"{len(files)} files"


def cases():
    out = [(name, partial(chip, name)) for name in SONGS]
    alone = ("dac", "dac_stream", "rf5c68", "rf5c164", "pwm", "qsound", "sn_noise", "c140_packed", "k054539_16", "ym2149")
    out += [(f"{name}, second chip", partial(second_chip, name)) for name in SONGS if "+" not in name and name not in alone]
    return out + [("tags", tags), ("loops", loops), ("volumes", volumes), ("packed blocks", packed), ("streams", streams),
                  ("prescaler", prescaler), ("noises", noises), ("spectrum", pure), ("GYM", gym), ("odd files", odd), ("ARM code", on_arm), ("samples", samples)]
