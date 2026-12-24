#!/usr/bin/env python3
"""Animated memos (.ppm, "PARA") written from the public format notes, and a
second, slow decoder. usage: make_memo.py DIR          test files and .ref
                              make_memo.py --ref FILE.ppm OUT.ref
A .ref holds what test_memo_ppm.c expects: every layer and all of the sound."""
import math, random, struct, sys
from pathlib import Path
import numpy as np

W, H, RATE = 256, 192, 8192
FPS = {8: 3000, 7: 2000, 6: 1200, 5: 600, 4: 400, 3: 200, 2: 100, 1: 50}
STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
        107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
        876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
        4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
        22385, 24623, 27086, 29794, 32767]
TURN = [-1, -1, -1, -1, 2, 4, 6, 8]


def shift(a, dx, dy):
    """The picture moved right and down, empty where nothing was."""
    out = np.zeros_like(a)
    h, w = a.shape
    if abs(dx) >= w or abs(dy) >= h: return out
    out[max(dy, 0):h + min(dy, 0), max(dx, 0):w + min(dx, 0)] = \
        a[max(-dy, 0):h + min(-dy, 0), max(-dx, 0):w + min(-dx, 0)]
    return out


def nibble(state, code):
    value, index = state
    step = STEP[index]
    diff = step >> 3
    if code & 1: diff += step >> 2
    if code & 2: diff += step >> 1
    if code & 4: diff += step
    value = max(-32768, min(32767, value - diff if code & 8 else value + diff))
    return value, max(0, min(88, index + TURN[code & 7]))


def adpcm(track):
    if len(track) <= 4: return []
    value, index = struct.unpack_from("<hB", track)
    out, state = [], (value, index)
    for byte in track[4:]:
        for code in (byte & 15, byte >> 4):
            state = nibble(state, code)
            out.append(state[0])
    return out


def pack_sound(pcm, value=0, index=0):
    out, codes, state = bytearray(struct.pack("<hBB", value, index, 0)), [], (value, index)
    for want in pcm:
        code = min(range(16), key=lambda c: abs(nibble(state, c)[0] - want))
        state = nibble(state, code)
        codes.append(code)
    codes += [0] * (-len(codes) % 8)
    return bytes(out + bytes(a | b << 4 for a, b in zip(codes[::2], codes[1::2])))


def pack_layer(a, rng):
    """Line kinds and data. Usually the shortest kind, sometimes another one."""
    kinds, data = bytearray(48), bytearray()
    rows = np.packbits(a, axis=1, bitorder="little")
    for y, row in enumerate(rows):
        forms = {3: bytes(row)}
        for kind, idle in (1, 0), (2, 255):
            used = [x for x in range(32) if row[x] != idle]
            forms[kind] = struct.pack(">I", sum(1 << 31 - x for x in used)) + bytes(row[x] for x in used)
        if not row.any(): forms[0] = b""
        kind = rng.choice(list(forms)) if rng.random() < .1 else min(forms, key=lambda k: len(forms[k]))
        kinds[y // 4] |= kind << y % 4 * 2
        data += forms[kind]
    return bytes(kinds), bytes(data)


def decode(d):
    """(frames, sound): every frame as (paper, pen, pen, layers) and the mix."""
    size, _, count = struct.unpack_from("<IIH", d, 4)
    count += 1
    table = struct.unpack_from("<H", d, 0x6a0)[0]
    base = 0x6a8 + table
    old, frames = np.zeros((2, H, W), np.uint8), []
    for i in range(count):
        at = base + struct.unpack_from("<I", d, 0x6a8 + 4 * i)[0]
        head = d[at]
        at += 1
        dx = dy = 0
        if not head & 128 and head & 0x60:
            dx, dy = struct.unpack_from("<bb", d, at)
            at += 2
        kinds = d[at:at + 96]
        at += 96
        new = np.zeros((2 * H, 32), np.uint8)
        for y in range(2 * H):
            kind = kinds[y // 4] >> y % 4 * 2 & 3
            if kind == 3:
                new[y] = np.frombuffer(d, np.uint8, 32, at)
                at += 32
            elif kind:
                if kind == 2: new[y] = 255
                flags = struct.unpack_from(">I", d, at)[0]
                at += 4
                for x in range(32):
                    if flags >> 31 - x & 1:
                        new[y, x] = d[at]
                        at += 1
        now = np.unpackbits(new, axis=1, bitorder="little").reshape(2, H, W)
        if not head & 128 and i:
            now = now ^ np.stack([shift(layer, dx, dy) for layer in old])
        frames.append((head & 1, head >> 1 & 3, head >> 3 & 3, now))
        old = now
    # Sound
    sound = 0x6a0 + size
    head = (sound + count + 3) & ~3
    sizes, (speed, recorded) = struct.unpack_from("<4I", d, head), d[head + 16:head + 18]
    fps, was = FPS[8 - speed], FPS[8 - recorded]
    tracks, at = [], head + 32
    for n in sizes:
        tracks.append(adpcm(d[at:at + n]))
        at += n
    start = lambda n: n * RATE * 100 // fps
    total = start(count)
    mix = np.zeros(total, np.int32)
    if tracks[0]:
        music = tracks[0] + [0, 0]
        step = (fps << 16) // was
        for k in range(total):
            i = k * step >> 16
            if i >= len(tracks[0]): break
            a, b = music[i], music[i + 1]
            mix[k] = a + ((b - a) * ((k * step & 0xffff) >> 4) >> 12)
    for e in range(3):
        effect, part = tracks[e + 1], np.zeros(total, np.int32)
        if not effect: continue
        for i in range(count):
            if d[sound + i] >> e & 1:
                at = start(i)
                n = min(len(effect), total - at)
                part[at:] = 0       # A new start ends the old one
                part[at:at + n] = effect[:n]
        mix = np.clip(mix + part, -32768, 32767)
    return fps, frames, mix.astype("<i2")


def reference(d):
    fps, frames, mix = decode(d)
    out = [struct.pack("<II", len(frames), fps)]
    for paper, a, b, layers in frames:
        out += [bytes((paper, a, b, 0)), np.packbits(layers, axis=2, bitorder="little").tobytes()]
    return b"".join(out + [struct.pack("<I", len(mix)), mix.tobytes()])


def drawing(rng, i, dense):
    a = np.zeros((2, H, W), np.uint8)
    for layer in a:
        for _ in range(rng.randint(0, 6)):
            x, y, w, h = rng.randrange(W), rng.randrange(H), rng.randint(1, 160), rng.randint(1, 60)
            layer[y:y + h, x:x + w] ^= 1
        x, y = rng.randrange(W), rng.randrange(H)
        for _ in range(400):
            x, y = (x + rng.randint(-2, 2)) % W, (y + rng.randint(-2, 2)) % H
            layer[y, x] = 1
    if dense: a[0, 40:90] = np.random.default_rng(i).integers(0, 2, (50, W))
    return a


def memo(seed, count=20, speed=8, recorded=8, music=0, effects=(0, 0, 0), flags=0x42, lock=0, name="지민", dense=False,
         mono=False):
    rng = random.Random(seed)
    head, table, body, old = [], [], bytearray(), np.zeros((2, H, W), np.uint8)
    for i in range(count):
        paper = rng.randrange(2) | rng.randint(0, 3) << 1 | rng.randint(1, 3) << 3
        if i and mono and rng.random() < .3:
            table.append(table[-1])     # Frames may share their data
            continue
        key = mono or not i or rng.random() < .2
        dx = dy = 0
        if key: now = diff = drawing(rng, i, dense)
        else:
            if rng.random() < .4: dx, dy = rng.randint(-128, 127), rng.randint(-128, 127)
            if rng.random() < .3: dx, dy = rng.choice([(0, 5), (-32, 0), (64, -1), (31, 1), (-33, -7)])
            moved = np.stack([shift(layer, dx, dy) for layer in old])
            now = moved ^ (drawing(rng, i, False) if rng.random() < .3 else 0)
            now[rng.randrange(2), rng.randrange(H)] ^= 1
            diff = now ^ moved
        table.append(len(body))
        body.append(paper | (128 if key else 0) | (rng.choice([32, 64, 96]) if dx or dy else 0))
        if dx or dy: body += struct.pack("<bb", dx, dy)
        parts = [pack_layer(layer, rng) for layer in diff]
        body += parts[0][0] + parts[1][0] + parts[0][1] + parts[1][1]
        old = now
    tone = lambda n, f, v: [int(v * math.sin(k * f) * (1 - k / n)) for k in range(n)]
    tracks = [pack_sound(tone(music, .21, 20000), 12, 24) if music else b""]
    tracks += [pack_sound(tone(n, .1 + .13 * e, 15000)) if n else b"" for e, n in enumerate(effects)]
    table = struct.pack(f"<{count}I", *table)
    size = 8 + len(table) + len(body)
    size += -size % 4
    body += bytes(size - 8 - len(table) - len(body))
    sound = sum(map(len, tracks))
    text = lambda s: s.encode("utf-16le")[:20].ljust(22, b"\0")
    out = b"PARA" + struct.pack("<IIHH", size, sound, count - 1, 0x24)
    out += struct.pack("<HH", lock, count // 2) + text("first") + text("parent") + text(name)
    out = out.ljust(0x9a, b"\1") + struct.pack("<IH", 800000000, 0)
    out += bytes(rng.randrange(256) for _ in range(1536))
    out += struct.pack("<HHHH", len(table), 0, 0, flags) + table + body
    assert len(out) == 0x6a0 + size
    out += bytes(rng.randrange(8) if rng.random() < .3 else 0 for _ in range(count))
    out += bytes(-len(out) % 4)
    out += struct.pack("<4IBB", *map(len, tracks), 8 - speed, 8 - recorded).ljust(32, b"\0")
    return out + b"".join(tracks) + bytes(range(128)) + bytes(16)


def main():
    if sys.argv[1] == "--ref":
        Path(sys.argv[3]).write_bytes(reference(Path(sys.argv[2]).read_bytes()))
        return
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    files = {
        "one": memo(1, 1, 6),
        "plain": memo(2, 24, 6, 6, music=9000),
        "slow": memo(3, 9, 3, 6, music=30000, effects=(3000, 0, 9000), flags=0x40, lock=1),
        "fast": memo(4, 60, 8, 4, music=9000, effects=(4000, 6000, 16000), dense=True, name="Ann\ue000 B"),
        "hidden": memo(5, 40, 7, 7, effects=(0, 500, 0), flags=0x72, name=""),
        "shared": memo(6, 50, 5, 5, music=70000, mono=True, name="열글자이름이다아아요요"),
        "half": memo(7, 5, 1, 2, music=20000, effects=(16000, 16000, 16000)),
    }
    for name, data in files.items():
        (out / f"{name}.ppm").write_bytes(data)
        (out / f"{name}.ref").write_bytes(reference(data))
    print(f"{len(files)} memos in {out}")


if __name__ == "__main__":
    main()
