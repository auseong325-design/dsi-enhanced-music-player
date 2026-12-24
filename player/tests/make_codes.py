#!/usr/bin/env python3
"""Pictures of QR codes for test_qr_read.c, as a camera would see them: at an
angle, blurred, noisy, in uneven light, stained, small, bent, light on dark, in
a mirror. The codes come from an encoder of its own below (all versions,
levels, masks and kinds of characters) and, with a file of modules written by
"test_qr_read codes", from studio.twl/qr.c.

usage: make_codes.py DIR [pictures of a kind] [modules file]"""
import math
import pathlib
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

ALNUM = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:"
# (check words of a block, blocks) by version, for L M Q H; from table 9 of the standard.
TABLE = """7.1 10.1 13.1 17.1|10.1 16.1 22.1 28.1|15.1 26.1 18.2 22.2|20.1 18.2 26.2 16.4|26.1 24.2 18.4 22.4|18.2 16.4 24.4 28.4|20.2 18.4 18.6 26.5
24.2 22.4 22.6 26.6|30.2 22.5 20.8 24.8|18.4 26.5 24.8 28.8|20.4 30.5 28.8 24.11|24.4 22.8 26.10 28.11|26.4 22.9 24.12 22.16|30.4 24.9 20.16 24.16
22.6 24.10 30.12 24.18|24.6 28.10 24.17 30.16|28.6 28.11 28.16 28.19|30.6 26.13 28.18 28.21|28.7 26.14 26.21 26.25|28.8 26.16 30.20 28.25
28.8 26.17 28.23 30.25|28.9 28.17 30.23 24.34|30.9 28.18 30.25 30.30|30.10 28.20 30.27 30.32|26.12 28.21 30.29 30.35|28.12 28.23 28.34 30.37
30.12 28.25 30.34 30.40|30.13 28.26 30.35 30.42|30.14 28.28 30.38 30.45|30.15 28.29 30.40 30.48|30.16 28.31 30.43 30.51|30.17 28.33 30.45 30.54
30.18 28.35 30.48 30.57|30.19 28.37 30.51 30.60|30.19 28.38 30.53 30.63|30.20 28.40 30.56 30.66|30.21 28.43 30.59 30.70|30.22 28.45 30.62 30.74
30.24 28.47 30.65 30.77|30.25 28.49 30.68 30.81""".replace("\n", "|")
TABLE = [[tuple(map(int, k.split("."))) for k in v.split()] for v in TABLE.split("|")]

EXP = [1]
for _ in range(254):
    EXP.append(EXP[-1] * 2 ^ (0x11d if EXP[-1] & 128 else 0))
LOG = {v: i for i, v in enumerate(EXP)}


def marks(v):
    """Places of the alignment marks along one side."""
    if v == 1:
        return []
    n, last = v // 7 + 2, 4 * v + 10
    gap = 26 if v == 32 else math.ceil((last - 6) / (2 * n - 2)) * 2
    return [6] + [last - gap * i for i in range(n - 2, -1, -1)]


def frame(v):
    """The fixed modules, and which ones are free for data."""
    n = 17 + 4 * v
    m = np.zeros((n, n), np.uint8)
    free = np.ones((n, n), bool)
    for y, x in ((0, 0), (0, n - 7), (n - 7, 0)):
        free[max(0, y - 1):y + 8, max(0, x - 1):x + 8] = False
        m[y:y + 7, x:x + 7] = 1
        m[y + 1:y + 6, x + 1:x + 6] = 0
        m[y + 2:y + 5, x + 2:x + 5] = 1
    m[6, 8:n - 8:1] = m[8:n - 8, 6] = 1 - (np.arange(8, n - 8) & 1)
    free[6] = free[:, 6] = False
    p = marks(v)
    for y in p:
        for x in p:
            if (y, x) in ((6, 6), (6, p[-1]), (p[-1], 6)):
                continue
            free[y - 2:y + 3, x - 2:x + 3] = False
            m[y - 2:y + 3, x - 2:x + 3] = 1
            m[y - 1:y + 2, x - 1:x + 2] = 0
            m[y, x] = 1
    free[8, :9] = free[:9, 8] = free[8, n - 8:] = free[n - 8:, 8] = False
    m[n - 8, 8] = 1
    if v >= 7:
        rest = v << 12
        for i in range(17, 11, -1):
            if rest >> i & 1:
                rest ^= 0x1f25 << (i - 12)
        bits = v << 12 | rest
        for i in range(18):
            m[i // 3, n - 11 + i % 3] = m[n - 11 + i % 3, i // 3] = bits >> i & 1
        free[:6, n - 11:n - 8] = free[n - 11:n - 8, :6] = False
    return m, free


def room(v, level):
    _, free = frame(v)
    ec, count = TABLE[v - 1][level]
    return int(free.sum()) // 8 - ec * count


def width(kind, v):
    return {1: (10, 12, 14), 2: (9, 11, 13), 4: (8, 16, 16), 8: (8, 10, 12)}[kind][0 if v < 10 else 1 if v < 27 else 2]


def segment(kind, data, v):
    """Bits of one segment. kind: 1 digits, 2 capitals, 4 bytes, 8 kanji, 7 the number of a character set."""
    if kind == 7:
        return f"0111{data:08b}"
    n = len(data) // 2 if kind == 8 else len(data)
    out = f"{kind:04b}{n:0{width(kind, v)}b}"
    if kind == 1:
        out += "".join(f"{int(data[i:i + 3]):0{3 * len(data[i:i + 3]) + 1}b}" for i in range(0, n, 3))
    elif kind == 2:
        for i in range(0, n, 2):
            a = [ALNUM.index(c) for c in data[i:i + 2]]
            out += f"{a[0] * 45 + a[1]:011b}" if len(a) == 2 else f"{a[0]:06b}"
    elif kind == 4:
        out += "".join(f"{b:08b}" for b in data)
    else:
        for i in range(0, len(data), 2):
            c = data[i] << 8 | data[i + 1]
            c -= 0x8140 if c < 0xa000 else 0xc140
            out += f"{(c >> 8) * 0xc0 + (c & 255):013b}"
    return out


def checks(data, n):
    g = [1]
    for i in range(n):
        g = [(g[j] if j < len(g) else 0) ^ (EXP[(LOG[g[j - 1]] + i) % 255] if j and g[j - 1] else 0) for j in range(len(g) + 1)]
    r = list(data) + [0] * n
    for i in range(len(data)):
        if r[i]:
            k = LOG[r[i]]
            for j, c in enumerate(g):
                if c:
                    r[i + j] ^= EXP[(LOG[c] + k) % 255]
    return r[len(data):]


MASKS = [lambda x, y: (x + y) % 2, lambda x, y: y % 2, lambda x, y: x % 3, lambda x, y: (x + y) % 3, lambda x, y: (y // 2 + x // 3) % 2,
         lambda x, y: x * y % 2 + x * y % 3, lambda x, y: (x * y % 2 + x * y % 3) % 2, lambda x, y: ((x + y) % 2 + x * y % 3) % 2]


def encode(segments, level, mask, least=1):
    """Modules of the smallest code from version `least` on that holds the segments."""
    for v in range(least, 41):
        bits = "".join(segment(k, d, v) for k, d in segments)
        if len(bits) <= room(v, level) * 8:
            break
    else:
        raise ValueError("too long")
    bits += "0" * min(4, room(v, level) * 8 - len(bits))
    bits += "0" * (-len(bits) % 8)
    data = [int(bits[i:i + 8], 2) for i in range(0, len(bits), 8)]
    data += [(0xec, 0x11)[i % 2] for i in range(room(v, level) - len(data))]
    ec, count = TABLE[v - 1][level]
    short, more = divmod(len(data), count)
    parts, at = [], 0
    for i in range(count):
        n = short + (i >= count - more)
        parts.append(data[at:at + n])
        at += n
    tails = [checks(p, ec) for p in parts]
    words = [p[i] for i in range(short + 1) for p in parts if i < len(p)] + [t[i] for i in range(ec) for t in tails]
    m, free = frame(v)
    n = len(m)
    stream = (w >> k & 1 for w in words for k in range(7, -1, -1))
    up, x = True, n - 1
    while x > 0:
        if x == 6:
            x -= 1
        for y in range(n - 1, -1, -1) if up else range(n):
            for c in (x, x - 1):
                if free[y, c]:
                    m[y, c] = next(stream, 0) ^ (MASKS[mask](c, y) == 0)
        up, x = not up, x - 2
    form = (1, 0, 3, 2)[level] << 3 | mask
    rest = form << 10
    for i in range(14, 9, -1):
        if rest >> i & 1:
            rest ^= 0x537 << (i - 10)
    form = (form << 10 | rest) ^ 0x5412
    for i in range(15):
        b = form >> i & 1
        m[(i, i + 1, 8)[(i > 5) + (i > 7)], 8 if i < 8 else 7 if i == 8 else 14 - i] = b
        if i < 8:
            m[8, n - 1 - i] = b
        else:
            m[n - 15 + i, 8] = b
    m[n - 8, 8] = 1
    return m


# ---------------------------------------------------------------------------
# What a camera makes of it

def smooth(a, sigma):
    if sigma < .05:
        return a
    r = max(1, int(3 * sigma + .5))
    k = np.exp(-np.arange(-r, r + 1) ** 2 / (2 * sigma * sigma))
    k /= k.sum()
    for axis in (0, 1):
        p = np.pad(a, [(r, r) if i == axis else (0, 0) for i in (0, 1)], mode="edge")
        a = sum(w * p[(slice(None), slice(i, i + a.shape[1])) if axis else slice(i, i + a.shape[0])] for i, w in enumerate(k))
    return a


def surroundings(rng, w, h):
    """A table with papers, lines of text and stripes on it."""
    a = np.full((h, w), rng.uniform(60, 200))
    for _ in range(12):
        x, y, u, v = rng.integers(0, w), rng.integers(0, h), rng.integers(20, w // 2), rng.integers(12, h // 2)
        a[y:y + v, x:x + u] = rng.uniform(20, 240)
        if rng.random() < .6:
            ink, gap = rng.uniform(0, 255), int(rng.integers(3, 12))
            for k in range(y + 2, min(h, y + v - 2), gap):
                line = np.repeat(rng.random(u // 2 + 1) < .5, 2)[:u]
                part = a[k:k + max(1, gap // 2), x:x + u]
                part[:, line[:part.shape[1]]] = ink
    return a


def shoot(rng, m, w, h, module, angle=0, tilt=0, turn=0, blur=0, noise=2, light=0, stains=0, inverted=False, mirrored=False, bend=0,
          scene=False, contrast=None, quiet=4, over=0):
    """module: pixels; tilt in degrees around an axis at `turn`; blur in modules."""
    if mirrored:
        m = m.T
    n = len(m)
    paper = np.pad(m, quiet).astype(np.float64)
    dark, bright = contrast or (rng.uniform(15, 60), rng.uniform(180, 235))
    if inverted:
        dark, bright = bright, dark
    # The code's plane before the camera, in modules around its middle.
    a, t, b = (math.radians(d) for d in (angle, tilt, turn))
    spin = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
    axis = np.array([math.cos(b), math.sin(b), 0])
    cross = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    lean = np.eye(3) + math.sin(t) * cross + (1 - math.cos(t)) * cross @ cross
    turned = lean @ spin
    lens = w * 1.15                         # about 47 degrees across
    away = lens / module
    # Somewhere in the picture with all its corners, smaller where it must be.
    while True:
        edge = turned @ np.array([[x, y, 0] for x in (-n / 2 - 1, n / 2 + 1) for y in (-n / 2 - 1, n / 2 + 1)]).T + np.array([[0], [0], [away]])
        spots = lens * edge[:2] / edge[2]
        lo, hi = -np.array([w, h]) / 2 - spots.min(axis=1), np.array([w, h]) / 2 - spots.max(axis=1)
        if (lo <= hi).all():
            break
        away *= 1.02
        module /= 1.02
    shift = rng.uniform(lo, hi)
    if over:                                # hangs over an edge by some modules
        side = int(rng.integers(0, 4))
        shift[side & 1] = (lo if side & 2 else hi)[side & 1] + (-1 if side & 2 else 1) * over * module
    fine = 2 if module > 6 else 3
    ys, xs = np.mgrid[0:h * fine, 0:w * fine]
    px, py = (xs + .5) / fine - w / 2 - shift[0], (ys + .5) / fine - h / 2 - shift[1]
    # Where the ray through each pixel meets the plane: solve  s*(px, py, lens) = turned*(X, Y, 0) + (0, 0, away)
    c0, c1 = turned[:, 0], turned[:, 1]
    q = np.stack([c0[0] * lens - px * c0[2], c1[0] * lens - px * c1[2], c0[1] * lens - py * c0[2], c1[1] * lens - py * c1[2]])
    det = q[0] * q[3] - q[1] * q[2]
    ax, ay = px * away, py * away
    X, Y = (ax * q[3] - ay * q[1]) / det, (ay * q[0] - ax * q[2]) / det
    if bend:                                # around a mug
        r = n / bend
        X = np.where(abs(X) < r * .98, r * np.arcsin(np.clip(X / r, -.98, .98)), 1e6)
    ix, iy = np.floor(X + n / 2 + quiet).astype(int), np.floor(Y + n / 2 + quiet).astype(int)
    size = n + 2 * quiet
    there = (ix >= 0) & (iy >= 0) & (ix < size) & (iy < size)
    back = surroundings(rng, w * fine, h * fine) if scene else np.full((h * fine, w * fine), bright)
    out = np.where(there, bright + (dark - bright) * paper[np.clip(iy, 0, size - 1), np.clip(ix, 0, size - 1)], back)
    if stains:
        # Round blots of one colour until that part of the code is covered.
        cover, inside = np.zeros((n * 4, n * 4), bool), np.mgrid[0:n * 4, 0:n * 4] / 4 + .125
        blots = []
        while cover.mean() < stains:
            r, y, x = rng.uniform(.04, .1) * n, rng.uniform(0, n), rng.uniform(0, n)
            if any(math.hypot(y - fy, x - fx) < r + 6.5 for fy, fx in ((3.5, 3.5), (3.5, n - 3.5), (n - 3.5, 3.5))):
                continue
            cover |= (inside[0] - y) ** 2 + (inside[1] - x) ** 2 < r * r
            blots.append((x, y, r, rng.choice([dark, bright, (dark + bright) / 2])))
        for x, y, r, colour in blots:
            out[(X + n / 2 - x) ** 2 + (Y + n / 2 - y) ** 2 < r * r] = colour
    out = smooth(out, blur * module * fine)
    out = out.reshape(h, fine, w, fine).mean(axis=(1, 3))
    if light:
        d = rng.uniform(0, 2 * math.pi)
        yy, xx = np.mgrid[0:h, 0:w]
        k = ((xx / w - .5) * math.cos(d) + (yy / h - .5) * math.sin(d)) / .7 + .5
        out = out * (1 - light * np.clip(k, 0, 1))
        if rng.random() < .5:               # and the shadow of a hand
            out = np.where((xx / w - .5) * math.sin(d) - (yy / h - .5) * math.cos(d) > rng.uniform(-.2, .2), out, out * .6)
    out = out + rng.normal(0, noise, out.shape)
    return np.clip(np.rint(out), 0, 255).astype(np.uint8)


TEXTS = ["https://example.com/a/{n}?song=여름", "창문을 열면 바람이 먼저 탄다 {n}", "WIFI:T:WPA;S:Attic {n};P:paper;boats;;", "HTTP://EXAMPLE.COM/{n}",
         "MECARD:N:김하늘;TEL:0105550{n};EMAIL:sky@example.com;;", "The quick brown fox jumps over the lazy dog {n}", "{n}{n}{n}{n}"]


def message(rng, longest=None):
    """Segments and the text they stand for."""
    n = int(rng.integers(100000, 999999))
    pick = int(rng.integers(0, 10))
    if longest:
        text = " ".join(TEXTS[int(rng.integers(0, 6))].format(n=int(rng.integers(100000, 999999))) for _ in range(longest // 30 + 1))
        data = text.encode()[:longest]
        text = data.decode(errors="ignore")
        return [(4, text.encode())], text
    if pick < 7:
        text = TEXTS[pick].format(n=n)
        kind = 1 if text.isdigit() else 2 if all(c in ALNUM for c in text) else 4
        return [(kind, text if kind < 4 else text.encode())], text
    if pick == 7:       # Shift-JIS as kanji, digits, capitals
        return [(8, "音楽と海".encode("shift-jis")), (1, str(n)), (2, "AB-")], f"音楽と海{n}AB-"
    if pick == 8:       # an older Korean code, and one with a character set
        text = f"막차 시간표 {n}"
        return [(4, text.encode("cp949"))], text
    text = f"Grüße aus Köln, {n}"
    return ([(7, 3), (4, text.encode("latin-1"))] if n & 1 else [(7, 26), (4, text.encode())]), text


def picture(job):
    kind, i, given = job
    rng = np.random.default_rng([sum(kind.encode()), i])
    w, h = 640, 480
    segments, text = message(rng)
    level, mask, least = int(rng.integers(0, 4)), i % 8, int(rng.integers(1, 7))
    o = {"module": 0, "noise": 3, "angle": rng.uniform(-12, 12)}
    fill = rng.uniform(.45, .9)
    if kind == "turned": o["angle"] = rng.uniform(0, 360)
    if kind == "tilted": o.update(angle=rng.uniform(0, 360), tilt=rng.uniform(15, 40), turn=rng.uniform(0, 360)); fill *= .85
    if kind == "blurred": o.update(blur=rng.uniform(.3, .6))
    if kind == "noisy": o.update(noise=rng.uniform(12, 22))
    if kind == "uneven": o.update(light=rng.uniform(.5, .75))
    if kind == "stained": o.update(stains=rng.uniform(.10, .15)); level = 2 + i % 2
    if kind == "inverted": o.update(inverted=True, angle=rng.uniform(0, 360))
    if kind == "mirrored": o.update(mirrored=True, angle=rng.uniform(0, 360))
    if kind == "cut": o.update(over=rng.uniform(1, 1.9))
    if kind == "bent": o.update(bend=rng.uniform(.6, 1.3)); least = 2
    if kind == "scene": o.update(scene=True, angle=rng.uniform(-30, 30)); fill = rng.uniform(.3, .6)
    if kind == "dense":
        least, level = 15 + i % 11, i // 11 % 2
        segments, text = message(rng, room(least, level) - 3)
        fill, o["angle"], o["tilt"] = .97, rng.uniform(-4, 4), rng.uniform(0, 8)
    if kind == "hand": o.update(tilt=rng.uniform(5, 28), turn=rng.uniform(0, 360), angle=rng.uniform(-25, 25), blur=rng.uniform(.15, .4), noise=rng.uniform(4, 9), light=rng.uniform(0, .5), scene=True)
    if kind in ("view", "small"): w, h = 256, 192
    if kind == "view": o.update(tilt=rng.uniform(0, 20), turn=rng.uniform(0, 360), blur=.2, noise=5, scene=True); least = int(rng.integers(1, 6)); fill = rng.uniform(.65, .95)
    if kind == "none":
        a = smooth(surroundings(rng, w, h), 1) + rng.normal(0, 4, (h, w))
        return i, "", np.clip(a, 0, 255).astype(np.uint8)
    m = encode(segments, level, mask, least)
    if given is not None:
        m, text = given
    if kind == "small":
        o["module"] = rng.uniform(2.1, 2.8)
        if len(m) * o["module"] > 185:
            o["module"] = 185 / len(m)
    else:
        across = len(m) + 4 if kind == "dense" else len(m) * (1 + abs(math.sin(math.radians(2 * o["angle"]))) * .4)
        o["module"] = h * fill / across
    if kind in ("blurred", "hand") and o["module"] < 3:
        o["module"] = 3
    return i, text, shoot(rng, m, w, h, **o)


KINDS = ["straight", "turned", "tilted", "blurred", "noisy", "uneven", "stained", "small", "inverted", "mirrored", "bent", "scene", "dense",
         "hand", "view", "cut", "none"]


def read_modules(path):
    """Text and modules as "test_qr_read codes" wrote them."""
    raw, at, out = pathlib.Path(path).read_bytes(), 0, []
    while at < len(raw):
        n, side = struct.unpack_from("<II", raw, at)
        text = raw[at + 8:at + 8 + n].decode()
        at += 8 + n
        out.append((np.frombuffer(raw, np.uint8, side * side, at).reshape(side, side), text))
        at += side * side
    return out


def main():
    out, count = pathlib.Path(sys.argv[1]), int(sys.argv[2]) if len(sys.argv) > 2 else 40
    given = read_modules(sys.argv[3]) if len(sys.argv) > 3 else []
    out.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(6) as pool:
        for kind in KINDS:
            # Every third code is one of qr.c, where its size fits the kind.
            jobs = [(kind, i, given[(i // 3) % len(given)] if given and i % 3 == 2 and kind not in ("dense", "stained") else None) for i in range(count)]
            with (out / kind).open("wb") as f:
                for _, text, a in pool.map(picture, jobs, chunksize=4):
                    t = text.encode()
                    f.write(struct.pack("<III", a.shape[1], a.shape[0], len(t)) + t + a.tobytes())


if __name__ == "__main__":
    main()
