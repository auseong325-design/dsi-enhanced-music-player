"""Tracker modules: made here for the common formats, compared with libopenmpt (ffmpeg)."""
import gzip
import struct
import subprocess
from functools import partial

import numpy as np

from common import DECODE, FF, SAMPLES, SAN, WORK, check, decode, fuzz, info, stress

RATE = 47605


# ---- Module writers ----
# A song is a dict: title, channels, speed, tempo, order, patterns. A pattern is
# (rows, cells), cells[(row, channel)] = (note, sample, volume, effect, parameter).
# Note 60 plays a sample at its own rate. Volume 0..64 or None.
class Sample:
    def __init__(self, data, rate=8363, loop=None, bidi=False, volume=64, pan=None, sustain=None, **more):
        self.data = np.asarray(data)
        self.wide = self.data.dtype != np.int8
        self.rate, self.loop, self.bidi, self.volume, self.pan, self.sustain = rate, loop, bidi, volume, pan, sustain
        self.more = more


def text(s, n):
    return s.encode("latin1")[:n].ljust(n, b"\0")


def mod(song, samples, magic=None):
    n = song["channels"]
    out = [text(song["title"], 20)]
    for i in range(31):
        s = samples[i] if i < len(samples) else None
        if s is None:
            out.append(text("", 22) + struct.pack(">HBBHH", 0, 0, 0, 0, 1))
            continue
        loop = s.loop or (0, 2)
        out.append(text(f"sample {i + 1}", 22) + struct.pack(">HBBHH", len(s.data) // 2, 0, s.volume, loop[0] // 2,
                                                            (loop[1] - loop[0]) // 2))
    order = song["order"]
    out.append(bytes([len(order), 127]) + bytes(order).ljust(128, b"\0"))
    out.append(magic or (b"M.K." if n == 4 else b"%dCHN" % n))
    for rows, cells in song["patterns"]:
        for r in range(64):
            for c in range(n):
                note, ins, vol, fx, par = cells.get((r, c), (None, 0, None, 0, 0))
                period = 0 if note is None else round(428 * 2 ** ((60 - note) / 12))
                if vol is not None and not fx:
                    fx, par = 12, vol
                if r == rows - 1 and rows < 64 and c == n - 1:
                    fx, par = 13, 0
                out.append(bytes([ins & 0xf0 | period >> 8, period & 255, (ins & 15) << 4 | fx, par]))
    for s in samples:
        out.append((s.data if not s.wide else s.data >> 8).astype("i1").tobytes())
    return b"".join(out)


def xm(song, samples):
    n, order = song["channels"], song["order"]
    out = [b"Extended Module: " + text(song["title"], 20) + b"\x1a" + text("FastTracker v2.00", 20) +
           struct.pack("<HIHHHHHHHH", 0x104, 276, len(order), song.get("restart", 0), n, len(song["patterns"]), len(samples),
                       1, song["speed"], song["tempo"]) + bytes(order).ljust(256, b"\0")]
    for rows, cells in song["patterns"]:
        body = bytearray()
        for r in range(rows):
            for c in range(n):
                cell = cells.get((r, c))
                if cell is None:
                    body.append(0x80)
                    continue
                note, ins, vol, fx, par = cell
                key = 97 if note == "off" else 0 if note is None else note - 60 + 49
                body += bytes([0x9f, key, ins, 0 if vol is None else 0x10 + vol, fx, par])
        out.append(struct.pack("<IBHH", 9, 0, rows, len(body)) + body)
    for i, s in enumerate(samples):
        env = s.more.get("envelope")
        points = env or []
        head = struct.pack("<I22sBH", 263, text(f"sample {i + 1}", 22), 0, 1) + struct.pack("<I", 40) + bytes(96)
        head += b"".join(struct.pack("<HH", *p) for p in points).ljust(48, b"\0") + bytes(48)
        head += bytes([len(points), 0, s.more.get("hold", 0), 0, 0, 0, 0, 0,
                       (1 if points else 0) | (2 if "hold" in s.more else 0), 0, 0, 0, 0, 0])
        head += struct.pack("<H", s.more.get("fadeout", 0)) + bytes(22)
        out.append(head[:263])
        size = 2 if s.wide else 1
        loop = s.loop or (0, 0)
        shift = 12 * np.log2(s.rate / 8363)
        relative = round(shift)
        kind = (0 if not s.loop else 2 if s.bidi else 1) | (16 if s.wide else 0)
        out.append(struct.pack("<IIIBbBBbB22s", len(s.data) * size, loop[0] * size, (loop[1] - loop[0]) * size, s.volume,
                               round((shift - relative) * 128), kind, 128 if s.pan is None else s.pan, relative, 0, b""))
        d = np.diff(s.data.astype("i4"), prepend=0)
        out.append(d.astype("i2" if s.wide else "i1").tobytes())
    return b"".join(out)


def s3m(song, samples):
    n, order = song["channels"], list(song["order"]) + [255]
    order += [255] * (len(order) & 1)
    head = text(song["title"], 28) + b"\x1a\x10\0\0" + struct.pack(
        "<HHHHHH", len(order), len(samples), len(song["patterns"]), 0, 0x1320, 2) + b"SCRM"
    head += bytes([64, song["speed"], song["tempo"], 0xb0, 0, 0]) + bytes(10)
    head += bytes(c // 2 + (c & 1) * 8 if c < n else 255 for c in range(32)) + bytes(order)
    base = len(head) + 2 * (len(samples) + len(song["patterns"]))
    chunks, where = [], []

    def add(data):
        nonlocal base
        pad = -base % 16
        chunks.append(bytes(pad) + data)
        where.append((base + pad) // 16)
        base += pad + len(data)

    for s in samples:
        add((s.data.astype("i4") + 32768).astype("<u2").tobytes() if s.wide else
            (s.data.astype("i4") + 128).astype("u1").tobytes())
    data, where = where, []
    for i, s in enumerate(samples):
        loop = s.loop or (0, 0)
        add(b"\1" + text(f"S{i}", 12) + bytes([data[i] >> 16]) + struct.pack("<HIIIBxBBI", data[i] & 0xffff, len(s.data), *loop,
            s.volume, 0, (1 if s.loop else 0) | (4 if s.wide else 0), s.rate) + bytes(12) + text(f"sample {i + 1}", 28) + b"SCRS")
    for rows, cells in song["patterns"]:
        body = bytearray()
        for r in range(64):
            for c in range(n):
                note, ins, vol, fx, par = cells.get((r, c), (None, 0, None, 0, 0))
                if r == rows - 1 and rows < 64 and c == n - 1:
                    fx, par = 3, 0
                if (note, ins, vol, fx) == (None, 0, None, 0):
                    continue
                key = 254 if note == "off" else 255 if note is None else (note // 12 - 1) << 4 | note % 12
                body += bytes([c | (32 if ins or note is not None else 0) | (0 if vol is None else 64) | (128 if fx else 0)])
                body += (bytes([key, ins]) if ins or note is not None else b"") + (b"" if vol is None else bytes([vol]))
                body += bytes([fx, par]) if fx else b""
            body.append(0)
        add(struct.pack("<H", len(body) + 2) + body)
    return head + struct.pack(f"<{len(where)}H", *where) + b"".join(chunks)


def it(song, samples, nna=None):
    """nna: instrument mode with this new note action. Samples may have cutoff and resonance then."""
    n, order = song["channels"], list(song["order"]) + [255]
    pans = song.get("pans", [32] * n)
    count = len(samples) if nna is not None else 0
    head = b"IMPM" + text(song["title"], 26) + b"\4\x10" + struct.pack(
        "<HHHHHHHHBBBBBBHII", len(order), count, len(samples), len(song["patterns"]), 0x214, 0x214, 9 | (4 if count else 0), 0,
        128, song.get("mix", 48), song["speed"], song["tempo"], 128, 0, 0, 0, 0)
    head += bytes(pans).ljust(64, b"\xa0") + bytes([64] * 64) + bytes(order)
    base = len(head) + 4 * (count + len(samples) + len(song["patterns"]))
    chunks, where = [], []

    def add(data):
        nonlocal base
        chunks.append(data)
        where.append(base)
        base += len(data)

    for i, s in enumerate(samples[:count]):
        env = s.more.get("envelope")
        body = b"IMPI" + bytes(13) + bytes([nna, 0, 0]) + struct.pack("<HbBBBBBHBB", s.more.get("fadeout", 64), 0, 60, 128, 160, 0, 0,
                                                                    0x214, 1, 0) + text(f"instrument {i + 1}", 26)
        body += bytes([s.more.get("cutoff", 127) | 128, s.more.get("resonance", 0) | 128]) + bytes([0, 0, 0, 0])
        body += b"".join(bytes([k, i + 1]) for k in range(120))
        for points in (env, None, None):
            points = points or []
            body += bytes([1 if points else 0, len(points), 0, 0, 0, 0]) + b"".join(
                struct.pack("<bH", y, x) for x, y in points).ljust(76, b"\0")
        add(body.ljust(554, b"\0"))
    first = base + 80 * len(samples)
    for i, s in enumerate(samples):
        loop, sus, size = s.loop or (0, 0), s.sustain or (0, 0), len(s.data) * (2 if s.wide else 1)
        flags = 1 | (2 if s.wide else 0) | (16 if s.loop else 0) | (32 if s.sustain else 0) | (64 if s.bidi else 0)
        add(b"IMPS" + bytes(13) + bytes([64, flags, s.volume]) + text(f"sample {i + 1}", 26) +
            bytes([1, 0 if s.pan is None else 128 | s.pan // 4]) +
            struct.pack("<IIIIIII", len(s.data), *loop, s.rate, *sus, first) + bytes(4))
        first += size
    chunks.append(b"".join(s.data.astype("i2" if s.wide else "i1").tobytes() for s in samples))
    base = first
    for rows, cells in song["patterns"]:
        body = bytearray()
        for r in range(rows):
            for c in range(n):
                cell = cells.get((r, c))
                if cell is None:
                    continue
                note, ins, vol, fx, par = cell
                body += bytes([c + 1 | 128, (note is not None) | (2 if ins else 0) | (4 if vol is not None else 0) | (8 if fx else 0)])
                if note is not None:
                    body.append(255 if note == "off" else note)
                body += bytes([ins] if ins else []) + bytes([vol] if vol is not None else []) + bytes([fx, par] if fx else [])
            body.append(0)
        add(struct.pack("<HHI", len(body), rows, 0) + body)
    return head + struct.pack(f"<{len(where)}I", *where) + b"".join(chunks)


def mtm(song, samples):
    n, order = song["channels"], song["order"]
    tracks, table = [bytes(192)], []
    for rows, cells in song["patterns"]:
        for c in range(32):
            body = bytearray()
            for r in range(64):
                note, ins, vol, fx, par = cells.get((r, c), (None, 0, None, 0, 0))
                if vol is not None and not fx:
                    fx, par = 12, vol
                if r == rows - 1 and rows < 64 and c == n - 1:
                    fx, par = 13, 0
                key = 0 if note is None else note - 36
                body += bytes([key << 2 | ins >> 4, (ins & 15) << 4 | fx, par])
            if any(body) and c < n:
                table.append(len(tracks))
                tracks.append(bytes(body))
            else:
                table.append(0)
    out = b"MTM\x10" + text(song["title"], 20) + struct.pack("<HBBHBBBB", len(tracks) - 1, len(song["patterns"]) - 1,
                                                            len(order) - 1, 0, len(samples), 0, 64, n)
    out += bytes([8] * 32)
    for i, s in enumerate(samples):
        loop = s.loop or (0, 0)
        out += text(f"sample {i + 1}", 22) + struct.pack("<IIIbBB", len(s.data), *loop, 0, s.volume, 0)
    out += bytes(order).ljust(128, b"\0") + b"".join(tracks[1:]) + struct.pack(f"<{len(table)}H", *table)
    return out + b"".join(((s.data if not s.wide else s.data >> 8).astype("i4") + 128).astype("u1").tobytes() for s in samples)


def stm(song, samples):
    out = text(song["title"], 20) + b"!Scream!\x1a\2\2\x15" + bytes([song["speed"] << 4, len(song["patterns"]), 64]) + bytes(13)
    base = 48 + 31 * 32 + 128 + len(song["patterns"]) * 1024
    for i in range(31):
        s = samples[i] if i < len(samples) else None
        if s is None:
            out += bytes(12) + struct.pack("<BBHHHHBBHIH", 0, 0, 0, 0, 0, 0xffff, 0, 0, 8448, 0, 0)
            continue
        base += -base % 16
        loop = s.loop or (0, 0xffff)
        out += text(f"S{i}", 12) + struct.pack("<BBHHHHBBHIH", 0, 0, base // 16, len(s.data), *loop, s.volume, 0, s.rate, 0, 0)
        base += len(s.data)
    out += bytes(song["order"]).ljust(128, b"\x63")
    for rows, cells in song["patterns"]:
        for r in range(64):
            for c in range(4):
                note, ins, vol, fx, par = cells.get((r, c), (None, 0, None, 0, 0))
                if r == rows - 1 and rows < 64 and c == 3:
                    fx, par = 3, 0
                key = 255 if note is None else (note // 12 - 3) << 4 | note % 12
                v = 65 if vol is None else vol
                out += bytes([key, ins << 3 | v & 7, (v & 0x78) << 1 | fx, par])
    for s in samples:
        out += bytes(-len(out) % 16) + (s.data if not s.wide else s.data >> 8).astype("i1").tobytes()
    return out


def ntk669(song, samples):
    """Composer 669: 8 channels, a tempo and a last row for every pattern."""
    order, patterns = song["order"], song["patterns"]
    out = b"if" + text(song["title"], 108) + bytes([len(samples), len(patterns), 0]) + bytes(order).ljust(128, b"\xff")
    out += bytes([song["speed"]] * len(patterns)).ljust(128, b"\0") + bytes(p[0] - 1 for p in patterns).ljust(128, b"\0")
    for i, s in enumerate(samples):
        loop = s.loop or (0, 0xfffff)
        out += text(f"SAMPLE{i + 1}", 13) + struct.pack("<III", len(s.data), *loop)
    for rows, cells in patterns:
        for r in range(64):
            for c in range(8):
                note, ins, vol, fx, par = cells.get((r, c), (None, 0, None, 0, 0))
                v = 15 if vol is None else vol * 15 // 64
                if note is None:
                    out += b"\xff\0\xff"
                else:
                    key = note - 36
                    out += bytes([key << 2 | (ins - 1) >> 4, (ins - 1 & 15) << 4 | v, 255])
    return out + b"".join(((s.data if not s.wide else s.data >> 8).astype("i4") + 128).astype("u1").tobytes() for s in samples)


def uni(song, samples, instruments=False):
    """MikMod UNI, version 6."""
    n, order, patterns = song["channels"], song["order"], song["patterns"]
    out = b"UN06\0" + struct.pack(">HBBHHHHHHBBB", 4 if instruments else 0, n, n, len(order), len(patterns), len(patterns) * n, len(samples),
                                  len(samples), 0, song["speed"], song["tempo"], 128)
    for line in (song["title"], "made by a test", ""):
        out += struct.pack("<H", len(line)) + line.encode("latin1")
    out += bytes(order) + struct.pack(f">{n}H", *[128] * n) + bytes([64] * n)
    for i, s in enumerate(samples):
        loop, name = s.loop or (0, 0), b"sample %d" % (i + 1)
        flags = (1 if s.wide else 0) | 2 | (0x20 if s.loop else 0) | (0x40 if s.bidi else 0)
        out += struct.pack(">HIBHIIIIIB5B", flags, s.rate, s.volume, 128, len(s.data), *loop, 0, 0, 64, 0, 0, 0, 0, 0)
        out += struct.pack("<H", len(name)) + name
    for i in range(len(samples) if instruments else 0):
        out += bytes([0, 0, 0, 0, 64]) + struct.pack(">HHHH", 128, 0, 0, 0) + bytes(6 * 3) + bytes([i] * 120)
        out += bytes(range(120)) + struct.pack("<H", 4) + b"Name"
    out += struct.pack(f">{len(patterns)}H", *[p[0] for p in patterns])
    out += struct.pack(f">{len(patterns) * n}H", *range(len(patterns) * n))
    for rows, cells in patterns:
        for c in range(n):
            body = b""
            for r in range(rows):
                note, ins, vol, _, _ = cells.get((r, c), (None, 0, None, 0, 0))
                cell = (b"" if note is None else bytes([1, note - 12])) + (bytes([2, ins - 1]) if ins else b"")
                cell += b"" if vol is None else bytes([15, vol])
                body += bytes([len(cell) + 1]) + cell
            out += struct.pack(">H", len(body) + 1) + body + b"\0"
    return out + b"".join(s.data.astype("<i2" if s.wide else "i1").tobytes() for s in samples)


def dsm(song, samples):
    """DSIK, in RIFF chunks."""
    def chunk(tag, data):
        return tag + struct.pack("<I", len(data)) + data

    n, order = song["channels"], song["order"]
    head = text(song["title"], 28) + struct.pack("<8H4B", 0, 0, 0, 0, len(order), len(samples), len(song["patterns"]), n, 64,
                                                0x80, song["speed"], song["tempo"])
    out = chunk(b"SONG", head.ljust(48, b"\0") + bytes([64] * 16) + bytes(order).ljust(128, b"\xff"))
    for rows, cells in song["patterns"]:
        body = b""
        for r in range(64):
            for c in range(n):
                note, ins, vol, fx, par = cells.get((r, c), (None, 0, None, 0, 0))
                if r == rows - 1 and rows < 64 and c == n - 1:
                    fx, par = 13, 0
                flag = (0 if note is None else 128) | (64 if ins else 0) | (0 if vol is None else 32) | (16 if fx else 0)
                if flag:
                    body += bytes([c | flag]) + (b"" if note is None else bytes([note - 11])) + (bytes([ins]) if ins else b"")
                    body += (b"" if vol is None else bytes([vol])) + (bytes([fx, par]) if fx else b"")
            body += b"\0"
        out += chunk(b"PATT", struct.pack("<H", len(body)) + body)
    for i, s in enumerate(samples):
        flags = (1 if s.loop else 0) | 2 | (4 if s.wide else 0)
        data = s.data.astype("<i2" if s.wide else "i1").tobytes()
        out += chunk(b"INST", text(f"S{i}", 13) + struct.pack("<HBIIIII", flags, s.volume, len(data), *(s.loop or (0, 0)), 0, s.rate) +
                     text(f"sample {i + 1}", 28) + data)
    return b"RIFF" + struct.pack("<I", len(out) + 4) + b"DSMF" + out


def umx(data, kind=b"it"):
    """The music package of a game (Unreal, version 61) with one module in it."""
    def compact(v):
        out, v = [v & 63], v >> 6
        while v:
            out[-1] |= 64 if len(out) == 1 else 128
            out.append(v & 127)
            v >>= 7
        return bytes(out)

    names = b"None\0" + bytes(4) + kind + b"\0" + bytes(4)
    body = b"\0\1" + compact(len(data)) + data
    where = 36 + len(names)
    exports = where + len(body)
    export = b"\1\0" + bytes(4) + b"\1" + bytes(4) + compact(len(body)) + compact(where)
    head = struct.pack("<IIIIIIIII", 0x9e2a83c1, 61, 0, 2, 36, 1, exports, 0, exports)
    return head + names + body + export + bytes(64)


# ---- Sounds ----
def sine(period=32, count=64, wide=True, level=0.9):
    """count periods, so a loop is seamless."""
    t = np.sin(2 * np.pi * np.arange(period * count) / period) * level
    return (t * 32767).round().astype("i2") if wide else (t * 127).round().astype("i1")


def thump(n=600, wide=False):
    """An attack with a fast decay."""
    t = np.sin(np.arange(n) * 0.7) * np.exp(-np.arange(n) / 90)
    return (t * 32000).round().astype("i2") if wide else (t * 125).round().astype("i1")


# ---- Measuring ----
WRITERS = {"mod": mod, "xm": xm, "s3m": s3m, "it": it, "mtm": mtm, "stm": stm, "669": ntk669, "uni": uni, "dsm": dsm}
ROW = 0.12                                      # Seconds of a row at speed 6 and tempo 125
AMIGA = 8287 / 8363                             # Pitch of an Amiga in PAL countries


def song(cells, title="Test tune", rows=64, **more):
    return dict(title=title, channels=4, speed=6, tempo=125, order=[0], patterns=[(rows, cells)]) | more


def save(name, data, ext=None):
    WORK.mkdir(parents=True, exist_ok=True)
    path = WORK / f"xmp-{name}.{ext or name.split('-')[0]}"
    path.write_bytes(data)
    return path


def play(path):
    pcm, fields = decode(path)
    check(int(fields["frames"]) == len(pcm), f"{path.name}: {fields['frames']} frames announced, {len(pcm)} decoded")
    return pcm.astype("f8") / 2.0 ** 31, fields


def openmpt(path):
    raw = subprocess.check_output([*FF, "-f", "libopenmpt", "-sample_rate", str(RATE), "-i", str(path), "-f", "f32le", "-"])
    return np.frombuffer(raw, "<f4").reshape(-1, 2).astype("f8")


def cut(pcm, start, stop):
    return pcm[round(start * RATE):round(stop * RATE)]


def rms(x):
    return float(np.sqrt(np.mean(np.square(x)) + 1e-30))


def db(x):
    return 20 * np.log10(abs(x) + 1e-15)


def frequency(x):
    n = len(x)
    s = np.log(np.abs(np.fft.rfft(x * np.hanning(n), 4 * n)) + 1e-12)
    k = int(np.argmax(s[8:-1])) + 8
    a, b, c = s[k - 1:k + 2]
    return (k + (a - c) / (2 * (a - 2 * b + c))) * RATE / (4 * n)


def impurity(x, freq):
    """What is left of x in dB after its sine of this frequency is taken away."""
    t = np.arange(len(x)) * 2 * np.pi * freq / RATE
    base = np.stack([np.sin(t), np.cos(t), np.ones(len(x))], 1)
    rest = x - base @ np.linalg.lstsq(base, x, rcond=None)[0]
    return db(rms(rest) / rms(x))


def near(value, expected, tolerance, what):
    check(abs(value - expected) <= tolerance, f"{what}: {value:.5g}, expected {expected:.5g} within {tolerance:g}")


# ---- Checks ----
def pitch(kind, writer):
    """Notes, onsets, level, title and length."""
    tone, hit = Sample(sine(32, 64, False), loop=(0, 2048)), Sample(thump())
    notes, rows = {0: 60, 16: 67, 32: 55, 48: 72}, (0, 3, 8, 13, 24, 40, 63)
    first = {(r, 0): (n, 1, None, 0, 0) for r, n in notes.items()}
    second = {(r, 0): (60, 2, None, 0, 0) for r in rows}
    path = save(f"pitch-{writer.__name__}", writer(song(first, order=[0, 1], patterns=[(64, first), (64, second)]), [tone, hit]), kind)
    pcm, fields = play(path)
    for mode in (fields, info(path, "probe")):
        check((mode["codec"], mode["title"]) == (kind.upper(), "Test tune"), f"tags {mode}")
        check((mode["rate"], mode["channels"], mode["bits"]) == (str(RATE), "2", "24"), f"format {mode}")
    row = 6 * 2.5 / 78 if kind == "669" else ROW
    near(len(pcm) / RATE, 128 * row, 0.001, "length")
    base = 8363 / 32 * (AMIGA if kind in ("mod", "mtm") else 1)
    worst = 0
    for r, note in notes.items():
        got = frequency(cut(pcm, (r + 2) * row, (r + 15) * row).sum(1))
        worst = max(worst, abs(1200 * np.log2(got / base) - 100 * (note - 60)))
    check(worst < 1, f"pitch off by {worst:.2f} cents")
    level, late = np.abs(pcm).sum(1), 0
    for r in rows[1:]:
        at = round((64 + r) * row * RATE)
        part = level[at - 200:at + 400]
        late = max(late, abs(int(np.argmax(part > 0.05 * part.max())) - 200))
    check(late <= 12, f"an onset is off by {late} frames")
    return f"{worst:.2f} cents, onsets within {late} frames"


def one_note(note=60, **more):
    return song({(0, 0): (note, 1, None, 0, 0)}, **more)


def loops():
    """Whole waves in loops as short as 8 samples stay pure sines, forward and back and forth."""
    worst, wide_worst = -200, -200
    for wide in (False, True):
        for kind in ("mod", "xm", "s3m", "it", "uni", "dsm"):
            for bidi in (False, True):
                if wide and kind == "mod" or bidi and kind not in ("xm", "it", "uni"):
                    continue
                for size in (8, 16, 30, 254):
                    # Impulse Tracker plays the last sample twice, the others the first one too.
                    period = 2 * size - (kind == "it") if bidi else size
                    k = np.arange(size) + (0.5 if bidi and kind != "it" else 0)
                    wave = np.round(np.cos(2 * np.pi * k / period) * (30000 if wide else 120)).astype("i2" if wide else "i1")
                    path = save(f"loop-{kind}", WRITERS[kind](one_note(rows=16), [Sample(wave, loop=(0, size), bidi=bidi)]), kind)
                    rest = impurity(cut(play(path)[0].sum(1), 0.2, 1.2), 8363 * (AMIGA if kind == "mod" else 1) / period)
                    check(rest < (-70 if wide else -48), f"{kind} loop of {size}, bidi {bidi}, 16 bit {wide}: {rest:.1f} dB")
                    worst, wide_worst = (worst, max(wide_worst, rest)) if wide else (max(worst, rest), wide_worst)
    return f"distortion {worst:.0f} dB with 8 bits, {wide_worst:.0f} dB with 16"


def sustain():
    """IT: the sustain loop until note off, then the rest of the sample with its own loop."""
    a, b = sine(32, 32, True, 0.8), sine(16, 32, True, 0.4)
    tone = Sample(np.concatenate([a, b]), sustain=(0, len(a)), loop=(len(a), len(a) + len(b)), fadeout=0)
    cells = {(0, 0): (60, 1, None, 0, 0), (32, 0): ("off", 0, None, 0, 0)}
    pcm, _ = play(save("sustain", it(song(cells), [tone], nna=0), "it"))
    x = pcm.sum(1)
    near(frequency(cut(x, 1, 3.7)), 8363 / 32, 0.05, "in the sustain loop")
    near(frequency(cut(x, 4.2, 7)), 8363 / 16, 0.05, "after note off")
    near(db(rms(cut(x, 4.2, 7)) / rms(cut(x, 1, 3.7))), -6.02, 0.1, "level after note off")


def interpolation():
    """A tone near the top of a slow sample: images of it must stay low."""
    out = []
    for kind, wide in (("it", True), ("mod", False)):
        level = {}
        for part in (0.1, 0.25, 0.35):
            n = 4000
            wave = np.sin(2 * np.pi * np.round(part * n) / n * np.arange(n)) * 0.9
            wave = np.round(wave * (32767 if wide else 127)).astype("i2" if wide else "i1")
            path = save(f"images-{kind}", WRITERS[kind](one_note(rows=16), [Sample(wave, loop=(0, n))]), kind)
            level[part] = impurity(cut(play(path)[0].sum(1), 0.2, 1.2), 8363 * part * (AMIGA if kind == "mod" else 1))
        check(level[0.1] < (-65 if wide else -45) and level[0.25] < (-50 if wide else -42) and level[0.35] < -25, f"{kind}: images {level}")
        out.append(f"{kind} " + " ".join(f"{v:.0f}" for v in level.values()))
    return "images at 0.1, 0.25 and 0.35 of the rate: " + ", ".join(out) + " dB"


def separation():
    """Amiga modules are not fully left and right, others keep their positions."""
    tone = Sample(sine(32, 64, False), loop=(0, 2048))
    left = play(save("sides", mod(one_note(rows=16), [tone]), "mod"))[0]
    right = play(save("sides", mod(song({(0, 1): (60, 1, None, 0, 0)}, rows=16), [tone]), "mod"))[0]
    ratio = rms(left[:, 0]) / rms(left[:, 1])
    near(ratio, 4, 0.1, "left to right of the first Amiga channel")
    near(rms(right[:, 1]) / rms(right[:, 0]), 4, 0.1, "right to left of the second")
    hard = play(save("sides", it(one_note(rows=16, pans=[0, 32, 32, 32]), [tone]), "it"))[0]
    check(rms(hard[:, 1]) < 1e-6, "IT channel at the left is heard at the right")
    middle = play(save("sides", it(one_note(rows=16), [tone]), "it"))[0]
    check(np.array_equal(middle[:, 0], middle[:, 1]), "a channel in the middle differs")
    return f"Amiga channels {db(ratio):.1f} dB apart"


def ramps():
    """Notes that start, stop, change their volume and are replaced do not click."""
    tone = Sample(sine(64, 64, True), loop=(0, 4096))
    cells = {(0, 0): (60, 1, None, 0, 0), (5, 0): (None, 0, 8, 0, 0), (9, 0): (None, 0, 64, 0, 0), (13, 0): (62, 1, None, 0, 0),
             (18, 0): ("off", 0, None, 0, 0), (21, 0): (60, 1, 1, 0, 0), (25, 0): (60, 1, 64, 0, 0)}
    worst = 0
    for kind in ("s3m", "it", "xm"):
        x = play(save(f"ramps-{kind}", WRITERS[kind](song(cells, rows=32), [tone]), kind))[0].sum(1)
        bend = np.abs(np.diff(x, 2))
        steady = bend[round(0.2 * RATE):round(0.5 * RATE)].max()
        worst = max(worst, bend.max() / steady)
        # A hard cut would be a step of up to the peak: about 800 times the bend of the wave.
        check(bend.max() < 70 * steady, f"{kind}: click of {bend.max() / steady:.0f} at {bend.argmax() / RATE:.3f} s")
    return f"at most {worst:.0f} times the curvature of the wave, a hard cut has 800"


def limiter():
    """Too many loud channels: the level goes down, nothing is clipped."""
    tones = [Sample(sine(32, 64, True, 0.99), loop=(0, 2048))]
    cells = {(0, c): (60, 1, 64, 0, 0) for c in range(16)}
    x, _ = play(save("limit", it(song(cells, channels=16, mix=128), tones), "it"))
    peak, rest = np.abs(x).max(), impurity(cut(x[:, 0], 1, 6), 8363 / 32)
    check(0.5 < peak <= 1 and rest < -50, f"peak {peak:.3f}, distortion {rest:.1f} dB")
    return f"peak {peak:.2f}, distortion {rest:.0f} dB"


def it_filter():
    """Response of the resonant filter to noise against libopenmpt."""
    noise = Sample((np.random.default_rng(1).uniform(-1, 1, 60000) * 20000).astype("i2"), rate=44100)
    lines, worst = [], 0
    for cutoff, resonance in ((127, 127), (100, 0), (80, 60), (60, 127), (40, 100), (20, 0)):
        noise.more = dict(cutoff=cutoff, resonance=resonance)
        path = save("filter", it(one_note(rows=12), [noise], nna=0), "it")
        spectra = []
        for x in (play(path)[0], openmpt(path)):
            f = np.lib.stride_tricks.sliding_window_view(cut(x.sum(1), 0.1, 1.2), 2048)[::512] * np.hanning(2048)
            power = (np.abs(np.fft.rfft(f)) ** 2).mean(0)
            spectra.append(np.array([power[a:b].mean() for a, b in zip((4, 8, 16, 32, 64, 128, 256), (8, 16, 32, 64, 128, 256, 512))]))
        diff = 10 * np.log10(spectra[0] / spectra[1])
        loud = spectra[1] > spectra[1].max() * 1e-5
        worst = max(worst, np.ptp(diff[loud]))
        check(worst < 2, f"cutoff {cutoff}, resonance {resonance}: {np.round(diff, 1)} dB")
    return f"within {worst:.1f} dB in {len(spectra[0])} bands"


def lengths():
    """A song that ends has its own length. One that jumps back plays twice and fades."""
    tone, out = Sample(sine(32, 64, False), loop=(0, 2048)), []
    cells = {(0, 0): (60, 1, None, 0, 0)}
    for kind, jump in (("mod", 11), ("xm", 11), ("s3m", 2), ("it", 2), ("mtm", 11)):
        w = WRITERS[kind]
        plain = [(64, cells), (32, cells)]
        pcm, _ = play(save(f"length-{kind}", w(song({}, order=[0, 1, 0], patterns=plain), [tone]), kind))
        near(len(pcm) / RATE, 160 * ROW, 0.001, f"{kind}: song with an end")
        check(rms(pcm[-300:]) < 0.02 and rms(pcm[-20000:-10000]) > 0.05, f"{kind}: the end")
        back = [(64, cells), (32, {**cells, (31, 1): (None, 0, None, jump, 1)})]
        pcm, _ = play(save(f"length-{kind}", w(song({}, order=[0, 1], patterns=back), [tone]), kind))
        near(len(pcm) / RATE, 128 * ROW + 8, 0.001, f"{kind}: song with a loop")
        near(db(rms(pcm[-round(4.2 * RATE):-round(3.8 * RATE)]) / rms(pcm[:RATE])), -12, 1.5, f"{kind}: fade")
        out.append(kind)
    return ", ".join(out)


def containers():
    """The same song packed with gzip, and inside a package of Unreal."""
    tone = Sample(sine(32, 64, False), loop=(0, 2048))
    data = it(one_note(rows=16), [tone])
    plain, _ = play(save("plain", data, "it"))
    packed, fields = play(save("packed", gzip.compress(data), "it"))
    check(np.array_equal(plain, packed) and fields["title"] == "Test tune", "gzip")
    for kind, writer in ((b"it", it), (b"s3m", s3m), (b"xm", xm), (b"mod", mod)):
        path = save(f"package-{kind.decode()}", umx(writer(one_note(rows=16), [tone]), kind), "umx")
        pcm, fields = play(path)
        check(fields["title"] == info(path, "probe")["title"] == "Test tune", f"title in a package: {fields}")
        near(frequency(cut(pcm.sum(1), 0.2, 1.5)), 8363 / 32 * (AMIGA if kind == b"mod" else 1), 0.05, "pitch in a package")


def effects(kind):
    """Random songs with the usual effects against libopenmpt, row by row."""
    amiga = kind in ("mod", "xm")
    if amiga:
        table = {"arpeggio": (0, (0x37, 0x47, 0x5c)), "up": (1, (1, 4, 9)), "down": (2, (1, 4, 9)), "glide": (3, (4, 16, 40)),
                 "vibrato": (4, (0x34, 0x62, 0x48)), "slide": (10, (0x04, 0x20, 0x01)), "offset": (9, (1, 3)), "volume": (12, (10, 40, 64)),
                 "retrig": (14, (0x92, 0x93)), "cut": (14, (0xc2, 0xc4)), "delay": (14, (0xd2, 0xd3)), "tremolo": (7, (0x34, 0x57)),
                 "fine": (14, (0x13, 0x25, 0xa3, 0xb2))}
    else:
        table = {"arpeggio": (10, (0x37, 0x47, 0x5c)), "up": (6, (1, 4, 9)), "down": (5, (1, 4, 9)), "glide": (7, (4, 16, 40)),
                 "vibrato": (8, (0x34, 0x62, 0x48)), "slide": (4, (0x04, 0x20, 0x01)), "offset": (15, (1, 3)), "fine": (4, (0x3f, 0xf2)),
                 "retrig": (17, (0x02, 0x03)), "cut": (19, (0xc2, 0xc4)), "delay": (19, (0xd2, 0xd3)), "tremolo": (18, (0x34, 0x57)),
                 "finer": (6, (0xf3, 0xe5))}
    wide, rnd, out = kind != "mod", np.random.default_rng(11), []
    ramp = np.linspace(-0.8, 0.8, 128, endpoint=False)
    sounds = [Sample(sine(32, 64, wide), loop=(0, 2048)),
              Sample((np.tile(ramp, 12) * (32767 if wide else 127)).astype("i2" if wide else "i1"), loop=(512, 1536), volume=50),
              Sample(thump(1600, wide), volume=60)]
    for name, (code, values) in table.items():
        cells = {}
        for r in range(0, 64, 4):
            note = int(rnd.integers(53, 68))
            value = int(rnd.choice(values))
            first = name in ("offset", "delay") or name == "glide" and r > 0
            cells[(r, 0)] = (note, 1 if name == "glide" else 1 + int(rnd.integers(3)), None, code if first else 0, value if first else 0)
            for k in range(1, 4):
                if name not in ("offset", "delay", "volume") or name == "volume" and k == 2:
                    cells[(r + k, 0)] = (None, 0, None, code, value)
        path = save(f"effect-{kind}", WRITERS[kind](song(cells), sounds), kind)
        good = likeness(play(path)[0].sum(1), openmpt(path).sum(1), 64)
        check(min(good) > 0.85 and np.mean(np.array(good) > 0.95) > 0.85, f"{name}: rows are only {np.sort(good)[:6].round(2)} alike")
        out.append((min(good), name))
    return ", ".join(f"{n} {v:.2f}" for v, n in sorted(out)[:4]) + " are the least alike"


def likeness(ours, ref, rows, reach=150):
    """Correlation of every row that is heard, at the best delay. libopenmpt rounds ticks to whole frames, ours do not."""
    out, size = [], 1 << 14
    ref = np.concatenate([np.zeros(reach), ref, np.zeros(len(ours))])
    for row in range(rows):
        i = round((row * ROW + 0.004) * RATE)
        a = ours[i:i + round(0.108 * RATE)]
        b = ref[i:i + len(a) + 2 * reach]
        if rms(a) < 0.01 and rms(b) < 0.01:
            continue
        c = np.fft.irfft(np.fft.rfft(b, size) * np.conj(np.fft.rfft(a, size)))[:2 * reach]
        energy = np.concatenate([[0], np.cumsum(b ** 2)])
        c /= np.sqrt((energy[len(a):len(a) + 2 * reach] - energy[:2 * reach]) * np.sum(a ** 2) + 1e-9)
        out.append(float(c.max()))
    return out


def uni_full(tune, samples):
    return uni(tune, samples, True)


def it_new(tune, samples):
    return it(tune, samples, nna=1)


def busy(writer):
    """Four patterns of notes, volumes and effects for every channel."""
    rnd, patterns = np.random.default_rng(3), []
    more = {} if writer in (mod, ntk669, mtm) else dict(channels=4)
    for _ in range(4):
        cells = {}
        for r in range(64):
            for c in range(4):
                if rnd.random() < 0.3:
                    cells[(r, c)] = (int(rnd.integers(48, 72)), 1 + int(rnd.integers(3)), int(rnd.integers(10, 65)), 0, 0)
                elif rnd.random() < 0.3:
                    cells[(r, c)] = (None, 0, None, int(rnd.choice([1, 2, 4, 10])), int(rnd.integers(1, 0x50)))
        patterns.append((64, cells))
    wide = writer not in (mod, mtm, stm, ntk669)
    tones = [Sample(sine(32, 32, wide, 0.6), loop=(0, 1024)), Sample(thump(900, wide)), Sample(sine(50, 12, wide, 0.5), loop=(100, 600))]
    if writer in (it, it_new):
        tones[0].more, tones[2].more = dict(cutoff=70, resonance=90, fadeout=20), dict(cutoff=100, resonance=30)
        tones[2].bidi = True
    return writer(song({}, order=[0, 1, 2, 3, 1], patterns=patterns, **more), tones)


ALL = WRITERS | {"uni-instruments": uni_full, "it-instruments": it_new}


def seeking(name):
    kind = name.split("-")[0]
    result = stress(save(f"busy-{name}", busy(ALL[name]), kind), 45)
    check(result["worst"] < 1e-6 and result["moved"] == 0, str(result))
    return f"{result['compared']:.0f} frames after jumps are those of playing"


def damage(name):
    """Broken headers, broken patterns, and a cut package."""
    kind = name.split("-")[0]
    data = busy(ALL[name])
    fuzz(save(f"fuzz-{name}", data, kind), 32, 1200)
    fuzz(save(f"fuzz-all-{name}", data, kind), 16, len(data))
    if name == "it":
        fuzz(save("fuzz-package", umx(data), "umx"), 24, 600)


def errors():
    """Files that are no modules, or have nothing to play."""
    for name, data in (("text.mod", b"Not a module. " * 200), ("empty.xm", b""), ("silent.it", it(one_note(rows=16), []))):
        path = WORK / f"xmp-{name}"
        path.write_bytes(data)
        run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True)
        check(run.returncode == 2 and "open failed: " in run.stderr, f"{name}: {run.returncode} {run.stderr[-300:]}")


def bands(x):
    """Loudness in 21 bands, 50 times per second."""
    edges = np.unique(np.geomspace(4, 1000, 22).astype(int))
    f = np.lib.stride_tricks.sliding_window_view(x, 4096)[::952] * np.hanning(4096).astype("f4")
    return np.log10(np.add.reduceat(np.abs(np.fft.rfft(f)) ** 2, edges, axis=1)[:, :-1] + 1e-4)


def similar(ours, theirs):
    """Median over pieces of 2.5 seconds, each at its best delay up to 0.6 seconds: the players differ in some tempos."""
    a, b, out = bands(ours), bands(theirs), []
    for at in range(0, len(a) - 125, 125):
        best = 0
        for lag in range(-30, 31):
            if 0 <= at + lag <= len(b) - 125:
                best = max(best, np.corrcoef(a[at:at + 125].ravel(), b[at + lag:at + lag + 125].ravel())[0, 1])
        out.append(best)
    return float(np.median(out))


def real(kind):
    """20 seconds of up to three modules from the wild, next to libopenmpt."""
    out = []
    for path in sorted((SAMPLES / "xmp" / kind).glob(f"*.{kind}*"))[:3]:
        if path.suffix != f".{kind}":
            path = save(f"real-{path.stem}", path.read_bytes(), kind)       # mmd0 to mmd3
        run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True, errors="replace")
        if "The module has no samples" in run.stderr:
            out.append("has no samples")
            continue
        fields, raw = info(path), WORK / f"xmp-real-{kind}.raw"
        run = subprocess.run([DECODE, "seek", str(path), "0", str(20 * RATE), str(raw)], capture_output=True, text=True)
        check(run.returncode == 0, f"{path.name}: exit {run.returncode} {run.stderr[-300:]}")
        ours = np.fromfile(raw, "<i4").reshape(-1, 2).sum(1) / 2.0 ** 31
        check(rms(ours) > 1e-3 and int(fields["frames"]) > RATE, f"{path.name}: silent or short: {fields['frames']}")
        ref = subprocess.run([*FF, "-f", "libopenmpt", "-sample_rate", str(RATE), "-t", "20", "-i", str(path), "-f", "f32le", "-"], capture_output=True)
        theirs = np.frombuffer(ref.stdout, "<f4").reshape(-1, 2).sum(1)
        if len(theirs) < 4 * RATE:
            out.append("plays")                 # libopenmpt cannot
            continue
        out.append(f"{similar(ours, theirs):.3f}")
        # Its Oktalyzer and DigiBooster players have other levels and echoes than libxmp's.
        check(float(out[-1]) > {"okt": 0.55, "dbm": 0.5}.get(kind, 0.85), f"{path.name}: only {out[-1]} like libopenmpt")
    return ", ".join(out) or "skipped, no real files"


KINDS = "mod xm s3m it mtm 669 med stm amf gdm ult uni asy imf okt stx far ptm dbm mmd nst wow psm mdl umx rtm liq sfx dsm mt2".split()


def cases():
    return ([(f"notes of {k}", partial(pitch, k, w)) for k, w in WRITERS.items()] +
            [("notes of uni with instruments", partial(pitch, "uni", uni_full)), ("loops", loops), ("sustain loop", sustain),
             ("interpolation", interpolation), ("separation", separation), ("ramps", ramps), ("limiter", limiter), ("filter", it_filter),
             ("lengths", lengths), ("gzip and umx", containers), ("errors", errors)] +
            [(f"effects of {k}", partial(effects, k)) for k in ("mod", "xm", "s3m", "it")] +
            [(f"seeks in {k}", partial(seeking, k)) for k in ALL] +
            [(f"damaged {k}", partial(damage, k)) for k in ALL] +
            [(f"real {k}", partial(real, k)) for k in KINDS])
