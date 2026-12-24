"""MIDI and Recomposer songs. The files, and the SoundFonts with known samples that
play them, are written here from the descriptions of the formats."""
import os
import struct
import subprocess
from functools import partial

import numpy as np

from common import SAN, WORK, check, decode, fuzz, info, stress

RATE = 47605             # Of the DSi. cases() asks the decoder
FULL = 2.0 ** 31


# --- Writers -------------------------------------------------------------------------

def varint(n):
    out = [n & 127]
    while n > 127:
        n >>= 7
        out.append(n & 127 | 128)
    return bytes(reversed(out))


def on(key, velocity=127, channel=0):
    return bytes([0x90 | channel, key, velocity])


def off(key, channel=0):
    return bytes([0x80 | channel, key, 64])


def cc(number, value, channel=0):
    return bytes([0xb0 | channel, number, value])


def program(number, channel=0):
    return bytes([0xc0 | channel, number])


def bend(value, channel=0):
    return bytes([0xe0 | channel, value + 8192 & 127, value + 8192 >> 7])


def meta(kind, data):
    return bytes([0xff, kind]) + varint(len(data)) + data


def tempo(us):
    return meta(0x51, us.to_bytes(3, "big"))


def sysex(*data):
    return b"\xf0" + varint(len(data) + 1) + bytes(data) + b"\xf7"


def roland(*body):
    total = -sum(body) & 127
    return sysex(0x41, 0x10, 0x42, 0x12, *body, total)


def track(events, running=False, end=True, last=0):
    """events: (tick, bytes)."""
    out, now, status = b"", 0, None
    for tick, data in sorted(events, key=lambda e: e[0]):
        out += varint(tick - now)
        now = tick
        if running and data[0] == status and data[0] < 0xf0:
            data = data[1:]
        elif data[0] < 0xf0:
            status = data[0]
        else:
            status = None
        out += data
    if end:
        out += varint(max(0, last - now)) + meta(0x2f, b"")
    return b"MTrk" + struct.pack(">I", len(out)) + out


def smf(name, *tracks, kind=None, division=480):
    kind = (len(tracks) > 1) if kind is None else kind
    path = WORK / f"midi-{name}.mid"
    WORK.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"MThd" + struct.pack(">IHHH", 6, kind, len(tracks), division) + b"".join(tracks))
    return path


def chunk(tag, data):
    return tag + struct.pack("<I", len(data)) + data + b"\0" * (len(data) & 1)


def soundfont(path, samples, instruments, presets):
    """samples: (int16 data, rate, root, loop start, loop end). instruments: zones, each a
    list of (generator, amount) with (53, sample) last, or with a "mods" entry of
    (source, destination, amount, source, transform). presets: (bank, program, zones)."""
    data, heads = b"", b""
    for i, (pcm, rate, root, start, end) in enumerate(samples):
        base = len(data) // 2
        data += np.asarray(pcm, "<i2").tobytes() + bytes(92)
        heads += struct.pack("<20sIIIIIBbHH", b"s%d" % i, base, base + len(pcm), base + start, base + end, rate, root, 0, 0, 1)
    heads += struct.pack("<20sIIIIIBbHH", b"EOS", 0, 0, 0, 0, 0, 0, 0, 0, 0)

    def zones(lists):
        bags, gens, mods, starts = b"", b"", b"", []
        for one in lists:
            starts.append(len(bags) // 4)
            for zone in one:
                bags += struct.pack("<HH", len(gens) // 4, len(mods) // 10)
                for g in zone:
                    if g[0] == "mods":
                        mods += b"".join(struct.pack("<HHhHH", *m) for m in g[1])
                    elif g[0] in (43, 44):
                        gens += struct.pack("<HBB", g[0], *g[1])
                    else:
                        gens += struct.pack("<Hh", *g)
        starts.append(len(bags) // 4)
        return bags + struct.pack("<HH", len(gens) // 4, len(mods) // 10), gens + bytes(4), mods + bytes(10), starts

    ibag, igen, imod, at = zones(instruments)
    inst = b"".join(struct.pack("<20sH", b"i%d" % i, a) for i, a in enumerate(at))
    pbag, pgen, pmod, at = zones([p[2] for p in presets])
    phdr = b"".join(struct.pack("<20sHHHIII", b"p", p[1], p[0], a, 0, 0, 0) for p, a in zip([*presets, (0, 0)], at))
    pdta = b"".join(chunk(t, d) for t, d in ((b"phdr", phdr), (b"pbag", pbag), (b"pmod", pmod), (b"pgen", pgen), (b"inst", inst),
                                             (b"ibag", ibag), (b"imod", imod), (b"igen", igen), (b"shdr", heads)))
    lists = [b"INFO" + chunk(b"ifil", struct.pack("<HH", 2, 1)), b"sdta" + chunk(b"smpl", data), b"pdta" + pdta]
    path.write_bytes(chunk(b"RIFF", b"sfbk" + b"".join(chunk(b"LIST", x) for x in lists)))


SAME, OPEN, BACK, BAR = 0xfc, 0xf9, 0xf8, 0xfd      # Commands of Recomposer without a step time


def recomposer(name, tracks, wide=False, most=None, title=b"", exclusive=(), bias=0, base=48):
    """A song as RCP, R36 (most = 36) or G36 (wide). tracks: (channel, events, options), events:
    (command, step, gate, velocity). The gate of SAME is the number of the event it goes to. The key
    of a track has 7 bits with a sign, 128 is for rhythm: never transposed."""
    most = most or (36 if wide else 18)
    if wide:
        head = bytearray(0xc98)
        head[:32] = b"COME ON MUSIC RECOMPOSER RCP3.0\0"
        head[0x20:0xa0] = title.ljust(128)
        struct.pack_into("<HHH", head, 0x208, most, base, 120)
        head[0x211] = bias & 255
        at = 0xb18
    else:
        head = bytearray(0x586)
        head[:32] = b"RCM-PC98V2.0(C)COME ON MUSIC\r\n\0\0"
        head[0x20:0x60] = title.ljust(64)
        head[0x1c0:0x1c6] = bytes([base & 255, 120, 4, 4, 0, bias & 255])
        head[0x1e6:0x1e8] = bytes([0 if most == 18 else most, base >> 8])
        at = 0x406
    for i in range(8):
        text = exclusive[i] if i < len(exclusive) else b""
        head[at + 48 * i:at + 48 * i + 48] = b" " * 24 + text.ljust(24, b"\xf7")
    out = bytes(head)
    for i in range(most):
        channel, events, options = tracks[i] if i < len(tracks) else (0xff, [], {})
        body = b""
        for cmd, step, gate, velocity in [*events, (0xfe, 0, 0, 0)]:
            if wide:
                if cmd == SAME:
                    gate += 48
                body += struct.pack("<BBHH", cmd, velocity, step, gate)
            else:
                if cmd == SAME:
                    offset = 44 + 4 * gate
                    gate, velocity = offset & 0xfc, offset >> 8
                body += bytes([cmd, step, gate, velocity])
        rest = bytes([options.get("rhythm", 0), channel, options.get("key", 0) & 255, options.get("start", 0) & 255,
                      options.get("mode", 0)]) + bytes(36)
        out += (struct.pack("<IB", 46 + len(body), i + 1) if wide else struct.pack("<HB", 44 + len(body), i + 1)) + rest + body
    path = WORK / f"midi-{name}.{'g36' if wide else 'r36' if most == 36 else 'rcp'}"
    WORK.mkdir(parents=True, exist_ok=True)
    path.write_bytes(out)
    return path


# Generators and modulators that keep a voice plain: no velocity curve, no filter.
PLAIN = ("mods", [(0x0502, 48, 0, 0, 0), (0x0102, 8, 0, 0, 0)])
CYCLE = 100
LEVEL = 8000                                    # Peak of the test tone


def tone(cycles=40, period=CYCLE, level=LEVEL):
    return np.round(np.sin(np.arange(cycles * period) * 2 * np.pi / period) * level).astype("i2")


DRY = [(0, cc(91, 0, channel)) for channel in range(16)]            # No reverb


def song(name, events, zones=((),), more=(), samples=None, last=0, **options):
    """A one-track song with its own SoundFont. The tone is key 60 at RATE / 100 Hz."""
    path = smf(name, track([*DRY, *events], last=last), **options)
    samples = samples or [(tone(), RATE, 60, 0, 4000)]
    inst = [[PLAIN, *z, *(() if any(g[0] == 53 for g in z) else ((54, 1), (53, 0)))] for z in zones]
    presets = [(0, 0, [[(41, 0)]]), *more]
    soundfont(path.with_suffix(".sf2"), samples, [inst], presets)
    return path


def play(path):
    pcm, fields = decode(path)
    check(int(fields["frames"]) == len(pcm), f"frames {fields['frames']}, got {len(pcm)}")
    return pcm.astype("f8") / FULL


def rms(x):
    return np.sqrt(np.mean(x ** 2) + 1e-30)


def db(x):
    return 20 * np.log10(x + 1e-15)


def frequency(x):
    """Peak of the spectrum, refined with a parabola on the logarithm."""
    n = len(x)
    s = np.log(np.abs(np.fft.rfft(x * np.hanning(n), 4 * n)) + 1e-12)
    k = int(np.argmax(s[8:-1])) + 8
    a, b, c = s[k - 1:k + 2]
    return (k + (a - c) / (2 * (a - 2 * b + c))) * RATE / (4 * n)


def cents(x, expected):
    return 1200 * np.log2(frequency(x) / expected)


def near(value, expected, tolerance, text):
    check(abs(value - expected) <= tolerance, f"{text}: {value:.3f}, expected {expected:.3f}")


def seconds(tick, us=500000, division=480):
    return tick * us / division / 1e6


# --- Checks --------------------------------------------------------------------------

def timing():
    """Onsets to the sample through tempo changes, with a click as the instrument."""
    click = np.zeros(400, "i2")
    click[100] = 20000                          # Behind the attack
    ticks = [0, 100, 480, 777, 1000, 1500, 2222, 3000, 3001, 4000]
    changes = [(480, 300000), (1500, 777777), (3000, 250000)]
    events = [(t, on(60)) for t in ticks] + [(t + 1, off(60)) for t in ticks] + [(t, tempo(u)) for t, u in changes]
    path = song("timing", events, zones=[[(54, 0), (53, 0)]], samples=[(click, RATE, 60, 0, 0)])
    pcm = play(path)
    level = np.abs(pcm[:, 0])
    want = []
    for t in ticks:
        at, us, base = 0.0, 500000, 0
        for tick, new in changes:
            if tick >= t:
                break
            at += (tick - base) * us / 480e6
            us, base = new, tick
        want.append(round((at + (t - base) * us / 480e6) * RATE))
    top = level.max()
    for frame in want:
        frame += 100
        lo = frame - 3
        near(lo + int(np.argmax(level[lo:frame + 4])), frame, 1, "onset")
        check(level[lo:frame + 4].max() > top / 4, f"no click at {frame}")
    return f"{len(ticks)} onsets"


def pitch():
    base = RATE / CYCLE
    for name, extra, key, expected in (
            ("plain", [], 60, 0), ("key", [], 72, 1200), ("low", [], 41, -1900), ("half", [], 47, -1300),
            ("bend", [bend(4096)], 60, 100), ("range", [cc(101, 0), cc(100, 0), cc(6, 12), bend(-8192)], 60, -1200),
            ("fine", [cc(101, 0), cc(100, 1), cc(6, 96), cc(38, 0)], 60, 50),
            ("coarse", [cc(101, 0), cc(100, 2), cc(6, 61)], 60, -300),
            ("master", [sysex(0x7f, 0x7f, 4, 4, 0, 66)], 60, 200), ("scale", [roland(0x40, 0x11, 0x40, 64 + 30)], 60, 30)):
        path = song(f"pitch-{name}", [*((0, e) for e in extra), (10, on(key)), (1500, off(key))])
        pcm = play(path)[4000:44000, 0]
        near(cents(pcm, base * 2 ** (expected / 1200)), 0, 0.3, name)
    return "10 kinds of tuning"


def levels():
    """Volume, expression, velocity, pan and master volume against the curves of General MIDI."""
    def level(name, *setup, velocity=127, zones=((),), plain=True):
        zones = zones if plain else [[("mods", [(0x0102, 8, 0, 0, 0)])]]
        path = song(f"level-{name}", [*((0, e) for e in setup), (10, on(60, velocity)), (960, off(60))], zones=zones)
        if not plain:
            data = path.with_suffix(".sf2").read_bytes().replace(struct.pack("<HHhHH", 0x0502, 48, 0, 0, 0), struct.pack("<HHhHH", 0x0502, 48, 960, 0, 0))
            path.with_suffix(".sf2").write_bytes(data)
        pcm = play(path)[4000:24000]
        return db(rms(pcm[:, 0])), db(rms(pcm[:, 1]))
    full = level("full", cc(7, 127))
    near(full[0], full[1], 0.01, "centre")
    for v in (100, 64, 20):
        near(level(f"volume{v}", cc(7, v))[0] - full[0], 40 * np.log10(v / 127), 0.05, f"volume {v}")
        near(level(f"expression{v}", cc(7, 127), cc(11, v))[0] - full[0], 40 * np.log10(v / 127), 0.05, f"expression {v}")
        near(level(f"velocity{v}", cc(7, 127), velocity=v, plain=False)[0] - full[0], 40 * np.log10(v / 127), 0.15, f"velocity {v}")
    near(level("master", cc(7, 127), sysex(0x7f, 0x7f, 4, 1, 0, 64))[0] - full[0], 40 * np.log10(64 / 127), 0.1, "master")
    for p in (0, 32, 96, 127):
        left, right = level(f"pan{p}", cc(7, 127), cc(10, p))
        power = 10 * np.log10((10 ** (left / 10) + 10 ** (right / 10)) / 2)
        near(power, full[0], 0.05, f"power at pan {p}")
        angle = np.degrees(np.arctan2(10 ** (right / 20), 10 ** (left / 20)))
        near(angle, 45 + (p - 64) / 128 * 90, 1.0, f"angle at pan {p}")
    near(level("attenuation", cc(7, 127), zones=[[(48, 200)]])[0] - full[0], -8, 0.05, "attenuation")
    return f"full scale tone at {full[0]:.1f} dB"


def timecents(s):
    return round(1200 * np.log2(s))


def envelope():
    """Delay, attack, hold, decay, sustain and release of the volume envelope."""
    zone = [(33, timecents(0.1)), (34, timecents(0.2)), (35, timecents(0.15)), (36, timecents(1.0)), (37, 300), (38, timecents(0.5))]
    path = song("envelope", [(0, cc(7, 127)), (0, on(60)), (1920, off(60))], zones=[zone])
    pcm = play(path)[:, 0]
    curve = np.array([rms(pcm[i:i + CYCLE]) for i in range(0, len(pcm) - CYCLE, CYCLE)])
    at = lambda t: curve[int(t * RATE / CYCLE)]
    top = at(0.4)
    check(at(0.09) < top / 1e4, "delay")
    near(at(0.2) / top, 0.5, 0.02, "attack")
    near(db(at(0.44) / top), 0, 0.1, "hold")
    near(db(at(0.65) / top), -20, 0.5, "decay")            # 100 dB in a second
    near(db(at(1.5) / top), -30, 0.1, "sustain")
    near(db(at(2.1) / top), -50, 0.5, "release")
    check(at(2.45) < top / 1e4, "end of the release")
    # Decay that depends on the key.
    path = song("keydecay", [(0, on(36)), (1920, off(36))], zones=[[(36, timecents(1.0)), (37, 1000), (40, 50)]])
    pcm = play(path)[:, 0]
    # 24 keys lower: twice as long.
    half = RATE // 2
    near(db(rms(pcm[half:half + 1600]) / rms(pcm[:1600])), -25, 1, "key to decay")
    return "volume envelope"


def filters():
    """The low-pass against the analog one it stands for."""
    saw = np.round((np.arange(4000) % 100 / 50 - 0.99) * 8000).astype("i2")

    def spectrum(name, *zone):
        path = song(f"filter-{name}", [(0, on(48)), (1920, off(48))], zones=[zone], samples=[(saw, RATE, 48, 0, 4000)])
        x = play(path)[8000:8000 + 40000, 0]
        s = np.abs(np.fft.rfft(x * np.hanning(len(x))))
        base = RATE / 100
        return np.array([s[int(round(base * k * len(x) / RATE))] for k in range(1, 31)]), base * np.arange(1, 31)
    flat, freq = spectrum("open")
    worst = []
    for name, corner, q in (("low", 1500, 0), ("resonant", 2500, 120), ("high", 6000, 60), ("higher", 11000, 0), ("top", 19000, 100)):
        got, _ = spectrum(name, (8, round(1200 * np.log2(corner / 8.1758))), (9, q))
        w = freq / corner
        quality = 10 ** ((q / 10 - 3.01) / 20)
        error = db(got / flat) - db(1 / np.abs(1 - w * w + 1j * w / quality)) + q / 20
        error = error[(w < 1.5) & (freq < RATE / 5)]
        worst.append(np.abs(error).max() if corner < RATE / 4 else error.max())     # Close to the edge it may only be softer
        check(worst[-1] < 1.3, f"{name}: off by {worst[-1]:.2f} dB {np.round(error, 2)}")
    return f"{len(worst)} responses within {max(worst):.2f} dB"


def vibrato():
    path = song("vibrato", [(0, on(60)), (3840, off(60))], zones=[[(6, 100), (24, round(1200 * np.log2(5 / 8.1758))), (23, timecents(0.5))]])
    pcm = play(path)[:, 0]
    # Instantaneous frequency from the analytic signal.
    s = np.fft.fft(pcm[:100000])
    s[50000:] = 0
    f = np.diff(np.unwrap(np.angle(np.fft.ifft(s)))) * RATE / 2 / np.pi
    f = 1200 * np.log2(np.convolve(f, np.ones(200) / 200, "same") / (RATE / 100))
    check(np.abs(f[2000:round(0.48 * RATE)]).max() < 2, "starts before its delay")
    part = f[30000:90000]
    near(part.max(), 100, 4, "depth")
    near(-part.min(), 100, 4, "depth")
    turn = np.unwrap(np.angle(np.fft.ifft(np.fft.fft(part) * (np.arange(len(part)) < 100))))
    near(np.polyfit(np.arange(40000), turn[10000:50000], 1)[0] * RATE / 2 / np.pi, 5, 0.05, "rate")
    return "depth, rate and delay"


def pedals():
    """Sustain, sostenuto, notes off, sound off."""
    def tail(name, *events, at=1.2, zone=((38, -7000),)):
        path = song(f"pedal-{name}", [*events], zones=[zone], last=1920)
        pcm = play(path)[:, 0]
        start = int(at * RATE)
        return len(pcm) > start + 2000 and rms(pcm[start:start + 2000]) > 0.01
    note = [(0, on(60)), (480, off(60))]
    check(not tail("none", *note), "sounds without a pedal")
    check(tail("sustain", (10, cc(64, 127)), *note), "sustain")
    check(not tail("lift", (10, cc(64, 127)), *note, (900, cc(64, 0))), "sustain lifted")
    check(tail("sostenuto", (10, cc(66, 127)), *note), "sostenuto")
    check(not tail("later", (0, cc(66, 127)), (5, on(60)), (480, off(60))), "sostenuto of a later note")
    check(not tail("alloff", (0, on(60)), (480, cc(123, 0))), "all notes off")
    check(not tail("soundoff", (0, cc(64, 127)), (0, on(60)), (480, cc(120, 0))), "all sound off")
    check(tail("held", (0, on(60))), "held to the end")
    return "8 cases"


def loops():
    """Loop points of the common kinds: the second pass repeats the first, then a fade."""
    done = []
    for name, start, end in (("marker", meta(6, b"loopStart"), meta(6, b"loopEnd")), ("rpg", cc(111, 0), None), ("xmi", cc(116, 0), cc(117, 127))):
        events = [(0, on(60)), (400, off(60)), (960, start), (970, on(64)), (1400, off(64)), (1920, on(67)), (2300, off(67))]
        last = 2880
        if end:
            events.append((last, end))
        path = song(f"loop-{name}", events, last=last)
        pcm = play(path)
        a, length = round(seconds(960) * RATE), round(seconds(1920) * RATE)
        near(len(pcm), a + 2 * length + 8 * RATE, 1, f"{name}: length")
        one, two = pcm[a:a + length], pcm[a + length:a + 2 * length]
        near(cents(two[1000:9000, 0], RATE / 100 * 2 ** (4 / 12)), 0, 5, f"{name}: second pass")
        check(abs(db(rms(one)) - db(rms(two))) < 0.1, f"{name}: level")
        late = pcm[a + 2 * length:]
        check(rms(late[length:length + 9000]) < rms(late[:9000]), f"{name}: no fade")
        done.append(name)
    # Twice, then on.
    path = song("loop-count", [(0, cc(116, 2)), (10, on(60)), (400, off(60)), (960, cc(117, 127)), (1000, on(72)), (1400, off(72))])
    pcm = play(path)
    near(cents(pcm[round(seconds(1000 + 960) * RATE) + 500:][:8000, 0], RATE / 50), 0, 5, "after the finite loop")
    return ", ".join(done) + ", counted"


def structure():
    """Running status, types, SMPTE, RMID, wrong lengths, a missing end, tags."""
    notes = [(0, on(60)), (300, off(60)), (480, on(62)), (700, on(64)), (900, off(62)), (960, off(64))]
    reference = play(song("plain", notes))

    def same(name, data):
        path = WORK / f"midi-{name}"
        path.write_bytes(data)
        (WORK / "midi-plain.sf2").replace(path.with_suffix(".sf2"))
        got = play(path)
        path.with_suffix(".sf2").replace(WORK / "midi-plain.sf2")
        n = min(len(got), len(reference))
        check(n > 40000 and np.array_equal(got[:n], reference[:n]), f"{name} differs")
    plain = (WORK / "midi-plain.mid").read_bytes()
    same("running.mid", smf("x", track(DRY + notes, running=True)).read_bytes())
    same("two.mid", smf("x", track(DRY + notes[:3]), track(notes[3:])).read_bytes())
    same("rmi.rmi", chunk(b"RIFF", b"RMID" + chunk(b"data", plain)))
    same("garbage.mid", b"\0" * 128 + plain)
    same("noend.mid", smf("x", track(DRY + notes, end=False)).read_bytes())
    at = plain.index(b"MTrk") + 4
    same("long.mid", plain[:at] + struct.pack(">I", 0x7fffffff) + plain[at + 4:])
    same("short.mid", plain[:at] + struct.pack(">I", 9) + plain[at + 4:])
    same("unknown.mid", plain[:at - 4] + b"XFIH" + struct.pack(">I", 5) + b"hello" + plain[at - 4:])
    # 25 frames of 40 parts: a millisecond per tick.
    ms = [(round(t * 500 / 480), e) for t, e in [(0, on(60)), (288, off(60)), (480, on(62)), (960, off(62))]]
    a = play(song("smpte", ms, division=(256 - 25) << 8 | 40))
    b = play(song("ppq", [(0, on(60)), (288, off(60)), (480, on(62)), (960, off(62))]))
    check(len(a) == len(b) and np.array_equal(a, b), "SMPTE timing")
    title = "연습곡".encode("cp949")
    path = song("tags", [(0, meta(3, title)), (0, meta(2, b"(c) Someone")), *notes])
    for mode in ("info", "probe"):
        f = info(path, mode)
        check((f["title"], f["artist"], f["codec"], f["rate"]) == ("연습곡", "(c) Someone", "MIDI", str(RATE)), str(f))
    path = smf("songs", track(notes), track([*DRY, *notes]), kind=2)
    soundfont(path.with_suffix(".sf2"), [(tone(), RATE, 60, 0, 4000)], [[[PLAIN, (54, 1), (53, 0)]]], [(0, 0, [[(41, 0)]])])
    pcm = play(path)
    second = round((seconds(960) + 1) * RATE)
    near(cents(pcm[second + 1000:second + 12000, 0], RATE / 100), 0, 2, "second song of type 2")
    return "13 layouts"


def programs():
    """Banks, drum parts, exclusive classes, layers and ranges."""
    samples = [(tone(40, p), RATE, 60, 0, 40 * p) for p in (100, 80, 64, 50)]
    zone = lambda s, *more: [[PLAIN, *more, (54, 1), (53, s)]]
    path = smf("programs", track([*DRY,
        (0, program(5)), (0, on(60)), (400, off(60)),                      # 0:5
        (480, cc(0, 8)), (480, program(5)), (480, on(60)), (880, off(60)),   # 8:5
        (960, cc(0, 3)), (960, program(5)), (960, on(60)), (1360, off(60)),  # 3:5 falls back to 0:5
        (1440, on(60, channel=9)), (1840, off(60, channel=9)),              # Drums
        (1920, roland(0x40, 0x11, 0x15, 1)), (1920, on(60)), (2320, off(60)),       # Channel 1 as drums
        (2400, on(60, channel=1)), (2800, off(60, channel=1)),              # 0:0
    ]))
    soundfont(path.with_suffix(".sf2"), samples, [zone(i) for i in range(4)],
              [(0, 0, [[(41, 0)]]), (0, 5, [[(41, 1)]]), (8, 5, [[(41, 2)]]), (128, 0, [[(41, 3)]])])
    pcm = play(path)[:, 0]
    for i, period in enumerate((80, 64, 80, 50, 50, 100)):
        at = round(seconds(480 * i) * RATE) + 2000
        near(cents(pcm[at:at + 12000], RATE / period), 0, 2, f"part {i}")
    # Closed and open hi-hat, a velocity switch, and a layer.
    path = smf("zones", track([*DRY,
        (0, on(46, channel=9)), (240, on(42, channel=9)), (960, off(46, 9)), (960, off(42, 9)),
        (1440, on(50, 40)), (1840, off(50)), (1920, on(50, 100)), (2320, off(50))]))
    soundfont(path.with_suffix(".sf2"), samples, [
        [[(43, (46, 46)), (58, 46), (57, 1), PLAIN, (54, 1), (53, 0)], [(43, (42, 42)), (58, 42), (57, 1), PLAIN, (54, 1), (53, 1)]],
        [[(44, (0, 63)), (58, 50), PLAIN, (54, 1), (53, 2)], [(44, (64, 127)), (58, 50), PLAIN, (54, 1), (53, 3)]]],
        [(0, 0, [[(41, 1)]]), (128, 0, [[(41, 0)]])])
    pcm = play(path)[:, 0]
    at = lambda t, n=8000: pcm[round(seconds(t) * RATE) + 1000:][:n]
    near(cents(at(0), RATE / 100), 0, 2, "open hi-hat")
    near(cents(at(240), RATE / 80), 0, 2, "closed hi-hat")
    x = at(240, 12000)
    s = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    check(s[round(len(x) / 100)] < s[round(len(x) / 80)] / 1000, "the open hi-hat goes on")
    near(cents(at(1440), RATE / 64), 0, 2, "soft layer")
    near(cents(at(1920), RATE / 50), 0, 2, "loud layer")
    return "banks, drums, classes, layers"


def seeking():
    """After a seek the sound is that of linear play."""
    rnd = np.random.default_rng(5)
    events, t = [(0, cc(7, 90))], 0
    while t < 480 * 40:
        key, length = int(rnd.integers(40, 80)), int(rnd.integers(20, 500))
        events += [(t, on(key, int(rnd.integers(30, 127)))), (t + length, off(key))]
        if rnd.random() < 0.2:
            events.append((t, cc(10, int(rnd.integers(20, 100)))))
        t += int(rnd.integers(10, 200))
    path = song("seek", events, zones=[[(38, timecents(0.1)), (36, timecents(3.0)), (37, 400)]])
    r = stress(path, 20)
    check(r["moved"] == 0 and r["worst"] <= 2e-4, f"seek {r}")
    return f"worst {r['worst']:.1e}"


def click_font(path):
    """The same click for every key, 100 samples after the note."""
    click = np.zeros(400, "i2")
    click[100] = 20000
    soundfont(path.with_suffix(".sf2"), [(click, RATE, 60, 0, 0)], [[[PLAIN, (54, 0), (56, 0), (53, 0)]]], [(0, 0, [[(41, 0)]])])


def clicks(pcm):
    level = np.abs(pcm).max(1)
    at = np.flatnonzero(level > level.max() / 2)
    first = at[np.concatenate(([True], np.diff(at) > 50))]
    return [f + int(np.argmax(level[f:f + 8])) - 100 for f in first]


def onsets(path, want, text):
    """want: seconds of the notes."""
    click_font(path)
    got = clicks(play(path))
    check(len(got) == len(want), f"{text}: {len(got)} notes, expected {len(want)}")
    for a, b in zip(got, want):
        near(a, b * RATE, 2, text)


NOTE = lambda step, key=60, gate=6, velocity=100: (key, step, gate, velocity)
TICK = 60 / 120 / 48


def recompose():
    """Songs written from the description of the format, in all of its layouts."""
    text = "練習曲 第一番"
    quiet = [(0xeb, 0, 91, 0)]                                      # No reverb
    nested = [*quiet, (OPEN, 0, 0, 0), NOTE(24), (OPEN, 0, 0, 0), NOTE(12), (BACK, 2, 0, 0), (BACK, 3, 0, 0), NOTE(24)]
    nested_at = [r * 48 + t for r in range(3) for t in (0, 24, 36)] + [144]
    # The second measure is the first once more, the third refers to the second.
    same = [*quiet, NOTE(24), NOTE(12), (BAR, 0, 0, 0), (SAME, 0, 1, 0), (SAME, 0, 4, 0), NOTE(24)]
    same_at = [0, 24, 36, 60, 72, 96, 108]
    kinds = (dict(), dict(most=36), dict(wide=True))
    for k in kinds:
        onsets(recomposer("nested", [(0, nested, {})], **k), [t * TICK for t in nested_at], f"repeats {k}")
        onsets(recomposer("same", [(0, same, {})], **k), [t * TICK for t in same_at], f"same measure {k}")
        slow = [*quiet, NOTE(48), (0xe7, 0, 32, 0), NOTE(48), NOTE(48)]
        onsets(recomposer("tempo", [(0, slow, {})], **k), [0, 0.5, 1.5], f"tempo {k}")
        # The other track starts later, the third is muted, the fourth has no output.
        some = [*quiet, NOTE(48), NOTE(48)]
        path = recomposer("tracks", [(0, some, {}), (1, some, {"start": 12}), (2, some, {"mode": 1, "start": 24}), (0xff, some, {"start": 36})], **k)
        onsets(path, [t * TICK for t in (0, 12, 48, 60)], f"tracks {k}")
        f = info(recomposer("title", [(0, nested, {})], title=text.encode("cp932"), **k))
        check((f["title"], f["codec"]) == (text, "RCP"), str(f))

    # From 120 to 60 beats: steps in between, then the new tempo.
    slow = [*quiet, (0xe7, 0, 32, 128), *[NOTE(12)] * 40]
    path = recomposer("graduation", [(0, slow, {})])
    click_font(path)
    gaps = np.diff(clicks(play(path))) / RATE
    check(np.all(np.diff(gaps) > -1e-4) and gaps[0] < 0.14, "the tempo does not fall evenly")
    near(gaps[-1], 0.25, 1e-4, "tempo after the graduation")

    # Transposed, but not the drums. A tied note is one note. Gate and step differ.
    plain = [[PLAIN, (54, 1), (53, 0)]]
    for k in kinds:
        path = recomposer("keys", [(0, [*quiet, (60, 48, 72, 127), (60, 96, 60, 127), (64, 96, 90, 127)], {"key": -2 & 127}),
                                   (1, [(0xeb, 0, 91, 0), (0xeb, 0, 10, 0), (60, 192, 180, 127)], {"key": 0x80})], bias=12, **k)
        soundfont(path.with_suffix(".sf2"), [(tone(), RATE, 60, 0, 4000)], [plain], [(0, 0, [[(41, 0)]])])
        pcm = play(path)
        near(cents(pcm[2000:12000, 1], RATE / 100 * 2 ** (10 / 12)), 0, 3, f"transposed {k}")
        near(cents(pcm[round(144 * TICK * RATE) + 2000:][:12000, 1], RATE / 100 * 2 ** (14 / 12)), 0, 3, f"next key {k}")
        near(cents(pcm[2000:12000, 0], RATE / 100), 0, 3, f"rhythm {k}")
        a, b, c = (rms(pcm[round(t * TICK * RATE):][:1000, 1]) for t in (40, 60, 90))
        check(abs(db(a / b)) < 0.3 and abs(db(a / c)) < 0.3, f"the tie has a gap {k}")
        check(db(rms(pcm[round(115 * TICK * RATE):][:3000, 1]) / a) < -35, f"the gate is wrong {k}")

    # Master volume of the GS, from the list in the header and from the track, with a checksum.
    for name, first, table in (("list", (0x90, 0, 64, 0), [b"\x41\x10\x42\x12\x83\x40\x00\x04\x80\x84\xf7"]),
                               ("track", (0x98, 0, 64, 0), [])):
        more = [(0xf7, 0, 0, 0)] if name == "track" else []
        long = (60, 96, 90, 127)
        for k in kinds:
            text = b"\x41\x10\x42\x12\x83\x40\x00\x04\x80\x84\xf7"
            if more:
                size = 5 if k.get("wide") else 2
                parts = [text[i:i + size].ljust(size, b"\xf7") for i in range(0, len(text), size)]
                more = [(0xf7, q[1] | q[2] << 8, q[3] | q[4] << 8, q[0]) if size == 5 else (0xf7, 0, q[0], q[1]) for q in parts]
            path = recomposer(f"exclusive-{name}", [(0, [*quiet, long, first, *more, long], {})], exclusive=table, **k)
            soundfont(path.with_suffix(".sf2"), [(tone(), RATE, 60, 0, 4000)], [plain], [(0, 0, [[(41, 0)]])])
            pcm = play(path)
            a, b = (rms(pcm[round(t * RATE):][:8000]) for t in (0.5, 1.5))
            near(db(b / a), 40 * np.log10(64 / 127), 0.3, f"volume by exclusive, {name} {k}")

    # A loop without end is played twice and faded.
    path = recomposer("endless", [(0, [*quiet, NOTE(96), (OPEN, 0, 0, 0), NOTE(96), NOTE(96), (BACK, 0, 0, 0)], {})])
    click_font(path)
    near(len(play(path)), (96 + 2 * 192) * TICK * RATE + 8 * RATE, 2, "endless loop: length")
    path = recomposer("ports", [(0, [*quiet, (0xeb, 0, 10, 0), (60, 48, 40, 127)], {}), (16, [(0xeb, 0, 91, 0), (0xeb, 0, 10, 127), (60, 48, 40, 127)], {})], most=36)
    soundfont(path.with_suffix(".sf2"), [(tone(), RATE, 60, 0, 4000)], [plain], [(0, 0, [[(41, 0)]])])
    pcm = play(path)
    near(db(rms(pcm[1000:9000, 0]) / rms(pcm[1000:9000, 1])), 0, 0.2, "ports share a channel")
    return "RCP, R36 and G36"


def built_in():
    """Without a SoundFont: every program and drum kit sounds, at a sane level."""
    quiet = []
    for name, parts in (("programs", [(p, 60, 0) for p in range(128)]), ("kits", [(p, k, 9) for p in (0, 8, 16, 24, 25, 32, 40, 48) for k in (36, 38, 42, 45, 49, 51)])):
        events = [(0, cc(91, 0, c)) for c in (0, 9)]
        for i, (number, key, channel) in enumerate(parts):
            events += [(960 * i, program(number, channel)), (960 * i + 1, on(key, 100, channel)), (960 * i + 700, off(key, channel))]
        path = smf(f"built-in-{name}", track(events))
        path.with_suffix(".sf2").unlink(missing_ok=True)
        pcm = play(path)
        length = round(seconds(960) * RATE)
        for i, part in enumerate(parts):
            level = db(np.abs(pcm[i * length:][:length]).max())
            check(-50 < level < -3, f"{name} {part}: peak {level:.1f} dB")
            quiet.append(level)
    return f"128 programs and 8 kits, peaks from {min(quiet):.0f} to {max(quiet):.0f} dB"


def card_font():
    """The SoundFont of the card is used if the song has none of its own."""
    folder = WORK / "x:"
    (folder / "_dsimusic").mkdir(parents=True, exist_ok=True)
    path = smf("card", track([(0, cc(91, 0)), (0, on(60)), (960, off(60))]))
    path.replace(folder / "song.mid")

    def run(name):
        subprocess.run([SAN, "raw", f"x:/{name}", "card.raw"], cwd=WORK, check=True, capture_output=True)
        return np.fromfile(WORK / "card.raw", "<i4").reshape(-1, 2) / FULL

    build = lambda name, period: soundfont(folder / name, [(tone(40, period), RATE, 60, 0, 40 * period)], [[[PLAIN, (54, 1), (53, 0)]]], [(0, 0, [[(41, 0)]])])
    build("_dsimusic/soundfont.sf2", 80)
    (folder / "song.sf2").unlink(missing_ok=True)
    near(cents(run("song.mid")[1000:20000, 0], RATE / 80), 0, 2, "font of the card")
    build("song.sf2", 64)
    near(cents(run("song.mid")[1000:20000, 0], RATE / 64), 0, 2, "font of the song")
    return "card and song"


def large():
    """A SoundFont above the memory budget: samples lose rate and length, not their pitch."""
    x = tone(33000)                             # 6.3 MiB each, 69 s
    zones = [[(43, (k, k)), (58, k), PLAIN, (54, k & 1), (53, i)] for i, k in enumerate((60, 61, 62))]
    path = smf("large", track([*DRY, *[(1920 * i + t, on(60 + i) if not t else off(60 + i)) for i in range(3) for t in (0, 1800)]]))
    soundfont(path.with_suffix(".sf2"), [(x, RATE, 60, 0, len(x))] * 3, [zones], [(0, 0, [[(41, 0)]])])
    pcm = play(path)[:, 0]
    path.with_suffix(".sf2").unlink()
    for i in range(3):
        part = pcm[round((2 * i + 0.1) * RATE):][:round(1.7 * RATE)]
        near(cents(part, RATE / 100), 0, 3, f"sample {i}")
        level = [rms(q) for q in np.array_split(part, 10)]
        if i == 1:
            check(max(level) / min(level) < 1.5, f"the loop of sample {i} is uneven {np.round(level, 3)}")
    return "3 samples of 6 MiB"


def loud():
    """More than full scale is turned down, not clipped."""
    keys = range(40, 64)
    path = song("loud", [(0, cc(7, 127)), (0, cc(11, 127)), *[(i, on(k)) for i, k in enumerate(keys)], *[(1900, off(k)) for k in keys]],
                samples=[(tone(40, CYCLE, 32000), RATE, 60, 0, 4000)])
    pcm = play(path)
    body = np.abs(pcm[20000:60000, 0])
    check(0.7 < body.max() < 0.9999, f"peak {body.max():.3f}")
    check(np.mean(body > 0.98 * body.max()) < 0.01, "flat tops")
    return f"peak {db(body.max()):.1f} dB"


def damage():
    notes = [(t, on(40 + t // 20)) for t in range(0, 960, 60)]
    path = song("fuzz", [(0, tempo(400000)), (0, cc(111, 0)), (5, roland(0x40, 0x11, 0x15, 1)), (7, cc(64, 127)), (90, bend(500)), *notes])
    fuzz(path, 80, 300)
    events = [NOTE(24), (OPEN, 0, 0, 0), NOTE(12), (BAR, 0, 0, 0), (SAME, 0, 0, 0), (0x90, 0, 3, 4), (0xe7, 0, 32, 200), (BACK, 2, 0, 0), NOTE(12, 70)]
    for wide in (False, True):
        path = recomposer("fuzz", [(0, events, {}), (1, events, {})], wide=wide)
        raw = path.read_bytes()
        at = 0xc98 if wide else 0x586
        # Most of the header is text: leave it out of the damage.
        for i, (start, size) in enumerate(((at, 160), (0x1c0 if not wide else 0x200, 48))):
            hurt_range(path, raw, start, size, 20, f"rcp-{wide}-{i}")
    font = path.with_suffix(".sf2")
    path = song("fuzz-font", [(0, on(60)), (300, off(60))], zones=[[(43, (20, 100)), (8, 9000), (6, 20)]])
    font = path.with_suffix(".sf2")
    raw = font.read_bytes()
    start = raw.index(b"pdta")
    hurt_range(path, raw, start, len(raw) - start, 50, "font", font)
    hurt_range(path, raw, 0, 60, 20, "font-head", font)
    return "80 MIDI, 80 Recomposer, 70 SoundFonts"


def hurt_range(song_path, raw, start, size, rounds, name, target=None):
    """Damages a range of a file, and plays the song."""
    target = target or song_path
    rnd = np.random.default_rng(len(name) + size)
    try:
        for i in range(rounds):
            bad = bytearray(raw)
            for _ in range(int(rnd.choice([1, 2, 8]))):
                bad[start + int(rnd.integers(min(size, len(raw) - start)))] = int(rnd.choice([0, 1, 127, 128, 255, int(rnd.integers(256))]))
            if i % 5 == 4:
                bad = bad[:start + int(rnd.integers(size))]
            target.write_bytes(bad)
            run = subprocess.run([SAN, "survive", str(song_path)], capture_output=True, text=True, errors="replace", timeout=60)
            if run.returncode:
                keep = WORK / f"crash-{name}-{i}{target.suffix}"
                keep.write_bytes(bad)
                check(False, f"crash: {keep} {run.stderr[-900:]}")
    finally:
        target.write_bytes(raw)


def cases():
    global RATE
    # Every process of the test runner comes here.
    path = smf(f"rate-{os.getpid()}", track([(0, on(60)), (480, off(60))]))
    RATE = int(info(path)["rate"])
    path.unlink()
    return [(f.__name__, f) for f in (timing, pitch, levels, envelope, filters, vibrato, pedals, loops, structure, programs, recompose,
                                      built_in, card_font, large, loud, seeking, damage)]
