#!/usr/bin/env python3
"""Builds the banks for the players from MuseScore_General.sf2 (MIT license).

usage: gen_bank.py MuseScore_General.sf2 WORKDIR [--fluidsynth PATH]

Acoustic programs are played by FluidSynth one note at a time, with everything the
SoundFont does to them. Each note is cut down to its attack and one loop, and its
decay goes into the envelope of the voice. Programs made of small waveforms keep
them, with their own envelopes and filters. Needs numpy, gcc and FluidSynth 2.

File: "DSB1", u16 presets, u16 samples, u32 0, u32 offset of the sample table.
From byte 16, for each preset: u8 bank (128: drums), u8 program, u16 regions, u32
offset of the regions and a gain for them in half dB as its top byte. A region: key low, key high, velocity low, velocity high,
mode, exclusive class, u16 sample, u8 n, then n times u8 parameter, s16 value.
Sample table: u32 offset, u32 samples, u32 loop length (at the end), u32 rate.
Sample data: 8 pairs of s16 predictor weights (Q11), then for each 32 samples a byte
with the pair << 4 | shift and 16 bytes of codes, low half first. All little endian.
"""
import argparse
import ctypes
import os
import shutil
import struct
import subprocess
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

# As in msynth.h.
PARAMS = ("ROOT TUNE SCALE ATTENUATION PAN CUTOFF Q VDELAY VATTACK VHOLD VDECAY VSUSTAIN VRELEASE VSLOPE VKEYHOLD "
          "VKEYDECAY MDELAY MATTACK MHOLD MDECAY MSUSTAIN MRELEASE MKEYHOLD MKEYDECAY MPITCH MCUTOFF LDELAY LRATE LPITCH "
          "LCUTOFF LVOLUME BDELAY BRATE BPITCH REVERB CHORUS VELOCITY VELCUTOFF WHEEL TOUCH START").split()
NUMBER = {name: i for i, name in enumerate(PARAMS)}
DEFAULT = dict.fromkeys(PARAMS, 0) | dict(ROOT=60, SCALE=100, CUTOFF=13500, VSLOPE=32767, VELOCITY=960, WHEEL=50, TOUCH=50)
DEFAULT |= dict.fromkeys("VDELAY VATTACK VHOLD VDECAY VRELEASE MDELAY MATTACK MHOLD MDECAY MRELEASE LDELAY BDELAY".split(), -12000)
GENERATOR = {5: "LPITCH", 6: "BPITCH", 7: "MPITCH", 8: "CUTOFF", 9: "Q", 10: "LCUTOFF", 11: "MCUTOFF", 13: "LVOLUME", 15: "CHORUS",
             16: "REVERB", 17: "PAN", 21: "LDELAY", 22: "LRATE", 23: "BDELAY", 24: "BRATE", 25: "MDELAY", 26: "MATTACK",
             27: "MHOLD", 28: "MDECAY", 29: "MSUSTAIN", 30: "MRELEASE", 31: "MKEYHOLD", 32: "MKEYDECAY", 33: "VDELAY",
             34: "VATTACK", 35: "VHOLD", 36: "VDECAY", 37: "VSUSTAIN", 38: "VRELEASE", 39: "VKEYHOLD", 40: "VKEYDECAY",
             48: "ATTENUATION", 56: "SCALE"}
RATE = 44100
NOMINAL = 100                       # Velocity the sounds are taken at

# --- What goes into the bank ----------------------------------------------------------

# Rendered programs: keys on the DSi, attack and loop in seconds. The keys marked with
# a minus sign are left out on the DS.
PLAYED = {
    0: ([28, -36, 43, -50, 56, -62, 68, -75, 82, 94], 0.80, 0.25), 2: ([36, 52, -64, 78], 0.35, 0.15),
    4: ([36, 48, -57, 67, 81], 0.40, 0.10), 5: ([40, 55, -67, 79], 0.35, 0.12),
    6: ([40, 55, -67, 79], 0.35, 0.10), 7: ([40, -53, 65], 0.25, 0.06), 8: ([65, 84], 0.25, 0.05), 9: ([77, 94], 0.35, 0.06),
    11: ([53, -65, 77], 0.25, 0.10), 12: ([48, -62, 76], 0.35, 0), 13: ([67, 84], 0.25, 0), 14: ([65], 0.60, 0.35),
    15: ([55, 72], 0.35, 0.10), 16: ([48, 72], 0.05, 0.30), 17: ([43, 60, -76], 0.15, 0.12), 18: ([43, 60, -76], 0.10, 0.35),
    19: ([43, 60, 76], 0.15, 0.40), 20: ([45, 60, -76], 0.08, 0.20), 21: ([53, 65, -77], 0.12, 0.35), 22: ([62, -74, 84], 0.12, 0.30),
    23: ([48, 62, -76], 0.12, 0.35), 24: ([40, 50, 59, -69, 79], 0.40, 0.08), 25: ([40, 50, 59, -69, 79], 0.40, 0.08),
    26: ([42, 54, 67], 0.35, 0.08), 27: ([42, 54, 67], 0.40, 0.10), 28: ([42, 54, 67], 0.25, 0), 29: ([40, 52, 64], 0.30, 0.30),
    30: ([40, 52, 64], 0.30, 0.35), 31: ([64], 0.35, 0.10), 32: ([31, 41, -52], 0.35, 0.08), 33: ([30, 39, 49], 0.35, 0.08),
    34: ([30, 39, 49], 0.35, 0.08), 35: ([33, 46], 0.40, 0.10), 36: ([30, 41, -52], 0.35, 0.08), 37: ([30, 41, -52], 0.35, 0.08),
    40: ([57, 67, 76, -86], 0.20, 0.35), 41: ([50, 62, -74], 0.20, 0.35), 42: ([38, 50, 62], 0.20, 0.35), 43: ([31, 43], 0.20, 0.35),
    45: ([43, 58, 72], 0.40, 0), 46: ([43, 58, -72, 84], 0.40, 0.08), 47: ([41, 53], 0.60, 0.25),
    48: ([38, 48, 57, 66, 76, -88], 0.30, 0.55), 52: ([45, 57, 66, -76], 0.25, 0.50), 53: ([48, 62, -74], 0.20, 0.35),
    54: ([48, 66], 0.12, 0.40), 55: ([60], 0.50, 0), 56: ([58, 67, -79], 0.18, 0.25), 57: ([43, 55, -66], 0.18, 0.25),
    58: ([34, 48], 0.18, 0.15), 59: ([62, 74], 0.18, 0.20), 60: ([43, 55, -67], 0.18, 0.30), 61: ([45, 57, 68, -79], 0.20, 0.40),
    64: ([62, 76], 0.18, 0.30), 65: ([53, 64, -75], 0.18, 0.30), 66: ([46, 57, -68], 0.18, 0.30), 67: ([39, 53], 0.18, 0.25),
    68: ([62, 75], 0.15, 0.25), 69: ([55, 68], 0.15, 0.25), 70: ([38, 52, -64], 0.15, 0.20), 71: ([53, 67, -80], 0.12, 0.15),
    72: ([79, 91], 0.15, 0.25), 73: ([64, 76, -88], 0.15, 0.30), 74: ([72, 84], 0.12, 0.20), 75: ([64, 79], 0.20, 0.20),
    76: ([67], 0.20, 0.25), 77: ([65], 0.30, 0.35), 78: ([79], 0.08, 0.10), 79: ([74], 0.12, 0.20), 82: ([74], 0.10, 0.20),
    83: ([64], 0.20, 0.30), 85: ([57, 72], 0.20, 0.45), 104: ([52, 64], 0.40, 0.12), 105: ([52, 66], 0.30, 0.08), 106: ([54, 66], 0.25, 0.06),
    107: ([52, 68], 0.35, 0.08), 108: ([64], 0.30, 0.05), 109: ([64], 0.10, 0.30), 111: ([68], 0.12, 0.10), 112: ([72], 0.40, 0),
    113: ([72], 0.25, 0), 114: ([64], 0.35, 0), 115: ([72], 0.12, 0), 116: ([50], 0.60, 0), 117: ([50], 0.45, 0), 119: ([60], 1.20, 0),
    120: ([60], 0.20, 0), 121: ([60], 0.18, 0), 123: ([72], 0.45, 0), 124: ([72], 0.15, 1.0), 125: ([60], 0.10, 0.45),
    127: ([60], 0.35, 0),
}
# Programs that take their regions from the SoundFont: keys, most layers.
KEPT = {
    10: ([72], 2), 38: ([36, 48, -60, 72], 2), 39: ([44], 1), 50: ([48, 62, 76], 2), 51: ([48, 62, 76], 2), 62: ([48, 60, 72], 2),
    63: ([48, 60, 72], 2), 80: ([48, 60, 72, -84], 2), 81: ([48, 60, 72, -84], 2), 84: ([48, 60, 72], 2), 86: ([48, 60, 72], 2),
    87: ([36, 48, 60, -72], 2), 88: ([48, 62, 76], 2), 89: ([48, 62, 76], 1), 90: ([48, 62, 76], 1), 91: ([60, 76], 2), 92: ([48, 62, 76], 2),
    93: ([48, 62, 76], 2), 94: ([48, 62, 76], 2), 95: ([48, 62, 76], 2), 96: ([48, 62, 76], 2), 97: ([48, 62, 76], 2), 98: ([60], 2),
    99: ([48, 62, 76], 2), 100: ([48, 62, 76], 2), 101: ([60], 2), 102: ([60], 2), 103: ([48, 62, 76], 2), 118: ([48], 2),
    122: ([60], 2), 126: ([60], 1),
}
# The same samples as another program: (source, changes, a second layer in cents).
ALIKE = {
    1: (0, {}, None), 3: (0, dict(ATTENUATION=60), 11), 44: (48, dict(LVOLUME=60, LRATE=735, ATTENUATION=190), None),
    49: (48, dict(VATTACK=-900, VRELEASE=600), None), 110: (40, dict(ATTENUATION=110), None),
}
# More of them on the DS. The attenuation is what the levels measured differ by.
ALIKE_DS = {
    4: (5, {}, None), 35: (33, {}, None), 37: (36, {}, None), 41: (40, {}, None), 43: (42, dict(ATTENUATION=100), None), 58: (57, {}, None),
    67: (66, {}, None), 64: (65, {}, None), 69: (68, dict(ATTENUATION=100), None), 23: (21, {}, None), 85: (53, dict(ATTENUATION=-200), None),
    126: (122, dict(VATTACK=-620, VHOLD=-12000, VDECAY=8000, ATTENUATION=-220), None), 127: (117, dict(ATTENUATION=-330), None), 107: (104, {}, None), 74: (75, {}, None),
    77: (75, {}, None), 17: (16, dict(ATTENUATION=-300), None),
}
# Drums: attack and loop. Everything else has what KEYS says.
DRUM = {
    35: (0.30, 0), 36: (0.30, 0), 38: (0.30, 0), 40: (0.30, 0), 37: (0.10, 0), 39: (0.20, 0), 41: (0.45, 0), 43: (0.45, 0), 45: (0.42, 0),
    47: (0.40, 0), 48: (0.38, 0), 50: (0.36, 0), 42: (0.10, 0), 44: (0.12, 0), 46: (0.22, 0.22), 49: (0.45, 0.45), 57: (0.40, 0.45),
    51: (0.35, 0.30), 59: (0.30, 0.30), 52: (0.35, 0.40), 53: (0.35, 0.15), 55: (0.35, 0.30), 54: (0.25, 0), 56: (0.25, 0), 58: (0.50, 0),
    69: (0.12, 0), 70: (0.10, 0), 71: (0.25, 0), 72: (0.40, 0), 73: (0.15, 0), 74: (0.35, 0), 75: (0.08, 0), 76: (0.10, 0), 77: (0.12, 0),
    80: (0.12, 0), 81: (0.35, 0.10), 34: (0.10, 0), 82: (0.12, 0), 83: (0.30, 0), 84: (0.35, 0.20), 85: (0.10, 0), 86: (0.30, 0), 87: (0.40, 0),
}
KITS = (0, 8, 16, 24, 25, 32, 40, 48)
KITS_DS = (0, 25, 48)               # The others are the first one at their own level
# Toms that share one sample: (key, taken from).
SAME_DRUM = {43: 41, 47: 45, 50: 48}
BRIGHT = {42, 44, 46, 49, 51, 52, 53, 55, 57, 59, 54, 69, 70, 80, 81, 82, 83, 84}
# How much of the shortening a program takes when the bank has to get smaller: 1 is normal.
SPARED = {0: 0.35, 24: 0.5, 25: 0.4, 26: 0.6, 27: 0.6, 28: 0.7, 29: 0.6, 30: 0.6, 32: 0.6, 33: 0.4, 34: 0.7, 35: 0.7, 48: 0.4, 4: 0.7, 5: 0.7,
          40: 0.7, 42: 0.7, 56: 0.6, 61: 0.6, 65: 0.7, 73: 0.7, 11: 0.7, 12: 0.7, 46: 0.7, 47: 0.7, 52: 0.7}
# Their length is what they are. How much treble they get.
EFFECTS = {115: 1.2, 117: 0.7, 119: 0.55, 120: 0.8, 121: 0.8, 122: 0.55, 123: 0.7, 124: 1, 125: 0.55, 126: 0.6, 127: 0.6}


class Target:
    """What one of the consoles gets."""
    def __init__(self, name, size, scale, cap, floor, ds):
        self.name, self.size, self.scale, self.cap, self.floor, self.ds = name, size, scale, cap, floor, ds


TARGETS = (Target("bank_dsi.bin", 1000 * 1024, 0.7, 22050, 32, False), Target("bank_ds.bin", 360 * 1024, 0.15, 16000, 26, True))


# --- The SoundFont ----------------------------------------------------------------------

class Font:
    def __init__(self, path):
        raw = self.raw = np.memmap(path, "u1", "r")
        self.chunk, self.found, at = {}, {}, 12
        while at + 8 < len(raw):
            tag, size = bytes(raw[at:at + 4]), int.from_bytes(raw[at + 4:at + 8], "little")
            if tag == b"LIST":
                p, end = at + 12, at + 8 + size
                while p + 8 <= end:
                    n = int.from_bytes(raw[p + 4:p + 8], "little")
                    self.chunk[bytes(raw[p:p + 4]).decode("latin1")] = (p + 8, n)
                    p += 8 + n + (n & 1)
            at += 8 + size + (size & 1)

        def table(name, *fields):
            a, n = self.chunk[name]
            return np.frombuffer(bytes(raw[a:a + n]), np.dtype(list(fields)))
        text, word = ("name", "S20"), "<u2"
        self.phdr = table("phdr", text, ("program", word), ("bank", word), ("bag", word), ("x", "<u4", 3))
        self.inst = table("inst", text, ("bag", word))
        self.bags = [table(n, ("gen", word), ("mod", word)) for n in ("ibag", "pbag")]
        self.gens = [table(n, ("id", word), ("value", "<i2")) for n in ("igen", "pgen")]
        self.mods = [table(n, ("source", word), ("to", word), ("amount", "<i2"), ("by", word), ("transform", word)) for n in ("imod", "pmod")]
        self.shdr = table("shdr", text, ("start", "<u4"), ("end", "<u4"), ("loop", "<u4"), ("loop_end", "<u4"), ("rate", "<u4"),
                          ("root", "u1"), ("fine", "i1"), ("link", word), ("type", word))
        a, n = self.chunk["smpl"]
        self.pcm = np.memmap(path, "<i2", "r", a, (n // 2,))

    def zones(self, preset, index):
        heads, target = (self.phdr, 41) if preset else (self.inst, 53)
        bags, gens, mods = self.bags[preset], self.gens[preset], self.mods[preset]
        common, links, out = {}, {}, []
        first, last = int(heads["bag"][index]), int(heads["bag"][index + 1])
        for z in range(first, last):
            g = {int(k): int(v) for k, v in gens[bags["gen"][z]:bags["gen"][z + 1]]}
            m = {(int(x[0]), int(x[1]), int(x[3]), int(x[4])): int(x[2]) for x in mods[bags["mod"][z]:bags["mod"][z + 1]]}
            if target in g:
                out.append((common | g, links | m))
            elif z == first:
                common, links = g, m
        return out

    def regions(self, bank, program, key, velocity):
        """Everything that sounds for a note: generators and modulators added up."""
        out = []
        found = [i for i in range(len(self.phdr) - 1) if self.phdr["bank"][i] == bank and self.phdr["program"][i] == program]

        def inside(g):
            return all(g.get(k, 0x7f00) & 255 <= v <= (g.get(k, 0x7f00) >> 8 & 255) for k, v in ((43, key), (44, velocity)))
        for pg, pm in self.zones(True, found[0]) if found else ():
            if not inside(pg):
                continue
            for ig, im in self.zones(False, pg[41]):
                if not inside(ig):
                    continue
                mods = {(0x502, 48, 0, 0): 960, (0x102, 8, 0, 0): 0} | im       # The filter link is off in FluidSynth
                for k, v in pm.items():
                    mods[k] = mods.get(k, 0) + v
                out.append(self.folded(ig, pg, mods, key, velocity))
        return out

    def folded(self, ig, pg, mods, key, velocity):
        """Parameters of the players, with the modulators worked out for this note."""
        p = dict(DEFAULT)
        extra = {}
        for (source, to, by, transform), amount in mods.items():
            if source == 0x502 and to == 48:
                p["VELOCITY"] = amount
            elif source & 0x7f in (2, 3) and not source & 0x80:
                v = amount * modulator(source, key, velocity) * modulator(by, key, velocity)
                extra[to] = extra.get(to, 0) + (abs(v) if transform == 2 else v)
        for g, name in GENERATOR.items():
            p[name] = ig.get(g, p[name]) + pg.get(g, 0) + round(extra.get(g, 0) * (2.5 if g == 48 else 1))
        s = self.shdr[ig[53]]
        p["ROOT"] = ig.get(58, int(s["root"]))
        p["TUNE"] = (ig.get(51, 0) + pg.get(51, 0)) * 100 + ig.get(52, 0) + pg.get(52, 0) + int(s["fine"]) + round(extra.get(52, 0))
        for name, low, high in (("CUTOFF", 1500, 13500), ("Q", 0, 960), ("ATTENUATION", -1440, 1440), ("VSUSTAIN", 0, 1440), ("MSUSTAIN", 0, 1000),
                                ("PAN", -500, 500), ("REVERB", 0, 1000), ("CHORUS", 0, 1000)):
            p[name] = min(max(p[name], low), high)
        for name in PARAMS:
            if DEFAULT[name] == -12000:
                p[name] = min(max(p[name], -12000), 8000)
        return dict(p=p, sample=ig[53], loop=bool(ig.get(54, 0) & 1), start=ig.get(0, 0) + ig.get(4, 0) * 32768, exclusive=ig.get(57, 0))

    def sample(self, i, seconds):
        """A sample as float, its loop played out to the given length. Also its loop start."""
        s = self.shdr[i]
        x = self.pcm[int(s["start"]):int(s["end"])].astype("f8") / 32768
        a, b = int(s["loop"]) - int(s["start"]), int(s["loop_end"]) - int(s["start"])
        return x, a, b, int(s["rate"])


def modulator(source, key, velocity):
    if not source:
        return 1.0
    x = {2: velocity, 3: key}.get(source & 127, 0) if not source & 0x80 else 0
    if source & 0x100:
        x = 127 - x
    kind, two_sided = source >> 10, bool(source & 0x200)
    concave = lambda v: 1.0 if v >= 127 else min(1.0, -400 / 960 * np.log10((127 - v) / 127))
    if kind == 0:
        return x / 64 - 1 if two_sided else x / 128
    if kind == 3:
        return 1.0 if x >= 64 else -1.0 if two_sided else 0.0
    curve = concave if kind == 1 else lambda v: 1 - concave(127 - v)
    if not two_sided:
        return curve(x)
    return float(np.copysign(curve(min(127, abs(x - 64) * 2)), x - 64))


# --- Rendering ------------------------------------------------------------------------------

def quiet_copy(font, path):
    """The SoundFont without LFOs. They are played by the players, not recorded."""
    if path.exists():
        return
    data = np.array(font.raw)
    for name in ("igen", "pgen"):
        a, n = font.chunk[name]
        g = data[a:a + n].reshape(-1, 4)
        ids = g[:, 0].astype(int) | g[:, 1].astype(int) << 8
        g[np.isin(ids, (5, 6, 10, 13)), 2:] = 0
    data.tofile(path.with_suffix(".part"))
    path.with_suffix(".part").replace(path)


def varint(n):
    out = [n & 127]
    while n > 127:
        n >>= 7
        out.append(n & 127 | 128)
    return bytes(reversed(out))


GAIN = 0.6
FILTER = 10 ** (1.505 / 20)         # What FluidSynth's filter adds when it is open


def render(job):
    """Plays notes with FluidSynth. Returns [(left, right)] for each (key, velocity, seconds held)."""
    tool, font, work, bank, program, notes = job
    name = work / f"note-{os.getpid()}-{bank}-{program}"
    channel, now, last, body, starts = 9 if bank == 128 else 0, 100, 0, b"", []
    head = bytes([0, 0xb0 | channel, 7, 127, 0, 0xb0 | channel, 91, 0, 0, 0xb0 | channel, 93, 0, 0, 0xc0 | channel, program])
    for key, velocity, held in notes:
        starts.append(now)
        body += varint(now - last) + bytes([0x90 | channel, key, velocity])
        body += varint(round(held * 1000)) + bytes([0x80 | channel, key, 0])
        last = now + round(held * 1000)
        body += varint(60) + bytes([0xb0 | channel, 120, 0])        # All sound off
        last += 60
        now = last + 140
    track = head + body + b"\x83\x00\xff\x2f\x00"
    name.with_suffix(".mid").write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 500) + b"MTrk" + struct.pack(">I", len(track)) + track)
    subprocess.run([tool, "-ni", "-q", "-g", str(GAIN), "-r", str(RATE), "-R", "0", "-C", "0", "-o", "synth.dynamic-sample-loading=1", "-O", "s16",
                    "-T", "raw", "-F", name.with_suffix(".raw"), font, name.with_suffix(".mid")], check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    pcm = np.fromfile(name.with_suffix(".raw"), "<i2").reshape(-1, 2) / 32768 / GAIN / FILTER
    name.with_suffix(".mid").unlink()
    out = [pcm[round(a * RATE / 1000) - 220:round((a + n[2] * 1000) * RATE / 1000)].astype("f4") for a, n in zip(starts, notes)]
    name.with_suffix(".raw").unlink()
    return out


# --- Shaping ----------------------------------------------------------------------------------

def db(x):
    return 20 * np.log10(np.maximum(x, 1e-9))


def level(x, rate, window):
    """RMS over a window, one value per sample."""
    n = max(4, int(rate * window)) | 1
    k = np.hanning(n + 2)[1:-1]
    size = 1 << (len(x) + n).bit_length()
    y = np.fft.irfft(np.fft.rfft(x * x, size) * np.fft.rfft(k / k.sum(), size), size)[n // 2:n // 2 + len(x)]
    w = np.fft.irfft(np.fft.rfft(np.ones(len(x)), size) * np.fft.rfft(k / k.sum(), size), size)[n // 2:n // 2 + len(x)]
    return np.sqrt(np.maximum(y, 0) / np.maximum(w, 1e-3))


def resample(x, rate, to):
    n = len(x)
    m = max(8, round(n * to / rate))
    pad = 1 << (n + 2000).bit_length()
    scale = m / n
    # The padded length must map to a whole number as well.
    pad = int(np.ceil(pad / n)) * n
    out = round(pad * scale)
    s = np.fft.rfft(x, pad)
    size = out // 2 + 1
    s = s[:size] if size <= len(s) else np.pad(s, (0, size - len(s)))
    if size <= pad // 2:
        edge = int(size * 0.96)
        s[edge:] *= np.cos(np.linspace(0, np.pi / 2, size - edge)) ** 2
    return np.fft.irfft(s, out)[:m] * out / pad, rate * out / pad


def needed_rate(x, rate, floor, cap):
    """The lowest rate that keeps everything within floor dB of the weighted energy."""
    n = min(len(x), int(rate * 0.8))
    s = np.abs(np.fft.rfft(x[:n] * np.hanning(n * 2)[n:])) ** 2
    f = np.arange(len(s)) * rate / n
    # What the ear hears less of counts less.
    weight = (f / 1000) ** 2 / (1 + (f / 1000) ** 2) * 1 / (1 + (f / 9000) ** 4)
    e = np.cumsum((s * weight)[::-1])[::-1]
    top = f[min(len(f) - 1, int(np.argmax(e < e[0] * 10 ** (-floor / 10))))]
    return float(np.clip(top * 2.25, 5000, min(cap, rate)))


def find_loop(x, first, length, period):
    """Start and length of the best loop near the wanted ones."""
    best = (1e9, first, length)
    w = int(max(min(length // 2, first // 2, 900), 24))
    low, high = int(length * 0.75), int(length * 1.3)
    if period and length < 6 * period:
        low, high = int(length - 0.6 * period), int(length + 0.6 * period)
    for start in np.linspace(first * 0.88, first * 1.12, 25).astype(int):
        if start - w < 0 or start + low + w >= len(x):
            continue
        a = x[start - w:start + w]
        top = min(high, len(x) - start - w - 1)
        if top <= low:
            continue
        part = x[start - w + low:start + w + top]
        size = 1 << len(part).bit_length()
        cross = np.fft.irfft(np.fft.rfft(part, size) * np.conj(np.fft.rfft(a, size)), size)[:top - low + 1]
        c = np.concatenate([[0], np.cumsum(part ** 2)])
        energy = c[2 * w:2 * w + top - low + 1] - c[:top - low + 1]
        error = (np.dot(a, a) + energy - 2 * cross) / (np.dot(a, a) + energy + 1e-12)
        k = int(np.argmin(error))
        if error[k] < best[0]:
            best = (float(error[k]), int(start), low + k)
    return best


def shape(x, rate, attack, loop, pitch, target, decay=None, treble=1.0):
    """Cuts a note down. Returns samples (float), rate, loop length, seconds before the loop,
    and the level of the original after that in dB, 100 values a second."""
    peak = np.abs(x).max()
    start = int(np.argmax(np.abs(x) > peak * 0.003))
    x = x[max(0, start - int(rate * 0.001)):]
    to = needed_rate(x, rate, target.floor, target.cap * treble)
    x, rate = resample(x, rate, to)
    loud = level(x, rate, max(0.02, 2.5 / pitch if pitch else 0.02))
    if not loop or len(x) < rate * (attack + loop * 1.6):
        # To the end, or as long as it is given, with a fade.
        quiet = np.flatnonzero(loud > loud.max() * 10 ** (-52 / 20))
        n = min(len(x), int(quiet[-1]) + int(rate * 0.01), int(rate * attack * 2.2))
        x = x[:n].copy()
        fade = min(n, int(rate * attack * 1.1)) if n >= int(rate * attack * 2.2) - 1 else min(n, int(rate * 0.01))
        x[n - fade:] *= np.linspace(1, 0, fade) ** 2
        return x, rate, 0, 0, None
    first, length = int(attack * rate), int(loop * rate)
    if not decay:
        first = min(max(first, int(np.argmax(loud > loud.max() * 0.7))), 3 * first)
    # Level what follows, a sustained sound to its mean.
    flat = x / np.maximum(loud, loud.max() * 1e-4)
    period = rate / pitch if pitch else 0
    error, start, length = find_loop(flat, first, length, period)
    ramp = min(start, int(rate * 0.08))
    end = start + length
    hold = loud[start]
    follow = loud[start:max(start + 1, len(loud) - int(rate * 0.1))].copy()
    if not decay:
        hold = np.sqrt((x[start:start + int(rate * 3)] ** 2).mean())
    gain = np.ones(end)
    gain[start:] = hold / np.maximum(loud[start:end], 1e-9)
    gain[start - ramp:start] = (hold / max(loud[start], 1e-9)) ** np.linspace(0, 1, ramp)
    y = x[:end] * gain
    fade = min(length // 2, int(rate * 0.12), start)
    w = np.linspace(0, 1, fade, endpoint=False)
    a, b = y[end - fade:end].copy(), x[start - fade:start] * (hold / np.maximum(loud[start - fade:start], 1e-9))
    match = float(np.clip(np.dot(a, b) / np.sqrt(np.dot(a, a) * np.dot(b, b) + 1e-12), 0, 1))
    y[end - fade:end] = (a * (1 - w) + b * w) / np.sqrt((1 - w) ** 2 + w ** 2 + 2 * w * (1 - w) * match)
    step = max(1, int(rate / 100))
    return y, rate, length, start / rate, db(follow[::step][:1200] / hold)


def two_slopes(curve):
    """Fits a level in dB by two lines: slope, break in seconds, slope. dB per second, positive."""
    n = len(curve)
    floor = np.flatnonzero(curve < -55)
    n = int(floor[0]) if len(floor) else n
    if n < 12:
        return 200.0, 0.0, 200.0
    y, t = -curve[:n], np.arange(n) / 100
    weight = np.exp(-y / 25)
    best = None
    for k in range(4, n - 4, max(1, n // 40)):
        a = np.stack([np.minimum(t, t[k]), np.maximum(t - t[k], 0)], 1)
        s, *_ = np.linalg.lstsq(a * weight[:, None], y * weight, rcond=None)
        s = np.maximum(s, (1, 0.05))            # What the parameters can say
        e = float((((a @ s) - y) ** 2 * weight).sum())
        if best is None or e < best[0]:
            best = (e, float(s[0]), float(t[k]), float(s[1]))
    return best[1:]


def falling(curve, hold, key, more=0.0):
    """The envelope of a sound that dies away. Higher keys are faster, except for drums."""
    one, turn, two = two_slopes(curve)
    one, two = one + more, two + more
    p = dict(VHOLD=timecents(hold), VDECAY=timecents(100 / one), VSUSTAIN=min(1000, round(one * turn * 10)),
             VSLOPE=timecents(100 / two) if two > 0.5 else 32767)
    if key is not None:
        for name in ("VHOLD", "VDECAY", "VSLOPE"):
            p[name] = min(p[name] + (key - 60) * 100, 32767)
        p["VKEYHOLD"] = p["VKEYDECAY"] = 100
    return p


def timecents(seconds):
    return int(np.clip(round(1200 * np.log2(max(seconds, 1e-4))), -12000, 8000))


# --- ADPCM ----------------------------------------------------------------------------------------

ENCODER = r"""
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
enum { N = 32, PAIRS = 8, KEEP = 12 };
static int clip(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
/* Weights that predict a block best, by the normal equations. */
static void solve(double r00, double r01, double r11, double b0, double b1, double *w)
{
    double d = r00 * r11 - r01 * r01;
    if (d < 1e-6 * (r00 * r11 + 1)) { w[0] = r00 > 0 ? b0 / r00 : 0; w[1] = 0; return; }
    w[0] = (b0 * r11 - b1 * r01) / d;
    w[1] = (b1 * r00 - b0 * r01) / d;
}
static void sums(const int16_t *x, int at, int n, double *s)
{
    for (int i = at; i < at + N && i < n; i++)
    {
        double a = i > 0 ? x[i-1] : 0, b = i > 1 ? x[i-2] : 0, c = x[i];
        s[0] += a * a; s[1] += a * b; s[2] += b * b; s[3] += c * a; s[4] += c * b; s[5] += c * c;
    }
}
static double left(const double *s, const double *w)
{
    return s[5] - 2 * (w[0] * s[3] + w[1] * s[4]) + w[0] * w[0] * s[0] + 2 * w[0] * w[1] * s[1] + w[1] * w[1] * s[2];
}
typedef struct { int one, two; double cost; int from; uint8_t code; } node_t;
/* x: n samples. out: 32 + 17 * ceil(n / 32) bytes. Returns the squared error. */
double encode(const int16_t *x, int n, uint8_t *out)
{
    int blocks = (n + N - 1) / N;
    double (*s)[6] = calloc(blocks, sizeof(*s)), w[PAIRS][2];
    for (int b = 0; b < blocks; b++) sums(x, b * N, n, s[b]);
    /* Clusters of blocks, each error weighted by what is left of its energy. */
    for (int k = 0; k < PAIRS; k++) { double r = 0.99 * cos(k * 0.38); w[k][0] = 2 * r * 0.95; w[k][1] = -0.9; }
    w[0][0] = 0; w[0][1] = 0;
    for (int round = 0; round < 40; round++)
    {
        double t[PAIRS][6] = {{0}};
        for (int b = 0; b < blocks; b++)
        {
            int best = 0;
            double e = 1e300;
            for (int k = 0; k < PAIRS; k++) { double v = left(s[b], w[k]); if (v < e) { e = v; best = k; } }
            double g = 1 / (e + 32.0 * 4);
            for (int i = 0; i < 6; i++) t[best][i] += s[b][i] * g;
        }
        for (int k = 0; k < PAIRS; k++) if (t[k][0] > 0) solve(t[k][0], t[k][1], t[k][2], t[k][3], t[k][4], w[k]);
    }
    int q[PAIRS][2];
    for (int k = 0; k < PAIRS; k++)
        for (int i = 0; i < 2; i++)
        {
            double v = w[k][i] * 2048;
            v = v > 8000 ? 8000 : v < -8000 ? -8000 : v;
            q[k][i] = (int)floor(v + 0.5);
            out[4*k + 2*i] = q[k][i] & 255;
            out[4*k + 2*i + 1] = q[k][i] >> 8 & 255;
        }
    out += 32;
    /* A search over the codes that keeps the best few pasts. */
    int one = 0, two = 0;
    double total = 0;
    static node_t node[N + 1][KEEP];
    for (int b = 0; b < blocks; b++, out += 17)
    {
        double best = 1e300;
        int last1 = 0, last2 = 0;
        uint8_t kept[17] = {0};
        int count = n - b * N < N ? n - b * N : N;
        for (int k = 0; k < PAIRS; k++)
            for (int shift = 0; shift < 13; shift++)
            {
                int have = 1;
                node[0][0] = (node_t){ one, two, 0, 0, 0 };
                for (int i = 0; i < count; i++)
                {
                    int next = 0;
                    for (int h = 0; h < have; h++)
                    {
                        node_t *p = &node[i][h];
                        int base = (p->one * q[k][0] + p->two * q[k][1] + 1024) >> 11, want = x[b * N + i] - base;
                        int c = (want + (shift ? 1 << (shift - 1) : 0)) >> shift;
                        for (int d = c - 1; d <= c + 1; d++)
                        {
                            int code = d < -8 ? -8 : d > 7 ? 7 : d;
                            if (code != d && d != c) continue;
                            int v = clip(base + code * (1 << shift));
                            double e = p->cost + (double)(v - x[b * N + i]) * (v - x[b * N + i]);
                            if (e >= best) continue;
                            int at = next < KEEP ? next++ : KEEP;
                            if (at == KEEP) { if (e >= node[i+1][KEEP-1].cost) continue; at = KEEP - 1; }
                            while (at && node[i+1][at-1].cost > e) { node[i+1][at] = node[i+1][at-1]; at--; }
                            node[i+1][at] = (node_t){ v, p->one, e, h, code & 15 };
                        }
                    }
                    have = next;
                    if (!have) break;
                }
                if (!have || node[count][0].cost >= best) continue;
                best = node[count][0].cost;
                last1 = node[count][0].one;
                last2 = node[count][0].two;
                memset(kept, 0, 17);
                kept[0] = k << 4 | shift;
                for (int i = count, h = 0; i; h = node[i][h].from, i--) kept[1 + (i - 1) / 2] |= node[i][h].code << ((i - 1) & 1 ? 4 : 0);
            }
        memcpy(out, kept, 17);
        one = last1;
        two = last2;
        total += best;
    }
    free(s);
    return total;
}
"""
encoder = None


def encode(x, work):
    """float to ADPCM. Returns bytes and the signal to noise ratio."""
    global encoder
    if encoder is None:
        path = work / f"encoder-{os.getpid()}.so"
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-x", "c", "-", "-o", path, "-lm"], input=ENCODER.encode(), check=True)
        encoder = ctypes.CDLL(str(path))
        encoder.encode.restype = ctypes.c_double
        path.unlink()
    pcm = np.clip(np.round(x * 32767), -32768, 32767).astype("i2")
    out = np.zeros(32 + 17 * ((len(pcm) + 31) // 32), "u1")
    error = encoder.encode(pcm.ctypes.data_as(ctypes.c_void_p), len(pcm), out.ctypes.data_as(ctypes.c_void_p))
    return out.tobytes(), float(10 * np.log10((pcm.astype("f8") ** 2).sum() / (error + 1)))


# --- Programs ------------------------------------------------------------------------------------------

def pitch_of(key):
    return 440 * 2 ** ((key - 69) / 12)


def velocity_curve(amount, velocity):
    """dB of the velocity modulator."""
    return amount / 10 * min(1, 400 / 960 * np.log10(127 / velocity))


def spans(font, program, keys):
    """Key ranges. They meet where the samples of the SoundFont do, or else halfway."""
    keys = sorted(keys)
    edges = [0]
    for a, b in zip(keys, keys[1:]):
        middle = (a + b) / 2 + 1
        heard = [loudest(font, program, k)["sample"] for k in range(a, b + 1)]
        changes = [a + i + 1 for i, (p, q) in enumerate(zip(heard, heard[1:])) if p != q]
        edges.append(min(changes, key=lambda k: abs(k - middle)) if changes else int(middle))
    edges.append(128)
    return {k: (edges[i], edges[i + 1] - 1) for i, k in enumerate(keys)}


def loudest(font, program, key):
    if (program, key) not in font.found:
        font.found[program, key] = min(font.regions(0, program, key, NOMINAL), key=lambda r: r["p"]["ATTENUATION"])
    return font.found[program, key]


def at_root(font, program, key):
    """The key a sample was made for, if it is not far."""
    root = loudest(font, program, key)["p"]["ROOT"]
    near = abs(root - key) <= 4 and loudest(font, program, root)["sample"] == loudest(font, program, key)["sample"]
    return root if near else key


def choose(keys, target):
    return [abs(k) for k in keys if k > 0 or not target.ds]


def played(job):
    """A note of a rendered program: (sample, region values)."""
    note, soft, region, key, attack, loop, target, drum, spared, treble, work = job
    both = note.astype("f8")
    power = (both ** 2).sum(0) + 1e-12
    left, right = both[:, 0], both[:, 1]
    mono = (left + right) / np.sqrt(2)
    mono *= np.sqrt(power.sum() / ((mono ** 2).sum() + 1e-12))
    pitch = 0 if drum else pitch_of(key)
    loud = level(mono, RATE, 0.03)
    mean = lambda a, b: np.sqrt((mono[int(a * RATE):int(b * RATE)] ** 2).mean() + 1e-12)
    decay = drum or mean(2.5, 4.3) < mean(0.5, 1.3) * 0.75
    scale = target.scale ** spared
    y, rate, length, hold, curve = shape(mono, RATE, max(attack * scale, min(attack, 0.06)), loop * scale ** 0.5, pitch, target, decay, treble)
    top = np.abs(y).max()
    q = region["p"]
    p = dict(VELOCITY=q["VELOCITY"], VRELEASE=q["VRELEASE"], ROOT=key, SCALE=q["SCALE"])
    # The sample at full scale, turned down to what was heard.
    p["ATTENUATION"] = -(db(top) + velocity_curve(q["VELOCITY"], NOMINAL)) * 25
    for name in "LDELAY LRATE LPITCH LVOLUME BDELAY BRATE BPITCH REVERB CHORUS".split():
        p[name] = q[name]
    if not p["LPITCH"] and not p["LVOLUME"]:
        p["LDELAY"], p["LRATE"] = -12000, 0
    if not p["BPITCH"]:
        p["BDELAY"], p["BRATE"] = -12000, 0
    if drum:
        p["SCALE"] = 100
        p["PAN"] = round((np.degrees(np.arctan2(np.sqrt(power[1]), np.sqrt(power[0]))) / 90 - 0.5) * 1000)
        if abs(p["PAN"]) < 25:
            p["PAN"] = 0
    if length and decay and curve is not None:
        p |= falling(curve, hold, None if drum else key)
    # Soft notes are darker: what a low-pass has to do at velocity 50.
    if soft is not None:
        a, b = [np.abs(np.fft.rfft((n[:, 0] + n[:, 1])[:RATE // 2].astype("f8"), RATE)) ** 2 for n in (note, soft)]
        edges = np.minimum(100 * 2 ** (np.arange(0, 30) / 4), 20000).astype(int)
        bands = np.array([[s[i:j].sum() + 1e-9 for i, j in zip(edges, edges[1:]) if j > i] for s in (a, b)])
        centre = np.array([(i + j) / 2 for i, j in zip(edges, edges[1:]) if j > i])
        use = bands[0] > bands[0].max() * 1e-4
        change = 10 * np.log10(bands[1] / bands[0])
        change -= change[use][:max(3, use.sum() // 3)].max()
        corners = 200 * 2 ** (np.arange(0, 53) / 8)
        errors = [np.sum(np.abs(-10 * np.log10(1 + (centre[use] / c) ** 4) - np.maximum(change[use], -30))) for c in corners]
        corner = corners[int(np.argmin(errors))]
        if corner < 7000 and min(errors) < errors[-1] * 0.7:
            p["soft"] = round(1200 * np.log2(corner / 8.1758))
    data, noise = encode(y / top * 0.98, work)
    p["ATTENUATION"] += db(0.98) * 25
    p["ATTENUATION"] = round(p["ATTENUATION"])
    return dict(data=data, count=len(y), loop=length, rate=round(rate), noise=noise), p, region["exclusive"]


def kept(job):
    """A sample of the SoundFont itself, for programs that keep their regions."""
    x, a, b, rate, root, target, work, name = job
    loop = b - a
    if len(x) <= 3200 or b <= 3200:
        x = x[:b]
        to = min(rate, target.cap)
        if rate > 30000:
            # Whole samples in the loop.
            size = max(1, round(loop * min(to, 24000) / rate))
            n = round(b * size / loop)
            y = np.concatenate([x[:a], np.tile(x[a:b], 1 + 4000 // loop)])
            y, _ = resample(y, rate, rate * size / loop)
            x, rate, loop = y[:n], rate * size / loop, size
            curve, hold = None, 0
        else:
            curve, hold = None, 0
        y = np.concatenate([x])
    else:
        long = np.concatenate([x[:a], np.tile(x[a:b], 1 + int(rate * 4) // loop)])[:rate * 6]
        still = name.startswith(("pulse", "square", "saw-", "sawb"))
        attack, length = (0.02, 0.08) if still else (0.10, 0.60) if "saw" in name else (0.22, 0.30)
        scale, treble, pitch = 1 if still else target.scale, 1, pitch_of(root)
        if name.startswith(("Sea", "Applause")):
            attack, length, scale, treble, pitch = 0.1, 0.8, scale ** 0.4, 0.9, 0
        y, rate, loop, hold, curve = shape(long, rate, attack * scale, length * scale ** 0.5, pitch, target, treble=treble)
        curve = curve if pitch else None
    top = np.abs(y).max()
    data, noise = encode(y / top * 0.98, work)
    return dict(data=data, count=len(y), loop=loop, rate=round(rate), noise=noise, fine=1200 * np.log2(rate / round(rate))), top / 0.98, curve, hold


def small(p):
    """Only what differs from the defaults of the loader."""
    out = {}
    for name, value in p.items():
        value = int(np.clip(round(value), -32768, 32767))
        if name in NUMBER and value != (0 if name == "VELCUTOFF" else DEFAULT[name]):
            out[name] = value
    return out


def build(font, target, tool, work, pool, heard):
    samples, presets = [], {}
    copy = work / "quiet.sf2"
    quiet_copy(font, copy)

    def add(sample):
        samples.append(sample)
        return len(samples) - 1

    # Rendered programs.
    drum_kits, alike = (KITS_DS, ALIKE | ALIKE_DS) if target.ds else (KITS, ALIKE)
    jobs, plan = [], []
    for program, (keys, attack, loop) in PLAYED.items():
        if program in alike:
            continue
        keys = sorted({at_root(font, program, k) for k in choose(keys, target)})
        held = max(4.5, attack + 3) if loop else attack * 2.5 + 0.3
        jobs.append((tool, copy, work, 0, program, [(k, v, held if v == NOMINAL else 0.6) for k in keys for v in (NOMINAL, 50)]))
        plan.append((program, keys, attack, loop))
    # Drums: each sample of the SoundFont is taken once, from the first key that has it.
    kits, sources = {}, {}
    for kit in drum_kits:
        for key in range(27, 88):
            found = font.regions(128, kit, key, NOMINAL)
            if found:
                kits[kit, key] = found[0]
                if kit or key not in SAME_DRUM:
                    sources.setdefault(found[0]["sample"], (kit, key))
        for key, source in SAME_DRUM.items() if kit == 0 else ():
            sources[kits[0, key]["sample"]] = (0, source)
    drum_plan = []
    for kit in drum_kits:
        mine = sorted({key for k, key in sources.values() if k == kit})
        jobs.append((tool, copy, work, 128, kit, [(k, NOMINAL, 5.0 if DRUM.get(k, (0.3, 0))[1] else 1.6) for k in mine]))
        drum_plan.append((kit, mine))
    if not heard:
        heard.extend(pool.map(render, jobs))
    notes = heard
    todo, where = [], []
    for (program, keys, attack, loop), pcm in zip(plan, notes):
        for i, key in enumerate(keys):
            todo.append((pcm[2 * i], pcm[2 * i + 1], loudest(font, program, key), key, attack, loop, target, False, (0.3 if target.ds else 0) if program in EFFECTS else SPARED.get(program, 1),
                         EFFECTS.get(program, 1), work))
            where.append((0, program, key, keys))
    for (kit, mine), pcm in zip(drum_plan, notes[len(plan):]):
        for key, note in zip(mine, pcm):
            attack, loop = DRUM.get(key, (0.25, 0))
            todo.append((note, None, kits[kit, key], key, attack, loop, target, True, 0.5 if kit == 0 and 35 <= key <= 59 else 1,
                         1.4 if key in BRIGHT and kit != 48 else 1, work))
            where.append((128, kit, key, None))
    drums = {}
    for (bank, program, key, keys), (sample, p, exclusive) in zip(where, pool.map(played, todo, chunksize=2)):
        index = add(sample | dict(what=f"{bank}:{program}:{key}"))
        if bank == 128:
            drums[program, key] = (index, p, exclusive)
            continue
        low, high = spans(font, program, keys)[key]
        mode = 1 if sample["loop"] else 0
        soft = p.pop("soft", None)
        out = presets.setdefault((0, program), [])
        if soft:
            # From velocity 80 down the filter closes, to the measured corner at 50.
            top = 13500
            fall = (top - soft) / 30 * 128
            out.append((low, high, 80, 127, mode, exclusive, index, p))
            out.append((low, high, 0, 79, mode, exclusive, index, p | dict(CUTOFF=round(top + fall * 48 / 128), VELCUTOFF=-round(fall))))
        else:
            out.append((low, high, 0, 127, mode, exclusive, index, p))
    for (kit, key), r in kits.items():
        first = sources[r["sample"]]
        index, p, _ = drums[first]
        source, p = kits[first], dict(p)
        tune = lambda q, k: q["TUNE"] + (k - q["ROOT"]) * q["SCALE"]
        a, b = source["p"], r["p"]
        p["ROOT"] = key
        p["TUNE"] = 0 if r["sample"] != source["sample"] else tune(b, key) - tune(a, first[1])
        if kit == 0 and key in SAME_DRUM:
            p["TUNE"] = 200
        else:
            p["ATTENUATION"] += b["ATTENUATION"] - a["ATTENUATION"]
            p["PAN"] = min(max(p.get("PAN", 0) + b["PAN"] - a["PAN"], -500), 500)
            if b["CUTOFF"] < a["CUTOFF"]:
                p |= {name: b[name] for name in "CUTOFF Q MDELAY MATTACK MHOLD MDECAY MSUSTAIN MRELEASE MCUTOFF".split()}
        presets.setdefault((128, kit), []).append((key, key, 0, 127, 1 if samples[index]["loop"] else 0, r["exclusive"], index, p))

    # Programs with their own waveforms.
    wanted = {}
    lists = {}
    for program, (keys, layers) in KEPT.items():
        keys = choose(keys, target)
        for key in keys:
            r = sorted(font.regions(0, program, key, NOMINAL), key=lambda r: r["p"]["ATTENUATION"])
            # Pairs that only differ in place count as one layer with two voices.
            r = r[:layers]
            lists[program, key] = r
            for one in r:
                wanted.setdefault(one["sample"], one["p"]["ROOT"])
    order = list(wanted)
    todo = []
    for s in order:
        x, a, b, rate = font.sample(s, 6)
        todo.append((x, a, b, rate, int(font.shdr["root"][s]), target, work, font.shdr["name"][s].decode("latin1")))
    made = {}
    for s, (sample, top, curve, hold) in zip(order, pool.map(kept, todo)):
        made[s] = add(sample | dict(what=font.shdr["name"][s].decode("latin1"))), top, curve, hold, sample["fine"]
    for (program, key), regions in lists.items():
        low, high = spans(font, program, choose(KEPT[program][0], target))[key]
        for r in regions:
            index, top, curve, hold, fine = made[r["sample"]]
            p = dict(r["p"])
            p["ATTENUATION"] -= db(top) * 25
            p["TUNE"] += fine
            p["VELCUTOFF"] = 0
            if program == 122:
                p["ATTENUATION"] -= 190         # What its treble was worth
            if r["start"] > 1000:
                p["START"] = 550
            if curve is not None and len(curve) > 150 and curve[150] < -4:
                # A struck sound: its own decay in the place of the envelope's.
                own = 100 / max(1e-3, 2 ** (p["VDECAY"] / 1200)) if p["VSUSTAIN"] > 100 else 0
                p |= falling(curve, hold, p["ROOT"], own)
            presets.setdefault((0, program), []).append((low, high, 0, 127, 1 if samples[index]["loop"] else 0, r["exclusive"], index, p))

    for kit in KITS:
        if kit not in drum_kits:
            first, own = [{k: r[0] for k in range(27, 88) if (r := font.regions(128, n, k, NOMINAL))} for n in (0, kit)]
            gains = [first[k]["p"]["ATTENUATION"] - r["p"]["ATTENUATION"] for k, r in own.items() if r["sample"] == first[k]["sample"]]
            presets[128, kit] = ((128, 0), float(np.median(gains)) / 12.5)

    for program, (source, change, detune) in alike.items():
        out = presets[0, program] = []
        for low, high, a, b, mode, exclusive, index, p in presets[0, source]:
            p = p | {k: (p.get(k, 0) + v if k == "ATTENUATION" else v) for k, v in change.items()}
            for cents in (-detune / 2, detune / 2) if detune else (0,):
                out.append((low, high, a, b, mode, exclusive, index, p | dict(TUNE=p.get("TUNE", 0) + cents)))
    return samples, presets


def write(path, samples, presets):
    order = sorted(presets)
    regions, table, body = b"", b"", b""
    base = 16 + 8 * len(order)
    place = {}
    for key in order:
        if isinstance(presets[key], tuple):
            continue
        place[key] = (len(presets[key]), base + len(regions), 0)
        for low, high, soft, loud, mode, exclusive, sample, p in presets[key]:
            values = small(p)
            regions += struct.pack("<BBBBBBHB", low, high, soft, loud, mode, exclusive, sample, len(values))
            regions += b"".join(struct.pack("<Bh", NUMBER[k], v) for k, v in values.items())
    for key in order:
        if key not in place:
            source, gain = presets[key]
            place[key] = (*place[source][:2], int(np.clip(round(gain), -128, 127)) & 255)
    index = b"".join(struct.pack("<BBHI", *key, count, at | gain << 24) for key in order for count, at, gain in [place[key]])
    regions += bytes(-(base + len(regions)) & 3)
    at = base + len(regions)
    data = at + 16 * len(samples)
    for s in samples:
        table += struct.pack("<IIII", data + len(body), s["count"], s["loop"], s["rate"])
        body += s["data"]
    path.write_bytes(b"DSB1" + struct.pack("<HHII", len(order), len(samples), 0, at) + index + regions + table + body)
    return len(regions) + len(index), len(body)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("font")
    parser.add_argument("work", type=Path)
    parser.add_argument("--fluidsynth", default="fluidsynth")
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--only")
    parser.add_argument("--list", action="store_true", help="print every sample")
    parser.add_argument("--rounds", type=int, default=8)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    font = Font(args.font)
    with ProcessPoolExecutor(args.jobs) as pool:
        for target in TARGETS:
            if args.only and args.only not in target.name:
                continue
            heard = []                  # The notes are the same in every round
            last = None
            for _ in range(args.rounds):
                samples, presets = build(font, target, args.fluidsynth, args.work, pool, heard)
                path = args.work / target.name
                head, body = write(path, samples, presets)
                size = path.stat().st_size
                print(f"{target.name}: scale {target.scale:.3f}, {len(presets)} presets, {sum(len(p) for p in presets.values() if isinstance(p, list))} regions ({head} bytes), "
                      f"{len(samples)} samples ({body} bytes), SNR {np.median([s['noise'] for s in samples]):.1f} dB median, {size} bytes of {target.size}",
                      flush=True)
                if target.size * 0.975 <= size <= target.size:
                    break
                # Straight on through the last two results.
                now = np.log([target.scale, size])
                bend = (now[1] - last[1]) / (now[0] - last[0]) if last is not None else 0.4
                last = now
                target.scale *= (target.size * 0.988 / size) ** (1 / np.clip(bend, 0.15, 1))
            else:
                if args.rounds > 1:
                    raise SystemExit(f"{target.name} does not fit")
            for s in samples if args.list else ():
                print(f"    {s['what']:24} {len(s['data']):6} bytes, {s['count'] / s['rate']:.3f} s, loop {s['loop'] / s['rate']:.3f} s, {s['rate']} Hz, {s['noise']:.1f} dB")
            shutil.copyfile(path, args.out / target.name)


if __name__ == "__main__":
    main()
