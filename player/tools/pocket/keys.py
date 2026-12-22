"""Hardware-inspired key caps. The device supplies all text and input."""

from dataclasses import dataclass

from .paint import Sheet, alpha, blend
from . import era, handset, west


@dataclass(frozen=True)
class Style:
    id: str
    name: str
    short: str
    bg: str
    panel: str
    ink: str
    sub: str
    edge: str
    accent: str
    active: str
    contrast: str
    key: str
    line: str
    status: str
    play: str
    glyph: str

    @property
    def pixel(self):
        return self.id == "arcade"

    @property
    def dark(self):
        return self.id in ("metro", "ion", "studio", "orbit", "classicamp")

    @property
    def western(self):
        return self.id in ("ipod", "classicamp", "itunes", "luna", "diner")

    @property
    def phone(self):
        return self.id in ("folder", "soda", "orbit")

    @property
    def early(self):
        return self.id in ("stride", "ion", "pop", "prism", "studio")

    def sheet(self, w, h, bg=None):
        return Sheet(w, h, bg, dot=self.pixel)

    def palette(self):
        scope_bg, scope_bar, scope_peak = {
            "classicamp": ("080b0b", "32ef4b", "ffb822"),
            "ipod": ("f2f5fa", "308bdb", "14418a"),
            "itunes": ("e4e8ce", "566447", "243222"),
            "luna": ("00247a", "89e138", "ffffff"),
            "diner": ("321826", "ff4460", "ffeb8c"),
            "lagoon": ("003547", "00f1ef", "caff3d"),
            "matrix": ("b7cf7f", "344f2c", "112b19"),
            "berry": ("381335", "ff7fb3", "fff1aa"),
            "arcade": ("102979", "64e4ff", "ffda2a"),
            "metro": ("18111c", "ff8234", "ffe199"),
            "stride": ("152837", "12dbbc", "ff5737"),
            "ion": ("010916", "19cbff", "b7fbff"),
            "pop": ("132641", "55ecc3", "ff6181"),
            "prism": ("29234e", "87eaff", "ff97b4"),
            "folder": ("282558", "b5c3ff", "ffd887"),
            "soda": ("074e69", "4cf3de", "ffd653"),
            "orbit": ("160b13", "fc3453", "ffd7ac"),
            "studio": ("2b190d", "ffb238", "ff5130"),
        }[self.id]
        return dict(bg=self.bg, panel=self.panel, button=self.key, text=self.ink,
                    scope_bg=scope_bg, scope_bar=scope_bar, scope_peak=scope_peak,
                    sub=self.sub, hilite=self.accent, bar_text="ffffff", btn_text=self.ink,
                    btn_on_text=self.contrast, tab_text=self.ink, tab_on_text=self.contrast,
                    sel_text=self.contrast, line=self.line, scroll=self.accent, shadow="",
                    lock_text=self.contrast, cover_frame=self.edge,
                    cover_shade=17 if self.dark else 22,
                    cover_gloss={"lagoon": 10, "berry": 7, "arcade": 0}.get(self.id, 3))


STYLES = {t.id: t for t in (
    Style("classicamp", "Amp 98", "Amp 98", "252535", "101017", "adff88", "94d5ab", "0a0a14",
          "8bff37", "a9c0cd", "151827", "383851", "454961", "353653", "c6d2d9", "22233a"),
    Style("ipod", "Wheel Classic", "Wheel", "fafafa", "ffffff", "101010", "333d4b", "92969a",
          "145ca8", "2578ce", "ffffff", "f5f5f5", "c7cbd0", "657c94", "56a5e7", "666970"),
    Style("itunes", "SilverMix 7", "Mix 7", "d5d5d5", "f9fbff", "222426", "42484f", "838589",
          "245da8", "3975ca", "ffffff", "d5d7da", "c6ced9", "66696e", "edefef", "353535"),
    Style("luna", "Luna XP", "Luna", "ece9d8", "fffef9", "112241", "224473", "1b4993",
          "1458c6", "2265d1", "ffffff", "eae9e5", "bfcae1", "1459d5", "60b824", "ffffff"),
    Style("diner", "Diner 45", "Diner", "f6e6c1", "fff7e5", "432127", "794036", "782032",
          "ae1733", "b71634", "fffada", "f1d799", "d2ae8a", "aa162a", "fd3047", "fffaeb"),
    Style("folder", "Folder Sky", "Folder", "e3e5ff", "f8f7ff", "24214f", "4a467a", "67658e",
          "5746a3", "5041a5", "ffffff", "dfddf8", "c0bee2", "44387e", "9875f9", "ffffff"),
    Style("soda", "Soda Beach", "Soda", "dcfff6", "f6fffa", "053c4e", "175a67", "258c95",
          "006673", "006575", "ffffff", "a8f2e4", "a5dcd5", "026779", "ffac20", "572f06"),
    Style("orbit", "Orbit Black", "Orbit", "161619", "222126", "fff9f5", "dfcbce", "08080b",
          "ff7382", "b4092c", "ffffff", "29292e", "484044", "24181f", "f82548", "ff4965"),
    Style("lagoon", "Lagoon CD", "Lagoon", "c7f7fd", "edffff", "003456", "14576b", "248bad",
          "006a8d", "00769d", "ffffff", "bceef7", "a9dee7", "00658a", "98df07", "194d04"),
    Style("matrix", "Matrix MD", "Matrix", "d7dce0", "bfd78b", "122e20", "2f4a32", "435055",
          "234c30", "234530", "e2ffad", "d5dde0", "9cb46d", "263b39", "233e36", "ceff6e"),
    Style("berry", "Berry Charm", "Berry", "ffe3eb", "fff8fb", "64194c", "813063", "c13975",
          "b30e61", "c31162", "ffffff", "ffd3e2", "f6c9dd", "ac1958", "ed186a", "ffffff"),
    Style("arcade", "Bit Arcade", "Arcade", "daf9ff", "f2ffff", "122966", "204987", "112d77",
          "1357c4", "1c54cb", "ffffff", "b6e5ff", "b8d6fa", "153fb2", "ffc620", "18285b"),
    Style("metro", "Metro FM", "Metro", "141620", "20212c", "fff2de", "dbc0ae", "070810",
          "ffab44", "ffa435", "2b1207", "343642", "3b3744", "161622", "241925", "ffb942"),
    Style("stride", "Stride", "Stride", "f6f6f0", "ffffff", "172c3d", "334f60", "103041",
          "bd311b", "c1361e", "ffffff", "e1e7e5", "cedbd9", "143245", "e7391d", "ffffff"),
    Style("ion", "Ion Wave", "Ion", "050a10", "0d1824", "edfaff", "9fcbe2", "246789",
          "45dcff", "35d5ff", "021423", "102536", "244056", "102335", "26d6ff", "9df5ff"),
    Style("prism", "Prism Air", "Prism", "e1ebfb", "f7fcff", "292256", "494178", "8168bf",
          "5846b3", "6546ca", "ffffff", "f6f9ff", "cdd5ed", "6249af", "6948cc", "ffffff"),
    Style("pop", "Dot Pop", "Pop", "def8ef", "ffffff", "142954", "254a62", "20334e",
          "006d67", "126963", "ffffff", "f7fffb", "a9dbd0", "1c3654", "f52d5b", "ffffff"),
    Style("studio", "Studio 11", "Studio", "201e1b", "27282a", "fff6dd", "e0c8a2", "080b0f",
          "ffb444", "ffc466", "2e1905", "414449", "514c47", "202125", "ff8625", "201e19"),
)}


def key(t, w, h, on):
    if t.western:
        return west.key(t, w, h, on)
    elif t.phone:
        return handset.key(t, w, h, on)
    if t.early:
        return era.key(t, w, h, on)
    c = t.sheet(w, h)
    color = t.active if on else t.key
    if t.pixel:
        # Dark clipped keycap with a crisp one-pixel lip and lower edge.
        c.box(0, 0, w, h, t.edge, 4)
        c.box(1, 1, w - 2, h - 3, "0736ad" if on else "73acef", 3)
        c.box(1, 1, w - 2, h - 5, color, 3)
        c.box(3, 1, w - 6, 1, "83c6ff" if on else "ffffff")
        c.box(1, 3, 1, h - 8, "74aef5" if on else "ffffff")
    elif t.id == "matrix":
        c.box(.5, .5, w - 1, h - 1, "34453d", 2.5)
        c.box(1, 1, w - 2, h - 2, "70924f" if on else "8b959e", 2)
        c.box(1.5, 1, w - 3, h - 3,
              ["0b281c", color] if on else ["ffffff", "e3e6e9", "b9c3c9", "e9ebed"], 1.7)
        if h > 24:
            c.box(w / 2 - 6, 3, 12, 2, "f46713" if on else "859097", 1)
    elif t.dark:
        c.box(0, 0, w, h, t.edge, 4)
        c.box(.75, .75, w - 1.5, h - 2, "ffcd68" if on else "6b6c74", 3.5)
        c.box(1, 1.5, w - 2, h - 3, ["ffd36f", color, "f67b21"] if on else
              ["484956", color, "23232b"], 3)
        if h > 24:
            c.box(w / 2 - 8, h - 5, 16, 1.5, t.contrast if on else t.accent, 1)
    else:
        r = min(h * .46, 9 if t.id == "lagoon" else 13)
        c.box(0, .5, w, h - .5, t.edge, r)
        c.box(.5, .75, w - 1, h - 2,
              [blend(color, "ffffff", .26), color, blend(color, t.edge, .25)] if on
              else ["ffffff", "fffefe", color, blend(color, "ffffff", .55)], r - .5)
        c.box(1.5, 1, w - 3, h * .38, alpha("ffffff", 29 if on else 100), r - 1)
        if h > 22:
            c.box(5, h - 4, w - 10, 1, alpha("ffffff", 140), 1)
    return c


def tab(c, t, x, on):
    if t.western:
        return west.tab(c, t, x, on)
    elif t.phone:
        return handset.tab(c, t, x, on)
    if t.early:
        return era.tab(c, t, x, on)
    col = t.active if on else t.key
    if t.pixel:
        c.box(x, 0, 63, 22, col)
        c.box(x, 0, 63, 2, "ffd31a" if on else "ffffff")
        c.box(x, 19, 63, 3, "ffbd08" if on else "6aa9f0")
        if on:
            c.box(x + 4, 9, 3, 4, "ffe95b")
            c.box(x + 56, 9, 3, 4, "ffe95b")
    elif t.id == "matrix":
        c.box(x, 0, 63, 22, ["13281e", col] if on else ["ffffff", "dfe8ea", "b4bebd"])
        c.box(x + 6, 19, 51, 2, "ff7916" if on else "a3acae")
        if on:
            c.box(x + 4, 7, 2, 8, t.contrast)
    elif t.dark:
        c.box(x, 0, 63, 22, ["ffba4a", col, "f59337"] if on else ["373743", "14141c"])
        c.box(x, 20, 63, 2, "ffd595" if on else "824326")
        if on:
            for i in range(3):
                c.box(x + 4 + i * 2, 12 - i * 2, 1, 3 + 2 * i, t.contrast)
    else:
        c.box(x, 0, 63, 22, [blend(col, "ffffff", .15), col, t.accent] if on else
              ["ffffff", col, "ffffff"])
        c.box(x + 1, 1, 61, 8, alpha("ffffff", 29 if on else 80), 4)
        if on:
            if t.id == "berry":
                c.sparkle(x + 8, 11, 4)
                c.sparkle(x + 55, 11, 3)
            else:
                c.box(x + 5, 19, 53, 2, "b7f247", 1)


def skip(c, t, x, direction, down):
    if t.western:
        return west.skip(c, t, x, direction, down)
    elif t.phone:
        return handset.skip(c, t, x, direction, down)
    if t.early:
        return era.skip(c, t, x, direction, down)
    y = 106 + int(down)
    if t.id == "lagoon":
        c.oval(x, 107, 31, 24, "23849e")
        c.oval(x, y, 30, 23, ["268eb5", "65e3fa"] if down else
               ["ffffff", "c4ffff", "58ceea", "e7ffff"])
        c.oval(x, y - 10, 26, 10, alpha("ffffff", 124))
        c.arc(x, y, 29, 22, 5, 175, "ffffff", 1)
    elif t.id == "berry":
        c.circle(x, 107, 27, "ce4178")
        c.circle(x, y, 26, ["ffffff", "ffb9da", "ed83aa"])
        c.circle(x, y, 23, ["ff79ac", "ffcfe4"] if down else
                 ["fff4fe", "ffffff", "ffd8eb", "fff4fd"])
        c.oval(x, y - 15, 15, 6, alpha("ffffff", 190))
        c.sparkle(x + 15 * direction, y - 13, 3.5)
    elif t.pixel:
        c.box(x - 30, 81, 60, 51, t.edge, 7)
        c.box(x - 28, 83, 56, 47, "0953b2", 5)
        c.box(x - 28, 83 + 4 * int(down), 56, 42, "73d6ff" if down else "e9fbff", 5)
        c.box(x - 26, 85 + 4 * int(down), 52, 38, "73b2ff" if down else "7accff", 4)
        if not down:
            c.box(x - 26, 85, 52, 18, "b2edff", 3)
            c.box(x - 23, 85, 46, 2, "ffffff")
        y = 104 + 4 * int(down)
    else:
        bright = t.id == "matrix"
        c.box(x - 30, 84, 60, 44, t.edge, 6)
        c.box(x - 29, 85, 58, 42, "828a93" if bright else "51494c", 5)
        stops = (["fefeff", "d4dbdf", "a8b4ba", "eef3f6"] if bright else
                 ["535461", "30323c", "1f2027"])
        c.box(x - 28, 86 + int(down), 56, 39, stops[::-1] if down else stops, 4)
        for i in range(3):
            c.box(x - 6, 117 + i * 2, 12, .65, t.edge if bright else "79717a")
        if not bright:
            c.box(x - 13, 88, 26, 1.5, "ffe190" if down else "f57527")
        y -= 3
    col = t.accent if t.id in ("berry", "metro") else t.ink
    for sign in (-1, 1):
        pos = x - 2 * direction + sign * 6
        if t.pixel:
            for i in range(6):
                c.box(pos + direction * (i * 2 - 5) - 1, y - 9 + i * 1.5, 2, 18 - i * 3, col)
        else:
            c.poly([(pos + direction * 6, y), (pos - direction * 6, y - 8),
                    (pos - direction * 6, y + 8)], col)
    c.box(x + direction * 14 - 1.5, y - 8, 3, 16, col, .7)


def play(c, t, down):
    if t.western:
        return west.play(c, t, down)
    elif t.phone:
        return handset.play(c, t, down)
    if t.early:
        return era.play(c, t, down)
    x, y = 128, 106
    if t.id == "lagoon":
        c.circle(x, y, 31, "1a8fa7")
        c.circle(x, y, 30, ["ffffff", "9be6ef", "2989bf", "ffffff"])
        c.circle(x, y, 26, "398409")
        stops = ["eaff58", "a5e000", "66b406", "dfff23"]
        c.circle(x, y, 25, stops[::-1] if down else stops)
        c.oval(x, y - 12, 21, 11, alpha("ffffff", 125))
        c.arc(x, y, 23, 23, 45, 132, "e2ff82", 1.4)
        c.sparkle(144, 89, 5)
    elif t.id == "berry":
        c.circle(x, y, 31, "dc4275")
        c.circle(x, y, 30, ["fffaff", "ffb5d8", "fffafa"])
        c.circle(x, y, 26, "b42866")
        stops = ["ff91b9", "f2226e", "dc0065", "ff7199"]
        c.circle(x, y, 25, stops[::-1] if down else stops)
        c.oval(x, y - 13, 19, 10, alpha("ffffff", 77))
        c.oval(x - 9, y - 18, 6, 2, "ffffff")
        c.arc(x, y, 22, 22, 42, 118, "ff9ccb", 1)
        c.sparkle(x + 15, y - 14, 5)
    elif t.pixel:
        c.box(97, 75, 62, 62, t.edge, 12)
        c.box(99, 77, 58, 58, "f5730d", 10)
        c.box(99, 77 + 3 * down, 58, 53, "ffd321", 10)
        if not down:
            c.box(101, 78, 54, 25, "ffe553", 8)
            c.box(106, 79, 44, 3, "fff9c1", 2)
            c.box(103, 82, 4, 6, "fff9c1", 1)
        c.box(110, 124 + 3 * down, 36, 2, "ffad13")
    else:
        bright = t.id == "matrix"
        c.circle(x, y, 31, "161b22" if bright else "03030a")
        c.circle(x, y, 30, ["ffffff", "848e95", "fdfefe", "69767f", "d5e2ea"] if bright
                 else ["b6917a", "422d30", "121112", "806754"])
        c.dial(x, y, 29, 48, 3, "5f686e" if bright else "060611", width=.85)
        c.circle(x, y, 25, "41494c" if bright else "11090f")
        c.circle(x, y, 24, "a4adab" if bright else "ff8733")
        stops = ["51635e", "172622", "253e35"] if bright else ["38323b", "1b1922", "261a29"]
        c.circle(x, y, 22.5, stops[::-1] if down else stops)
        if bright:
            c.box(x - 4, y - 17, 8, 2, "ff7918", 1)
        else:
            c.arc(x, y, 27, 27, 216, 324, "ffb434", 1.6)
            c.arc(x, y, 20, 20, 8, 172, "765042", 1)


def glyph(t, paused):
    c = t.sheet(24, 24)
    col = t.glyph
    if paused:
        for x in (5, 14):
            c.box(x, 3, 5, 18, col, 0 if t.pixel else 1)
    elif t.pixel:
        for i in range(8):
            c.box(5 + 2 * i, 3 + i, 2, 18 - 2 * i, col)
    else:
        c.poly([(5, 2), (22, 12), (5, 22)], col)
    return c
