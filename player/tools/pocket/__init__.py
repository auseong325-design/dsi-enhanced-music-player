"""2000s pocket-player pack. This module runs at build time only."""

from . import era, handset, west
from .covers import STAR, bubble, cover
from .keys import STYLES, glyph, key, play, skip, tab
from .paint import alpha, blend, pixels


def wallpaper(c, t, player):
    if t.western:
        return west.wallpaper(c, t, player)
    elif t.phone:
        return handset.wallpaper(c, t, player)
    if t.early:
        return era.wallpaper(c, t, player)
    if t.id == "lagoon":
        c.box(0, 0, 256, 192, ["8ae6fa", "ecffff", "adf4fa", "e3ffff"])
        for x, y, r in [(3, 58, 7), (248, 81, 14), (74, 78, 9), (165, 74, 4),
                        (11, 139, 17), (227, 147, 11), (215, 154, 4)]:
            bubble(c, x, y, r)
        if player:
            c.oval(0, 155, 140, 52, ["8acb0e", "d6ff36", "53b715"])
            c.oval(224, 153, 148, 57, ["dfff29", "85d417", "58a620"])
            c.oval(117, 182, 186, 52, ["ffffff", "9deffc", "28c4e1"])
            for x, y, r in [(5, 116, 18), (245, 130, 12), (237, 115, 5), (57, 135, 6)]:
                bubble(c, x, y, r)
            c.sparkle(173, 100, 4)
    elif t.id == "matrix":
        c.box(0, 0, 256, 192, ["939ea7", "fefefe", "bbc6cc", "ffffff", "aab3b9"])
        for y in range(0, 192, 2):
            c.box(0, y, 256, .5, alpha("415168", 25 + (y * 7) % 21))
        if player:
            c.box(0, 74, 256, 64, ["8a9499", "f1f4f6", "a2acb4", "828c94"])
            c.box(0, 75, 256, 62, ["e9edf1", "c4cace", "ebedef"])
            for x in (79, 171):
                for y in range(87, 128, 4):
                    c.box(x, y, 6, 2, "ffffff", 1)
                    c.box(x, y, 6, 1.5, "707c87", 1)
            for x in (5, 251):
                for y in (80, 132):
                    c.circle(x, y, 2.5, ["39404a", "ffffff"])
                    c.line([(x - 1, y + 1), (x + 1, y - 1)], "354653")
    elif t.id == "berry":
        c.box(0, 0, 256, 192, ["ffeef0", "ffd8ed", "fff1f8"])
        for x in range(0, 256, 12):
            c.box(x, 0, 6, 192, alpha("ff97bd", 41))
        for y in range(0, 192, 12):
            c.box(0, y, 256, 6, alpha("ffacc5", 50))
        if player:
            for y in (85, 127):
                for x in range(0, 257, 8):
                    c.circle(x, y, 5, "fff7fd")
            c.box(0, 85, 256, 42, ["f283ad", "ffb0d9", "ff6aab"])
            for x in range(0, 256, 8):
                for y in (87, 124):
                    c.box(x, y, 4, 1.5, "ffffff", .75)
            for x, y in [(6, 94), (80, 118), (91, 95), (171, 107), (178, 92), (249, 117)]:
                c.sparkle(x, y, 5)
    elif t.pixel:
        c.box(0, 0, 256, 192, "d4f5ff")
        for x in range(0, 256, 8):
            c.box(x, 0, 1, 192, "beeaff")
        for y in range(0, 192, 8):
            c.box(0, y, 256, 1, "beeaff")
        if player:
            c.box(0, 78, 256, 58, t.edge)
            c.box(0, 80, 256, 54, ["4787fc", "1a65d7", "64daff"])
            for x in range(-18, 256, 20):
                c.poly([(x, 133), (x + 24, 81), (x + 32, 81), (x + 8, 133)], alpha("b7feff", 49))
            for x, y in [(0, 88), (78, 108), (163, 90), (244, 114)]:
                c.stamp(x, y, STAR, {"x": "ffffff", "y": "ffdf1b"}, 2)
            for i in range(32):
                c.box(i * 8, 188, 8, 4, "225ddd" if i % 2 else "6eaaf9")
    else:
        c.box(0, 0, 256, 192, ["262431", "131420", "292633", "12141e"])
        if player:
            for i, x in enumerate(range(0, 256, 5)):
                h = 1 + int(abs(11 - ((i * 7) % 21)) * .83)
                for j in range(h):
                    c.box(x, 128 - j * 4, 4, 3, blend("643334", "dc5e30", j / 10))
                c.box(x, 127 - h * 4, 4, 1.5, "e46723")
            c.box(0, 132, 256, 1, "ff7d27")
            for x in range(0, 256, 5):
                c.box(x, 133, 1, 2 if x % 25 else 4, "d48249")


def panel(c, t, x, y, w, h, *, art=False):
    if t.western:
        return west.panel(c, t, x, y, w, h, art)
    elif t.phone:
        return handset.panel(c, t, x, y, w, h, art)
    if t.early:
        return era.panel(c, t, x, y, w, h, art)
    r = {"matrix": 2, "lagoon": 7, "arcade": 3, "berry": 9, "metro": 4}[t.id]
    r = min(r, 3) if art else r
    if t.pixel:
        c.box(x, y, w, h, t.edge, r)
        c.box(x + 1, y + 1, w - 2, h - 2, "67ade6", r - 1)
        c.box(x + 2, y + 2, w - 4, h - 5, t.panel, r - 1)
    elif t.id == "matrix":
        c.box(x, y, w, h, ["79858d", "323c45", "ffffff"], r)
        c.box(x + 1, y + 1, w - 2, h - 2, "2e3836", r)
        c.box(x + 2, y + 2, w - 4, h - 4, ["91a767", "b5cc83", "c4d989"], r - 1)
    else:
        c.box(x, y + .75, w, h, alpha(t.edge, 104), r)
        c.box(x, y, w, h - .5, t.edge if t.dark else "ffffff", r)
        c.box(x + 1, y + 1, w - 2, h - 2.5, ["141620", "211b26", "151321"] if t.dark else
              ["ffffff", t.panel, blend(t.panel, t.bg, .67)], r - 1)
        if t.dark and not art:
            c.box(x + 4, y, w - 8, .75, "e57d29")


def groove(c, t, x, y, w, h):
    if t.western:
        return west.groove(c, t, x, y, w, h)
    elif t.phone:
        return handset.groove(c, t, x, y, w, h)
    if t.early:
        return era.groove(c, t, x, y, w, h)
    r = 1 if t.id in ("arcade", "matrix", "metro") else 3
    c.box(x, y, w, h, t.edge, r)
    c.box(x + 1, y + 1, w - 2, h - 2, t.line, r - 1)
    if w > h and t.id in ("arcade", "matrix", "metro"):
        for i in range(7, w - 1, 8):
            c.box(x + i, y, 1, h, t.edge)


def chrome_canvas(t, part, down=False, controls=True):
    c = t.sheet(256, 192, t.bg)
    wallpaper(c, t, part == "bot_play")
    if part.startswith("top"):
        c.box(0, 0, 256, 16, [blend(t.status, "ffffff", .18), t.status, t.status])
        c.box(0, 15, 256, 1, t.accent if t.dark else t.edge)
        c.box(222, 4, 24, 9, "ffffff", 1.5)
        c.box(223, 5, 22, 7, t.status, 1)
        c.box(246, 7, 2, 3, "ffffff")
        if part == "top_now":
            panel(c, t, 5, 21, 102, 102, art=True)
            panel(c, t, 110, 21, 142, 100)
            # Keep the first 80 px clear for wrapped titles and ID3.
            if t.western:
                west.trim(c, t)
            elif t.phone:
                handset.trim(c, t)
            elif t.early:
                era.trim(c, t)
            elif t.id == "lagoon":
                c.oval(183, 114, 54, 2, alpha("5dd9cd", 68))
                bubble(c, 233, 110, 6)
                bubble(c, 222, 107, 3)
            elif t.id == "berry":
                for x in range(122, 245, 6):
                    c.box(x, 110, 3, 1, "f7accc")
                c.sparkle(221, 110, 5, "f15a91")
                c.sparkle(229, 107, 3, "f9a51b")
            elif t.pixel:
                for x in range(118, 239, 8):
                    c.box(x, 109, 6, 4, "ffca16" if x % 16 == 6 else "3e8aff")
            elif t.id == "matrix":
                for x in range(119, 245, 5):
                    c.box(x, 109, 3, 6 if (x - 119) % 25 == 0 else 3, "77934c")
            else:
                for x in range(117, 245, 4):
                    c.box(x, 108, 1, 6 if (x - 117) % 20 == 0 else 3, "d58941")
                c.box(199, 104, 2, 11, "ff7021")
            groove(c, t, 8, 128, 240, 6)
            panel(c, t, 6, 156, 244, 32)
        else:
            panel(c, t, 6, 40, 244, 148)
            c.box(8, 35, 240, 1, t.line)
        return c
    c.box(0, 0, 256, 22, t.edge)
    for x in range(0, 256, 64):
        tab(c, t, x, False)
    if part == "bot_play":
        if t.id == "ipod":
            return c
        if t.id == "matrix":
            panel(c, t, 3, 22, 250, 51)
        groove(c, t, 12, 44, 232, 8)
        if not controls:
            return c
        play(c, t, down)
        skip(c, t, 44, -1, down)
        skip(c, t, 212, 1, down)
    elif part in ("bot_list", "bot_flow"):
        c.box(0, 22, 256, 18, t.bg)
        c.box(0, 39, 256, 1, t.edge)
        if part == "bot_list":
            c.box(0, 40, 246, 152, t.panel)
            groove(c, t, 247, 42, 8, 148)
        else:
            c.box(0, 40, 256, 74, [t.edge, t.panel, t.line])
            c.box(0, 114, 256, 78, [t.panel, t.bg])
            c.box(8, 114, 240, 1, t.edge)
            panel(c, t, 14, 145, 228, 43)
    else:
        panel(c, t, 2, 22, 252, 169)
        if part == "bot_settings":
            for row in range(1, 5):
                c.box(8, 48 + 28 * row, 240, 1, t.line)
        elif part == "bot_eq":
            c.box(8, 67, 240, 1, t.line)
            for y in (74, 96, 118, 140, 162):
                c.box(8, y, 240, 1, t.edge if y == 118 else t.line)
            for x in range(20, 240, 24):
                groove(c, t, x - 3, 71, 6, 94)
        else:
            raise ValueError(part)
    return c


def chrome(t, part, down=False):
    return chrome_canvas(t, part, down).finish()


def sleeve(t, kind, side):
    return (west.cover(t, kind == "folder", side) if t.western else
            handset.cover(t, kind == "folder", side) if t.phone else
            era.cover(t, kind == "folder", side) if t.early else
            cover(t.id, kind == "folder", side))


def pack(t, pak, buttons, save_chrome):
    """Use the same DPAK contract and v1 renderer as the original four skins."""
    def add(name, c, x=0, y=0):
        pak.add(name, x, y, pixels(c.finish()))

    for name in ("top_now", "top_lyrics", "bot_play", "bot_list", "bot_flow", "bot_settings", "bot_eq"):
        img = chrome(t, name)
        pak.add(name, 0, 0, pixels(img), keep_alpha=False)
        save_chrome(name, img)
    c = t.sheet(63, 22)
    tab(c, t, 0, True)
    add("tab_on", c)
    for w, h, name in buttons:
        for state, on in (("off", False), ("on", True)):
            add(f"{name}_{state}", key(t, w, h, on))
    pressed = chrome(t, "bot_play", True)
    for name, x, y, w, h in (("prev_dn", 12, 78, 64, 56), ("next_dn", 180, 78, 64, 56),
                             ("play_dn", 97, 75, 62, 62)):
        pak.add(name, x, y, pixels(pressed.crop((x, y, x + w, y + h))), keep_alpha=False)
    for name in ("icon_pause", "icon_play"):
        add(name, glyph(t, name == "icon_pause"), 116, 94)
    for name, w, h in (("prog_fill", 240, 6), ("seek_fill", 232, 8)):
        c = t.sheet(w, h)
        if t.western:
            west.progress(c, t, w, h)
        elif t.phone:
            handset.progress(c, t, w, h)
        elif t.early:
            era.progress(c, t, w, h)
        elif t.id in ("arcade", "metro", "matrix"):
            tone = {"arcade": "ffd327", "matrix": "284528", "metro": "ff9726"}[t.id]
            for x in range(0, w, 8):
                c.box(x + 1, 1, 6, h - 2, tone)
        else:
            c.box(0, 0, w, h, [t.accent, blend(t.active, "ffffff", .37), t.active], 3)
            c.box(3, .5, w - 6, 1, alpha("ffffff", 123))
        add(name, c)
    c = t.sheet(13, 18)
    handle = "ff6f14" if t.id == "matrix" else t.play
    if t.western:
        west.handle(c, t)
    elif t.phone:
        handset.handle(c, t)
    elif t.early:
        era.handle(c, t)
    elif t.id in ("lagoon", "berry"):
        c.circle(6.5, 9, 6.5, t.edge)
        c.circle(6.5, 9, 6, ["ffffff", handle, blend(handle, t.edge, .3)])
        c.oval(5, 6, 2, 1, "ffffff")
    else:
        c.box(1, 1, 11, 16, t.edge, 2)
        c.box(2, 2, 9, 14, [t.key, "ffffff", t.key], 1)
        c.box(5, 4, 3, 10, t.accent if t.dark else handle)
    add("seek_knob", c)
    for on in (False, True):
        c = key(t, 16, 9, on)
        c.box(4, 4, 8, 1, t.contrast if on else t.accent)
        add("eq_knob_on" if on else "eq_knob", c)
    c = t.sheet(96, 96)
    if t.id in ("lagoon", "berry"):
        c.poly([(0, 0), (94, 0), (0, 55)], alpha("ffffff", 29))
    else:
        c.box(0, 0, 96, 1, alpha(t.panel, 33))
    add("art_gloss", c, 8, 24)
    for name, side in (("art", 96), ("cover", 64)):
        for kind in ("note", "folder"):
            img = sleeve(t, kind, side)
            pak.add(f"{name}_{kind}", 0, 0, pixels(img), keep_alpha=False)
    for h in (14, 20):
        c = t.sheet(246, h, t.active)
        c.box(0, 0, 3, h, t.play if not t.dark else t.contrast)
        c.box(3, 0, 243, 1, alpha(t.contrast, 66))
        add(f"row_sel{h}", c)
    c = t.sheet(256, 22, t.active)
    for x in range(-16, 256, 12):
        c.line([(x, 22), (x + 16, 0)], alpha(t.contrast, 18), 5)
    add("lock_banner", c)
