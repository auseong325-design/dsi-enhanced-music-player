"""Console streams: every container is built here and compared bit for bit with
plain Python decoders, through the loops and the fade. ffmpeg checks the models."""
import fcntl
import os
import shutil
import struct
import subprocess
from functools import partial
from pathlib import Path

import numpy as np

from common import DECODE, HERE, SAMPLES, WORK, check, decode, ff, fuzz, info, reference, snr, source, stress

STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
        118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
        1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
        6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
        32767]
MOVE = [-1, -1, -1, -1, 2, 4, 6, 8]
COEF = [[0, 0, 2048, 0, 1024, 1024, 4096, -2048, 3584, -1536, 3072, -1024, 4600, -2600, 4200, -2300],
        [100, 0, 1900, 100, 1100, 900, 4000, -1960, 3500, -1500, 3000, -1000, 4500, -2500, 4100, -2200]]
LOOPS, FADE = 2, 8


# --- Models -----------------------------------------------------------------

def clip(v):
    return -32768 if v < -32768 else 32767 if v > 32767 else v


def signed(n):
    return n - 16 if n & 8 else n


def dsp(data, coef, count, half=1024):
    """GameCube ADPCM. half is the rounding, which ffmpeg leaves out."""
    a = b = 0
    out = []
    for i in range(count):
        f = i // 14 * 8
        k = i % 14
        head, byte = data[f], data[f + 1 + k // 2]
        n = signed(byte & 15 if k & 1 else byte >> 4)
        c = (head >> 4 & 7) * 2
        a, b = clip(((n << (head & 15) << 11) + half + coef[c] * a + coef[c + 1] * b) >> 11), a
        out.append(a)
    return out


def ima(data, value, index, count, floor=-32767):
    out = []
    for i in range(count):
        n = data[i // 2] >> (4 if i & 1 else 0) & 15
        step = STEP[index]
        diff = (step >> 3) + (step if n & 4 else 0) + (step >> 1 if n & 2 else 0) + (step >> 2 if n & 1 else 0)
        value = max(floor, min(32767, value - diff if n & 8 else value + diff))
        index = max(0, min(88, index + MOVE[n & 7]))
        out.append(value)
    return out


def psx(data, exact=True):
    """ffmpeg cuts instead of rounding, and clips the output only."""
    a = b = 0
    out = []
    for f in range(0, len(data), 16):
        c1, c2 = [(0, 0), (60, 0), (115, -52), (98, -55), (122, -60)][data[f] >> 4]
        shift = data[f] & 15
        for k in range(28):
            byte = data[f + 2 + k // 2]
            guess = c1 * a + c2 * b
            guess = (guess + 32) >> 6 if exact else int(guess / 64)
            v = 0 if data[f + 1] == 7 else (signed(byte >> 4 if k & 1 else byte & 15) * 4096 >> shift) + guess
            a, b = clip(v) if exact else v, a
            out.append(clip(v))
    return out


def adx(data, rate, channels, count, kind=3, state=((0, 0), (0, 0)), cutoff=500):
    z = np.cos(2 * np.pi * cutoff / rate)
    a, b = np.sqrt(2) - z, np.sqrt(2) - 1
    c = (a - np.sqrt((a + b) * (a - b))) / b
    main = (int(c * 8192), int(c * c * -4096))
    lines = []
    for ch in range(channels):
        h1, h2 = state[ch]
        line = []
        for f in range(ch * 18, len(data) - 17, 18 * channels):
            head = data[f] << 8 | data[f + 1]
            c1, c2 = main if kind != 2 else [(0, 0), (0xf00, 0), (0x1cc0, -0xd00), (0x1880, -0xdc0)][head >> 13]
            scale = 1 << (12 - head) if kind == 4 else (head & 0x1fff) + 1
            for k in range(32):
                byte = data[f + 2 + k // 2]
                n = signed(byte & 15 if k & 1 else byte >> 4)
                h1, h2 = clip(n * scale + ((c1 * h1 + c2 * h2) >> 12)), h1
                line.append(h1)
        lines.append(line[:count])
    return np.array(lines).T


def played(pcm, rate, loop):
    """What a file with this loop must sound like: loops, then the fade."""
    pcm = np.asarray(pcm, "i8").reshape(len(pcm), -1)
    if not loop:
        return pcm.astype("i4") << 16
    start, end = loop
    body = start + (end - start) * LOOPS
    fade = FADE * rate
    at = np.arange(body + fade)
    at = np.where(at < end, at, start + (at - start) % (end - start))
    out = pcm[at]
    left = (np.arange(fade, 0, -1) << 15) // fade
    gain = left * left >> 15
    out[body:] = out[body:] * gain[:, None] >> 15
    return (out << 16).astype("i4")


# --- Material ---------------------------------------------------------------

def noise_dsp(seed, samples):
    """Random frames. Loud ones among them clip."""
    rnd = np.random.default_rng(seed)
    frames = (samples + 13) // 14
    data = rnd.integers(0, 256, (frames, 8), "u1")
    data[:, 0] = rnd.integers(0, 8, frames) << 4 | rnd.integers(0, 12, frames)
    return data.tobytes()


def context(data, coef, at):
    head = dsp(data, coef, at)
    a, b = head[-1] if at else 0, head[-2] if at > 1 else 0
    return data[at // 14 * 8], a, b


def interleave(parts, block, pad_last=None):
    """Blocks of every channel in turn, a shorter last one padded."""
    out = b""
    for at in range(0, len(parts[0]), block):
        for p in parts:
            piece = p[at:at + block]
            out += piece if len(piece) == block else piece + bytes(-len(piece) % (pad_last or 1))
    return out


def material(codec, big, channels, samples, seed=1):
    """Raw channel data and its samples for the NintendoWare codecs 0 to 2."""
    parts, pcm, coefs = [], [], []
    for c in range(channels):
        rnd = np.random.default_rng(seed * 100 + c)
        coefs.append(COEF[c & 1])
        if codec == 0:
            v = rnd.integers(-128, 128, samples)
            parts.append(v.astype("i1").tobytes())
            pcm.append(v * 256)
        elif codec == 1:
            v = rnd.integers(-32768, 32768, samples)
            parts.append(v.astype(">i2" if big else "<i2").tobytes())
            pcm.append(v)
        else:
            parts.append(noise_dsp(seed * 100 + c, samples))
            pcm.append(dsp(parts[-1], coefs[-1], samples))
    return parts, np.array(pcm).T, coefs


def adpcm_info(e, part, coef, loop, gain):
    ps, a, b = context(part, coef, loop[0]) if loop else (0, 0, 0)
    return struct.pack(e + "16h", *coef) + (b"\0\0" if gain else b"") + struct.pack(e + "HhhHhh", part[0], 0, 0, ps, a, b) + b"\0\0"


def history_table(e, pcm, step):
    out = b""
    for at in range(0, len(pcm), step):
        for c in range(pcm.shape[1]):
            out += struct.pack(e + "hh", pcm[at - 1, c] if at else 0, pcm[at - 2, c] if at else 0)
    return out


def layout(codec, block, samples):
    per = {0: block, 1: block // 2, 2: block // 8 * 14}[codec]
    count = (samples + per - 1) // per
    rest = samples - (count - 1) * per
    size = {0: rest, 1: rest * 2, 2: (rest + 13) // 14 * 8}[codec]
    return per, count, rest, size, (size + 31) & ~31


def chunk(e, name, body):
    size = (len(body) + 8 + 31) & ~31
    return name + struct.pack(e + "I", size) + body + bytes(size - 8 - len(body))


def rstm(codec, channels, samples, rate, loop, block=0x2000, tracks=None, early=False):
    parts, pcm, coefs = material(codec, True, channels, samples)
    per, count, rest, size, pad = layout(codec, block, samples)
    data = interleave(parts, block, 32)
    seek = per
    if early:
        head = struct.pack(">BBBBHHIIIIIIIIIIII", codec, bool(loop), channels, 0, rate, 0, loop[0] if loop else 0, samples, 0,
                           count, block, per, size, rest, pad, seek, 4, 0)[:0x30]
        head += b"".join(adpcm_info(">", p, c, loop, True) for p, c in zip(parts, coefs))
        head = b"HEAD" + struct.pack(">I", 8) + head
        start = 0x10 + len(head)
        head = head[:8 + 0x10] + struct.pack(">I", start) + head[8 + 0x14:]
        return b"RSTM" + struct.pack(">HHIHH", 0xfeff, 1, start + len(data), 0x10, 1) + head + data, pcm, 0
    tracks = tracks or [list(range(channels))[:2]]
    first = struct.pack(">BBBBHHIIIIIIIIIIII", codec, bool(loop), channels, 0, rate, 0, loop[0] if loop else 0, samples, 0,
                        count, block, per, size, rest, pad, seek, 4, 0)[:0x34]
    ref = lambda at, kind=0: struct.pack(">BBHI", 1, kind, 0, at)
    zero = 24
    at_track = zero + len(first)
    kinds = [i % 2 for i in range(len(tracks))]
    table = struct.pack(">BBH", len(tracks), kinds[0], 0)
    where = at_track + 4 + 8 * len(tracks)
    bodies = b""
    for t, kind in zip(tracks, kinds):
        table += ref(where + len(bodies), kind)
        bodies += (struct.pack(">BBHI", 127, 64, 0, 0) if kind else b"") + bytes([len(t), t[0], t[1] if len(t) > 1 else 0])
        bodies += bytes(-len(bodies) % 4)
    table += bodies
    at_channel = at_track + len(table)
    lines = struct.pack(">BBH", channels, 0, 0)
    where = at_channel + 4 + 8 * channels
    infos = b""
    for p, c in zip(parts, coefs):
        lines += ref(where + len(infos))
        infos += ref(where + len(infos) + 8) if codec == 2 else ref(0)
        if codec == 2:
            infos += adpcm_info(">", p, c, loop, True)
    head = ref(zero) + ref(at_track, 0) + ref(at_channel) + first + table + lines + infos
    head = bytearray(chunk(">", b"HEAD", head))
    adpc = chunk(">", b"ADPC", history_table(">", pcm, seek)) if codec == 2 else b""
    start = 0x40 + len(head) + len(adpc)
    struct.pack_into(">I", head, 8 + zero + 16, start + 32)
    body = b"DATA" + struct.pack(">II", len(data) + 32, 24) + bytes(20) + data
    head_at = 0x40
    top = b"RSTM" + struct.pack(">HHIHHIIIIII", 0xfeff, 0x100, start + len(body), 0x40, 2, head_at, len(head),
                                head_at + len(head) if adpc else 0, len(adpc), start, len(body))
    return top + bytes(0x40 - len(top)) + bytes(head) + adpc + body, pcm, tracks[0]


def sections(e, magic, version, parts):
    """The header of the 3DS and Wii U containers: (id, bytes) in order."""
    at = 0x40
    refs = b""
    for kind, body in parts:
        refs += struct.pack(e + "HHII", kind, 0, at, len(body))
        at += len(body)
    top = magic + struct.pack(e + "HHIIHH", 0xfeff, 0x40, version, at, len(parts), 0) + refs
    return top + bytes(0x40 - len(top)) + b"".join(b for _, b in parts)


def cstm(magic, big, version, codec, channels, samples, rate, loop, block=0x2000, tracks=None):
    e = ">" if big else "<"
    parts, pcm, coefs = material(codec, big, channels, samples, 2)
    per, count, rest, size, pad = layout(codec, block, samples)
    ref = lambda kind, at: struct.pack(e + "HHI", kind, 0, at & 0xffffffff)
    stream = struct.pack(e + "BBBBIIIIIIIIIII", codec, bool(loop), channels, 0, rate, loop[0] if loop else 0, samples, count,
                         block, per, size, rest, pad, 4, per) + ref(0x1f00, 24)
    if version >= 0x401:
        stream += struct.pack(e + "HH", 0x100, 0) + ref(0, -1) + struct.pack(e + "II", loop[0] if loop else 0, samples)
    tracks_at = 24 + len(stream)
    table = b""
    if tracks:
        table = struct.pack(e + "I", len(tracks))
        where = 4 + 8 * len(tracks)
        bodies = b""
        for t in tracks:
            table += ref(0x4101, where + len(bodies))
            bodies += struct.pack(e + "BBBB", 127, 64, 0, 0) + ref(0x100, 12) + struct.pack(e + "I", len(t)) + bytes(t)
            bodies += bytes(-len(bodies) % 4)
        table += bodies
    lines = struct.pack(e + "I", channels)
    where = 4 + 8 * channels
    for c in range(channels):
        lines += ref(0x4102, where + c * 8)
    infos = b"".join(ref(0x300 if codec == 2 else 0, 8 * channels - 8 * c + 46 * c if codec == 2 else -1) for c in range(channels))
    if codec == 2:
        infos += b"".join(adpcm_info(e, p, c, loop, False) for p, c in zip(parts, coefs))
    body = ref(0x4100, 24) + ref(0x101 if tracks else 0, tracks_at if tracks else -1) + ref(0x101, tracks_at + len(table))
    body += stream + table + lines + infos
    out = [(0x4000, chunk(e, b"INFO", body))]
    if codec == 2:
        out.append((0x4001, chunk(e, b"SEEK", history_table(e, pcm, per))))
    out.append((0x4002, b"DATA" + struct.pack(e + "I", 32 + len(interleave(parts, block, 32))) + bytes(24) + interleave(parts, block, 32)))
    return sections(e, magic, version, out), pcm, tracks[0] if tracks else [0, 1]


def cwav(magic, big, codec, channels, samples, rate, loop):
    e = ">" if big else "<"
    if codec == 3:
        rnd = np.random.default_rng(9)
        parts = [rnd.integers(0, 256, samples // 2 + 1, "u1").tobytes() for _ in range(channels)]
        state = [(100 * c, 20 + c) for c in range(channels)]
        pcm = np.array([ima(p, *s, samples) for p, s in zip(parts, state)]).T
    else:
        parts, pcm, coefs = material(codec, big, channels, samples, 3)
    ref = lambda kind, at: struct.pack(e + "HHI", kind, 0, at & 0xffffffff)
    data = b""
    places = []
    for p in parts:
        data += bytes(-(len(data) + 8) % 32)
        places.append(len(data))
        data += p
    lines = struct.pack(e + "I", channels)
    where = 4 + 8 * channels
    for c in range(channels):
        lines += ref(0x7100, where + 20 * c)
    infos, tail = b"", b""
    for c in range(channels):
        infos += ref(0x1f00, places[c])
        at = 20 * (channels - c) + len(tail)
        infos += ref({2: 0x300, 3: 0x301}.get(codec, 0), at if codec > 1 else -1) + bytes(4)
        if codec == 2:
            tail += adpcm_info(e, parts[c], coefs[c], loop, False)
        if codec == 3:
            value, index = state[c]
            looped = ima(parts[c], value, index, loop[0]) if loop else []
            index_at = index
            for i in range(loop[0] if loop else 0):
                index_at = max(0, min(88, index_at + MOVE[parts[c][i // 2] >> (4 if i & 1 else 0) & 7]))
            tail += struct.pack(e + "hBBhBB", value, index, 0, looped[-1] if looped else value, index_at, 0)
    head = struct.pack(e + "BBHIIII", codec, bool(loop), 0, rate, loop[0] if loop else 0, samples, 0) + lines + infos + tail
    return sections(e, magic, 0x210, [(0x7000, chunk(e, b"INFO", head)), (0x7001, chunk(e, b"DATA", data))]), pcm, [0, 1]


def bwav(codec, channels, samples, rate, loop):
    parts, pcm, coefs = material(codec + 1, False, channels, samples, 6)
    at = [0x40 * ((0x10 + 0x4c * channels + 0x3f) // 0x40)]
    for p in parts:
        at.append((at[-1] + len(p) + 0x3f) & ~0x3f)
    out = b"BWAV" + struct.pack("<HHIHH", 0xfeff, 1, 0, 0, channels)
    for c in range(channels):
        ps, a, b = context(parts[c], coefs[c], loop[0]) if loop and codec else (0, 0, 0)
        out += struct.pack("<HHIII16hIIIIIHhhH", codec, c, rate, samples, samples, *coefs[c], at[c], at[c], bool(loop),
                           loop[1] if loop else 0, loop[0] if loop else 0, ps, a, b, 0)
    for c in range(channels):
        out += bytes(at[c] - len(out)) + parts[c]
    return out, pcm, [0, 1]


def ast(channels, samples, rate, loop, block=0x2760):
    parts, pcm, _ = material(1, True, channels, samples, 7)
    data = b""
    for i in range(0, len(parts[0]), block):
        size = (len(parts[0][i:i + block]) + 31) & ~31
        data += b"BLCK" + struct.pack(">I", size) + bytes(24) + b"".join(p[i:i + block].ljust(size, b"\0") for p in parts)
    head = b"STRM" + struct.pack(">IHHHHIIIIII", len(data), 1, 16, channels, 0xffff if loop else 0, rate, samples,
                                 loop[0] if loop else 0, loop[1] if loop else samples, block, 0)
    return head + bytes(0x40 - len(head)) + data, pcm, [0, 1]


def nibble(sample):
    return sample // 14 * 16 + sample % 14 + 2


def rwav(codec, channels, samples, rate, loop):
    parts, pcm, coefs = material(codec, True, channels, samples, 4)
    data, places = b"", []
    for p in parts:
        data += bytes(-len(data) % 32)
        places.append(len(data))
        data += p
    addr = nibble if codec == 2 else lambda v: v
    table = 28
    lines = 28
    infos_at = table + 4 * channels
    listing = b"".join(struct.pack(">I", infos_at + 28 * c) for c in range(channels))
    adpcm_at = infos_at + 28 * channels
    infos = b"".join(struct.pack(">7I", places[c], adpcm_at + 48 * c, 0, 0, 0, 0, 0) for c in range(channels))
    if codec == 2:
        infos += b"".join(adpcm_info(">", p, c, loop, True) for p, c in zip(parts, coefs))
    head = struct.pack(">BBBBHBBIIIII", codec, bool(loop), channels, 0, rate, 0, 0, addr(loop[0] if loop else 0), addr(samples),
                       lines, 0, 0) + listing + infos
    head = chunk(">", b"INFO", head)
    body = chunk(">", b"DATA", data)
    top = b"RWAV" + struct.pack(">HHIHHIIII", 0xfeff, 0x102, 0x20 + len(head) + len(body), 0x20, 2, 0x20, len(head),
                                0x20 + len(head), len(body))
    return top + head + body, pcm, [0, 1]


def dsp_head(part, coef, samples, rate, loop, big=True, channels=0, block=0):
    e = ">" if big else "<"
    ps, a, b = context(part, coef, loop[0]) if loop else (0, 0, 0)
    return struct.pack(e + "IIIHHIII16hHHhhHhhHH", samples, len(part) * 2, rate, bool(loop), 0, nibble(loop[0]) if loop else 2,
                       nibble(loop[1] - 1) if loop else 0, 2, *coef, 0, part[0], 0, 0, ps, a, b, channels, block) + bytes(18)


def gc_dsp(shape, samples, rate, loop, big=True):
    parts, pcm, coefs = material(2, True, 1 if shape == "mono" else 2, samples, 5)
    marked = shape.startswith("sdk")
    step = int(shape[3:]) if marked else int(shape[1:]) if shape[0] == "i" else 0
    heads = [dsp_head(p, c, samples, rate, loop, big, 2 if marked else 0, step // 8 if marked else 0) for p, c in zip(parts, coefs)]
    if shape == "mono":
        return [heads[0] + parts[0]], pcm
    if shape == "pair":
        return [h + p for h, p in zip(heads, parts)], pcm
    if shape == "whole":
        one = heads[0] + parts[0]
        return [one + bytes(-len(one) % 32) + heads[1] + parts[1]], pcm
    if shape == "after":
        return [b"".join(heads) + b"".join(parts)], pcm
    return [b"".join(heads) + interleave(parts, step, 8)], pcm


def strm(codec, channels, samples, rate, loop, block=0x200):
    parts, lines = [], []
    per = {0: block, 1: block // 2, 2: (block - 4) * 2}[codec]
    count = (samples + per - 1) // per
    rest = samples - (count - 1) * per
    last = {0: rest, 1: rest * 2, 2: 4 + (rest + 1) // 2}[codec]
    last = (last + 3) & ~3
    for c in range(channels):
        rnd = np.random.default_rng(60 + c)
        if codec == 2:
            data, line = b"", []
            for b in range(count):
                n = per if b < count - 1 else rest
                value, index = int(rnd.integers(-9000, 9000)), int(rnd.integers(0, 89))
                body = rnd.integers(0, 256, block - 4 if b < count - 1 else last - 4, "u1").tobytes()
                data += struct.pack("<hH", value, index) + body
                line += ima(body, value, index, n)
        else:
            v = rnd.integers(-128, 128, samples) if codec == 0 else rnd.integers(-32768, 32768, samples)
            data = v.astype("i1" if codec == 0 else "<i2").tobytes()
            line = v * 256 if codec == 0 else v
        parts.append(data)
        lines.append(line)
    data = interleave(parts, block, 4)
    head = b"HEAD" + struct.pack("<IBBHHHIIIIIIII", 0x50, codec, bool(loop), channels, rate, 16756991 // rate, loop[0] if loop else 0,
                                 samples, 0x68, count, block, per, last, rest) + bytes(32)
    top = b"STRM" + struct.pack("<HHIHH", 0xfeff, 0x100, 0x68 + len(data), 0x10, 2)
    return top + head + b"DATA" + struct.pack("<I", len(data) + 8) + data, np.array(lines).T


def swav(codec, words, rate, loop):
    """The body of a SWAV and its samples. The loop is in samples."""
    rnd = np.random.default_rng(70 + codec)
    per = {0: 4, 1: 2, 2: 8}[codec]
    if codec == 2:
        value, index = -1234, 33
        body = rnd.integers(0, 256, words * 4, "u1").tobytes()
        line = ima(body, value, index, words * 8)
        body = struct.pack("<hH", value, index) + body
    else:
        v = rnd.integers(-128, 128, words * 4) if codec == 0 else rnd.integers(-32768, 32768, words * 2)
        body = v.astype("i1" if codec == 0 else "<i2").tobytes()
        line = v * 256 if codec == 0 else v
    extra = codec == 2
    start = (loop[0] if loop else 0) // per + extra
    head = struct.pack("<BBHHHI", codec, bool(loop), rate, 16756991 // rate, start, words + extra - start)
    return head + body, np.array(line)


def swav_file(body):
    return b"SWAV" + struct.pack("<HHIHH", 0xfeff, 0x100, len(body) + 0x18, 0x10, 1) + b"DATA" + struct.pack("<I", len(body) + 8) + body


def adx_file(kind, channels, samples, rate, loop, version=4, state=((0, 0), (0, 0))):
    rnd = np.random.default_rng(80 + kind)
    frames = (samples + 31) // 32 * channels
    data = rnd.integers(0, 256, (frames, 18), "u1")
    scale = rnd.integers(0, 12, frames) if kind == 4 else rnd.integers(0, 2000, frames) | (rnd.integers(0, 4, frames) << 13 if kind == 2 else 0)
    data[:, 0], data[:, 1] = scale >> 8, scale & 255
    data = data.tobytes()
    pcm = adx(data, rate, channels, samples, kind, state)
    head = b""
    if version == 4:
        head += bytes(4) + b"".join(struct.pack(">hh", *state[c]) for c in range(max(channels, 2)))
    if loop:
        head += struct.pack(">HHIIIII", 0, 1, 1, loop[0], 0, loop[1], 0)
    start = 0x14 + len(head) + 6
    start += -start % 4 + 32
    top = struct.pack(">HHBBBBIIHBB", 0x8000, start - 4, kind, 18, 4, channels, rate, samples, 500, version, 0)
    return top + head + bytes(start - 6 - 0x14 - len(head)) + b"(c)CRI" + data + struct.pack(">HH", 0x8001, 14) + bytes(14), pcm


def vag(frames, rate, loop=None, end=1, channels=1, interleave_vagi=0):
    parts, pcm = [], []
    for c in range(channels):
        rnd = np.random.default_rng(90 + c)
        data = rnd.integers(0, 256, (frames, 16), "u1")
        data[:, 0] = rnd.integers(0, 5, frames) << 4 | rnd.integers(1, 13, frames)
        data[:, 1] = 2 if loop else 0
        data[0] = 0
        data[-1, 1] = 3 if loop else end
        if loop:
            data[loop[0] // 28, 1] = 6
        raw = data.tobytes()
        pcm.append(psx(raw))
        parts.append(raw + b"\0\7" + b"\x77" * 14)
    size = len(parts[0])
    if interleave_vagi:
        parts = [p + bytes(-len(p) % interleave_vagi) for p in parts]
        head = b"VAGi" + struct.pack(">I", 0x20) + struct.pack("<I", interleave_vagi) + struct.pack(">II", size, rate)
        return head + bytes(0x800 - len(head)) + interleave(parts, interleave_vagi), np.array(pcm).T
    multi = channels > 1
    head = b"VAGp" + struct.pack(">IIII", 0x20001 if multi else 0x20, 0, size * channels, rate) + bytes(10) + bytes([channels if multi else 0, 0]) + b"name".ljust(16, b"\0")
    return head + interleave(parts, 16), np.array(pcm).T


# --- ARM --------------------------------------------------------------------

ARM_MAIN = r"""
// usage: arm FILE OUT [SONG]. Writes the 16-bit output of OPS.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "decoder.h"

static long os(long call, long a, long b, long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = call;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}
void __attribute__((naked, noreturn)) _start(void) { __asm__ volatile("mov r0, sp\nbic sp, sp, #7\nbl begin\n"); }
__attribute__((noreturn)) void _exit(int code) { for (;;) os(248, code, 0, 0); }
int open(const char *path, int flags, ...) { return os(5, (long)path, flags & O_WRONLY ? 01 | 0100 | 01000 : 0, 0644); }
int close(int f) { return os(6, f, 0, 0); }
ssize_t read(int f, void *p, size_t n) { return os(3, f, (long)p, n); }
ssize_t write(int f, const void *p, size_t n) { return os(4, f, (long)p, n); }
off_t lseek(int f, off_t at, int whence) { return os(19, f, at, whence); }
static uint64_t tls[64];
void *__aeabi_read_tp(void) { return tls; }
static uint8_t arena[16 << 20] __attribute__((aligned(32)));
static size_t used;
void *sbrk(ptrdiff_t n) { void *p = arena + used; return n > (ptrdiff_t)(sizeof(arena) - used) ? (void *)-1 : (used += n, p); }

extern const decoder_ops_t OPS;
static int file;
volatile uint32_t decoder_bad_frames;
bool (*decoder_poll)(void);
size_t dio_read(decoder_t *d, void *dst, size_t n)
{
    size_t left = d->file_size - d->io_pos;
    if (n > left) n = left;
    lseek(file, d->io_pos, SEEK_SET);
    n = read(file, dst, n);
    d->io_pos += n;
    return n;
}
const uint8_t *dio_view(decoder_t *d, size_t n, void *scratch) { return dio_read(d, scratch, n) == n ? scratch : NULL; }
int dio_seek(decoder_t *d, long offset, int whence)
{
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? d->io_pos : d->file_size;
    if (offset < -base || offset > d->file_size - base) return -1;
    d->io_pos = base + offset;
    return 0;
}
long dio_tell(decoder_t *d) { return d->io_pos; }
void format_tag(track_info_t *info, const char *key, int encoding, const void *text, uint32_t n) {}
SPLIT

static int run(int argc, char **argv)
{
    static int16_t pcm[1024 * 2];
    static decoder_t d;
    static track_info_t info;
    if (argc < 3 || (file = open(argv[1], O_RDONLY)) < 0) return 1;
    d.file_size = lseek(file, 0, SEEK_END);
    d.path = argv[1];
    d.ops = &OPS;
    if (argc > 3) d.song = atoi(argv[3]);
    if (!d.ops->open(&d, &info)) { write(2, d.error, strlen(d.error)); return 2; }
    int out = open(argv[2], O_WRONLY);
    for (int block = 0, n; (n = d.ops->read16(&d, pcm, 1 + block * 397 % 1024)) != 0; block++)
        if (n < 0 || write(out, pcm, n * info.channels * 2) != n * info.channels * 2) return 3;
    d.ops->close(&d);
    return decoder_bad_frames ? 4 : 0;
}
__attribute__((used, noreturn)) void begin(long *sp) { _exit(run(sp[0], (char **)(sp + 1))); }
"""


def arm_program(name, ops, folders, split=""):
    """Builds decoders of formats.twl as an ARM program for qemu. None without the tools."""
    gcc = Path(os.environ.get("WONDERFUL_TOOLCHAIN", "/opt/wonderful")) / "toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc"
    emulator = Path.home() / "qemu/root/usr/bin/qemu-arm"
    emulator = str(emulator) if emulator.exists() else shutil.which("qemu-arm")
    if not emulator or not gcc.exists():
        return None
    player = HERE.resolve().parents[1]
    formats = player / "formats.twl"
    program, main = WORK / f"{name}.arm", WORK / f"{name}_arm.c"
    with open(WORK / f"{name}.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        watch = [p for f in folders for p in (formats / f).iterdir() if p.suffix in (".c", ".s", ".h")]
        if not program.exists() or any(p.stat().st_mtime > program.stat().st_mtime for p in [*watch, Path(__file__).resolve()]):
            main.write_text(ARM_MAIN.replace("OPS", ops).replace("SPLIT", split))
            lib = gcc.parent.parent / "arm-none-eabi/lib/thumb/arm946e-s"
            args = [gcc, "-mcpu=arm946e-s+nofp", "-marm", "-O2", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-fshort-enums",
                    f"-I{formats}/common", f"-I{formats}/stream", f"-I{player}/engine", f"-I{player}/codecs/helix",
                    f"-I{player}/common", "-nostdlib", "-Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack", main]
            for p in watch:
                args += [p] if p.suffix == ".c" else ["-x", "assembler-with-cpp", p, "-x", "none"] if p.suffix == ".s" else []
            run = subprocess.run([*map(str, args), str(lib / "libc.a"), "-lgcc", "-o", str(program)], capture_output=True, text=True)
            check(run.returncode == 0, run.stderr[:1500])
    return [emulator, "-cpu", "arm926", str(program)]


def arm_equal(program, path, song=None):
    """The ARM code, assembly included, gives the samples of the host build."""
    outs = [WORK / f"{Path(path).name}-{os.getpid()}.{k}" for k in ("arm", "host")]
    extra = [] if song is None else [str(song)]
    run = subprocess.run([*program, str(path), str(outs[0]), *extra], capture_output=True, text=True)
    check(run.returncode == 0, f"ARM exit {run.returncode} {run.stderr[-300:]}")
    whole = str(path) if song is None else f"{path}*{song}"
    run = subprocess.run([DECODE, "raw", whole, str(outs[1])], capture_output=True, text=True)
    check(run.returncode == 0, f"host exit {run.returncode}")
    a, b = np.fromfile(outs[0], "<i2"), np.fromfile(outs[1], "<i4") >> 16
    for out in outs:
        out.unlink()
    check(len(a) == len(b) and len(a) > 1000, f"{len(a)} samples on ARM, {len(b)} on the host")
    check(np.array_equal(a, b), f"ARM differs at {np.flatnonzero(a != b)[:4]}")
    return len(a)


def on_arm():
    program = arm_program("stream", "stream_ops", ["stream"])
    if not program:
        return "no qemu-arm or ARM compiler, skipped"
    total = 0
    n = 40007
    for name, data in (("arm.brstm", rstm(2, 2, n, 32000, (14336, n))[0]), ("arm1.brstm", rstm(2, 1, n, 32000, (5000, n))[0]),
                       ("arm.dsp", gc_dsp("i8", n, 32000, (3003, 38009))[0][0]), ("arm.adx", adx_file(3, 2, n, 44100, (4129, 39000))[0]),
                       ("arm.strm", strm(2, 2, n, 32728, (5080, n))[0]), ("arm.vag", vag(1500, 44100, (2800, 42000))[0]),
                       ("arm16.brstm", rstm(1, 2, n, 32000, (4096, n))[0])):
        (WORK / name).write_bytes(data)
        total += arm_equal(program, WORK / name)
    return f"{total} samples equal"


# --- Cases ------------------------------------------------------------------

def verify(path, pcm, rate, loop, channels=None, rounds=16):
    ours, fields = decode(path)
    want = played(pcm, rate, loop)
    check(int(fields["rate"]) == rate and int(fields["channels"]) == want.shape[1], str(fields))
    check(int(fields["frames"]) == len(want) == len(ours), f"length {len(ours)} {fields['frames']}, expected {len(want)}")
    if not np.array_equal(ours, want):
        at = int(np.argmax((ours != want).any(1)))
        check(False, f"differs from frame {at} (loop {loop}): {ours[at] >> 16} instead of {want[at] >> 16}")
    seek = stress(path, 14)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    check(info(path, "probe")["frames"] == fields["frames"], "probe")
    if rounds:
        fuzz(path, rounds, 512)
    return f"{fields['codec']} {fields['kbps']} kbps"


def built(name, build, rate, loop):
    path = WORK / name
    data, pcm, pick = build(rate=rate, loop=loop)
    path.write_bytes(data)
    if pcm.shape[1] > 1:
        pcm = pcm[:, pick] if pick else pcm[:, :2]
    return verify(path, pcm, rate, loop)


def simple(name, build, rate, loop):
    path = WORK / name
    data, pcm = build(rate=rate, loop=loop)
    path.write_bytes(data)
    pcm = pcm.reshape(len(pcm), -1)[:, :2]
    return verify(path, pcm, rate, loop)


def dsp_case(name, shape, samples, rate, loop, big=True):
    files, pcm = gc_dsp(shape, samples, rate, loop, big)
    if shape != "pair":
        path = WORK / f"{name}.dsp"
        path.write_bytes(files[0])
        return verify(path, pcm, rate, loop)
    for side, data in zip("lr", files):
        (WORK / f"{name}_{side}.dsp").write_bytes(data)
    text = verify(WORK / f"{name}_l.dsp", pcm, rate, loop)
    verify(WORK / f"{name}_r.dsp", pcm, rate, loop, rounds=0)
    return text + ", both sides"


def swav_case(codec, words, rate, loop):
    path = WORK / f"wave{codec}{'l' if loop else ''}.swav"
    body, pcm = swav(codec, words, rate, loop)
    path.write_bytes(swav_file(body))
    return verify(path, pcm, rate, loop)


def encoder(wave, pairs, unit, levels, width):
    """Frames of the predictor pair and step that fit best: [(pair, level, codes)]."""
    a = b = 0
    out = []
    for f in range(0, len(wave), width):
        best = None
        for p, (c1, c2) in enumerate(pairs):
            for level, step in levels:
                h1, h2, codes, worst = a, b, [], 0
                for x in wave[f:f + width]:
                    guess = (c1 * h1 + c2 * h2 + unit // 2) // unit
                    n = max(-8, min(7, round((x - guess) / step)))
                    h1, h2 = clip(n * step + guess), h1
                    worst = max(worst, abs(h1 - x))
                    codes.append(n & 15)
                if best is None or worst < best[0]:
                    best = worst, (p, level, codes), h1, h2
        out.append(best[1])
        a, b = best[2:]
    return out


def cut(name, build, rate, frames):
    """A file cut off in the middle plays up to there, without its loop."""
    data, pcm = build(rate=rate, loop=(1000, frames))[:2]
    path = WORK / name
    path.write_bytes(data[:len(data) * 3 // 5])
    ours, fields = decode(path)
    check(len(pcm) * 0.4 < len(ours) < len(pcm) * 0.65, f"{len(ours)} of {len(pcm)}")
    full = len(ours) // 1000 * 1000 - 1000
    check(np.array_equal(ours[:full] >> 16, pcm[:full, :ours.shape[1]]), "values")
    return f"{len(ours)} of {len(pcm)} frames"


def against_ffmpeg(name, build, model=None, least=0.99):
    """ffmpeg has its own demuxers for these containers. Its GameCube and
    PlayStation decoders cut where the hardware rounds, so the model of this
    test can do the same and must then agree with it to the bit."""
    path = WORK / name
    data, pcm = build(loop=None)[:2]
    path.write_bytes(data)
    pcm = pcm.reshape(len(pcm), -1)
    ref = reference(path)[:, :pcm.shape[1]] >> 16
    want = pcm if model is None else model(pcm.shape[1])
    n = min(len(ref), len(want))
    n = int(least * len(want)) if n >= int(least * len(want)) else 0
    check(n and np.array_equal(ref[:n], want[:n]), f"the model differs from ffmpeg, {len(ref)} frames")
    ours, fields = decode(path)
    check(np.array_equal(ours >> 16, pcm), "ours differs from the model")
    return f"{fields['codec']}, {n} frames"


def cut_dsp(samples, seed):
    return lambda channels: np.array([dsp(noise_dsp(seed * 100 + c, samples), COEF[c & 1], samples, 0)
                                      for c in range(channels)]).T


def cut_psx(frames):
    def model(channels):
        data = (WORK / "ff.vag").read_bytes()[48:48 + frames * 16]
        return np.array([psx(data, False)]).T
    return model


def adx_encoded(channels):
    """Music through the encoder of ffmpeg."""
    path = WORK / f"enc{channels}.adx"
    ff("-i", source(44100, 3, channels), "-c:a", "adpcm_adx", path)
    ours, fields = decode(path)
    ref = reference(source(44100, 3, channels))
    level = snr(ours, ref)
    check(level > 20 and abs(len(ours) - len(ref)) < 64, f"{level:.1f} dB, {len(ours)} frames")
    return f"{level:.1f} dB against the source"


def no_click():
    """A steady tone must run through the loop point without a step."""
    rate, period = 32000, 100
    samples, loop = 14 * 700, (1400, 1400 + period * 80)
    wave = [round(12000 * np.sin(2 * np.pi * i / period)) for i in range(samples)]
    coef = [0, 0, 2048, 0, 4088, -2048, 0, 0] + [0] * 8
    data = b"".join(bytes([2 << 4 | e]) + bytes(c[i] << 4 | c[i + 1] for i in range(0, 14, 2))
                    for _, e, c in encoder(wave, [(4088, -2048)], 2048, [(i, 1 << i) for i in range(12)], 14))
    head = dsp_head(data, coef, samples, rate, loop)
    results = []
    for clear in (False, True):     # Some tools leave the loop state out
        path = WORK / f"tone{clear}.dsp"
        path.write_bytes((head[:0x44] + bytes(6) + head[0x4a:] if clear else head) + data)
        ours = decode(path)[0][:, 0] >> 16
        at = loop[1]
        ideal = 12000 * np.sin(2 * np.pi * np.arange(at - 300, at + 300) / period)
        results.append(np.abs(ours[at - 300:at + 300] - ideal).max())
    check(max(results) < 40, f"error at the loop {results}")
    return f"error at most {max(results):.0f} of 12000"


def songs():
    out = []
    for path in sorted((SAMPLES / "nds").glob("*")):
        if path.suffix.lower() in (".brstm", ".bcstm", ".bfstm", ".adx", ".vag", ".strm", ".swav", ".dsp", ".bwav", ".hps"):
            fields = info(path)
            check(stress(path)["worst"] == 0, path.name)
            out.append(f"{path.name} {fields['codec']}")
    return ", ".join(out) or "no real files in samples/nds, skipped"


def refused():
    """Clear messages instead of noise."""
    from common import SAN
    head = struct.pack(">HHBBBBIIHBB", 0x8000, 0x40, 3, 18, 4, 1, 44100, 9999, 500, 4, 8)
    for name, data, text in (("key.adx", head, "Encrypted"), ("ahx.adx", head[:4] + b"\x10" + head[5:], "AHX")):
        (WORK / name).write_bytes(data + bytes(500))
        run = subprocess.run([SAN, "info", str(WORK / name)], capture_output=True, text=True)
        check(run.returncode == 2 and text in run.stderr, run.stderr)


def cases():
    out = []
    n = 40007
    whole = (14336, n)
    for codec, kind in ((0, "pcm8"), (1, "pcm16"), (2, "dsp")):
        start = {0: 8192, 1: 4096, 2: 14336}[codec]
        for ch in (1, 2):
            out.append((f"brstm {kind} {ch}", partial(built, f"{kind}{ch}.brstm", partial(rstm, codec, ch, n), 32000, (start, n))))
            for magic, ext, big in ((b"CSTM", "bcstm", False), (b"FSTM", "bfstm", True), (b"FSTM", "bfstm", False)):
                name = f"{kind}{ch}{'be' if big else 'le'}.{ext}"
                out.append((f"{ext} {kind} {ch} {'BE' if big else 'LE'}", partial(
                    built, name, partial(cstm, magic, big, 0x400 if big else 0x20000, codec, ch, n), 32728, (start, n))))
            out.append((f"brwav {kind} {ch}", partial(built, f"{kind}{ch}.brwav", partial(rwav, codec, ch, n), 22050, (4900, n))))
            for magic, ext, big in ((b"CWAV", "bcwav", False), (b"FWAV", "bfwav", True)):
                out.append((f"{ext} {kind} {ch}", partial(built, f"{kind}{ch}.{ext}", partial(cwav, magic, big, codec, ch, n), 24000, (4900, n))))
    out += [
        ("bcwav ima 2", partial(built, "ima2.bcwav", partial(cwav, b"CWAV", False, 3, 2, n), 22050, (1001, n))),
        ("brstm no loop", partial(built, "once.brstm", partial(rstm, 2, 2, n), 44100, None)),
        ("brstm old version", partial(built, "old.brstm", partial(rstm, 2, 2, n, early=True), 32000, whole)),
        ("brstm tracks", partial(built, "tracks.brstm", partial(rstm, 2, 6, n, tracks=[[2, 3], [0, 1], [4, 5]]), 32000, whole)),
        ("brstm mono track", partial(built, "single.brstm", partial(rstm, 2, 3, n, tracks=[[2], [0, 1]]), 32000, whole)),
        ("bfstm tracks", partial(built, "tracks.bfstm", partial(cstm, b"FSTM", True, 0x401, 2, 4, n, tracks=[[2, 3], [0, 1]]), 48000, whole)),
        ("bcstm full last block", partial(built, "even.bcstm", partial(cstm, b"CSTM", False, 0x200, 2, 2, 14336 * 3), 32000, (0, 14336 * 3))),
    ]
    for shape in ("mono", "i8", "i256", "i32768", "sdk8", "sdk256", "after", "whole", "pair"):
        out.append((f"dsp {shape}", partial(dsp_case, f"std-{shape}", shape, n, 32000, (3003, 38009))))
    out += [("dsp once", partial(dsp_case, "once", "i8", n, 48000, None)),
            ("dsp little endian", partial(dsp_case, "le", "mono", n, 32028, (0, n), False))]
    for codec, kind in ((0, "pcm8"), (1, "pcm16"), (2, "ima")):
        for ch in (1, 2):
            out.append((f"strm {kind} {ch}", partial(simple, f"{kind}{ch}.strm", partial(strm, codec, ch, n), 32728, (5080, n))))
        out.append((f"swav {kind}", partial(swav_case, codec, 5000, 22050, (800, {0: 20000, 1: 10000, 2: 40000}[codec]))))
        out.append((f"swav {kind} once", partial(swav_case, codec, 5000, 16000, None)))
    out += [
        ("strm large blocks", partial(simple, "large.strm", partial(strm, 1, 2, 90001, block=0x10000), 44100, (12345, 90001))),
        ("adx v4", partial(simple, "v4.adx", partial(adx_file, 3, 2, n, state=((900, 700), (-300, 20))), 44100, (4129, 39000))),
        ("adx v3 mono", partial(simple, "v3.adx", partial(adx_file, 3, 1, n, version=3), 32000, (64, n))),
        ("adx once", partial(simple, "once.adx", partial(adx_file, 3, 2, n), 48000, None)),
        ("adx fixed", partial(simple, "fixed.adx", partial(adx_file, 2, 2, n), 44100, (32, n))),
        ("adx exponential", partial(simple, "exp.adx", partial(adx_file, 4, 2, n), 44100, None)),
        ("vag loop", partial(simple, "loop.vag", partial(vag, 1500), 44100, (2800, 42000))),
        ("vag once", partial(simple, "once.vag", partial(vag, 1500), 22050, None)),
        ("vag two channels", partial(simple, "two.vag", partial(vag, 1500, channels=2), 48000, (28, 42000))),
        ("vag interleaved", partial(simple, "turns.vag", partial(vag, 1500, channels=2, interleave_vagi=0x2000), 44100, None)),
        ("brstm ffmpeg", partial(against_ffmpeg, "ff.brstm", partial(rstm, 2, 2, n, 32000), cut_dsp(n, 1))),
        ("bfstm ffmpeg", partial(against_ffmpeg, "ff.bfstm", partial(cstm, b"FSTM", True, 0x400, 2, 2, n, 32000), cut_dsp(n, 2))),
        ("bcstm ffmpeg", partial(against_ffmpeg, "ff.bcstm", partial(cstm, b"CSTM", False, 0x20000, 2, 2, n, 32000), cut_dsp(n, 2))),
        ("vag ffmpeg", partial(against_ffmpeg, "ff.vag", partial(vag, 1500, 44100), cut_psx(1500))),
        # ffmpeg takes the last block of PCM16 for ADPCM and stops early.
        ("brstm pcm16 ffmpeg", partial(against_ffmpeg, "ff16.brstm", partial(rstm, 1, 2, 40960, 32000), None, 0.9)),
        ("ast ffmpeg", partial(against_ffmpeg, "ffast.brstm", partial(ast, 2, 5040 * 8, 32000))),
        ("ast", partial(built, "ast.brstm", partial(ast, 2, n), 32000, (5040, n))),
        ("ast four channels", partial(built, "ast4.brstm", partial(ast, 4, n), 48000, None)),
        ("bwav dsp 2", partial(built, "bwav2.brstm", partial(bwav, 1, 2, n), 48000, (4900, n))),
        ("bwav dsp 1", partial(built, "bwav1.brstm", partial(bwav, 1, 1, n), 48000, None)),
        ("bwav pcm16 2", partial(built, "bwavp.brstm", partial(bwav, 0, 2, n), 48000, (77, n))),
        ("adx ffmpeg mono", partial(adx_encoded, 1)), ("adx ffmpeg stereo", partial(adx_encoded, 2)),
        ("cut brstm", partial(cut, "cut.brstm", partial(rstm, 2, 2, 120000), 32000, 120000)),
        ("cut dsp", partial(cut, "cut.dsp", lambda rate, loop: (lambda f: (f[0][0], f[1]))(gc_dsp("i8", 60000, rate, loop)), 32000, 60000)),
        ("cut strm", partial(cut, "cut.strm", partial(strm, 2, 2, 60000), 32000, 60000)),
        ("no click", no_click), ("ARM code", on_arm), ("messages", refused), ("real files", songs),
    ]
    return out
