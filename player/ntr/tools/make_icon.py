#!/usr/bin/env python3
"""Generate the static Pocket Stereo tile for the original DS banner."""
from pathlib import Path
from PIL import Image

# Native 4 bpp. The banner treats palette slot 0 as transparent.
INK = (
    "000000", "12243a", "385273", "6886a6", "adc9dc", "e4f5ff", "ffffff", "0a334f",
    "005a8e", "0088ba", "0ebfdd", "6be7ff", "d2faff", "ec8039", "ffe076", "706986",
)


def tile():
    image = Image.new("P", (32, 32))
    image.putpalette(bytes.fromhex("".join(INK)))
    pixel = image.load()

    def bar(x, y, w, h, ink):
        for row in range(y, y + h):
            for col in range(x, x + w):
                pixel[col, row] = ink

    def shell(x, y, w, h, ink):
        for row in range(h):
            gap = (3, 1, 1, 0)[min(3, row, h - row - 1)]
            bar(x + gap, y + row, w - gap * 2, 1, ink)

    shell(0, 1, 32, 30, 1)
    shell(1, 2, 30, 28, 3)
    shell(1, 2, 30, 26, 5)
    shell(2, 3, 28, 24, 4)
    shell(3, 4, 26, 18, 2)
    shell(4, 5, 24, 16, 1)
    for y in range(6, 20):
        bar(5, y, 22, 1, 7 if y > 11 else 8)
    bar(4, 3, 23, 1, 6)
    # Compact disc with two reflected wedges and a recessed centre.
    for y in range(-6, 7):
        for x in range(-6, 7):
            rr = x*x + y*y
            if 36 < rr <= 43:
                ink = 9
            elif 5 <= rr <= 36:
                ink = 12 if x*y >= 0 else 11
                if abs(x + y) < 2:
                    ink = 6
                if abs(x - y) < 2:
                    ink = 10
            elif rr <= 4:
                ink = 1 if rr <= 1 else 9
            else:
                continue
            pixel[12 + x, 13 + y] = ink
    # Three independently stepped level columns and an amber peak light.
    for i, value in enumerate((3, 5, 4)):
        for n in range(value):
            bar(19 + i*3, 17 - n*2, 2, 1, 11 if n < 3 else 14)
    bar(22, 7, 2, 1, 13)
    # Brushed metal transport keys.
    bar(5, 22, 22, 1, 6)
    for i in (5, 21):
        bar(i, 24, 6, 3, 3)
        bar(i, 24, 6, 1, 6)
        bar(i + 1, 25, 4, 1, 2)
    shell(11, 22, 10, 7, 2)
    shell(12, 23, 8, 5, 9)
    for i in range(3):
        bar(15 + i, 23 + i, 1, 5 - 2*i, 6)
    bar(4, 28, 6, 1, 5)
    bar(22, 28, 6, 1, 5)
    return image


if __name__ == "__main__":
    tile().save(Path(__file__).resolve().parents[1] / "icon.gif",
                optimize=False, transparency=0)
