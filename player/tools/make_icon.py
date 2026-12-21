#!/usr/bin/env python3
"""Draw the 32 x 32 Crystal launcher tile on the DS 4-bit pixel grid."""
from pathlib import Path
from PIL import Image

# Index zero is transparent in a Nintendo DS banner. The other fifteen
# entries are opaque. Keep full white for the note and specular highlights.
PALETTE = (
    "000000", "0c4174", "1465aa", "0a7acb", "108ade", "219bea", "38acf2", "59bcf9",
    "80cfff", "a4e0ff", "cef0ff", "eefaff", "065493", "5aa0d4", "b1defb", "ffffff",
)


def tile(phase):
    out = Image.new("P", (32, 32))
    out.putpalette(bytes.fromhex("".join(PALETTE)))
    pix = out.load()
    # Rounded enamel edge. Clip the diagonal glint to the inset.
    radius = (5, 3, 2, 1, 1)
    for inset in range(4):
        for y in range(inset, 32 - inset):
            edge = min(y, 31 - y) - inset
            trim = inset + (max(0, radius[edge] - inset) if edge < len(radius) else 0)
            for x in range(trim, 32 - trim):
                if inset == 0:
                    ink = 1
                elif inset == 1:
                    ink = 11 if y < 3 or x == 1 else 2
                elif inset == 2:
                    ink = 9 if y < 10 else 7 if y < 22 else 4
                else:
                    ink = max(3, 7 - y // 6)
                    if x + 2 * y < 38:
                        ink += 2
                    if y < 6:
                        ink += 1
                pix[x, y] = ink
    # Hooked eighth note. Consecutive rows describe the flag, stem and head.
    spans = [(16, 17), (16, 19), (16, 21), (16, 23), (16, 24), (16, 24),
             (16, 18, 21, 24), (16, 18, 23, 24)] + [(16, 18)] * 4
    spans += [(11, 18), (9, 18), (8, 18), (7, 18), (7, 18), (7, 17), (8, 16), (10, 14)]
    for dx, dy, color in ((1, 2, 12), (0, 1, 13), (0, 0, 15)):
        for y, row in enumerate(spans, 6):
            for first, last in zip(row[::2], row[1::2]):
                for x in range(first, last + 1):
                    pix[x + dx, y + dy] = color
    # Stagger two fleeting reflections. The note stays still even on launchers
    # which only read the first, non-animated DS tile.
    for (x, y), extent in zip(((7, 9), (24, 22)), phase):
        for delta in range(-extent, extent + 1):
            pix[x, y + delta] = pix[x + delta, y] = 15 if abs(delta) < extent else 14
    return out


if __name__ == "__main__":
    # More than one frame also selects the DSi banner, including the Korean title slot.
    frames = [tile(pair) for pair in ((2, 1), (1, 0), (0, 0), (0, 2), (0, 1), (1, 0), (3, 0))]
    frames[0].save(Path(__file__).resolve().parents[1] / "icon.gif", save_all=True,
                   append_images=frames[1:], duration=[120, 160, 1680, 110, 180, 960, 80],
                   loop=0, disposal=2, optimize=False, transparency=0)
