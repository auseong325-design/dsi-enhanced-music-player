#!/usr/bin/env python3
"""Write the moving launcher tiles icon.gif (DSi) and ntr/icon.gif (DS) from brand/launcher.txt.

Usage: make_icon.py [--check]
"""
import io
import re
import sys
from pathlib import Path

from PIL import Image

PLAYER = Path(__file__).resolve().parents[1]
KEYS = ".K1234VvCcabdeSs"           # palette entry 0 is transparent in a launcher tile
PALETTE = {
    "dsi": "000000 0d1f24 0c3b38 14614f 2f8f70 86cba6 3a1230 6d2541 cdb98f fbf0d2 5a3116 a86f2c dfae4a ffe79e 7088a0 e2ebf0",
    "ds": "000000 1a1230 3f1440 7b2a5e b4558c eba6c4 161d40 2f4684 cdb98f fbf0d2 5a3116 a86f2c dfae4a ffe79e 7088a0 e2ebf0",
}
# The i floats while the cylinder turns three times. Then the lid shuts, opens again
# and lets the next i out. The first drawing is all that a still launcher shows.
# The DS box keeps the same time without an i. The format holds 8 drawings and 64 steps.
TURNS = [(f"s{k}", 170) for _ in range(3) for k in range(4)]
STEPS = {
    "dsi": TURNS + [("s0", 170), ("small", 80), ("75", 70), ("40", 70), ("shut", 400), ("40", 70), ("75", 80),
                    ("small", 90), ("s1", 140), ("s2", 150), ("s3", 160)],
    "ds": TURNS + [("s0", 250), ("75", 70), ("40", 70), ("shut", 400), ("40", 70), ("75", 80),
                   ("s0", 90), ("s1", 140), ("s2", 150), ("s3", 160)],
}


def tiles():
    text = (PLAYER / "tools/brand/launcher.txt").read_text("utf8")
    out = {name: rows.split() for name, rows in re.findall(r"^\[(\w+)\]\n((?:\S{32}\n){32})", text, re.M)}
    if len(out) != 15:
        raise SystemExit("launcher.txt is damaged")
    return out


def picture(rows, edition):
    image = Image.frombytes("P", (32, 32), bytes(KEYS.index(c) for c in "".join(rows)))
    image.putpalette(bytes.fromhex(PALETTE[edition].replace(" ", "")))
    return image


def tile(drawn, edition):
    steps = STEPS[edition]
    frames = [picture(drawn[("ds_" if edition == "ds" else "") + name], edition) for name, _ in steps]
    moving = io.BytesIO()
    frames[0].save(moving, "GIF", save_all=True, append_images=frames[1:], duration=[ms for _, ms in steps],
                   loop=0, disposal=2, optimize=False, transparency=0)
    return moving.getvalue()


def files():
    drawn = tiles()
    return {PLAYER / "icon.gif": tile(drawn, "dsi"), PLAYER / "ntr/icon.gif": tile(drawn, "ds")}


if __name__ == "__main__":
    for path, data in files().items():
        if "--check" not in sys.argv:
            path.write_bytes(data)
        elif path.read_bytes() != data:
            raise SystemExit(f"{path.relative_to(PLAYER)} does not match launcher.txt; run make_icon.py")
