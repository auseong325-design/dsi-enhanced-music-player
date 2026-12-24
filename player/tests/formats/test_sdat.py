"""DS sequences. Archives, banks, waves and sequences are assembled here. Waves
of a constant value make the output show volume and pan directly, and tuned
waves show the pitch. Expected values follow from the formulas of the driver."""
import importlib.util
import struct
import subprocess
import zlib
from functools import partial

import numpy as np

import test_stream
from common import DECODE, HERE, SAMPLES, SAN, WORK, check, decode, fuzz, info, stress

spec = importlib.util.spec_from_file_location("nds_tables", HERE / "../../formats.twl/sdat/tables.py")
RATE = 47605
TICK = 248                  # Frames of one driver update
CLOCK = 33513982
UNITY = 352                 # Wave timer for one sample per output frame


# --- Builders -----------------------------------------------------------------

def vl(n):
    out = [n & 127]
    while n > 127:
        n >>= 7
        out.append(n & 127 | 128)
    return bytes(out[::-1])


def u24(v):
    return struct.pack("<I", v)[:3]


def note(key, velocity=127, length=48):
    return bytes([key, velocity]) + vl(length)


def wait(n):
    return b"\x80" + vl(n)


def program(n):
    return b"\x81" + vl(n)


def cmd(op, *args):
    return bytes([op, *[a & 255 for a in args]])


def s16(op, *args):
    return bytes([op]) + b"".join(struct.pack("<h", a) for a in args)


def var(op, index, value):
    return bytes([op, index]) + struct.pack("<h", value)


class To:
    """A command with the address of a label."""
    def __init__(self, op, label, *args):
        self.head, self.label = bytes([op, *args]), label


def assemble(items):
    """Bytes, 'label' strings and To objects."""
    at, labels = 0, {}
    for i in items:
        if isinstance(i, str):
            labels[i] = at
        else:
            at += len(i) if isinstance(i, bytes) else len(i.head) + 3
    return b"".join(i if isinstance(i, bytes) else i.head + u24(labels[i.label]) for i in items if not isinstance(i, str))


def tracks(*parts):
    """One list of items per track. The labels of the tracks are t0, t1.."""
    out = [cmd(0xfe, 255, 255)] + [To(0x93, f"t{i}", i) for i in range(1, len(parts))]
    for i, p in enumerate(parts):
        out += [f"t{i}", *p]
    return out


def nds_file(magic, body, blocks=1):
    return magic + struct.pack("<HHIHH", 0xfeff, 0x100, len(body) + 16, 16, blocks) + body


def sseq(items):
    data = assemble(items)
    data += bytes(-len(data) % 4)
    return nds_file(b"SSEQ", b"DATA" + struct.pack("<II", len(data) + 12, 0x1c) + data)


def params(wave=0, archive=0, root=60, adsr=(127, 127, 127, 127), pan=64):
    return struct.pack("<HH6B", wave, archive, root, *adsr, pan)


def split(ends, regions):
    return 17, bytes(ends) + bytes(8 - len(ends)) + b"".join(struct.pack("<H", t) + p for t, p in regions)


def drums(low, regions):
    return 16, bytes([low, low + len(regions) - 1]) + b"".join(struct.pack("<H", t) + p for t, p in regions)


def sbnk(instruments):
    """(type, data) or None per program."""
    at, records, data = 0x3c + 4 * len(instruments), b"", b""
    for i in instruments:
        records += struct.pack("<I", i[0] | (at + len(data)) << 8) if i else bytes(4)
        data += i[1] if i else b""
    body = bytes(32) + struct.pack("<I", len(instruments)) + records + data
    body += bytes(-len(body) % 4)
    return nds_file(b"SBNK", b"DATA" + struct.pack("<I", len(body) + 8) + body)


def swar(waves):
    at, table, data = 0x3c + 4 * len(waves), b"", b""
    for w in waves:
        table += struct.pack("<I", at + len(data))
        data += w
    body = bytes(32) + struct.pack("<I", len(waves)) + table + data
    return nds_file(b"SWAR", b"DATA" + struct.pack("<I", len(body) + 8) + body)


def wave(kind, pcm, timer=UNITY, loop=None):
    """kind 0 or 1 with samples, 2 with (value, index, ADPCM bytes). The loop start is in samples."""
    if kind == 2:
        data, per, first = struct.pack("<hH", pcm[0], pcm[1]) + pcm[2], 8, 1
    else:
        data, per, first = np.asarray(pcm).astype("<i2" if kind else "i1").tobytes(), 2 if kind else 4, 0
    start = (loop or 0) // per + first
    return struct.pack("<BBHHHI", kind, loop is not None, CLOCK // 2 // timer & 0xffff, timer, start, len(data) // 4 - start) + data


def sdat(songs, banks, archives, streams=(), names=None, masks=(0,), order="file"):
    """songs: (file, bank, volume, priority, player) or None. banks: (file, archive numbers)."""
    files, entries = [], []

    def add(data):
        files.append(data)
        return len(files) - 1

    groups = [[] for _ in range(8)]
    for s in songs:
        groups[0].append(s and struct.pack("<HHHBBBBH", add(s[0]), 0, s[1], s[2], s[3], 64, s[4], 0))
    for b, used in banks:
        groups[2].append(struct.pack("<HH4H", add(b), 0, *(list(used) + [0xffff] * 4)[:4]))
    for a in archives:
        groups[3].append(struct.pack("<I", add(a)))
    for m in masks:
        groups[4].append(struct.pack("<HHI", 1, m, 0))
    for s in streams:
        groups[7].append(struct.pack("<IBBBB", add(s), 127, 64, 0, 0) + bytes(4))
    info_block, lists = b"", []
    for g in groups:
        lists.append(0x28 + len(info_block))
        at = lists[-1] + 4 + 4 * len(g)
        info_block += struct.pack("<I", len(g))
        body = b""
        for e in g:
            info_block += struct.pack("<I", at + len(body) if e else 0)
            body += e or b""
        info_block += body
    info_block = b"INFO" + struct.pack("<I8I", 0x28 + len(info_block), *lists) + info_block
    symbols = b""
    if names:
        body, text = struct.pack("<I", len(names)), b""
        at = 0x40 + 4 + 4 * len(names)
        for n in names:
            body += struct.pack("<I", at + len(text) if n else 0)
            text += n.encode("ascii") + b"\0" if n else b""
        empty = 0x40 + len(body) + len(text)
        symbols = body + text
        symbols += bytes(-len(symbols) % 4)
        empty = 0x40 + len(symbols)
        symbols = b"SYMB" + struct.pack("<I8I", 0x44 + len(symbols), 0x40, *[empty] * 7) + bytes(24) + symbols + bytes(4)
    fat_size = 12 + 16 * len(files)
    base = 0x40 + len(symbols) + len(info_block)
    start = base + fat_size
    at = start + 16
    fat, data = b"", b""
    for f in files:
        gap = -(at + len(data)) % 32
        data += bytes(gap)
        fat += struct.pack("<IIII", at + len(data), len(f), 0, 0)
        data += f
    fat = b"FAT " + struct.pack("<II", fat_size, len(files)) + fat
    tail = b"FILE" + struct.pack("<III", len(data) + 16, len(files), 0) + data
    blocks = struct.pack("<8I", 0x40 if names else 0, len(symbols), 0x40 + len(symbols), len(info_block), base, len(fat), start, len(tail))
    whole = 0x40 + len(symbols) + len(info_block) + len(fat) + len(tail)
    return (b"SDAT" + struct.pack("<HHIHH", 0xfeff, 0x100, whole, 0x40, 4 if names else 3) + blocks + bytes(16)
            + symbols + info_block + fat + tail)


def psf(version, program_data, reserved=b"", tags="", level=6):
    packed = zlib.compress(program_data, level) if program_data else b""
    out = b"PSF" + bytes([version]) + struct.pack("<III", len(reserved), len(packed), zlib.crc32(packed)) + reserved + packed
    return out + (b"[TAG]" + (tags if isinstance(tags, bytes) else tags.encode()) if tags else b"")


# --- Expected values ------------------------------------------------------------

def level(x):
    return -32768 if x == 0 else max(-722, round(400 * np.log10(x / 127)))


def gain(db10):
    return 0.0 if db10 <= -723 else 10 ** (db10 / 200)


ATTACK = [0x00, 0x01, 0x05, 0x0e, 0x1a, 0x26, 0x33, 0x3f, 0x49, 0x54, 0x5c, 0x64, 0x6d, 0x74, 0x7b, 0x7f, 0x84, 0x89, 0x8f]


def slope(x):
    return 0xffff if x == 127 else 0x3c00 if x == 126 else 2 * x + 1 if x < 50 else 0x1e00 // (126 - x)


def envelope(adsr, held, count):
    """0.1 dB per update, released after so many of them. None once it is over."""
    a, d, s, r = adsr
    env, state, out = -92544, "a", []
    for t in range(count):
        if t >= held:
            state = "r"
        if state == "a":
            env = -((-env * (ATTACK[127 - a] if a >= 109 else 255 - a)) >> 8)
            if env == 0:
                state = "d"
        elif state == "d":
            env -= slope(d)
            if env <= level(s) * 128:
                env, state = level(s) * 128, "s"
        elif state == "r":
            env -= slope(r)
            if env >> 7 <= -723:
                break
        out.append(env >> 7)
    return out + [None] * (count - len(out))


FLAT = 16000        # The value of constant waves
DC = wave(1, [FLAT] * 64, loop=0)


def simple(items, bank=None, waves=None, volume=127, priority=64, mask=0):
    """An archive with one song. Program 0 is a constant wave."""
    bank = bank or [(1, params())]
    return sdat([(sseq(items), 0, volume, priority, 0)], [(sbnk(bank), [0])], [swar(waves or [DC])], masks=(mask,))


def play(name, data, check_seek=True):
    path = WORK / name
    path.write_bytes(data)
    ours, fields = decode(path)
    check(int(fields["rate"]) == RATE and int(fields["channels"]) == 2 and int(fields["frames"]) == len(ours), str(fields))
    if check_seek:
        seek = stress(path, 14)
        check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    return ours >> 16


def near(value, want, slack, text):
    check(abs(value - want) <= slack, f"{text}: {value}, expected {want:.2f}")


def at_tick(pcm, t):
    """Volume of an update: the glide to it ends where the next one starts."""
    return pcm[min(len(pcm) - 1, (t + 1) * TICK)]


# Tempo 240 makes one step of the sequence one update.
FAST = s16(0xe1, 240)


# --- Cases ------------------------------------------------------------------------

def envelopes():
    shapes = [(127, 127, 127, 127), (100, 60, 100, 100), (60, 100, 64, 110), (0, 40, 90, 60), (120, 126, 30, 90),
              (109, 49, 0, 126), (127, 50, 127, 20), (110, 125, 64, 0)]
    worst = 0
    for i, adsr in enumerate(shapes):
        pcm = play(f"env{i}.sdat", simple([FAST, note(60, 127, 300), cmd(0xff)], [(1, params(adsr=adsr))]), i == 1)
        # A release of more than ten seconds fades out with the song.
        want = envelope(adsr, 300, len(pcm) // TICK if None in envelope(adsr, 300, 2200) else 300)
        for t, db in enumerate(want):
            value = FLAT / 2 * gain(db) if db is not None else 0
            got = at_tick(pcm, t)
            worst = max(worst, abs(got[0] - value))
            check(abs(got[0] - value) <= 2 + value / 1000 and got[0] == got[1], f"{adsr} update {t}: {got}, expected {value:.1f}")
    return f"{len(shapes)} shapes, off by at most {worst:.1f} of {FLAT // 2}"


def volumes():
    """Velocity, volume, expression, master, song volume and pan add up in dB."""
    items, want = [FAST], []
    for velocity, vol, expr, master, pan in ((127, 127, 127, 127, 64), (64, 127, 127, 127, 64), (127, 90, 100, 127, 0),
                                             (100, 110, 127, 60, 127), (127, 127, 33, 127, 100), (1, 127, 127, 127, 64),
                                             (127, 0, 127, 127, 64), (127, 127, 127, 127, 32)):
        items += [cmd(0xc1, vol), cmd(0xd5, expr), cmd(0xc2, master), cmd(0xc0, pan), note(60, velocity, 20)]
        db = sum(map(level, (velocity, vol, expr, master, 100)))
        want.append((FLAT * gain(db) * (128 - pan) / 128, FLAT * gain(db) * pan / 128))
    pcm = play("volumes.sdat", simple(items + [cmd(0xff)], volume=100))
    for i, w in enumerate(want):
        got = pcm[(i * 20 + 10) * TICK]
        check(np.abs(got - w).max() <= 1.5, f"note {i}: {got}, expected {w}")
    # Changes inside a note glide over one update.
    pcm = play("glide.sdat", simple([FAST, cmd(0xc7, 0), note(60, 127, 40), wait(10), cmd(0xc1, 60), wait(10), cmd(0xc0, 0), wait(30), cmd(0xff)]))
    check(np.abs(np.diff(pcm[TICK:35 * TICK].astype("i4"), axis=0)).max() < 60, "volume steps")
    near(pcm[15 * TICK, 0], FLAT / 2 * gain(level(60)), 1.5, "volume")
    near(pcm[25 * TICK, 0], FLAT * gain(level(60)), 1.5, "pan left")
    return f"{len(want)} settings"


KERNEL = None


def interpolated(line, step, frames, table):
    """The filter of the mixer on a padded line of samples, in whole numbers."""
    global KERNEL
    if KERNEL is None:
        module = importlib.util.module_from_spec(spec)
        import contextlib
        import io
        with contextlib.redirect_stdout(io.StringIO()):
            spec.loader.exec_module(module)
        KERNEL = [np.array(module.kernel(c)) for c in module.CUTOFF]
    pos = np.arange(frames, dtype="i8") * step
    index = pos >> 23
    padded = np.concatenate([np.zeros(7, "i8"), np.asarray(line, "i8")])
    window = padded[index[:, None] + np.arange(8)]
    return (window * KERNEL[table][pos >> 16 & 127]).sum(1)


def looped(line, start, count):
    line = np.asarray(line, "i8")
    if start is None:
        return np.concatenate([line, np.zeros(max(0, count - len(line)), "i8")])
    at = np.arange(count)
    return line[np.where(at < len(line), at, start + (at - start) % (len(line) - start))]


def waves_exact():
    """Every wave type with and without a loop, at several rates, to the bit."""
    rnd = np.random.default_rng(5)
    adpcm = rnd.integers(0, 256, 800, "u1").tobytes()
    done = 0
    lines = {0: rnd.integers(-128, 128, 1600), 1: rnd.integers(-20000, 20000, 1600), 2: (-700, 20, adpcm)}
    for kind, data in lines.items():
        line = data * 256 if kind == 0 else data if kind == 1 else test_stream.ima(adpcm, -700, 20, 1600)
        for loop in (None, 0, 800):
            for timer, table in ((352, 0), (1000, 0), (300, 1), (176, 2), (100, 3), (20, 3)):
                name = f"wave{kind}{'n' if loop is None else loop}-{timer}.sdat"
                pcm = play(name, simple([FAST, note(60, 127, 40), cmd(0xff)], waves=[wave(kind, data, timer, loop)]), timer in (1000, 100))
                step = (UNITY << 23) // timer
                frames = min(39 * TICK, len(pcm))
                value = interpolated(looped(line, loop, (frames * step >> 23) + 8), step, frames, table)
                # Full volume in the middle: a quarter in Q14, then down to 16 bits.
                want = np.clip(((value * 8192 >> 16) + 1024) >> 11, -24576, 24576)
                got = pcm[:frames, 0]
                check(np.array_equal(got, want), f"{name} differs from frame {np.argmax(got != want)}: {got[got != want][:3]} {want[got != want][:3]}")
                done += 1
    return f"{done} waves equal"


TONE = np.round(20000 * np.sin(2 * np.pi * np.arange(64) / 64))


def pitch(pcm, first, count):
    """Frequency from the zero crossings, in Hz."""
    x = pcm[first:first + count, 0].astype("f8")
    up = np.flatnonzero((x[:-1] < 0) & (x[1:] >= 0))
    exact = up + x[up] / (x[up] - x[up + 1])
    return (len(exact) - 1) * CLOCK / 704 / (exact[-1] - exact[0])


def cents(a, b):
    return 1200 * np.log2(a / b)


def pitches():
    base = CLOCK / 2 / 1024 / 64        # The tone at its root key
    tone = [wave(1, TONE, 1024, 0)]
    settings = [(60, []), (72, []), (47, []), (100, []), (24, []), (60, [cmd(0xc4, 64)]), (60, [cmd(0xc5, 12), cmd(0xc4, -128)]),
                (60, [cmd(0xc4, 0), cmd(0xc3, 7)]), (60, [cmd(0xc3, -12)])]
    shift = [0, 12, -13, 40, -36, 64 * 128 // 128 / 64, -12, 7, -12]
    items = [FAST]
    for key, extra in settings:
        items += [*extra, note(key, 127, 100)]
    pcm = play("pitch.sdat", simple(items + [cmd(0xff)], waves=tone))
    worst = 0
    for i, s in enumerate(shift):
        off = cents(pitch(pcm, (i * 100 + 5) * TICK, 90 * TICK), base * 2 ** (s / 12))
        worst = max(worst, abs(off))
        check(abs(off) < 0.5, f"note {i} is off by {off:.2f} cents")
    return f"{len(shift)} notes within {worst:.2f} cents"


def slides():
    """Sweep, portamento with and without time, tie and vibrato."""
    base = CLOCK / 2 / 1024 / 64
    tone = [wave(1, TONE, 1024, 0)]

    def expect(pcm, tick, semitones, text, slack=6.0):
        off = cents(pitch(pcm, int((tick - 3) * TICK), 6 * TICK), base * 2 ** (semitones / 12))
        check(abs(off) < slack, f"{text} at update {tick}: off by {off:.1f} cents")

    # A sweep of 12 semitones down to the note, over its length.
    pcm = play("sweep.sdat", simple([FAST, s16(0xe3, 768), note(60, 127, 200), cmd(0xff)], waves=tone))
    for t in (20, 60, 100, 180):
        expect(pcm, t, 12 * (200 - t) / 200, "sweep")
    # With a time: 32 * 32 * 768 >> 11 = 384 updates, whatever the length.
    pcm = play("porta.sdat", simple([FAST, cmd(0xcf, 32), cmd(0xc9, 48), note(60, 127, 500), note(72, 127, 500), cmd(0xff)], waves=tone))
    for t, s in ((30, -12 * (384 - 30) / 384), (200, -12 * 184 / 384), (450, 0), (500 + 100, 12 - 12 * 284 / 384), (990, 12)):
        expect(pcm, t, s, "portamento")
    # Tied notes change the pitch without a new attack.
    pcm = play("tie.sdat", simple([FAST, cmd(0xc8, 1), note(60, 127, 100), note(67, 127, 100), cmd(0xc8, 0), wait(50), cmd(0xff)],
                                  [(1, params(adsr=(60, 127, 127, 127)))], tone))
    expect(pcm, 90, 0, "first tied note")
    expect(pcm, 150, 7, "second tied note")
    check(np.abs(pcm[100 * TICK:104 * TICK]).max() > 9000, "the tied note starts again")
    check(np.abs(pcm[203 * TICK:]).max() == 0, "the tied note goes on")
    # Vibrato of one semitone: 32 << 6 of 32768 per update is one round in 16.
    pcm = play("vibrato.sdat", simple([FAST, cmd(0xca, 127), cmd(0xcb, 2), s16(0xe0, 50), note(60, 127, 700), cmd(0xff)], waves=tone))
    expect(pcm, 40, 0, "before the vibrato", 1.0)
    for t in (64, 192, 320):        # 256 updates a round
        s = np.sin(2 * np.pi * t / 256) * 127 * 127 * 64 / 16384 / 64
        expect(pcm, 50 + t, s, "vibrato")
    # The same for volume and pan, on a constant wave.
    pcm = play("tremolo.sdat", simple([FAST, cmd(0xc1, 100), cmd(0xca, 127), cmd(0xcb, 2), cmd(0xcc, 1), cmd(0xcd, 2), note(60, 127, 300), cmd(0xff)]))
    near(at_tick(pcm, 192)[0], FLAT / 2 * gain(level(100) - int(2 * 127 * 127 * 60 / 16384) - 1), 20, "tremolo")
    pcm = play("panning.sdat", simple([FAST, cmd(0xca, 127), cmd(0xcb, 2), cmd(0xcc, 2), note(60, 127, 300), cmd(0xff)]))
    near(at_tick(pcm, 64)[1], FLAT * (64 + 63) / 128, 2, "auto pan")
    near(at_tick(pcm, 192)[0], FLAT * (64 + 64) / 128, 2, "auto pan")


LEVELS = [127, 100, 80, 64, 50, 40, 32, 25]


def velocities(pcm, ticks, step=10):
    """The velocities that make the levels in the middle of every slot."""
    table = np.array([FLAT / 2 * gain(level(v)) for v in range(128)])
    out = []
    for i in range(ticks):
        v = pcm[(i * step + step // 2) * TICK, 0]
        out.append(int(np.argmin(np.abs(table - v))) if v > 3 else 0)
    return out


def commands():
    """Every note is ten updates of a constant wave. Its velocity tells which one it is."""
    n = lambda v: note(60, v, 10)
    tests = {
        "call": ([n(100), To(0x95, "sub"), n(60), To(0x95, "sub"), cmd(0xff), "sub", n(80), n(70), cmd(0xfd)], [100, 80, 70, 60, 80, 70]),
        "loop": ([cmd(0xd4, 3), n(100), cmd(0xd4, 2), n(50), cmd(0xfc), cmd(0xfc), n(90), cmd(0xff)], [100, 50, 50] * 3 + [90]),
        "variables": ([var(0xb0, 3, 50), var(0xb1, 3, 20), var(0xb2, 3, 5), b"\xa1" + cmd(0x80, 3), n(100), var(0xb3, 3, 2),
                       var(0xb4, 3, 13), var(0xb5, 3, 2), b"\xa1" + cmd(0xc1, 3), n(127), var(0xb5, 3, -1), b"\xa1" + cmd(0xc1, 3),
                       n(127), cmd(0xff)], None),
        "compare": ([var(0xb0, 0, 5)] + [x for op, value in ((0xb8, 5), (0xb8, 4), (0xb9, 5), (0xb9, 6), (0xba, 4), (0xba, 5), (0xbb, 5),
                    (0xbb, 4), (0xbc, 6), (0xbc, 5), (0xbd, 4), (0xbd, 5))
                    for x in (var(op, 0, value), b"\xa2" + n(100), n(50))] + [cmd(0xff)], [100, 50, 50] * 6),
        "conditional jump": (["again", n(100), var(0xb1, 0, 1), var(0xbc, 0, 3), To(0xa2, "again", 0x94), n(50), cmd(0xff)], [100] * 4 + [50]),
        "defaults": ([var(0xb8, 15, -1), b"\xa2" + n(100), var(0xb8, 16, -1), b"\xa2" + n(90), cmd(0xd6, 0), n(80), cmd(0xff)], [100, 90, 80]),
        "chord": ([cmd(0xc7, 0), n(40), wait(10), n(60), wait(10), n(80), wait(10), cmd(0xff)], [40, 60, 80]),
        "no length": ([cmd(0xd3, 126), note(60, 100, 0), cmd(0xff)], None),
    }
    for name, (items, want) in tests.items():
        pcm = play(f"cmd-{name.replace(' ', '-')}.sdat", simple([FAST, *items]), name in ("loop", "chord"))
        if name == "variables":
            # 65 updates of rest, then 65 * 2 / 13 << 2 = 40, and half of it.
            check(not pcm[:65 * TICK].any() and pcm[65 * TICK + 300].any(), "rest from a variable")
            check(velocities(pcm[75 * TICK:], 2) == [40, 20], f"{velocities(pcm[75 * TICK:], 2)}")
        elif want:
            got = velocities(pcm, len(want))
            check(got == want, f"{name}: {got}, expected {want}")
            check(len(pcm) <= (len(want) * 10 + 3) * TICK, f"{name}: length {len(pcm) / TICK}")
    # Random values stay inside their range and use all of it.
    items = [FAST]
    for _ in range(200):
        items += [b"\xa0" + s16(0xc1, 60, 70), n(127)]
    got = velocities(play("random.sdat", simple(items + [cmd(0xff)])), 200)
    check(set(got) == set(range(60, 71)), f"random values {sorted(set(got))}")
    pcm = play("waits.sdat", simple([FAST, note(60, 100, 0), note(60, 50, 10), cmd(0xff)], waves=[wave(1, [FLAT] * 5000)]))
    ends = np.flatnonzero(pcm[:, 0] > 100)
    check(abs(ends[0]) < 10 and 5000 < pcm.shape[0] < 5000 + 14 * TICK, f"a note without a length: {len(pcm)} frames")
    return f"{len(tests) + 2} programs"


def timing():
    """Tempo 100 moves the sequence 100 / 240 steps per update."""
    items = [s16(0xe1, 100)]
    for i in range(20):
        items += [note(60, 100, 6), wait(6)]
    pcm = play("tempo.sdat", simple(items + [cmd(0xff)]))
    on = np.flatnonzero((pcm[1:, 0] > 2000) & (pcm[:-1, 0] <= 2000)) + 1
    # The counter starts with one step. Step k runs when 240 + 100 t >= 240 (k + 1).
    want = [-(-240 * 12 * i // 100) * TICK for i in range(20)]
    check(len(on) >= 19 and np.abs(on[-19:] - want[1:]).max() < 6, f"{on[:4]} {want[:5]}")
    return f"{len(on)} notes on time"


def regions():
    flat = [wave(1, [2000 * (i + 1)] * 64, loop=0) for i in range(6)]
    bank = [split([40, 60, 80, 127], [(1, params(i)) for i in range(4)]),
            drums(30, [(1, params(5)), (1, params(4, root=31)), (2, params(3)), (3, params(0))]), None, (1, params(5, 1)), (5, params())]
    items, want = [FAST], []
    for prog, key, value in ((0, 0, 1), (0, 40, 1), (0, 41, 2), (0, 60, 2), (0, 80, 3), (0, 81, 4), (0, 127, 4), (1, 30, 6), (1, 31, 5),
                             (1, 29, 0), (1, 34, 0), (2, 60, 0), (3, 60, 6), (4, 60, 0), (99, 60, 0)):
        items += [program(prog), note(key, 127, 10)]
        want.append(1000 * value)
    data = sdat([(sseq(items + [cmd(0xff)]), 0, 127, 64, 0)], [(sbnk(bank), [0, 1])], [swar(flat), swar(flat)])
    pcm = play("regions.sdat", data)
    got = [int(pcm[(i * 10 + 5) * TICK, 0]) for i in range(len(want))]
    check(got == want, f"{got}, expected {want}")
    return f"{len(want)} notes"


def squares():
    bank = [(2, params(d)) for d in range(8)]
    items = [FAST]
    for d in range(8):
        items += [program(d), note(69, 127, 100)]
    pcm = play("square.sdat", simple(items + [cmd(0xff)], bank))
    freq = CLOCK / 2 / 8006 / 8 * 2 ** (9 / 12)
    for d in range(7):
        part = pcm[(d * 100 + 5) * TICK:(d * 100 + 95) * TICK]
        off = cents(pitch(part, 0, len(part)), freq)
        check(abs(off) < 0.5, f"duty {d}: {off:.2f} cents")
        high = (part[:, 0] > part[:, 0].astype("f8").mean() * 0 + (part.max() + part.min()) / 2).mean()
        near(high, (d + 1) / 8, 0.01, f"duty {d}")
        near(part[:, 0].astype("f8").mean(), 0, 250, "constant part")
        # Between the steps the full swing is there: 32767 * 2 / 2.
        near(np.percentile(part[:, 0], 99 if d > 3 else 97) - np.percentile(part[:, 0], 1), 32767, 5000, f"swing of duty {d}")
    check(not pcm[703 * TICK:].any(), "duty 7 is silent")
    # Nothing between the harmonics: the steps are band limited.
    part = pcm[305 * TICK:395 * TICK, 0].astype("f8")
    size = np.abs(np.fft.rfft(part * np.blackman(len(part))))
    f = np.arange(len(size)) * CLOCK / 704 / len(part)
    away = np.abs((f / freq + 0.5) % 1 - 0.5) * freq > 60
    noise = 20 * np.log10(size[away & (f < 15000) & (f > 100)].max() / size.max())
    check(noise < -60, f"aliases at {noise:.1f} dB")
    return f"aliases below {noise:.0f} dB"


def noises():
    lfsr, bits = 0x7fff, []
    for _ in range(40000):
        carry = lfsr & 1
        lfsr = lfsr >> 1 ^ (0x6000 if carry else 0)
        bits.append(-1 if carry else 1)
    # Slow enough to see every bit, then faster than the output.
    pcm = play("noise.sdat", simple([FAST, note(60, 127, 200), note(127, 127, 200), cmd(0xff)], [(3, params())]))
    step = UNITY / 8006
    k = np.arange(5, 1000)
    middle = np.round((k + 1.5) / step + 3.5).astype(int)
    got = np.sign(pcm[middle, 0])
    check(np.array_equal(got, np.array(bits)[k]), "bits of the slow noise")
    near(np.abs(pcm[middle, 0].astype("f8")).mean(), 16383, 2500, "level of the noise")
    fast = pcm[205 * TICK:395 * TICK, 0]
    check(np.abs(fast).min() > 16000 and abs(np.sign(fast).mean()) < 0.03, "fast noise")
    return f"{len(k)} bits"


def lengths():
    """Two rounds of the loop, then the fade. Songs that stop have none."""
    fade = 8 * RATE
    n = lambda v=100, l=10: note(60, v, l)
    tests = {
        "intro": ([[n(l=30), "a", *[n(l=20)] * 5, To(0x94, "a")]], 230),
        "at once": ([["a", n(l=100), To(0x94, "a")]], 200),
        "two tracks": ([["a", n(l=100), To(0x94, "a")], [n(l=20), "b", n(l=150), To(0x94, "b")]], 320),
        "one ends": ([[n(l=10), cmd(0xff)], ["b", n(l=150), To(0x94, "b")]], 300),
        "short pad": ([["a", n(l=2), To(0x94, "a")], ["b", n(l=150), To(0x94, "b")]], 300),
        "endless loop": ([[cmd(0xd4, 0), n(l=120), cmd(0xfc)]], 240),
        "counted": ([[ "a", var(0xb0, 1, 0), "b", n(l=10), var(0xb1, 1, 1), var(0xbc, 1, 4), To(0xa2, "b", 0x94), To(0x94, "a")]], 80),
        "called": ([["a", To(0x95, "s"), To(0x95, "s"), To(0x94, "a"), "s", n(l=30), cmd(0xfd)]], 120),
    }
    for name, (parts, ticks) in tests.items():
        pcm = play(f"len-{name.replace(' ', '-')}.sdat", simple([FAST, *tracks(*parts)]))
        check(len(pcm) == ticks * TICK + fade, f"{name}: {(len(pcm) - fade) / TICK} updates, expected {ticks}")
        middle, whole = pcm[ticks * TICK + fade // 2, 0], pcm[ticks * TICK - 200, 0]
        check(abs(middle - whole / 4) < whole / 30, f"{name}: {middle} in the middle of the fade")
    pcm = play("stops.sdat", simple([FAST, note(60, 127, 100), cmd(0xff)], [(1, params(adsr=(127, 127, 127, 100)))]))
    tail = sum(x is not None for x in envelope((127, 127, 127, 100), 100, 2000))
    check(abs(len(pcm) / TICK - tail) <= 2 and not pcm[-1].any(), f"a song that stops: {len(pcm) / TICK}, expected {tail}")
    # A song that waits for ever.
    pcm = play("waiting.sdat", simple([FAST, n(), wait(100000000), cmd(0xff)]), False)
    near(len(pcm) / RATE, 158, 1, "a song without an end")
    return f"{len(tests) + 2} songs"


def priorities():
    """Sixteen channels: important notes push out others, and the quietest go first."""
    parts = [[cmd(0xc6, 40), cmd(0xc7, 0), *[note(60, 127 if i else 60, 100) for i in range(8)], wait(100), cmd(0xff)] for _ in range(2)]
    late = [cmd(0xc6, 50), wait(20), cmd(0xc7, 0), *[note(60, 30, 80)] * 4, wait(80), cmd(0xff)]
    weak = [cmd(0xc6, 10), wait(40), note(60, 127, 60), cmd(0xff)]
    pcm = play("channels.sdat", simple([FAST, cmd(0xc2, 50), *tracks(*parts, late, weak)]))
    one = FLAT / 2 * gain(level(50))
    before, after, last = (pcm[t * TICK + 100, 0] for t in (10, 30, 60))
    near(before, one * (14 + 2 * gain(level(60))), 20, "sixteen notes")
    near(after, one * (12 + 4 * gain(level(30))), 20, "the quietest are replaced")
    near(last, after, 1, "a weak note finds no channel")
    # The player of the song can keep channels for itself.
    pcm = play("mask.sdat", simple([FAST, cmd(0xc2, 50), cmd(0xc7, 0), *[note(60, 127, 50)] * 6, wait(50), cmd(0xff)], mask=0x0007))
    near(pcm[20 * TICK, 0], one * 3, 6, "three channels")


def loud():
    """Sixteen full voices bend at the top and never wrap."""
    items = [FAST, *tracks(*[[cmd(0xc7, 0), *[note(60, 127, 100)] * 4, wait(100), cmd(0xff)]] * 4)]
    pcm = play("loud.sdat", simple(items, waves=[wave(1, [32767] * 64, loop=0)]))
    check(pcm.max() == 32767 and pcm[500:90 * TICK].min() > 32000, f"{pcm.min()} {pcm.max()}")
    pcm = play("loudmin.sdat", simple(items, waves=[wave(1, [-32768] * 64, loop=0)]))
    check(pcm.min() == -32767 and pcm[500:90 * TICK].max() < -32000, f"{pcm.min()} {pcm.max()}")


def crowd():
    """The short filter of the quiet voices keeps the shape of a tone."""
    tone = [wave(1, TONE / 2, 1024, 0)]
    out = []
    for voices in (8, 16):
        items = [FAST, cmd(0xc2, 45), cmd(0xc7, 0), *[note(60, 127, 200)] * voices, wait(200), cmd(0xff)]
        pcm = play(f"crowd{voices}.sdat", simple(items, waves=tone))
        part = pcm[1000:1000 + 40000, 0].astype("f8")
        size = np.abs(np.fft.rfft(part * np.blackman(len(part)))) ** 2
        top = int(size.argmax())
        out.append(10 * np.log10(size[top - 5:top + 6].sum() / (size.sum() - size[max(0, top - 5):top + 6].sum())))
    check(out[0] > 64 and out[1] > 55, f"{out}")
    return f"tone {out[0]:.0f} dB above the rest with 8 voices, {out[1]:.0f} dB with 16"


def dense(seed=1, bars=24, parts=16, loop=True):
    """A busy song with all kinds of instruments and commands."""
    rnd = np.random.default_rng(seed)
    r = lambda a, b: int(rnd.integers(a, b))
    adpcm = lambda n: (r(-500, 500), r(10, 40), rnd.integers(0, 256, n, "u1").tobytes())
    t = np.arange(4096)
    sound = 9000 * np.sin(t * 2 * np.pi / 64) + 5000 * np.sin(t * 2 * np.pi / 32 + 1) + 3000 * np.sin(t * 2 * np.pi / 16)
    waves = [wave(1, sound, 1024, 0), wave(0, sound / 256, 2095, 1024), wave(2, adpcm(4096), 760, 512), wave(2, adpcm(2048), 1520, None),
             wave(1, rnd.integers(-9000, 9000, 3000), 700, None), wave(0, rnd.integers(-90, 90, 4000), 1047, None)]
    bank = [(1, params(0, adsr=(127, 100, 100, 110))), (1, params(1, adsr=(110, 110, 90, 100))), (1, params(2, adsr=(127, 110, 80, 115))),
            split([50, 70, 127], [(1, params(2, adsr=(120, 100, 90, 110))), (1, params(0, adsr=(127, 90, 70, 105))), (1, params(1))]),
            drums(36, [(1, params(3, root=36 + i, pan=40 + 8 * i)) for i in range(4)] + [(1, params(4, root=40)), (3, params(root=20, adsr=(127, 118, 0, 118)))]),
            (2, params(3, adsr=(127, 100, 90, 110))), (2, params(1, adsr=(127, 110, 60, 110)))]
    out = []
    for i in range(parts):
        prog = 4 if i == 9 else [0, 1, 2, 3, 5, 6][i % 6]
        items = [program(prog), cmd(0xc0, r(20, 108)), cmd(0xc1, r(60, 100)), cmd(0xc6, r(40, 80)), cmd(0xc7, 0)]
        if i % 5 == 1:
            items += [cmd(0xca, r(5, 40)), cmd(0xcb, r(10, 40)), s16(0xe0, r(0, 60))]
        items.append(f"loop{i}")
        for _ in range(bars):
            for _ in range(8):
                kind = r(0, 12)
                key = r(36, 42) if prog == 4 else r(40, 84)
                if kind == 0:
                    items.append(cmd(0xc4, r(-60, 60)))
                if kind == 1:
                    items.append(cmd(0xd5, r(70, 127)))
                if kind == 2:
                    items += [cmd(0xce, 1), cmd(0xcf, r(0, 30))]
                if kind == 3:
                    items.append(cmd(0xce, 0))
                if kind == 4:
                    items.append(b"\xa0" + s16(0xc0, 30, 100))
                items += [note(key, r(60, 127), r(8, 60)), wait(24)]
        items += [To(0x94, f"loop{i}") if loop else cmd(0xff)]
        out.append(items)
    return sdat([(sseq([s16(0xe1, 140), cmd(0xc2, 90), *tracks(*out)]), 0, 110, 64, 0)], [(sbnk(bank), [0])], [swar(waves)], names=["DENSE"])


def busy():
    path = WORK / "dense.sdat"
    pcm = play("dense.sdat", dense(bars=6))
    check(np.abs(pcm).max() > 8000, "level")
    fuzz(path, 40, 600)
    fuzz(path, 24, 1 << 30)
    return f"{len(pcm) / RATE:.1f} s, peak {np.abs(pcm).max()}"


def numbered():
    """Sequences, then streams, without the holes. Names become titles."""
    song = lambda v: (sseq([FAST, note(60, v, 50), cmd(0xff)]), 0, 127, 64, 0)
    stream, pcm = test_stream.strm(2, 2, 9000, 32728, (1016, 9000))
    data = sdat([song(100), None, song(50), None, song(25)], [(sbnk([(1, params())]), [0])], [swar([DC])], [stream],
                ["SEQ_FIRST", "", "SEQ_THIRD", "", ""])
    path = WORK / "many.sdat"
    path.write_bytes(data)
    for i, (velocity, title) in enumerate(((100, "SEQ_FIRST"), (50, "SEQ_THIRD"), (25, ""))):
        ours, fields = decode(f"{path}*{i + 1}")
        check(fields.get("title", "") == title, str(fields))
        check(velocities(ours >> 16, 1) == [velocity], f"song {i + 1}")
        check(info(f"{path}*{i + 1}", "probe").get("title", "") == title, "probe")
    ours, fields = decode(f"{path}*4")
    check(fields["codec"] == "STRM" and info(path, "probe")["songs"] == "4", str(fields))
    check(np.array_equal(ours, test_stream.played(pcm, 32728, (1016, 9000))), "stream")
    check(stress(f"{path}*4")["worst"] == 0, "seek in the stream")
    run = subprocess.run([SAN, "info", f"{path}*5"], capture_output=True, text=True)
    check(run.returncode == 2 and "No such song" in run.stderr, run.stderr)
    fuzz(path, 24, 1500)


def loose():
    """An .sseq with its bank, with an archive beside it, and on its own."""
    items = [FAST, program(1), note(60, 100, 50), note(67, 80, 50), cmd(0xff)]
    bank = sbnk([None, (1, params())])
    song = sseq(items)
    data = sdat([(sseq([note(1), cmd(0xff)]), 0, 127, 64, 0), (song, 0, 127, 64, 0)], [(bank, [0])], [swar([DC])], names=["OTHER", "wanted"])
    root = WORK / "loose"
    want = None
    for name, files in (("bank", {"a.sseq": song, "a.sbnk": bank, "a.swar": swar([DC])}), ("same", {"b.sseq": song, "b.sdat": data}),
                        ("byname", {"wanted.sseq": song + b"\0", "game.sdat": data}), ("contents", {"x.sseq": song, "game.sdat": data})):
        folder = root / name
        folder.mkdir(parents=True, exist_ok=True)
        for file, content in files.items():
            (folder / file).write_bytes(content)
        first = folder / next(iter(files))
        ours, fields = decode(first)
        want = ours if want is None else want
        check(fields["codec"] == "SSEQ" and velocities(ours >> 16, 2, 50) == [100, 80], f"{name}: {velocities(ours >> 16, 2, 50)}")
        check(np.array_equal(ours, want), name)
    (root / "alone").mkdir(exist_ok=True)
    path = root / "alone/s.sseq"
    path.write_bytes(song)
    ours, fields = decode(path)
    freq = CLOCK / 2 / 8006 / 8
    check(abs(cents(pitch(ours, 5 * TICK, 40 * TICK), freq)) < 1 and abs(cents(pitch(ours, 55 * TICK, 40 * TICK), freq * 2 ** (7 / 12))) < 1, "plain tones")
    fuzz(path, 16, 200)


def packed():
    """The same song from an archive, and through NCSF and 2SF with libraries."""
    root = WORK / "packed"
    root.mkdir(exist_ok=True)
    rnd = np.random.default_rng(3)
    filler = [(sseq([note(10 + i), cmd(0xff)]), 0, 127, 64, 0) for i in range(3)]
    items = [s16(0xe1, 200), "a", *[note(50 + 5 * i, 100, 24) for i in range(6)], To(0x94, "a")]
    pcm = rnd.integers(-9000, 9000, 60000)      # Past the window of the unpacker
    bank = [(1, params(1, 1, adsr=(127, 100, 90, 110)))]
    data = sdat(filler + [(sseq(items), 0, 127, 64, 0)], [(sbnk(bank), [0, 1])],
                [swar([wave(1, pcm, 500)]), swar([DC, wave(1, pcm[:30000], 900, 100)])])
    (root / "plain.sdat").write_bytes(data)
    want = decode(f"{root / 'plain.sdat'}*4")[0]
    tags = "title=Lied der Zeit\nartist=\u3042\u3044\ngame=Spiel\ngenre=Game\n_lib=set.ncsflib\nutf8=1\n"
    (root / "set.ncsflib").write_bytes(psf(0x25, data))
    (root / "a.minincsf").write_bytes(psf(0x25, b"", struct.pack("<I", 3), tags))
    (root / "b.ncsf").write_bytes(psf(0x25, data, struct.pack("<I", 3), "title=\u6b4c".encode("shift-jis"), 9))
    (root / "stored.ncsf").write_bytes(psf(0x25, data, struct.pack("<I", 3), "", 0))
    rom = bytearray(rnd.integers(0, 256, 40000, "u1").tobytes())
    rom[8000:8004] = b"SDAT"                    # A false start
    rom += bytes(-len(rom) % 512) + data
    (root / "set.2sflib").write_bytes(psf(0x24, struct.pack("<II", 0, len(rom)) + bytes(rom)))
    (root / "c.mini2sf").write_bytes(psf(0x24, struct.pack("<IIH", 0x1234, 2, 3), b"", "_lib=set.2sflib\ntitle=Three\nlength=0:05.5\nfade=2\n"))
    (root / "d.mini2sf").write_bytes(psf(0x24, struct.pack("<III", 0x1234, 4, 3), b"", "_lib=set.2sflib\n"))
    alone = sdat([None, (sseq(items), 0, 127, 64, 0)], [(sbnk(bank), [0, 1])],
                 [swar([wave(1, pcm, 500)]), swar([DC, wave(1, pcm[:30000], 900, 100)])])
    (root / "e.2sf").write_bytes(psf(0x24, struct.pack("<II", 0x4001, len(alone) + 3) + b"abc" + alone))
    for name, codec, title in (("a.minincsf", "NCSF", "Lied der Zeit"), ("b.ncsf", "NCSF", "\u6b4c"), ("stored.ncsf", "NCSF", ""),
                               ("d.mini2sf", "2SF", ""), ("e.2sf", "2SF", "")):
        ours, fields = decode(root / name)
        check(fields["codec"] == codec and fields.get("title", "") == title, str(fields))
        check(np.array_equal(ours, want), f"{name} differs, {len(ours)} {len(want)}")
        check(info(root / name, "probe").get("title", "") == title, f"probe of {name}")
        check(stress(root / name)["worst"] == 0, f"seek in {name}")
    fields = info(root / "a.minincsf")
    check((fields["artist"], fields["album"]) == ("\u3042\u3044", "Spiel"), str(fields))
    ours, fields = decode(root / "c.mini2sf")
    check(len(ours) == RATE * 11 // 2 + RATE * 2 and np.array_equal(ours[:3 * RATE // 2], want[:3 * RATE // 2]), f"tagged length {len(ours)}")
    check(info(root / "c.mini2sf", "probe")["frames"] == fields["frames"], "length in probe")
    (root / "f.ncsf").write_bytes(psf(0x25, data))
    ours, fields = decode(f"{root / 'f.ncsf'}*4")
    check(info(root / "f.ncsf", "probe")["songs"] == "4" and np.array_equal(ours, want), "NCSF with several songs")
    (root / "g.mini2sf").write_bytes(psf(0x24, struct.pack("<IIH", 0, 2, 3), b"", "_lib=gone.2sflib\n"))
    (root / "h.2sf").write_bytes(psf(0x24, struct.pack("<II", 0, 5000) + bytes(5000)))
    for name, text in (("g.mini2sf", "Missing file gone.2sflib"), ("h.2sf", "No known sound driver")):
        run = subprocess.run([SAN, "info", str(root / name)], capture_output=True, text=True)
        check(run.returncode == 2 and text in run.stderr, run.stderr)
    for name in ("a.minincsf", "b.ncsf", "c.mini2sf", "e.2sf"):
        fuzz(root / name, 20, 1 << 30 if name in ("b.ncsf", "e.2sf") else 400)


def on_arm():
    split_code = 'size_t format_split(const char *path, unsigned *song) { if (song) *song = 0; return strlen(path); }'
    split_code += "\n#include <dirent.h>\nDIR *opendir(const char *p) { return NULL; }\nstruct dirent *readdir(DIR *d) { return NULL; }\nint closedir(DIR *d) { return 0; }"
    program_line = test_stream.arm_program("sdat", "sdat_ops", ["sdat", "stream"], split_code)
    if not program_line:
        return "no qemu-arm or ARM compiler, skipped"
    total = 0
    # The last one goes over full scale most of the time.
    hot = [FAST, *tracks(*[[cmd(0xc7, 0), *[note(50 + 5 * i, 127, 100)] * 4, wait(100), cmd(0xff)] for i in range(3)])]
    for name, data in (("arm-dense.sdat", dense(4, 6)), ("arm-short.sdat", dense(5, 3, 12, False)),
                       ("arm-hot.sdat", simple(hot, waves=[wave(1, TONE, 1024, 0)]))):
        (WORK / name).write_bytes(data)
        total += test_stream.arm_equal(program_line, WORK / name)
    return f"{total} samples equal"


def real_files():
    out = []
    for path in sorted((SAMPLES / "nds").glob("*")):
        if path.suffix.lower() in (".sdat", ".sseq", ".ncsf", ".minincsf", ".2sf", ".mini2sf"):
            fields = info(path)
            check(stress(path)["worst"] == 0, path.name)
            out.append(f"{path.name} {fields['codec']} {fields['frames']}")
    return ", ".join(out) or "no real files in samples/nds, skipped"


def cases():
    return [("envelopes", envelopes), ("volumes and pan", volumes), ("waves", waves_exact), ("pitch", pitches), ("slides and vibrato", slides),
            ("commands", commands), ("timing", timing), ("instruments", regions), ("square waves", squares), ("noise", noises),
            ("lengths", lengths), ("channels", priorities), ("full scale", loud), ("crowds", crowd), ("dense song", busy), ("numbered songs", numbered),
            ("loose sequences", loose), ("NCSF and 2SF", packed), ("ARM code", on_arm), ("real files", real_files)]
