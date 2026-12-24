"""NSF, GBS, KSS, AY, HES, SAP and SPC. Small programs for each processor play
register logs; the result is checked for pitch, level and length, and against
ffmpeg's libgme."""
import os
import shutil
import struct
import subprocess
from concurrent.futures import ThreadPoolExecutor
from functools import partial
from pathlib import Path

import numpy as np

import test_stream
from common import DECODE, SAMPLES, SAN, WORK, check, decode, fuzz, info, stress

RATE = 47605


# --- Programs -----------------------------------------------------------------------

def asm(org, *code):
    """Bytes of a program. ":name" sets a label, "name" is its address, "~name" a
    relative branch, "<name" and ">name" are the halves of the address."""
    at, labels = org, {}
    for c in code:
        if isinstance(c, str) and c[0] == ":":
            labels[c[1:]] = at
        else:
            at += 1 if not isinstance(c, str) or c[0] in "~<>" else 2
    out = bytearray()
    for c in code:
        if not isinstance(c, str):
            out.append(c & 255)
        elif c[0] == "~":
            offset = labels[c[1:]] - (org + len(out) + 1)
            assert -128 <= offset < 128
            out.append(offset & 255)
        elif c[0] in "<>":
            out.append(labels[c[1:]] >> (8 if c[0] == ">" else 0) & 255)
        elif c[0] != ":":
            out += struct.pack("<H", labels[c])
    return bytes(out), labels


def log(frames):
    """[[(address, value), ...] per frame] as bytes: a count, then address and value. 255 ends."""
    out = bytearray()
    for writes in frames:
        assert len(writes) < 255
        out.append(len(writes))
        for address, value in writes:
            out += struct.pack("<HB", address, value & 255)
    return bytes(out) + b"\xff"


def program(code, songs):
    """Adds the logs of the songs and a table of their addresses. code(at): assembles
    with the address of the table."""
    size = len(code(0)[0])
    logs = [log(s) for s in songs]

    def place(org):
        at, table = org + size + 2 * len(logs), b""
        for part in logs:
            table += struct.pack("<H", at)
            at += len(part)
        return table + b"".join(logs)
    return size, place


def player6502(t):
    """init takes the song in A, play makes the writes of one frame."""
    return [":init", 0x0a, 0xaa,                                # ASL, TAX
            0xbd, t & 255, t >> 8, 0x85, 0x00,                  # LDA table,X; STA 0
            0xbd, t + 1 & 255, t + 1 >> 8, 0x85, 0x01, 0x60,
            ":play", 0xa0, 0, 0xb1, 0, 0xc9, 255, 0xf0, "~done", 0xaa,      # LDY #0; LDA (0),Y; CMP; BEQ; TAX
            0xe6, 0, 0xd0, "~loop", 0xe6, 1,                    # INC 0; BNE; INC 1
            ":loop", 0xe0, 0, 0xf0, "~done",                    # CPX #0; BEQ
            0xa0, 0, 0xb1, 0, 0x85, 2, 0xc8, 0xb1, 0, 0x85, 3, 0xc8, 0xb1, 0, 0xa0, 0, 0x91, 2,
            0x18, 0xa5, 0, 0x69, 3, 0x85, 0, 0xa5, 1, 0x69, 0, 0x85, 1,     # pointer += 3
            0xca, 0x4c, "loop", ":done", 0x60]


def play6502(org, songs):
    def code(t):
        return asm(org, *player6502(t))
    size, place = program(code, songs)
    data, labels = code(org + size)
    return data + place(org), labels["init"], labels["play"]


def play_huc(songs, timer=0):
    """A bank of 8 KB at $E000 with its vectors. timer: 1 to 128 counts of 1024 clocks, or
    the picture calls."""
    org, irq = 0xe000, []

    def code(t):
        start = [0x78, 0xd4, 0x20, "init"]
        if timer:
            start += [0xa9, timer - 1, 0x8d, 0x00, 0x0c, 0xa9, 1, 0x8d, 0x01, 0x0c, 0xa9, 3]     # LDA #; STA $C00; ...
        else:
            start += [0x03, 5, 0x13, 8, 0xa9, 5]                # ST0 #5; ST1 #8; LDA #5
        return asm(org, *start, 0x8d, 0x02, 0x14, 0x58, ":wait", 0x80, "~wait",         # STA $1402; CLI; BRA
                   ":irq", 0x48, 0xda, 0x5a, 0xad, 0, 0, 0x8d, 0x03, 0x14, 0x20, "play", 0x7a, 0xfa, 0x68, 0x40,
                   *player6502(t))
    size, place = program(code, songs)
    data, labels = code(org + size)
    data = (data + place(org)).ljust(0x1ff6, b"\xff")
    assert len(data) == 0x1ff6
    return data + struct.pack("<HHHHH", labels["irq"], labels["irq"], labels["irq"], org, org), org


def play_z80(org, songs, ram=0xd000, wide=False):
    """Addresses below 256 are ports. wide: all are, of 16 bits."""
    lo, hi = ram & 255, ram >> 8
    port = [0xc5, 0x42, 0x4b, 0xed, 0x79, 0xc1] if wide else [0x4b, 0xed, 0x79]     # LD C,E; OUT (C),A
    memory = [] if wide else [0x14, 0x15, 0x28, "~port", 0x12, 0x18, "~next"]       # INC D; DEC D; JR Z; LD (DE),A; JR

    def code(t):
        return asm(org, ":init", 0x87, 0x5f, 0x16, 0, 0x21, t & 255, t >> 8, 0x19,  # ADD A,A; LD E,A; LD D,0; LD HL,table; ADD HL,DE
                   0x5e, 0x23, 0x56, 0xeb, 0x22, lo, hi, 0xc9,                      # LD E,(HL); INC HL; LD D,(HL); EX DE,HL; LD (ram),HL; RET
                   ":play", 0x2a, lo, hi, 0x7e, 0xfe, 255, 0xc8, 0x23, 0x47, 0xb7, 0x28, "~done",
                   ":loop", 0x5e, 0x23, 0x56, 0x23, 0x7e, 0x23, *memory, ":port", *port, ":next", 0x10, "~loop",
                   ":done", 0x22, lo, hi, 0xc9)
    size, place = program(code, songs)
    data, labels = code(org + size)
    return data + place(org), labels["init"], labels["play"]


def play_sm83(org, songs):
    def code(t):
        return asm(org, ":init", 0x87, 0x5f, 0x16, 0, 0x21, t & 255, t >> 8, 0x19,
                   0x2a, 0xea, 0, 0xd0, 0x7e, 0xea, 1, 0xd0, 0xc9,                  # LD A,(HL+); LD (d000),A; ...
                   ":play", 0xfa, 0, 0xd0, 0x6f, 0xfa, 1, 0xd0, 0x67, 0x2a, 0xfe, 255, 0xc8, 0xb7, 0x28, "~done", 0x47,
                   ":loop", 0x2a, 0x5f, 0x2a, 0x57, 0x2a, 0x12, 0x05, 0x20, "~loop",
                   ":done", 0x7d, 0xea, 0, 0xd0, 0x7c, 0xea, 1, 0xd0, 0xc9)
    size, place = program(code, songs)
    data, labels = code(org + size)
    return data + place(org), labels["init"], labels["play"]


def play_spc(org, period):
    """Plays the log behind it: register and value, 128 + n waits n ticks of period / 8000 s, 255 ends."""
    def code(t):
        return asm(org, 0x8f, 0, 0xf1, 0x8f, period, 0xfa, 0x8f, 1, 0xf1, 0x8f, t & 255, 0, 0x8f, t >> 8, 1, 0x8d, 0,
                   ":loop", 0xf7, 0, 0x68, 0x80, 0xb0, "~wait", 0xc4, 0xf2, 0x3a, 0, 0xf7, 0, 0xc4, 0xf3, 0x3a, 0, 0x2f, "~loop",
                   ":wait", 0x3a, 0, 0x68, 255, 0xf0, "~end", 0x28, 0x7f, 0x5d,
                   ":tick", 0xe4, 0xfd, 0xf0, "~tick", 0x1d, 0xd0, "~tick", 0x2f, "~loop",
                   ":end", 0x2f, "~end")[0]
    return code(org + len(code(0)))


# --- Files --------------------------------------------------------------------------

def text(s, n):
    return s.encode("latin-1")[:n].ljust(n, b"\0")


def nsf(songs, chips=0, first=1, pal=0, banks=bytes(8), version=1, more=b"", name="Tune", speed=16639, prefix=b""):
    code, init, play = play6502(0x8000 + len(prefix), songs)
    code = prefix + code
    head = b"NESM\x1a" + struct.pack("<BBBHHH", version, len(songs), first, 0x8000, init, play)
    head += text(name, 32) + text("Somebody", 32) + text("2025 Nobody", 32)
    head += struct.pack("<H", speed) + banks + struct.pack("<HBB", 20000, pal, chips) + struct.pack("<I", len(code) if more else 0)
    return head[:124] + (bytes([0]) + struct.pack("<I", len(code))[:3] if more else bytes(4)) + code + more


def nsfe(songs, chunks=(), chips=0, first=0):
    code, init, play = play6502(0x8000, songs)

    def chunk(name, data):
        return struct.pack("<I", len(data)) + name + data
    head = chunk(b"INFO", struct.pack("<HHHBBBB", 0x8000, init, play, 0, chips, len(songs), first))
    return b"NSFE" + head + b"".join(chunk(n, d) for n, d in chunks) + chunk(b"DATA", code) + chunk(b"NEND", b"")


def gbs(songs, first=1, modulo=0, control=0):
    code, init, play = play_sm83(0x0470, songs)
    return b"GBS" + struct.pack("<BBBHHHHBB", 1, len(songs), first, 0x0470, init, play, 0xfffe, modulo, control) + \
        text("Tune", 32) + text("Somebody", 32) + text("2025 Nobody", 32) + code


def kss(songs, flags=0, extra=None, banks=(), small=False, first_bank=0):
    code, init, play = play_z80(0x4000, songs)
    head = struct.pack("<HHHHBBBB", 0x4000, len(code), init, play, first_bank, len(banks) | (128 if small else 0),
                       16 if extra else 0, flags)
    more = struct.pack("<IIHH4x", 0, 0, *extra) if extra else b""
    return (b"KSSX" if extra else b"KSCC") + head + more + code + b"".join(banks)


def ay(songs, names=("Tune",), length=0, fade=0, first=0):
    code, init, play = play_z80(0x8000, songs, ram=0x7000, wide=True)
    out = bytearray(b"ZXAYEMUL" + bytes([0, 3]) + bytes(10))
    fix = []

    def pointer(at, to):
        struct.pack_into(">h", out, at, to - at)

    def put(data):
        at = len(out)
        out.extend(data)
        return at
    out[16], out[17] = len(songs) - 1, first
    pointer(12, put(b"Somebody\0"))
    pointer(14, put(b"Nothing\0"))
    table = put(bytes(4 * len(songs)))
    pointer(18, table)
    for i in range(len(songs)):
        pointer(table + 4 * i, put(names[i % len(names)].encode() + b"\0"))
        info_at = put(bytes([0, 1, 2, 3]) + struct.pack(">HHBB", length, fade, i, i) + bytes(4))
        pointer(table + 4 * i + 2, info_at)
        pointer(info_at + 10, put(struct.pack(">HHH", 0x6000, init, play)))
        blocks = put(struct.pack(">HHH", 0x8000, len(code), 0) + b"\0\0")
        pointer(info_at + 12, blocks)
        fix.append(blocks + 4)
    data = put(code)
    for at in fix:
        pointer(at, data)
    return bytes(out)


def hes(songs, first=0, timer=0):
    data, init = play_huc(songs, timer)
    head = b"HESM" + struct.pack("<BBH", 0, first, init) + bytes([255, 0xf8, 0, 0, 0, 0, 0, 0])
    return head + b"DATA" + struct.pack("<II4x", len(data), 0) + data


def sap(songs, lines=(), kind="B"):
    code, init, play = play6502(0x2000, songs)
    head = ["SAP", 'AUTHOR "Somebody"', 'NAME "Tune"', 'DATE "2025"', f"SONGS {len(songs)}", f"TYPE {kind}",
            f"INIT {init:04X}", f"PLAYER {play:04X}", *lines]
    half = len(code) // 2                                       # Two blocks, as assemblers make them
    return "\r\n".join(head).encode() + b"\r\n\xff\xff" + struct.pack("<HH", 0x2000, 0x2000 + half - 1) + code[:half] + \
        struct.pack("<HH", 0x2000 + half, 0x2000 + len(code) - 1) + code[half:]


def brr(samples, loop=True):
    """Blocks of 16 samples without prediction."""
    out = bytearray()
    for i in range(0, len(samples), 16):
        x = samples[i:i + 16]
        shift = int(np.ceil(np.log2(max(np.abs(x).max() / 7.5, 1))))
        y = np.clip(np.round(x / 2 ** shift), -8, 7).astype(int) & 15
        out += bytes([shift << 4 | (3 if loop else 1) * (i + 16 >= len(samples))]) + bytes(y[k] << 4 | y[k + 1] for k in range(0, 16, 2))
    return bytes(out)


def spc(writes, samples, period=64, length="", fade="", more=b"", title="Tune", author="Somebody"):
    """writes: [(ticks to wait before, register, value)...]; samples: BRR data, all loop to their start."""
    ram, directory, at = bytearray(0x10000), 0x200, 0x1000
    for i, data in enumerate(samples):
        struct.pack_into("<HH", ram, directory + 4 * i, at, at)
        ram[at:at + len(data)] = data
        at += len(data)
    out = bytearray()
    for wait, reg, value in writes:
        while wait > 0:
            out.append(128 + min(wait, 126))
            wait -= 126
        out += bytes([reg, value & 255])
    assert at < 0x4000
    code = play_spc(0x4000, period) + bytes(out) + b"\xff"
    ram[0x4000:0x4000 + len(code)] = code
    head = b"SNES-SPC700 Sound File Data v0.30\x1a\x1a\x1a\x1e" + struct.pack("<HBBBBB2x", 0x4000, 0, 0, 0, 0, 0xef)
    head += text(title, 32) + text("Game", 32) + text("Dumper", 16) + text("Comment", 32) + text("01/02/2003", 11)
    head += text(length, 3) + text(fade, 5) + text(author, 32)
    dsp = bytearray(128)
    dsp[0x6c] = 0x20
    if more:
        more = b"xid6" + struct.pack("<I", len(more)) + more
    return head.ljust(256, b"\0") + bytes(ram) + bytes(dsp) + bytes(128) + more


# --- Songs ----------------------------------------------------------------------------

def song(frames, *events):
    """events: (frame, [(address, value)...])."""
    out = [[] for _ in range(frames)]
    for at, writes in events:
        out[at] += writes
    return out


def apu(hz, channel=0, volume=15, duty=2, clock=1789773):
    at, period = 0x4000 + 4 * channel, round(clock / 16 / hz) - 1
    return [(0x4015, 15), (at, duty << 6 | 0x30 | volume), (at + 1, 8), (at + 2, period), (at + 3, period >> 8)]


def triangle(hz, clock=1789773):
    period = round(clock / 32 / hz) - 1
    return [(0x4015, 15), (0x4008, 0xff), (0x400a, period), (0x400b, period >> 8)]


def dmg(hz, volume=15, duty=2):
    x = 2048 - round(131072 / hz)
    return [(0xff26, 0x80), (0xff24, 0x77), (0xff25, 0xff), (0xff16, duty << 6), (0xff17, volume << 4 | 8),
            (0xff18, x), (0xff19, x >> 8 | 0x80)]


def psg(hz, volume=15, channel=0, clock=1789772):
    """AY-3-8910 on an MSX."""
    period = round(clock / 16 / hz)
    regs = [(7, 0x38), (channel * 2, period), (channel * 2 + 1, period >> 8), (8 + channel, volume)]
    return [w for r, v in regs for w in ((0xa0, r), (0xa1, v & 255))]


def spectrum(hz, volume=15, channel=0, clock=1773450):
    period = round(clock / 16 / hz)
    regs = [(7, 0x38), (channel * 2, period), (channel * 2 + 1, period >> 8), (8 + channel, volume)]
    return [w for r, v in regs for w in ((0xfffd, r), (0xbffd, v & 255))]


def cpc(hz, volume=15, channel=0, clock=1000000):
    period = round(clock / 16 / hz)
    regs = [(7, 0x38), (channel * 2, period), (channel * 2 + 1, period >> 8), (8 + channel, volume)]
    return [w for r, v in regs for w in ((0xf400, r), (0xf6c0, 0xc0), (0xf600, 0), (0xf400, v & 255), (0xf680, 0x80), (0xf600, 0))]


def scc(hz, volume=15, channel=0, clock=3579545):
    period = round(clock / 32 / hz) - 1
    wave = [(0x9800 + 32 * channel + i, 100 if i < 16 else -100) for i in range(32)]
    return [(0x9000, 0x3f), *wave, (0x9880 + 2 * channel, period), (0x9881 + 2 * channel, period >> 8),
            (0x988a + channel, volume), (0x988f, 31)]


def opll(hz, volume=0, channel=0, instrument=4, ports=(0x7c, 0x7d), on=True):
    block = max(0, int(np.floor(np.log2(hz / 49.716e3 * 2 ** 19 / 256))) + 0)
    f = round(hz * 2 ** (19 - block) / 49716)
    while f > 511:
        block += 1
        f = round(hz * 2 ** (19 - block) / 49716)
    regs = [(0x30 + channel, instrument << 4 | volume), (0x10 + channel, f & 255), (0x20 + channel, (16 if on else 0) | block << 1 | f >> 8)]
    return [w for r, v in regs for w in ((ports[0], r), (ports[1], v))]


def sn(hz, volume=0, channel=0, clock=3579545):
    n = round(clock / 32 / hz)
    return [(0x7f, 0x80 | channel << 5 | n & 15), (0x7f, n >> 4), (0x7f, 0x90 | channel << 5 | volume)]


def huc(hz, volume=31, channel=0, clock=3579545):
    period = round(clock / 32 / hz)
    wave = [(0x806, 31 if i < 16 else 0) for i in range(32)]
    return [(0x800, channel), (0x801, 255), (0x804, 0x40), (0x804, 0), *wave, (0x802, period & 255), (0x803, period >> 8),
            (0x805, 255), (0x804, 0x80 | volume)]


def pokey(hz, volume=15, channel=0, control=0xa0, clock=1773447, all=0, base=0xd200):
    period = round(clock / 56 / hz) - 1
    return [(base + 15, 3), (base + 8, all), (base + 2 * channel, period), (base + 2 * channel + 1, control | volume)]


def dsp_setup(echo=0, volume=60):
    regs = [(0x6c, 0x20), (0x5d, 2), (0x0c, volume), (0x1c, volume), (0x5c, 0), (0x2d, 0), (0x3d, 0), (0x4d, echo)]
    if echo:
        fir = [0x0c, 0x21, 0x2b, 0x2b, 0x13, -2, -13, -7]
        regs += [(0x6d, 0xc0), (0x7d, 5), (0x0d, 70), (0x2c, 50), (0x3c, 50)] + [(0x0f + 16 * i, v) for i, v in enumerate(fir)] + [(0x6c, 0)]
    return regs


def dsp_note(hz, voice=0, sample=0, size=16, volume=(100, 100), adsr=(0x8f, 0xe0)):
    pitch = round(hz * size / 32000 * 4096)
    regs = [(0, volume[0]), (1, volume[1]), (2, pitch), (3, pitch >> 8), (4, sample), (5, adsr[0]), (6, adsr[1])]
    return [(voice * 16 + r, v & 255) for r, v in regs] + [(0x4c, 1 << voice)]


def waves():
    t = 2 * np.pi * np.arange(64) / 64
    rng = np.random.default_rng(3)
    return [brr(26000 * np.sin(t * 4)), brr(sum(16000 / k * np.sin(k * t) for k in range(1, 12))),
            brr(9000 * np.sin(t) + 9000 * np.sin(3 * t + 1) + 4000 * np.sin(7 * t)), brr(rng.normal(0, 5000, 4096))]


def spc_scale(step=25):
    out = [(0, r, v) for r, v in dsp_setup()]
    for hz in SCALE:
        out += [(step * (i == 0), r, v) for i, (r, v) in enumerate(dsp_note(hz))]
    return out + [(step, 0x5c, 255)]


def spc_band(steps=400):
    """All voices with chords, a melody, drums and echo, like a song of a game."""
    rng, out = np.random.default_rng(1), [(0, r, v) for r, v in dsp_setup(0x3f)]
    for i in range(steps):
        notes = []
        if i % 8 == 0:
            root = 110 * 2 ** (rng.integers(0, 12) / 12)
            notes += [dsp_note(root * k, v, 1, 64, (50, 40), (0x8e, 0x6f)) for v, k in enumerate((1, 1.26, 1.5))]
        if i % 2 == 0:
            notes.append(dsp_note(440 * 2 ** (rng.integers(0, 24) / 12), 3, 2, 64, (45, 60), (0xfa, 0x73)))
        if i % 4 == 0:
            notes.append(dsp_note(55 * 2 ** (rng.integers(0, 12) / 12), 4, 0, 16, (90, 90), (0x8f, 0xf1)))
        if i % 3 == 0:
            notes.append(dsp_note(880 * 2 ** (rng.integers(0, 12) / 12), 5, 1, 64, (20, 50), (0xff, 0x70)))
        notes.append(dsp_note(8 * (1 + i % 3), 6 + i % 2, 3, 4096, (70, 70), (0xff, 0xf5 if i % 4 else 0xf0)))
        first = True
        for n in notes:
            for r, v in n:
                out.append((12 if first else 0, r, v))
                first = False
    return out


# The chips of NSF cartridges.

def vrc6(hz, volume=15, channel=0, clock=1789773):
    at, period = 0x9000 + 0x1000 * channel, round(clock / 16 / hz) - 1
    return [(0x9003, 0), (at, 0x70 | volume), (at + 1, period), (at + 2, 0x80 | period >> 8)]


def vrc6_saw(hz, volume=36, clock=1789773):
    period = round(clock / 14 / hz) - 1
    return [(0x9003, 0), (0xb000, volume), (0xb001, period), (0xb002, 0x80 | period >> 8)]


def vrc7(hz, volume=0, channel=0, instrument=0):
    """instrument 0: the one that the NSFe description compares with."""
    patch = [(r, v) for r, v in enumerate([0x22, 0x21, 0x20, 0x07, 0xf0, 0xf0, 0x0f, 0x0f])]
    notes = [(a, v) for a, v in opll(hz, volume, channel, instrument, ports=(0x9010, 0x9030))]
    return [w for r, v in patch for w in ((0x9010, r), (0x9030, v))] + notes


def fds(hz, volume=32, clock=1789773):
    f = round(hz * 65536 * 64 / clock)
    wave = [(0x4040 + i, 63 if i < 32 else 0) for i in range(64)]
    return [(0x4023, 2), (0x4089, 0x80), *wave, (0x4089, 0), (0x4087, 0x80), (0x4080, 0x80 | volume), (0x4082, f & 255), (0x4083, f >> 8)]


def mmc5(hz, volume=15, channel=0, clock=1789773):
    at, period = 0x5000 + 4 * channel, round(clock / 16 / hz) - 1
    return [(0x5015, 3), (at, 0xb0 | volume), (at + 2, period), (at + 3, period >> 8)]


def n163(hz, volume=15, channel=0, channels=1, clock=1789773):
    """channel 0 is the last one of the chip, which always plays."""
    f, at = round(hz * 15 * 65536 * 32 * channels / clock), 0x78 - 8 * channel
    regs = [(at, f), (at + 2, f >> 8), (at + 4, 0xe0 | f >> 16), (at + 6, 0), (at + 7, volume | (channels - 1 << 4 if channel == 0 else 0))]
    return [(0xf800, 0x80)] + [(0x4800, 255 if i < 8 else 0) for i in range(16)] + [w for r, v in regs for w in ((0xf800, r), (0x4800, v & 255))]


def s5b(hz, volume=12, channel=0, clock=1789773):
    period = round(clock / 32 / hz)
    regs = [(7, 0x38), (channel * 2, period), (channel * 2 + 1, period >> 8), (8 + channel, volume)]
    return [w for r, v in regs for w in ((0xc000, r), (0xe000, v & 255))]


NSF_CHIPS = {"APU": (0, apu), "triangle": (0, triangle), "VRC6": (1, vrc6), "VRC7": (2, vrc7), "FDS": (4, fds), "MMC5": (8, mmc5),
             "N163": (16, n163), "5B": (32, s5b)}


SCALE = [220 * 2 ** (n / 12) for n in (0, 4, 7, 12, 16, 19, 24, 28, 31, 36)]


def scale(note, *setup, step=20, extra=()):
    """A song that plays a scale with one kind of note."""
    events = [(1 + i * step, note(hz)) for i, hz in enumerate(SCALE)]
    return song(len(SCALE) * step + 60, *setup, *events, *extra)


# --- Checks ---------------------------------------------------------------------------

def save(name, data, folder="gme"):
    path = WORK / folder / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def play(path, number=0, tool=None):
    """The song as 16-bit values, checked against the length that the header gives."""
    pcm, fields = decode(f"{path}*{number}" if number else path, tool)
    check(int(fields["frames"]) >= len(pcm), f"{len(pcm)} frames, header {fields['frames']}")
    return pcm.astype("f8") / 65536, fields


def pitch(x, rate=RATE):
    n = 1 << 19
    s = np.abs(np.fft.rfft((x - x.mean()) * np.hanning(len(x)), n))
    s[:30 * n // rate] = 0
    return np.argmax(s) * rate / n


def fails(path, why, number=0):
    run = subprocess.run([SAN, "info", f"{path}*{number}" if number else str(path)], capture_output=True, text=True, errors="replace")
    check(run.returncode == 2 and why in run.stderr, f"{path.name} {number}: {run.returncode} {run.stderr[:300]}")


def notes(pcm, clock, divide, level, fps=60, step=20, right=None, rate=RATE, wrong=0.0012):
    """The scale: pitch as the divider of the chip gives it, and level."""
    for i, hz in enumerate(SCALE):
        want = clock / divide / round(clock / divide / hz) if divide else hz
        part = pcm[int((1 + i * step + 4) / fps * rate):int((1 + i * step + step - 2) / fps * rate)]
        for side, loud in enumerate((level, level if right is None else right)):
            got = float(np.std(part[:, side]))
            check(abs(got - loud) < 0.03 * loud + 3, f"note {i} side {side}: level {got:.0f}, expected {loud}")
            if loud:
                got = pitch(part[:, side], rate)
                check(abs(got / want - 1) < wrong, f"note {i} side {side}: {got:.2f} Hz, expected {want:.2f}")


def upstream(path, track, seconds, rate=48000):
    """The song from ffmpeg's Game_Music_Emu, or None without it."""
    run = subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-f", "libgme", "-sample_rate", str(rate), "-track_index",
                          str(track), "-i", str(path), "-t", str(seconds), "-f", "s16le", "-"], capture_output=True)
    if b"Unknown input format" in run.stderr:
        return None
    check(run.returncode == 0, f"libgme: {run.stderr[-200:]}")
    return np.frombuffer(run.stdout, "<i2").reshape(-1, 2).astype("f8")


MSX, NES, PAL = 3579545, 1789773, 1662607
# Songs of a scale: maker, notes with (clock, divide, level, more of notes()).
MACHINES = {
    "apu.nsf": (nsf, [(apu, (NES, 16, 4880)), (partial(apu, channel=1, duty=1, volume=9), (NES, 16, 2708)), (triangle, (NES, 32, 5140))]),
    "pal.nsf": (partial(nsf, pal=1), [(partial(apu, clock=PAL), (PAL, 16, 4880, {"fps": 50}))]),
    "dmg.gbs": (gbs, [(dmg, (131072, 1, 5106)), (partial(dmg, duty=0, volume=8), (131072, 1, 1793))]),
    "psg.kss": (kss, [(psg, (MSX, 32, 5108)), (partial(psg, channel=2, volume=10), (MSX, 32, 1493))]),
    "scc.kss": (kss, [(scc, (MSX, 32, 3820)), (partial(scc, channel=3, volume=8), (MSX, 32, 2038))]),
    "sms.kss": (partial(kss, flags=2), [(sn, (MSX, 32, 5108)), (partial(sn, channel=1, volume=4), (MSX, 32, 2033))]),
    "spectrum.ay": (ay, [(spectrum, (1773450, 16, 6540, {"fps": 50})), (partial(spectrum, channel=1, volume=11), (1773450, 16, 2438, {"fps": 50}))]),
    "cpc.ay": (ay, [(cpc, (1000000, 16, 6540, {"fps": 50}))]),
    "psg.hes": (hes, [(huc, (MSX, 32, 7916)), (partial(huc, channel=5, volume=25), (MSX, 32, 2809))]),
    "timer.hes": (partial(hes, timer=117), [(huc, (MSX, 32, 7916, {"fps": MSX * 2 / 1024 / 117}))]),
    "pokey.sap": (sap, [(pokey, (1773447, 56, 6132, {"fps": 50}))]),
}
LONG = 158 * RATE + 0                                               # 150 s and the fade


def machine(name):
    """Pitch, level, length, seeking and damaged copies of the scales, and the same from upstream."""
    make, songs = MACHINES[name]
    path = save(name, make([scale(note) for note, _ in songs]))
    ratios = []
    for i, (note, (clock, divide, level, *more)) in enumerate(songs):
        more = more[0] if more else {}
        pcm, fields = play(path, i + 1)
        check(int(fields["frames"]) == len(pcm) == LONG, f"length {len(pcm)}")
        check(np.abs(pcm[0]).max() < 400 and np.abs(pcm[-1]).max() < 3, f"click at the start or end {pcm[0]} {pcm[-1]}")
        notes(pcm, clock, divide, level, **more)
        check(abs(pcm[RATE * 4:RATE * 9].mean()) < 30, "no silence between the waves")
        other = upstream(path, i, 4)
        if other is not None:
            loud = [float(np.std(x[r // 10:int(3.3 * r)])) for x, r in ((pcm, RATE), (other, 48000))]
            ratios.append(loud[0] / loud[1])
    # Headers of KSS and HES do not tell the number of songs.
    if name[-3:] in ("nsf", "gbs", ".ay", "sap"):
        fails(path, "No such song", len(songs) + 1)
    # libgme has other curves for the volume, a softer triangle and more headroom for some machines.
    check(all(0.4 < r < 1.6 for r in ratios), f"levels against libgme {ratios}")
    seek = stress(path, 12)
    check(seek["moved"] == 0 and seek["ratio"] < 0.02, f"seek {seek}")
    fuzz(path, 40, 600)
    return f"{len(songs)} scales, {np.mean(ratios):.2f} of libgme" if ratios else f"{len(songs)} scales, no libgme"


def cartridges():
    """Levels of the NSF chips against a pulse of the console, as the NSFe description gives them."""
    path = save("chips.nsf", nsf([song(130, (1, note(440))) for _, note in NSF_CHIPS.values()], chips=63))
    want = {"APU": 0, "triangle": 0.44, "VRC6": 0, "VRC7": 11, "FDS": 7, "MMC5": 0, "N163": 15, "5B": -1.3}
    level = {}
    for i, name in enumerate(NSF_CHIPS):
        pcm, _ = play(path, i + 1)
        part = pcm[RATE // 2:RATE * 2, 0]
        level[name] = 20 * np.log10(np.std(part))
        check(abs(pitch(part) / 440 - 1) < 0.0012, f"{name}: {pitch(part):.2f} Hz")
        check(abs(level[name] - level["APU"] - want[name]) < 0.1, f"{name}: {level[name] - level['APU']:.2f} dB, expected {want[name]}")
        # The other machines play each chip alone at the usual level.
        if NSF_CHIPS[name][0]:
            alone = save(f"{name}.nsf", nsf([song(130, (1, apu(440))), song(130, (1, NSF_CHIPS[name][1](440)))], chips=NSF_CHIPS[name][0]))
            both = [20 * np.log10(np.std(play(alone, k)[0][RATE // 2:RATE * 2, 0])) for k in (1, 2)]
            check(abs(both[1] - both[0] - want[name]) < 0.1, f"{name} alone: {both[1] - both[0]:.2f} dB")
            seek = stress(alone, 6)
            check(seek["moved"] == 0, f"{name} {seek}")
            fuzz(alone, 10, 700)
    # The sawtooth, other channels, and a cartridge with more voices.
    more = [vrc6_saw, partial(vrc6, channel=1), partial(vrc7, channel=5), partial(mmc5, channel=1), partial(n163, channel=2, channels=4),
            partial(s5b, channel=2)]
    path = save("more.nsf", nsf([song(130, (1, note(440))) for note in more[:-2]] +
                                [song(130, (1, n163(440, channels=4, volume=0) + n163(440, channel=2, channels=4))), song(130, (1, s5b(440, channel=2)))], chips=63))
    for i in range(len(more)):
        got = pitch(play(path, i + 1)[0][RATE // 2:RATE * 2, 0])
        check(abs(got / 440 - 1) < 0.004, f"more {i}: {got:.2f} Hz")
    return ", ".join(f"{k} {level[k] - level['APU']:+.1f}" for k in list(want)[1:]) + " dB"


def opll_notes():
    """MSX-MUSIC and the FM unit of the Master System."""
    for name, flags, ports in (("music.kss", 1, (0x7c, 0x7d)), ("fmunit.kss", 3, (0xf0, 0xf1))):
        path = save(name, kss([scale(partial(opll, instrument=8, ports=ports)), song(100, (1, opll(440, ports=ports, instrument=8) + psg(440)))], flags=flags))
        pcm, _ = play(path, 1)
        for i, hz in enumerate(SCALE):
            part = pcm[int((1 + i * 20 + 4) / 60 * RATE):int((1 + i * 20 + 18) / 60 * RATE), 0]
            check(abs(pitch(part) / hz - 1) < 0.004 and np.std(part) > 500, f"{name} note {i}: {pitch(part):.2f} Hz, {np.std(part):.0f}")
        seek = stress(path, 8)
        check(seek["moved"] == 0, f"seek {seek}")
        fuzz(path, 16, 700)


def ended():
    """Silence ends a song, known lengths and fades do too."""
    end = 1 + len(SCALE) * 20
    quiet = [(end, [(0x4015, 0)])]
    pcm, _ = play(save("quiet.nsf", nsf([scale(apu, extra=quiet)])))
    check(end / 60 < len(pcm) / RATE < end / 60 + 7, f"{len(pcm) / RATE:.2f} s")
    # Silence before the first note is skipped, up to a pause that belongs to the song.
    pcm, _ = play(save("late.nsf", nsf([song(400, (90, apu(440)))])))
    check(np.std(pcm[RATE // 2:RATE]) > 3000, "silence at the start")
    pcm, _ = play(save("pause.nsf", nsf([song(800, (1, apu(440)), (60, [(0x4015, 0)]), (300, apu(440)))])))
    check(len(pcm) == LONG and np.std(pcm[int(5.2 * RATE):6 * RATE]) > 3000, "a pause of 4 s ended the song")
    # A number without a song is over at once, and seeking there does no harm.
    for name, data in (("holes.kss", kss([song(9), scale(psg), song(9)])), ("holes.hes", hes([song(9), scale(huc), song(9)]))):
        path = save(name, data)
        for number, seconds in ((1, 0.5), (2, None), (3, 0.5)):
            pcm, fields = play(f"{path}*{number}")
            if seconds: check(len(pcm) == int(fields["frames"]) == int(RATE * seconds) and not pcm.any(), f"{name}*{number}: {fields}")
            else: check(np.std(pcm[RATE // 2:RATE]) > 1000, f"{name}*{number}: silent")
        stress(f"{path}*3", 4)
    # Lengths of the file: AY in frames of 1/50 s, SAP as a time.
    for name, data, body, fade in (("length.ay", ay([scale(spectrum)], length=200, fade=50), 4, 1),
                                   ("length.sap", sap([scale(pokey)], lines=("TIME 0:03.5",)), 3.5, 0),
                                   ("loop.sap", sap([scale(pokey)], lines=("TIME 0:03.5 LOOP",)), 3.5 * 2, 8)):
        pcm, fields = play(save(name, data))
        got = int(fields["frames"]) / RATE
        check(abs(got - body - fade) < 0.03, f"{name}: {got:.3f} s, expected {body + fade}")


def nsfe_file():
    """Names, times, fades and the list of an NSFe."""
    songs = [scale(apu), scale(triangle), scale(partial(apu, volume=6))]
    chunks = [(b"auth", b"Album\0Someone\0Nobody\0Ripper\0"), (b"tlbl", b"First\0Second\0Third\0"),
              (b"time", struct.pack("<iii", 3000, 2000, -1)), (b"fade", struct.pack("<iii", 1000, 0, -1)), (b"text", b"Hello\0"), (b"abcd", b"xyz")]
    path = save("tune.nsfe", nsfe(songs, chunks, first=1))
    for number, title, seconds in ((1, "First", 4), (2, "Second", 2), (3, "Third", 158), (0, "Second", 2)):
        for mode in ("info", "probe"):
            f = info(f"{path}*{number}" if number else path, mode)
            check((f["title"], f["artist"], f["album"]) == (title, "Someone", "Album"), f"{number} {mode} {f}")
            check(abs(int(f["frames"]) / RATE - seconds) < 0.01, f"{number} {mode}: {int(f['frames']) / RATE:.2f} s, expected {seconds}")
    fails(path, "No such song", 4)
    # A list gives the order.
    path = save("list.nsfe", nsfe(songs, chunks + [(b"plst", bytes([2, 0]))]))
    check(info(f"{path}*1")["title"] == "Third" and info(f"{path}*2")["title"] == "First", "plst")
    fails(path, "No such song", 3)
    fuzz(path, 60, 400)


def lists():
    """An .m3u beside the file."""
    path = save("game.nsf", nsf([scale(apu), scale(triangle), scale(partial(apu, volume=6))]), "gme/list")
    save("game.m3u", ("# Game\r\ngame.nsf::NSF,3,Boss\\, the last,0:02,,1\r\ngame.nsf::NSF,1,Start,1:01.5,,0\r\n"
                      "\r\nbroken line\r\nother.nsf::NSF,2,No,5\r\ngame.nsf::NSF,$1,Middle,,,\r\n").encode(), "gme/list")
    for number, title, seconds in ((1, "Boss, the last", 3), (2, "Start", 61.5), (3, "Middle", 158)):
        f = info(f"{path}*{number}")
        check(f["title"] == title and abs(int(f["frames"]) / RATE - seconds) < 0.01, f"{number}: {f}")
    fails(path, "No such song", 4)
    check(abs(np.std(play(path, 1)[0][RATE:RATE * 2]) / np.std(play(path, 2)[0][RATE:RATE * 2]) - 0.44) < 0.03, "wrong song")


def tags():
    songs = [scale(apu), scale(triangle)]
    ay_songs = [scale(spectrum), scale(spectrum)]
    for name, data, want in (("tags.nsf", nsf(songs), ("", "Somebody", "Tune")), ("tags.gbs", gbs([scale(dmg)]), (None, "Somebody", None)),
                             ("tags.ay", ay(ay_songs, names=("One", "Two")), ("One", "Somebody", None)),
                             ("tags.sap", sap([scale(pokey)]), ("Tune", "Somebody", None)),
                             ("tags.spc", spc(spc_scale(), waves(), length="60", fade="1000"), ("Tune", "Somebody", "Game"))):
        path = save(name, data)
        a, b = info(path), info(path, "probe")
        b.pop("songs", None)
        check(a == b, f"{name}: probe {b}, info {a}")
        for key, value in zip(("title", "artist", "album"), want):
            check(value is None or a[key] == value, f"{name}: {a}")
        check(a["codec"] == name[5:].upper(), f"{name}: {a}")
    check(info(f"{WORK}/gme/tags.ay*2")["title"] == "Two", "second song")


# --- More of each machine -------------------------------------------------------------

def banks():
    """NSF with banks, KSS with banks of 16 and 8 KB: a note whose period stands in the last one."""
    data = nsf([scale(apu)])
    code = data[128:].ljust(0x1000, b"\0")
    banked = data[:0x70] + bytes([1, 0, 0, 0, 0, 0, 0, 0]) + data[0x78:128] + bytes(0x1000) + code
    notes(play(save("banks.nsf", banked))[0], NES, 16, 4880)

    def song_of(select):
        # play: selects bank 3, takes the period from 8000 there and writes the chip.
        writes = [0x3e, 0, 0xd3, 0xa0, 0x3a, 0x00, 0x80, 0xd3, 0xa1, 0x3e, 1, 0xd3, 0xa0, 0xaf, 0xd3, 0xa1,
                  0x3e, 7, 0xd3, 0xa0, 0x3e, 0x38, 0xd3, 0xa1, 0x3e, 8, 0xd3, 0xa0, 0x3e, 15, 0xd3, 0xa1, 0xc9]
        return bytes([0xc9, *select, *writes])
    period = round(MSX / 32 / 880)
    for name, small, select in (("bank16.kss", False, [0x3e, 3, 0xd3, 0xfe]), ("bank8.kss", True, [0x3e, 3, 0x32, 0x00, 0x90])):
        code, size = song_of(select), 0x2000 if small else 0x4000
        extra = b"".join(bytes([period if i == 3 else 200 - i]).ljust(size, b"\0") for i in range(4))
        head = struct.pack("<4sHHHHBBBB", b"KSCC", 0x4000, len(code), 0x4000, 0x4001, 0, 4 | (128 if small else 0), 0, 0)
        path = save(name, head + code + extra)
        got = pitch(play(path)[0][RATE:2 * RATE, 0])
        check(abs(got / (MSX / 32 / period) - 1) < 0.001, f"{name}: {got:.1f} Hz, expected {MSX / 32 / period:.1f}")
        fuzz(path, 24, 200)
    # KSSX names its songs, by numbers from 0.
    path = save("range.kss", kss([scale(psg), scale(partial(psg, volume=10))], extra=(1, 1)))
    check(abs(np.std(play(path, 2)[0][RATE:2 * RATE]) / 1493 - 1) < 0.03, "second song of a KSSX file")


def rates():
    """How often the player is called: by the timer of a Game Boy, the speed of an NSF, FASTPLAY of a SAP."""
    for name, data, fps, clock, divide, level in (
            ("timer.gbs", gbs([scale(dmg)], modulo=256 - 64, control=4), 4096 / 64, 131072, 1, 5106),
            ("speed.nsf", nsf([scale(apu)], speed=12500), 80, NES, 16, 4880),
            ("fast.sap", sap([scale(pokey)], lines=("FASTPLAY 156",)), 100, 1773447, 56, 6132)):
        notes(play(save(name, data))[0], clock, divide, level, fps=fps)


def sap_types():
    """Type C is the player CMC, type D plays samples from its own loop, STEREO has two chips."""
    left, right = pokey(440), pokey(660, base=0xd210)
    pcm, _ = play(save("stereo.sap", sap([song(400, (1, left + right))], lines=("STEREO",))))
    got = [pitch(pcm[RATE:2 * RATE, side]) for side in (0, 1)]
    real = [1773447 / 56 / round(1773447 / 56 / hz) for hz in (440, 660)]
    check(all(abs(a / b - 1) < 0.001 for a, b in zip(got, real)), f"stereo {got}")
    # D: INIT never returns and makes a square with the volume of a channel, one line high and one low.
    loop = [0xa9, 3, 0x8d, 0x0f, 0xd2, ":loop", 0xa9, 0x1f, 0x8d, 0x01, 0xd2, 0x8d, 0x0a, 0xd4, 0xa9, 0x10, 0x8d, 0x01, 0xd2, 0x8d, 0x0a, 0xd4,
            0x4c, "loop", ":play", 0x60]
    code, labels = asm(0x2000, *loop)
    head = f"SAP\r\nTYPE D\r\nINIT 2000\r\nPLAYER {labels['play']:04X}\r\n".encode()
    path = save("digi.sap", head + b"\xff\xff" + struct.pack("<HH", 0x2000, 0x2000 + len(code) - 1) + code)
    pcm, _ = play(path)
    got = pitch(pcm[RATE:2 * RATE, 0])
    check(abs(got / (1773447 / 114 / 2) - 1) < 0.02 and np.std(pcm[RATE:2 * RATE, 0]) > 500, f"type D {got:.1f} Hz, {np.std(pcm[RATE:2 * RATE, 0]):.0f}")
    fuzz(path, 24, 200)
    # C: the player gets the music in A = $70 with X and Y, then the song in A = 0.
    code, labels = asm(0x2000, ":player", 0x4c, "play", 0xc9, 0x70, 0xd0, "~start", 0x86, 0x80, 0x84, 0x81, 0x60,       # +3: init
                       ":start", 0x60, ":play", 0x60)
    # +3 takes A; +6 is called for each picture.
    code, labels = asm(0x2000, 0x4c, "none", 0x4c, "init", 0x4c, "play", ":none", 0x60,
                       ":init", 0xc9, 0x70, 0xd0, "~start", 0x86, 0x80, 0x84, 0x81, 0x60,
                       ":start", 0xa9, 3, 0x8d, 0x0f, 0xd2, 0x60,
                       ":play", 0xa0, 0, 0xb1, 0x80, 0x8d, 0x00, 0xd2, 0xa9, 0xaf, 0x8d, 0x01, 0xd2, 0x60)
    period = round(1773447 / 56 / 440)
    data = b"SAP\r\nTYPE C\r\nPLAYER 2000\r\nMUSIC 3000\r\n\xff\xff" + struct.pack("<HH", 0x2000, 0x2000 + len(code) - 1) + code
    path = save("cmc.sap", data + struct.pack("<HHB", 0x3000, 0x3000, period - 1))
    got = pitch(play(path)[0][RATE:2 * RATE, 0])
    check(abs(got / (1773447 / 56 / period) - 1) < 0.001, f"type C {got:.1f} Hz")
    fuzz(path, 24, 200)


# --- SPC ------------------------------------------------------------------------------

def spc_notes():
    """Pitch and level of a sine in all octaves."""
    path = save("notes.spc", spc(spc_scale(), waves()))
    pcm, fields = play(path)
    check(fields["rate"] == "32000" and fields["channels"] == "2", str(fields))
    fps = 8000 / 64
    notes(pcm, 0, 0, np.std(pcm[8000:12000, 0]), fps=fps, step=25, rate=32000, wrong=0.002)


def same(ours, other):
    """How close one is to the other as it is, in dB. libgme filters and has another volume."""
    # The one that starts later, by some samples.
    x, y = ours[8000:40000, 0], other[8000:40000, 0]
    late = int(np.argmax([x[200:-200] @ y[200 + k:len(y) - 200 + k] for k in range(-200, 200)])) - 200
    ours, other = ours[max(0, -late):], other[max(0, late):]
    n = min(len(ours), len(other), 32000 * 20)
    size, a, b = 1 << 12, [], []
    for k in range(4, n // size):
        x, y = ours[k * size:(k + 1) * size, 0], other[k * size:(k + 1) * size, 0]
        if np.std(y) > 50:
            a.append(np.fft.rfft(x * np.hanning(size))), b.append(np.fft.rfft(y * np.hanning(size)))
    a, b = np.array(a), np.array(b)
    # One gain for each frequency, that is the filter.
    gain = (a.conj() * b).sum(0) / np.maximum((abs(a) ** 2).sum(0), 1e-9)
    left = (abs(b - a * gain) ** 2).sum() / (abs(b) ** 2).sum()
    return -10 * np.log10(left)


def spc_all():
    """Chords, drums, noise and echo against upstream, the length of the tags, seeking."""
    path = save("whole.spc", spc(spc_band(), waves(), length="38", fade="3000"))
    pcm, fields = play(path)
    check(int(fields["frames"]) == 41 * 32000 == len(pcm), f"{fields} {len(pcm)}")
    check(np.abs(pcm[-20:]).max() < 40, "end of the fade")
    other = upstream(path, 0, 20, 32000)
    seek = stress(path, 30)
    check(seek["moved"] == 0, f"seek {seek}")
    fuzz(path, 24, 0x10200)
    if other is None:
        return "no libgme"
    near = same(pcm, other)
    check(near > 40, f"{near:.1f} dB from libgme")
    return f"{near:.0f} dB from libgme"


def spc_tags():
    songs = spc_scale(), waves()
    item = lambda n, kind, data: bytes([n, kind]) + (struct.pack("<H", len(data)) + data + bytes(-len(data) % 4))
    more = item(1, 1, b"A title that is longer than thirty-two letters\0") + item(3, 1, b"Another one\0") + bytes([0x12, 0, 0, 7]) + \
        item(0x30, 4, struct.pack("<I", 64000 * 5)) + item(0x31, 4, struct.pack("<I", 64000 * 10)) + bytes([0x35, 0, 2, 0]) + \
        item(0x33, 4, struct.pack("<I", 64000 * 4))
    for name, data, title, seconds in (("text.spc", spc(*songs, length="61", fade="2500"), "Tune", 63.5),
                                       ("none.spc", spc(*songs), "Tune", 158),
                                       ("long.spc", spc(*songs, more=more, length="61"), "A title that is longer than thirty-two letters", 29)):
        path = save(name, data)
        for mode in ("info", "probe"):
            f = info(path, mode)
            check(f["title"] == title and abs(int(f["frames"]) / 32000 - seconds) < 0.01, f"{name} {mode}: {f}")
    check(f["artist"] == "Another one" and f["album"] == "Game", f"{f}")
    # Numbers instead of text, as other programs write them.
    data = bytearray(spc(*songs))
    data[0xa9:0xd1] = struct.pack("<HxI", 90, 5000)[:7] + text("Somebody", 32) + b"\0"
    f = info(save("binary.spc", bytes(data)))
    check(f["artist"] == "Somebody" and abs(int(f["frames"]) / 32000 - 95) < 0.01, f"binary: {f}")
    fails(save("short.spc", bytes(data[:0x10000])), "Damaged SPC file")
    fuzz(path, 24, 256)


# --- Whole player ---------------------------------------------------------------------

def arm_program():
    """gme_ops for qemu-arm like test_stream.arm_program, but with C++. None without the tools."""
    tools = Path(os.environ.get("WONDERFUL_TOOLCHAIN", "/opt/wonderful")) / "toolchain/gcc-arm-none-eabi"
    emulator = Path.home() / "qemu/root/usr/bin/qemu-arm"
    emulator = str(emulator) if emulator.exists() else shutil.which("qemu-arm")
    gcc = tools / "bin/arm-none-eabi-gcc"
    if not emulator or not gcc.exists():
        return None
    player, out = Path(__file__).resolve().parents[2], WORK / "gme_arm"
    formats = player / "formats.twl"
    out.mkdir(parents=True, exist_ok=True)
    (out / "main.c").write_text(test_stream.ARM_MAIN.replace("OPS", "gme_ops").replace("SPLIT", """#include "song_name.h"
size_t format_split(const char *path, unsigned *song) { return song_split(path, strlen(path), song); }
size_t music_inflate_work(void) { return 0; }
size_t music_inflate(void *w, const uint8_t *s, size_t n, uint8_t *d, size_t c, bool z) { return 0; }
uint8_t *dio_load(decoder_t *d, uint32_t max, uint32_t *size)
{ uint8_t *p = malloc(d->file_size + 16); d->io_pos = 0; *size = dio_read(d, p, d->file_size); return p; }"""))
    flags = ["-mcpu=arm946e-s+nofp", "-marm", "-O2", "-fwrapv", "-fno-strict-aliasing", "-fshort-enums", "-ffunction-sections",
             *(f"-I{d}" for d in (formats / "common", player / "engine", player / "codecs/helix", player / "common", formats / "gme", formats / "vgm"))]
    kinds = {".c": ["-std=gnu11"], ".cpp": ["-std=gnu++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics"], ".s": ["-x", "assembler-with-cpp"]}
    files = [out / "main.c"] + [p for d in ("gme", "vgm") for p in sorted((formats / d).iterdir()) if p.suffix in kinds]

    def build(p):
        o = out / f"{p.parent.name}_{p.name}.o"
        run = subprocess.run([str(gcc), *flags, *kinds[p.suffix], "-c", str(p), "-o", str(o)], capture_output=True, text=True)
        check(run.returncode == 0, run.stderr[:1500])
        return str(o)
    with ThreadPoolExecutor(8) as pool:
        objects = list(pool.map(build, files))
    run = subprocess.run([str(gcc), "-mcpu=arm946e-s+nofp", "-marm", "-nostdlib", "-Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack", *objects,
                          str(tools / "arm-none-eabi/lib/thumb/arm946e-s/libc.a"), "-lgcc", "-o", str(out / "gme.arm")], capture_output=True, text=True)
    check(run.returncode == 0, run.stderr[:1500])
    return [emulator, "-cpu", "arm926", str(out / "gme.arm")]


def on_arm():
    """The assembly of the processors, the FM chips and the sound unit of the SNES gives the samples of the C."""
    program = arm_program()
    if not program:
        return "SKIPPED, no ARM compiler or qemu-arm"
    files = {name: MACHINES[name][0]([scale(note) for note, _ in MACHINES[name][1]]) for name in MACHINES}
    files["chips.nsf"] = nsf([song(130, *((1 + i, note(440)) for i, (_, note) in enumerate(NSF_CHIPS.values())))], chips=63)
    files["music.kss"] = kss([song(100, (1, opll(440)), (30, psg(330)), (50, scc(550)))], flags=1)
    jobs = []
    for name, data in files.items():
        path = save(name, data, "gme/arm")
        save(f"{path.stem}.m3u", f"{name}::X,$0,Tune,0:04,,1\n".encode(), f"gme/arm")
        jobs.append(path)
    jobs.append(save("band.spc", spc(spc_band(80), waves(), length="6", fade="1000"), "gme/arm"))
    with ThreadPoolExecutor(6) as pool:
        total = sum(pool.map(lambda path: test_stream.arm_equal(program, path), jobs))
    return f"{len(jobs)} songs, {total} samples"


def odd():
    for name in ("nsf", "nsfe", "gbs", "kss", "ay", "hes", "sap", "spc"):
        for i, data in enumerate((b"", b"NESM\x1a", b"KSCC" + bytes(20), b"hello" * 100, b"NSFE" + b"\xff" * 40)):
            run = subprocess.run([SAN, "info", str(save(f"odd{i}.{name}", data))], capture_output=True, text=True, errors="replace")
            check(run.returncode == 2 and "open failed: " in run.stderr, f"odd{i}.{name}: {run.returncode} {run.stderr[:300]}")


def samples():
    files = sorted(p for p in (SAMPLES / "chip").glob("*") if p.suffix.lower() in (".nsf", ".nsfe", ".gbs", ".kss", ".ay", ".hes", ".sap", ".spc"))
    if not files:
        return "SKIPPED, no files in samples/chip"

    def one(path):
        pcm, f = decode(path, DECODE)
        check(len(pcm) <= int(f["frames"]) and np.std(pcm.astype("f8")) > 2e7, f"{path.name}: {f}")
        check(np.mean(np.abs(pcm.astype("i8")) > 2 ** 31 - 65537) < 2e-3, f"{path.name}: clips")
        seek = stress(path, 20)
        check(seek["moved"] == 0, f"{path.name}: {seek}")
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(one, files))
    return f"{len(files)} files"


def cases():
    return [(name, partial(machine, name)) for name in MACHINES] + [
        ("NSF cartridges", cartridges), ("KSS with FM", opll_notes), ("ends", ended), ("NSFe", nsfe_file), ("lists", lists), ("tags", tags),
        ("banks", banks), ("rates", rates), ("SAP types", sap_types), ("SPC notes", spc_notes), ("SPC song", spc_all), ("SPC tags", spc_tags),
        ("odd files", odd), ("ARM code", on_arm), ("samples", samples)]
