#!/usr/bin/env python3
"""The picture shown while the players start: the music box and the wordmark, first as lines.

Reads box.txt (96 x 96, the icon's keys), edges.json (the edges of the icon's 3D model as its
camera sees them: x, y, visible) and wordmark.py. Writes arm9/source/opening_data.h.
Usage: make_opening.py [--check]
"""
import json
import struct
import sys
from pathlib import Path

import numpy as np

from wordmark import colours, wordmark

HERE = Path(__file__).resolve().parent
PLAYER = HERE.parents[1]
OUT = PLAYER / "arm9/source/opening_data.h"
KEYS = ".K1234VvCcabdeSs"
WORD_KEYS = ".KbwWedBA"
BOX = {
    "dsi": "000000 0d1f24 0c3b38 14614f 2f8f70 86cba6 3a1230 6d2541 cdb98f fbf0d2 5a3116 a86f2c dfae4a ffe79e 7088a0 e2ebf0",
    "ds": "000000 1a1230 3f1440 7b2a5e b4558c eba6c4 161d40 2f4684 cdb98f fbf0d2 5a3116 a86f2c dfae4a ffe79e 7088a0 e2ebf0",
}
BOX_AT = 80, 14                 # upper left corners on the 256 x 192 screen
WORD_Y = 122
# The strokes of the box: name, first frame, frames, where the pen starts (x, y)
STROKES = (("rim", 0, 20, (33, 81)), ("foot", 3, 17, (33, 95)), ("left", 6, 8, (17, 60)), ("right", 6, 8, (89, 64)),
           ("lid", 5, 20, (17, 52)), ("lidback", 9, 14, (12, 52)), ("card", 13, 14, (22, 44)),
           ("drumL", 15, 9, (33, 57)), ("drum", 17, 9, (37, 48)), ("drumR", 20, 7, (65, 42)),
           ("key", 12, 12, (26, 76)), ("note", 18, 10, (27, 38)))
WORD_FIRST, WORD_LAST, WORD_FRAMES = 4, 17, 13      # the first and the last letter begin


def border(mask):
    p = np.pad(mask, 1)
    return mask & ~(p[:-2, 1:-1] & p[2:, 1:-1] & p[1:-1, :-2] & p[1:-1, 2:])


def walk(cells, start):
    """How far every cell of a line lies from the pen's first one, along the line, as 0..1."""
    cells = {tuple(c) for c in cells}
    far = {}
    while cells - far.keys():
        rest = cells - far.keys()
        first = min(rest, key=lambda c: ((c[0] - start[0]) ** 2 + (c[1] - start[1]) ** 2, c))
        ring, far[first] = [first], 0
        while ring:
            nxt = []
            for x, y in ring:
                for dx, dy in ((1, 0), (0, 1), (-1, 0), (0, -1), (1, 1), (-1, 1), (1, -1), (-1, -1)):
                    c = x + dx, y + dy
                    if c in rest and c not in far:
                        far[c] = far[x, y] + 1
                        nxt.append(c)
            ring = nxt
    most = max(far.values()) or 1
    return {c: d / most for c, d in far.items()}


def cells_of(path, closed=True):
    """The pixels of the visible part of a path, one wide."""
    out = []
    ends = list(zip(path, path[1:] + path[:1] if closed else path[1:]))
    for (x, y, v), (X, Y, V) in ends:
        if not (v and V):
            continue
        n = max(1, int(max(abs(X - x), abs(Y - y)) * 4))
        for i in range(n):
            c = int(x + (X - x) * i / n), int(y + (Y - y) * i / n)
            if not out or out[-1] != c:
                out.append(c)
    # no elbows: a cell whose two neighbours already touch is not needed
    i = 1
    while i < len(out) - 1:
        (ax, ay), (bx, by) = out[i - 1], out[i + 1]
        if abs(ax - bx) <= 1 and abs(ay - by) <= 1:
            del out[i]
        else:
            i += 1
    return out


def box_strokes(art):
    edges = json.loads((HERE / "edges.json").read_text("ascii"))
    left, right = min(edges["rim"]), max(edges["rim"])
    foot = [p for p in edges["foot"] if p[2]]
    edges["left"] = [[left[0], left[1], 1], [left[0] + .6, 70, 1]]
    edges["right"] = [[right[0], right[1], 1], [max(foot)[0], max(foot)[1], 1]]
    a, b = min(edges["drumL"], key=lambda p: p[1]), min(edges["drumR"], key=lambda p: p[1])
    edges["drum"] = [[*a[:2], 1], [*b[:2], 1]]
    lines = {n: cells_of(p, n not in ("left", "right", "drum")) for n, p in edges.items() if n != "mouth"}
    # the lower edge of the lid lies on the rim: one line is enough
    lid = {(x + dx, y + dy) for x, y in lines["lid"] for dx in (-1, 0, 1) for dy in (-1, 0, 1)}
    lines["rim"] = [c for c in lines["rim"] if c not in lid or c[1] > 58]
    solid = art != "."
    key = np.zeros_like(solid)
    key[69:90, 10:27] = np.isin(art, list("Kabde"))[69:90, 10:27]
    for y, x in np.argwhere(key):      # up to the case
        if x > 14 + (y - 69) * .62 + 6:
            key[y, x] = False
    note = np.zeros_like(solid)
    note[15:40, 20:50] = (art == "a")[15:40, 20:50]
    lines["key"] = [(x, y) for y, x in np.argwhere(border(key))]
    lines["note"] = [(x, y) for y, x in np.argwhere(border(note))]
    return lines


def ease(t):
    """The pen starts at once and slows down at the end."""
    return 1 - (1 - t) ** 1.7


def when(far, frames):
    """The frame in which the pen gets that far."""
    return next(f for f in range(frames + 1) if ease(f / frames) >= far - 1e-9)


def line_cells(edition, art, word):
    """(x, y) on the screen -> frame"""
    out = {}
    strokes = box_strokes(art)
    for name, first, frames, start in STROKES:
        for (x, y), far in walk(strokes[name], start).items():
            c = x + BOX_AT[0], y + BOX_AT[1]
            out[c] = min(out.get(c, 999), first + when(far, frames))
    left = (256 - word.shape[1]) // 2
    ink = np.isin(word, list("wWedB"))
    todo, letters = {(x, y) for y, x in np.argwhere(ink)}, []
    while todo:                         # one connected form after the other
        ring = [min(todo)]
        form = set(ring)
        while ring:
            ring = [c for x, y in ring for c in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))
                    if c in todo and c not in form and not form.add(c)]
        todo -= form
        letters.append(form)
    letters.sort(key=min)
    for i, form in enumerate(letters):
        begin = WORD_FIRST + (WORD_LAST - WORD_FIRST) * i // (len(letters) - 1)
        mask = np.zeros(word.shape, bool)
        for x, y in form:
            mask[y, x] = True
        for (x, y), far in walk([(x, y) for y, x in np.argwhere(border(mask))], (min(form)[0], word.shape[0])).items():
            out[x + left, y + WORD_Y] = begin + when(far, WORD_FRAMES)
    return out


def bgr(text):
    r, g, b = bytes.fromhex(text)
    return (b >> 3) << 10 | (g >> 3) << 5 | r >> 3


def nibbles(art, keys):
    flat = [keys.index(c) for c in art.ravel()]
    flat += [0] * (len(flat) & 1)
    return bytes(a | b << 4 for a, b in zip(flat[::2], flat[1::2]))


def table(kind, name, values, form, wide):
    rows = [", ".join(form % v for v in values[i:i + wide]) for i in range(0, len(values), wide)]
    return f"static const {kind} {name}[{len(values)}] = {{\n    " + ",\n    ".join(rows) + "\n};\n"


def version_font():
    """The letters a version is written with, from the 12 pixel font of the players."""
    data = (PLAYER / "arm9/data/font12.bin").read_bytes()
    _, count, height, cp, adv, bmp = struct.unpack_from("<4sIIIII", data)
    codes = struct.unpack_from(f"<{count}H", data, cp)
    out = []
    for c in "-.0123456789abdehlprtv":
        i = codes.index(ord(c))
        out.append((ord(c), data[adv + i], struct.unpack_from(f"<{height}H", data, bmp + 2 * height * i)))
    return height, out


def main():
    art = np.array([list(line) for line in (HERE / "box.txt").read_text("ascii").split()])
    text = ["// Made by tools/brand/make_opening.py. The artwork is in that folder.\n",
            "#define BOX_X %d\n#define BOX_Y %d\n#define BOX_SIZE %d\n#define WORD_Y %d\n" % (*BOX_AT, len(art), WORD_Y),
            table("uint8_t", "box_art", nibbles(art, KEYS), "0x%02x", 24)]
    height, font = version_font()
    text.append(f"#define FONT_HEIGHT {height}\n")
    text.append("static const struct { char c; uint8_t wide; uint16_t rows[FONT_HEIGHT]; } font[%d] = {\n" % len(font)
                + "".join("    {'%c', %d, {%s}},\n" % (c, w, ", ".join("0x%x" % r for r in rows)) for c, w, rows in font) + "};\n")
    for edition in ("dsi", "ds"):
        word = wordmark(edition)
        cells = line_cells(edition, art, word)
        found = sorted(cells.items(), key=lambda c: (c[1], c[0][1], c[0][0]))
        text.append("#ifndef MUSIC_NTR\n" if edition == "dsi" else "#else\n")
        text.append("#define WORD_WIDTH %d\n#define WORD_HEIGHT %d\n#define LINE_FRAMES %d\n"
                    % (word.shape[1], word.shape[0], max(cells.values()) + 1))
        text.append(table("uint8_t", "word_art", nibbles(word, WORD_KEYS), "0x%02x", 24))
        text.append(table("uint16_t", "box_colours", [bgr(c) for c in BOX[edition].split()], "0x%04x", 16))
        text.append(table("uint16_t", "word_colours", [bgr(colours(edition).get(k, "000000")) for k in WORD_KEYS], "0x%04x", 16))
        text.append("// x, y, the frame in which the pen passes\n")
        text.append(table("uint8_t", "lines", [v for (x, y), f in found for v in (x, y, f)], "%d", 30))
        print(edition, "word", word.shape[::-1], "line cells", len(cells), "last frame", max(cells.values()))
    text.append("#endif\n")
    made = "\n".join(text).encode("ascii")
    if "--check" in sys.argv:
        if OUT.read_bytes().replace(b"\r\n", b"\n") != made:
            raise SystemExit(f"{OUT.name} is not what the artwork gives")
        return
    OUT.write_bytes(made)


if __name__ == "__main__":
    main()
