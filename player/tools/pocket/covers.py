"""Original cover and folder illustrations for the portable audio themes."""

import numpy as np
from PIL import Image

from .paint import Sheet, alpha


def bubble(c, x, y, r):
    c.circle(x, y, r, alpha("edffff", 45))
    c.arc(x, y, r, r, 0, 360, alpha("ffffff", 150), max(.45, r / 17))
    c.arc(x, y, r * .86, r * .86, 25, 117, "e4ffff", max(.6, r / 8))
    c.arc(x, y, r * .76, r * .76, 208, 271, "ffffff", max(1, r / 6))
    c.circle(x - r * .54, y - r * .34, r * .11, "ffffff")


def lagoon(c):
    c.box(0, 0, 96, 96, ["0088d5", "37dfff", "f3ffff", "11c9de", "006bc3"])
    # Rays and soft cloud banks along the water.
    for x in range(-50, 151, 18):
        c.poly([(32, 50), (x, -4), (x + 8, -4)], alpha("faffd4", 42))
    for x, y, r in [(1, 33, 8), (10, 34, 6), (15, 37, 7), (84, 27, 10),
                    (94, 23, 11), (74, 32, 9), (24, 39, 5)]:
        c.circle(x, y, r, alpha("ffffff", 160))
    c.box(0, 38, 96, 15, ["dcffff", "80f2ff", "18c0d2"])
    c.oval(-7, 59, 54, 19, ["d3ff46", "50c437", "89df16"])
    c.oval(91, 59, 57, 24, ["eaff49", "a5dc00", "2eac13"])
    c.box(0, 55, 96, 41, ["f6ffff", "54ecff", "139fe3", "004bba"])
    for x, y, r in [(22, 61, 34), (56, 66, 45), (42, 72, 55), (76, 82, 21)]:
        c.arc(x, y, r, r / 7, 0, 360, alpha("ffffff", 160), 1)
    c.oval(47, 72, 33, 4, alpha("0960b5", 135))
    # The iridescence follows the disc's angle rather than screen space.
    x, y = np.meshgrid(*(np.arange(n * c.s) / c.s for n in (c.w, c.h)))
    x, y = x - 48, y - 42
    r, phi = np.hypot(x, y), np.arctan2(y, x)
    shine = np.cos(4 * phi + 1.1) ** 6
    hue = np.sin(phi[..., None] * 9 + r[..., None] / 14 + np.array([0, 2.09, 4.19]))
    color = [172, 210, 230] + hue * (33 + 55 * shine[..., None]) + (np.sin(phi * 4 + .4) * 38)[..., None]
    color += (np.sin(r * 7) * 8)[..., None]
    ring = Image.fromarray(np.clip(color, 0, 255).astype(np.uint8))
    mask = Image.fromarray(((r < 31) & (r > 6)).astype(np.uint8) * 255)
    c.im.paste(ring, (0, 0), mask)
    for rad, color, width in [(31, "1269a3", 1.2), (30, "ffffff", 1), (28, "799dd3", .5),
                              (13, "f7ffff", 1), (12, "0a78ad", 1), (11, "38c2e5", 2),
                              (9, "e1feff", 2), (7, "096290", 1)]:
        c.arc(48, 42, rad, rad, 0, 360, color, width)
    for x, y, r in [(11, 17, 6), (79, 12, 4), (87, 47, 7), (17, 68, 10),
                    (27, 82, 4), (68, 66, 7), (8, 81, 2.5), (87, 33, 3)]:
        bubble(c, x, y, r)
    c.sparkle(67, 20, 9)
    c.sparkle(24, 47, 5)
    c.sparkle(77, 74, 4)
    for x, y, tone in [(10, 99, "72ba15"), (6, 93, "bbf626"), (82, 98, "9cdb0d")]:
        c.oval(x, y, 27, 9, tone)


HEADPHONES = (
    ".......#######.......",
    ".....##+++++++##.....",
    "....#++#######++#....",
    "...#+##.......##+#...",
    "..#+#...........#+#..",
    ".#+#.............#+#.",
    ".#+#.............#+#.",
    ".##..##.......##..##.",
    ".##.#+#.......#+#.##.",
    ".###++#.......#++###.",
    "#+##++#...###.#++##+#",
    "#+##++#...#...#++##+#",
    "#+##++#...#...#++##+#",
    ".###++#.###...#++###.",
    "....#+#.###...#+#....",
    ".....##........##....",
)


def matrix(c):
    c.box(0, 0, 96, 96, ["526737", "b0ce7d", "bed680", "acca71", "97b462"])
    ink, half = "1c3523", "516d39"
    c.stamp(6, 14, HEADPHONES, {"#": ink, "+": half}, 4)
    c.box(5, 6, 85, 2, ink)
    for i in range(14):
        c.box(6 + 6 * i, 83, 4, 6, ink if i < 11 else "849b53")
    for i in range(2, 96, 3):
        c.box(i, 0, 1, 96, alpha("abc174", 75))
        c.box(0, i, 96, 1, alpha("abc174", 75))
    c.poly([(0, 4), (68, 4), (0, 70)], alpha("efffb1", 26))


def berry(c):
    c.box(0, 0, 96, 96, ["fa4d91", "ff9cc9", "ff76af", "e61c73"])
    for y in range(0, 96, 8):
        for x in range(y % 16, 96, 16):
            c.box(x, y, 8, 8, alpha("ffe8f9", 51))
    for i in range(6):
        c.arc(48, 17, 40 + i * 3, 32 + i * 3, 5, 175, alpha("ffffff", 76), 1)
    # A tiny beaded phone strap and a winged enamel heart.
    for y in range(0, 27, 5):
        c.circle(48, y, 2.7, "994584")
        c.circle(48, y - .6, 2.2, ["fffdf2", "ffd152", "dc873c"])
        c.circle(47.4, y - 1, .7, "ffffff")
    for sign in (-1, 1):
        for i in range(3):
            xx, yy = 48 + sign * (36 - i * 3), 38 + i * 7
            c.oval(xx, yy + 1, 11 - i, 7, "b33679")
            c.oval(xx, yy, 10.6 - i, 6.6, ["ffffff", "fff8fe", "edc4ff"])
        wing = [(24, 37), (14, 36), (3, 26), (6, 40), (19, 45), (24, 42)]
        c.poly([(x if sign < 0 else 96 - x, y) for x, y in wing], "ffffff")
    c.arc(48, 26, 6, 6, 0, 360, "ae365b", 4)
    c.arc(48, 26, 5, 5, 0, 360, "ffec74", 2)
    for dx, dy, s, col in [(0, 3, 1.17, "b2296c"), (0, 0, 1.16, "ffffff"),
                           (0, 0, 1.04, "ffc637"), (0, 0, .99, "bb145b"),
                           (0, 0, .90, "ff2771")]:
        for side in (-1, 1):
            c.circle(48 + dx + side * 12 * s, 42 + dy, 15.5 * s, col)
        c.poly([(48 + dx + (x - 48) * s, 42 + dy + (y - 42) * s)
                for x, y in [(22, 48), (48, 44), (74, 48), (71, 54), (48, 77), (25, 54)]], col)
    c.oval(37, 40, 10, 7, ["ffcade", "ff6197"])
    c.oval(59, 40, 10, 7, ["ffcade", "ff6197"])
    c.oval(34, 37, 4, 2, "ffffff")
    c.line([(37, 55), (48, 66), (64, 51)], "ff7397", 1.6)
    c.sparkle(62, 48, 8)
    for x, y, r in [(10, 11, 5), (26, 16, 3), (17, 74, 7), (79, 80, 5), (80, 12, 8), (88, 21, 3)]:
        c.sparkle(x, y, r + 1, "e72b80")
        c.sparkle(x, y, r, "fffbe1")


BOT = (
    "..........#####..........",
    "........##fffff##........",
    ".......#ffwwwwfff#.......",
    ".......#fffffffaa#.......",
    "........##aaaaa##........",
    "..........##d##..........",
    "......#############......",
    "....##wwwwwwwwwwwww##....",
    "...#wwwwwwwwwwwwwwwww#...",
    "..#wwwwwwwwwwwwwwwwwww#..",
    "..#ww###############ww#..",
    ".####bbbbbbbbbbbbbbb####.",
    "#ffa#bbbccbbbbbbbbbb#aff#",
    "#wff#bbccbbbbbbbbbbb#ffw#",
    "#wff#bbbcggbbbbbggbb#ffw#",
    "#afa#bbbbggbbbbbggbb#afa#",
    "#afa#bbbbggbbbbbggbb#afa#",
    "#aaa#bppbbbbbbbbbbpp#aaa#",
    ".####bbbbbbgggbbbbbb####.",
    "..#td###############dt#..",
    "...#tttttwwwwwwwttttt#...",
    "....##ttttttttttttt##....",
    "......#############......",
)
STAR = ("...x...", "...y...", "..xyx..", "xyyxyyx", "..xyx..", "...y...", "...x...")


def arcade(c):
    # A 48x48 tile redrawn at 32x32 for the carousel, with square pixels.
    for y in range(0, 96, 4):
        c.box(0, y, 96, 4, (23, 76 + y, 242 if y < 72 else 251))
    for x, y in [(-4, 34), (72, 22), (52, 72), (-2, 64)]:
        for dx, dy, w in [(8, -4, 10), (4, 0, 20), (0, 4, 32), (4, 8, 24)]:
            c.box(x + dx, y + dy, w, 4, "c4f4ff" if dy == 8 else "f2ffff")
    for x in range(0, 96, 8):
        y = 80 if x % 24 else 76
        c.box(x, y, 8, 96 - y, "65bfee")
        c.box(x, y, 8, 2, "d5ffff")
    for x in range(0, 96, 12):
        for y in (84, 90):
            c.box(x + y % 12 - 6, y, 6, 6, "257cdb")
    c.box(0, 82, 96, 2, "1c4eab")
    c.box(22, 86, 54, 4, "1552b9")
    c.box(28, 84, 42, 8, "1552b9")
    c.stamp(10, 10, BOT, {"#": "142662", "f": "ffce1d", "a": "ff7824", "w": "ffffff",
                          "d": "3d76d8", "t": "a9edff", "b": "1a3676", "c": "3552a7",
                          "g": "65fff9", "p": "ff739e"}, 3)
    for x, y in [(6, 6), (76, 6), (78, 60), (4, 64)]:
        c.stamp(x, y, STAR, {"x": "ffffff", "y": "ffdf1b"}, 2)


def metro(c):
    c.box(0, 0, 96, 96, ["0b0c24", "572449", "ff7730", "16112c", "0a0c17"])
    for x, y in [(13, 9), (5, 24), (44, 17), (70, 5), (80, 14), (34, 6), (18, 28)]:
        c.sparkle(x, y, 1.6)
    c.circle(62, 34, 27, alpha("ff8247", 30))
    c.circle(62, 34, 23, alpha("ffb348", 50))
    c.circle(62, 34, 20, ["fffcd1", "ffbd46", "ff6530"])
    for y in range(31, 58, 4):
        c.box(41, y, 43, .35 + (y - 28) * .06, alpha("c44630", 200))
    # Unequal cabin lights, aerials, and a bank of VU meters after dusk.
    rng = np.random.default_rng(2007)
    for depth in range(2):
        x = 0
        while x < 96:
            w = int(rng.integers(4, 13))
            y = int(rng.integers(27, 53)) + 9 * depth
            col = ("56213b", "13122a")[depth]
            c.box(x, y, w, 70 - y, col)
            if x % 3 == 0:
                c.box(x + w / 2, y - 7, .9, 8, col)
                c.circle(x + w / 2, y - 7, .85, "ff4435")
            for z in range(y + 2, 66, 3):
                for i in range(x + 1, x + w - 1, 3):
                    if rng.random() < .45:
                        c.box(i, z, 1.7, 1.1, "ffca77" if (z + i) % 4 else "ff7743")
            x += w
    c.box(0, 65, 96, 31, ["0d0c1c", "21111e", "0a0913"])
    c.box(0, 65, 96, .6, "ff7836")
    for i, h in enumerate((2, 4, 6, 5, 3, 8, 7, 5, 6, 3, 2, 3, 7, 5, 2, 1, 6, 5)):
        for j in range(h):
            c.box(3 + i * 5, 90 - 2.5 * j, 4, 1.75, ("ff7131", "ffae3a", "ffe584")[min(2, j // 3)])
        c.box(3 + i * 5, 89 - 2.5 * h, 4, 1, "ff4730")
    c.sparkle(35, 65, 5, "fff7cd")


def folder(c, theme):
    # Badge in the same place in both browser sizes. Leave the design visible.
    outline, front, shine = {
        "lagoon": ("095486", "ffc020", "fff0aa"),
        "matrix": ("1c3523", "acc571", "c3dc85"),
        "berry": ("911458", "ff9bcb", "fffbf8"),
        "arcade": ("122163", "ffbf00", "fff257"),
        "metro": ("3e0b12", "ff7727", "ffdf98"),
    }[theme]
    r = 0 if theme in ("arcade", "matrix") else 3
    c.box(40, 54, 24, 33, outline, r)
    c.box(40, 59, 52, 31, outline, r)
    c.box(43, 57, 18, 15, shine, r)
    c.box(43, 62, 46, 18, shine, r)
    c.box(45, 65, 42, 15, outline)
    c.box(48, 67, 36, 12, shine)
    c.box(40, 70, 52, 18, outline, r)
    c.box(43, 73, 46, 14, front, r)
    c.box(45, 73, 42, 2, shine)
    c.box(76, 79, 8, 3, outline, 1)


def cover(theme, is_dir, side):
    pixel = theme in ("matrix", "arcade")
    c = Sheet(96, 96, dot=pixel)
    {"lagoon": lagoon, "matrix": matrix, "berry": berry, "arcade": arcade, "metro": metro}[theme](c)
    if is_dir:
        folder(c, theme)
    if pixel:
        return c.im.resize((side, side), Image.Resampling.NEAREST)
    return c.finish((side, side))
