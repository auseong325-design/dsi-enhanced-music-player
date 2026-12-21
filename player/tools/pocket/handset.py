"""Three pocket-phone skins. The console only reads the finished 15-bit packs."""

import math
from .paint import alpha, blend

# These three cases are intentionally different hardware families. The hinge
# and navigation ring stay inside the existing hit boxes, including down states.
SILVER = ["ffffff", "a8a9c8", "edeafa", "8588ab", "e2e3f2"]
PEARL = ["ffffff", "eeedf9", "bebdd7", "e7e4fa"]
STEEL = ["65656a", "1f1f24", "09090d", "393941"]
MINT = ["ffffff", "bdfff5", "6bdaca", "b8f4e5"]


def sky(c):
    c.box(0, 0, 96, 96, ["31285c", "6364ae", "dc9cc8", "ffc6ab"])
    for x, y, r in [(12, 10, 3), (85, 16, 4), (74, 50, 2), (20, 38, 1.7), (46, 8, 2.5)]:
        c.sparkle(x, y, r, "fffaca")
    for i in range(37):
        c.box((i * 29) % 96, (i * 13) % 52, .85, .85, "e6e6ff")
    c.circle(71, 25, 12, "fff5c4")
    c.circle(75, 21, 11.5, "6860a4")
    for i, color in enumerate(("8c72ac", "574880", "312951")):
        for j in range(14):
            x = j * 8 - i * 3
            y = 53 + 12 * i + ((j * j + i * 4) * 5 % 17)
            c.box(x, y, 9, 96 - y, color)
            for k in range(2):
                for row in range(3):
                    if (i + row + 2 * k + j) % 3:
                        c.box(x + 2 + 3*k, y + 3 + row * 4, 1.75, 2, "ffd9b4" if k else "d0c2fa")
    # Pearl clamshell, two-piece hinge and backlit crescent keypad.
    c.box(23, 6, 36, 43, "302a5f", 7)
    c.box(24, 7, 34, 41, SILVER, 6)
    c.box(35, 9, 12, 1.5, "636484", 1)
    c.box(27, 13, 28, 30, "352964", 2)
    c.box(28, 14, 26, 28, ["4435a7", "b379ee", "ffc4c8"], 1.5)
    c.box(40, 21, 3, 12, "ffffff")
    c.oval(37.5, 33, 5.5, 4, "ffffff")
    c.poly([(41, 21), (49, 24), (50, 28), (41, 25)], "ffffff")
    c.sparkle(32, 20, 3)
    c.poly([(23, 47), (59, 47), (72, 82), (69, 87), (32, 87), (28, 82)], "342b67")
    c.poly([(24, 47), (58, 47), (70, 82), (68, 85), (32, 85), (29, 82)], "cfcaeb")
    c.box(22, 45, 39, 6, SILVER, 2)
    for x in (29, 53):
        c.box(x, 45, 1, 5, "636484")
    c.oval(43, 57, 10, 6, "574aa0")
    c.oval(43, 57, 8, 5, ["ffffff", "aa99ee", "efdeff"])
    c.oval(43, 57, 5, 3, "6753bf")
    c.oval(30, 57, 3.5, 1.75, "028275")
    c.oval(56, 57, 3.5, 1.75, "e35475")
    for i in range(4):
        for j in range(3):
            c.box(31 + i * 1.2 + j * 11, 65 + 4.5 * i, 9, 3.5, ["ffffff", "938ebc"], 1.5)
            c.box(34 + i * 1.2 + j * 11, 66 + 4.5 * i, 2.5, 1, "634697")
    c.sparkle(62, 60, 5)
    c.sparkle(23, 34, 3.5)


def soda(c):
    c.box(0, 0, 96, 96, ["0078b1", "50e0ed", "dcfff9"])
    c.circle(72, 24, 16, "fff5bb")
    c.circle(72, 24, 13, ["ffca26", "ff8b19"])
    for x, y in ((0, 20), (44, 32), (73, 19)):
        for dx, dy, r in ((0, 0, 4), (6, -2, 7), (13, 0, 5), (21, 1, 3)):
            c.circle(x + dx, y + dy, r, "ffffff")
        c.box(x - 1, y, 25, 4, "ffffff")
    c.box(0, 49, 96, 47, ["0876a4", "48d7ed", "18b2ac"])
    for i in range(20):
        c.box((11 * i) % 94, 50 + (i * 7) % 22, 2 + i % 6, .75, "caffe5", .25)
    c.oval(19, 91, 95, 17, "fff7e2")
    c.oval(23, 95, 82, 18, ["ffdf9c", "ef9a3c"])
    # Unbranded beach radio with a scale, speaker perforations and antenna.
    c.line([(34, 43), (18, 10)], "235877", 3)
    c.line([(34, 43), (18, 10)], "eaffff", 1.5)
    c.circle(18, 10, 2, "defcff")
    c.box(32, 36, 32, 14, "17475e", 4)
    c.box(35, 39, 26, 10, "a3edef", 2)
    c.box(22, 45, 55, 37, "07556e", 6)
    c.box(23.5, 46, 52, 34, ["fff7c0", "ffb52e", "ff8122"], 5)
    c.box(28, 49, 42, 6, "163f58", 1)
    for i in range(10):
        c.box(30 + i * 4, 50, 1, 2 if i % 3 else 3, "bff5eb")
    c.box(53, 49, 1.5, 6, "ff4c39")
    for y in (62, 72):
        c.circle(64, y, 4.5, "994f22")
        c.circle(64, y, 3.5, MINT)
        c.box(63.5, y - 3, 1, 3, "094e61")
    c.box(28, 58, 27, 18, "146475", 4)
    for j in range(5):
        for i in range(8):
            c.circle(31 + i * 3, 61 + j * 3, .85, "69e4cb")
    for x, y, r in ((10, 38, 6), (84, 55, 5), (76, 69, 3), (87, 39, 2), (14, 64, 3)):
        c.circle(x, y, r, alpha("cdffff", 85))
        c.arc(x, y, r, r, 12, 332, "ffffff", .8)
        c.oval(x - r / 3, y - r / 2, r / 3, r / 5, "ffffff")
    c.sparkle(72, 48, 5)


def orbit(c):
    c.box(0, 0, 96, 96, ["0b080d", "331223", "180c18", "040407"])
    for i in range(70):
        x, y = ((i * 73) % 96, (i * i * 17 + 3 * i) % 96)
        c.circle(x, y, .48 if i % 4 else .76, "b9a6ac")
    c.sparkle(18, 17, 4.8, "ffc8b3")
    c.sparkle(78, 68, 2.5, "ff9994")
    # A tilted, segmented orbital dial around a black record.
    def arc(a, b, radius, weight, color):
        path = []
        for angle in range(a, b + 1, 2):
            x = radius * math.cos(math.radians(angle))
            y = radius * .324 * math.sin(math.radians(angle))
            path.append((48 + x * .924 + y * .383, 47 + y * .924 - x * .383))
        c.line(path, color, weight)
    for r, w, col in ((51, 1, "f44658"), (46, 4, "cf0a30"), (42, 1, "ffe5c0")):
        arc(180, 360, r, w, col)
    c.circle(48, 47, 31, ["fff3dc", "ff503f", "fd1539", "45091c", "040408"])
    c.circle(47, 49, 29, ["d40c2a", "3d0817", "0d0913", "050407"])
    for r in range(11, 29, 3):
        c.arc(47, 49, r, r, 200, 341, alpha("ffac9c", 92), .7)
        c.arc(47, 49, r, r, 30, 99, alpha("84253f", 140), .7)
    c.circle(47, 49, 10, ["fa3b36", "ba072e", "710324"])
    c.circle(47, 49, 3, "0a050d")
    for r, w, col in ((51, 1, "f44658"), (46, 4, "cf0a30"), (45, 1, "ff675b"), (42, 1, "ffe5c0")):
        arc(0, 180, r, w, col)
    c.sparkle(22, 71, 6, "ffede2")
    c.circle(87, 22, 3, ["ffd39b", "e3213f", "700929"])


def cover(t, folder, side):
    c = t.sheet(96, 96, t.bg)
    {"folder": sky, "soda": soda, "orbit": orbit}[t.id](c)
    if folder:
        c.box(36, 60, 24, 16, t.edge, 3)
        c.box(37, 61, 22, 14, "ffeab4", 3)
        c.box(36, 65, 52, 26, t.edge, 3)
        c.box(37, 66, 50, 24, ["fff3b7", "ffac3f"], 3)
        c.box(42, 70, 39, 14, "fffde8", 1)
        for y in (74, 77, 80):
            c.box(45, y, 27 if y == 80 else 33, 1, "a38a65")
    return c.finish((side, side))


def wallpaper(c, t, player):
    if t.id == "folder":
        c.box(0, 0, 256, 192, ["cccdf3", "f6efff", "dfd5fa", "f9f8ff"])
        for x, y in ((110, 15), (230, 126), (16, 147), (191, 158)):
            c.sparkle(x, y, 5)
        if player:
            c.box(0, 74, 256, 63, SILVER)
            c.box(0, 75, 256, 60, PEARL)
            for x in (79, 169):
                c.box(x, 83, 8, 46, SILVER, 4)
                for k in range(3):
                    c.box(x + 2, 99 + k * 5, 4, 2, "776c99", 1)
            for x in (0, 247):
                c.box(x, 74, 9, 63, ["ede8ff", "9493af", "f2eefb", "8484a6"], 2)
    elif t.id == "soda":
        c.box(0, 0, 256, 192, ["9eeced", "ebfffa", "b4f3e5", "f7fff1"])
        if player:
            c.box(0, 78, 256, 55, ["199caa", "9df9e6", "51d7bf", "198688"])
            c.box(0, 80, 256, 1, "fafad7")
            for i in range(29):
                x, y = (i * 39) % 256, 85 + ((i * i * 5) % 42)
                r = 1.6 + i % 4
                c.arc(x, y, r, r, 0, 359, alpha("ffffff", 164))
                c.circle(x - r * .37, y - .36 * r, .75, "ffffff")
    else:
        c.box(0, 0, 256, 192, ["2a282d", "141417", "09090d", "201f24"])
        if player:
            c.box(0, 73, 256, 65, STEEL)
            c.box(0, 74, 256, 62, ["27272c", "1e1d22", "0b0a0e", "111114"])
            c.box(0, 74, 256, 1, "a80729")
            for x in (83, 171):
                for y in range(95, 117, 4):
                    c.box(x, y, 2, 2, "cd0c34", .7)
            c.box(0, 136, 256, 1, "651428")


def panel(c, t, x, y, w, h, art):
    radius = 2.5 if art else {"folder": 5, "soda": 8, "orbit": 2}[t.id]
    c.box(x, y, w, h, STEEL if t.dark else SILVER if t.id == "folder" else MINT, radius)
    c.box(x+1, y+1, w-2, h-2, t.edge, radius-1)
    c.box(x+1.8, y+1.8, w-3.6, h-3.6, [t.panel, blend(t.panel, t.bg, .55)], radius-1.5)


def trim(c, t):
    if t.id == "folder":
        for i in range(5):
            c.box(119 + 4*i, 114 - 2*i, 3, 2 + i * 2, "a49ed4")
        c.line([(141, 115), (240, 115)], t.line)
        c.sparkle(237, 108, 3, "bca3e9")
    elif t.id == "soda":
        for i in range(15):
            c.arc(121 + i * 8, 110, 4, 2, 0, 180, "60c3c3", 1)
    else:
        c.box(119, 109, 124, .75, "65152a")
        for x in range(121, 241, 6):
            c.box(x, 107, 1, 5, "9e2039")


def groove(c, t, x, y, w, h):
    c.box(x, y, w, h, t.edge, 2)
    c.box(x+1, y+1, w-2, h-2, "30252e" if t.dark else blend(t.line, t.panel, .22), 1)
    if w > h and t.dark:
        for i in range(6, w-1, 6):
            c.box(x+i, y+1, 1, h-2, t.edge)


def progress(c, t, w, h):
    if t.dark:
        for x in range(0, w, 6):
            c.box(x+1, 1, 5, h-2, ["ff8a88", "ff2044", "ca0421"])
    else:
        c.box(0, 0, w, h, [t.active, t.play, t.active], 2)
        c.box(2, .5, w-4, 1, alpha("ffffff", 160))


def handle(c, t):
    c.box(1, 1, 11, 16, t.edge, 3)
    c.box(2, 2, 9, 14, STEEL if t.dark else SILVER if t.id == "folder" else MINT, 2)
    c.box(5, 4, 3, 10, t.play, 1)


def key(t, w, h, on):
    c = t.sheet(w, h)
    radius = {"folder": 5, "soda": 7, "orbit": 2.5}[t.id]
    radius = min(radius, h/2 - .75)
    c.box(.25, .25, w-.5, h-.5, t.edge, radius)
    off = STEEL if t.dark else PEARL if t.id == "folder" else MINT
    c.box(1, 1, w-2, h-2, [blend(t.active, "ffffff", .18), t.active, blend(t.active, "000000", .26)] if on else off, radius-.75)
    c.box(3, 1.5, w-6, .75, alpha("ffffff", 70 if t.dark or on else 220))
    if h > 24:
        c.box(w/2-6, h-5, 12, 1, t.contrast if on else t.accent)
    return c


def tab(c, t, x, on):
    c.box(x, 0, 63, 22, [blend(t.active, "ffffff", .14), t.active, blend(t.active, "000000", .21)]
          if on else STEEL if t.dark else PEARL if t.id == "folder" else MINT)
    c.box(x, 20, 63, 2, t.play if on else t.edge)
    if on:
        c.box(x + 5, 8, 2, 6, t.contrast, 1)


def skip(c, t, x, direction, down):
    y = 106 + int(down)
    if t.id == "folder":
        c.box(x-30, 85, 60, 43, "535277", 13)
        c.box(x-29, 86, 58, 41, SILVER, 12)
        c.box(x-27, 87 + int(down), 54, 37, PEARL[::-1] if down else PEARL, 11)
        for i in range(3):
            c.box(x - 6 + i * 5, 118, 3, 1.25, t.edge, .5)
    elif t.id == "soda":
        c.oval(x, 107, 31, 23, "097885")
        c.oval(x, y, 30, 22, MINT[::-1] if down else MINT)
        c.arc(x, y, 27, 19, 195, 320, "ffffff", 1.6)
    else:
        c.box(x-29, 83, 58, 46, "050508", 3)
        c.box(x-28, 84, 56, 44, STEEL, 3)
        c.box(x-27, 85, 54, 42, ["0a0a0d", "171719"] if down else ["29292c", "1a191d", "0e0d10"], 2)
        c.box(x-10, 121, 20, 1, t.play if down else "890d2f")
    col = "ffd0ce" if t.dark and down else t.play if t.dark else t.accent
    for shift in (-4, 5):
        p = x + (shift - 2) * direction
        c.poly([(p-4*direction, y-6), (p+4*direction, y), (p-4*direction, y+6)], col)
    c.box(x + 10*direction - 1, y-6, 2, 12, col)


def play(c, t, down):
    x, y = 128, 106
    if t.id == "folder":
        c.circle(x, y, 31, "5a557c")
        c.circle(x, y, 30, SILVER)
        c.dial(x, y, 28, 48, 1.5, "8582a0", width=.65)
        c.circle(x, y, 25, "3f3478")
        c.circle(x, y, 24, ["453490", "9877ed"] if down else ["d0c4ff", "8a6bea", "493790", "9277e1"])
        c.arc(x, y, 21, 21, 201, 340, "d5cafd", 1.15)
    elif t.id == "soda":
        c.circle(x, y, 31, "006072")
        c.circle(x, y, 30, MINT)
        c.circle(x, y, 26, "bd6921")
        c.circle(x, y, 25, ["ea7a1f", "ffbf2f"] if down else ["fff58c", "ffcb2f", "ff9114", "ffc637"])
        c.arc(x, y, 22, 22, 210, 321, "fffcd6", 2)
        c.sparkle(x + 17, y - 13, 4)
    else:
        c.box(98, 76, 60, 60, STEEL, 10)
        c.box(99, 77, 58, 58, "18060b", 9)
        c.circle(x, y, 27, ["541626", "1d0b12", "ab0b2e"])
        c.circle(x, y, 25.5, "f94358" if down else "c81834")
        c.circle(x, y, 24, ["360c1c", "150910"] if down else ["30242a", "171116", "0e0d10"])
        c.arc(x, y, 27, 27, 198, 332, "ff5361", 1)
