"""Five early-2010s players. Artwork is drawn here, in physical DS pixels.

The motifs are original. There are no fonts, raster assets or UI sounds
borrowed from a phone OS. The screen, hit zones and 42-image DPAK layout
remain identical to the other players.
"""

import math

from .paint import Sheet, alpha, blend


def point(x, y, radius, angle):
    return x + radius * math.cos(angle), y + radius * math.sin(angle)


def stride_art(c):
    # A cut-paper sleeve. The spindle and its offset shadow cross the fold.
    c.box(0, 0, 96, 96, "f34528")
    c.poly([(0, 0), (56, 0), (0, 67)], "ffcb40")
    c.poly([(0, 88), (74, 0), (96, 0), (96, 96), (0, 96)], "092d41")
    c.poly([(12, 96), (96, 15), (96, 96)], "0bc2ac")
    c.poly([(73, 96), (96, 72), (96, 96)], "f1f4e6")
    c.circle(48, 50, 34, "062e40")
    c.circle(45, 46, 33, "fffdf1")
    for r in (20, 23, 26, 29):
        c.arc(45, 46, r, r, 110, 230, "a3ddd3", 1)
        c.arc(45, 46, r, r, 273, 347, "fecd39", 1)
    c.circle(45, 46, 15, "e9391c")
    c.circle(45, 46, 6, "143041")
    c.circle(45, 46, 2, "ffe75c")
    c.line([(77, 13), (77, 47), (64, 61)], "163549", 4)
    c.line([(75, 12), (75, 44), (62, 58)], "ffffff", 3)
    c.poly([(58, 58), (64, 51), (70, 57), (64, 64)], "ffbc31")
    c.box(71, 10, 8, 8, "f54220")
    for i in range(3):
        c.box(6 + i * 6, 85, 4, 4, ("fffdf1", "ffb927", "ff5a32")[i])


def ion_art(c):
    c.box(0, 0, 96, 96, ["051527", "07121b", "000914"])
    for i in range(0, 96, 8):
        c.box(0, i, 96, .5, "122838")
        c.box(i, 0, .5, 96, "122838")
    for r, col in ((43, "163242"), (38, "12597a"), (31, "122d4e"), (27, "0b192e")):
        c.circle(48, 48, r, col)
        c.circle(48, 48, r - 1, "03111c")
    c.dial(48, 48, 42, 80, 2.2, "347ab0", width=.7)
    c.arc(48, 48, 38, 38, 212, 340, "72f4ff", 2)
    c.arc(48, 48, 38, 38, 0, 116, "02c0fa", 2)
    for i in range(72):
        a = i * math.pi / 36
        r = 19 + math.sin(a * 3) * 5 + math.sin(a * 11) * 2
        c.line([point(48, 48, r-1.5, a), point(48, 48, r + (6 if i % 2 else 10), a)],
               blend("175eb8", "40efff", math.cos(a*3)**2), 1.45)
    for i, shade in enumerate(("167cb3", "46dcff", "e4ffff")):
        curve = [(x, 48 + (1 - abs(x - 48) / 42) ** 2 * 17 * math.sin((x-48)*.57))
                 for x in range(6, 91)]
        c.line(curve, shade, (4, 2, .8)[i])
    c.circle(77.5, 24.5, 3, "85f9ff")
    c.circle(77.5, 24.5, 1.75, "ffffff")


def pop_art(c):
    c.box(0, 0, 96, 96, "8ae2c4")
    for x, y, r, col in ((9, 85, 36, "0cc8ac"), (87, 21, 32, "fff097"), (88, 76, 17, "f75077"),
                         (12, 11, 7, "fffaf4"), (1, 30, 2, "159e9b"), (65, 6, 3, "ff7d65")):
        c.circle(x, y, r, col)
    c.box(12, 12, 76, 78, "1aa89c", 26)
    c.box(11, 9, 74, 76, ["fffef1", "fff8ed", "ffe9cb"], 25)
    c.arc(48, 47, 24, 25, 172, 368, "152849", 6)
    c.arc(48, 47, 24, 25, 203, 337, "337399", 2)
    for x, y in ((19, 45), (59, 45)):
        c.box(x, y+3, 18, 24, "202851", 7)
        c.box(x, y, 18, 23, "fb3d67", 7)
        c.box(x+5, y+3, 8, 4, "ff9b94", 2)
        c.box(x+4, y+16, 10, 3, "ce204a", 2)
    c.line([(66, 69), (66, 76), (58, 76), (58, 86), (77, 86)], "142442", 2.5)
    c.box(76, 84, 10, 5, "132940", 1)
    c.box(86, 85, 5, 3, "fff4c8")
    c.circle(45, 53, 6.5, "047a76")
    c.box(48, 35, 3.5, 19, "047a76")
    c.poly([(48, 35), (58, 38), (58, 44), (48, 40)], "047a76")


def facets(c, w, h, strength):
    # Hand-set low-poly vertices, in fractions of the destination.
    points = [(0, 0), (.43, 0), (.89, 0), (1, 0), (0, .57), (.26, .33), (.63, .53),
              (1, .29), (0, .96), (.37, .79), (.85, .72), (1, .59), (0, 1), (.56, 1), (1, 1)]
    for a, b, d, col in (
        (0, 1, 5, "ffc0b8"), (0, 4, 5, "ffa5d1"), (1, 5, 6, "f2c2ef"),
        (1, 2, 6, "d1b5ff"), (2, 7, 6, "e998f2"), (2, 3, 7, "ff9acd"),
        (4, 5, 8, "ad8ee7"), (5, 6, 9, "8c93e7"), (5, 8, 9, "7d83f2"),
        (6, 7, 10, "91b0fb"), (6, 9, 10, "71bceb"), (7, 10, 11, "86fff3"),
        (8, 9, 12, "6482c8"), (9, 12, 13, "339bcf"), (9, 10, 13, "4ac6e2"),
        (10, 11, 14, "68cadf"), (10, 13, 14, "4fdee1"),
    ):
        c.poly([(w*points[i][0], h*points[i][1]) for i in (a,b,d)], alpha(col, strength))


def prism_art(c):
    c.box(0, 0, 96, 96, ["ffafb2", "a3a4f0", "4edcec"])
    facets(c, 96, 96, 218)
    c.circle(24, 19, 11, alpha("fff7dc", 171))
    for i in range(10):
        c.circle(4 + i * 3.5, 86 - i * i / 4, .8, "edffff")
    c.poly([(9, 57), (89, 22), (59, 82), (43, 67), (33, 74), (31, 59)], alpha("404cb8", 109))
    c.poly([(8, 49), (88, 13), (33, 58)], "ffffff")
    c.poly([(33, 58), (88, 13), (40, 69)], "85bce8")
    c.poly([(40, 69), (88, 13), (44, 53)], "4c56ab")
    c.poly([(39, 50), (88, 13), (60, 74)], "f4fcff")
    c.poly([(60, 74), (88, 13), (69, 54)], "d5edff")
    c.sparkle(76, 72, 4)
    c.sparkle(12, 31, 2.5)


def wood(c, y, h):
    c.box(0, y, c.w, h, ["482818", "814320", "95512a", "542617"])
    for j in range(0, h, 2):
        path = [(x, y + j + 1.3 * math.sin(x/18 + j*.23) + math.cos(x/23 + j*.1))
                for x in range(0, c.w + 6, 5)]
        c.line(path, alpha("ffe099" if j%6 else "130704", 40 + j*17%32), .45 + j%5*.19)


def screw(c, x, y):
    c.circle(x,y,2.9,"291813")
    c.circle(x,y,2.3,["ffefda","9f8b74","e5d9c5"])
    c.line([(x-1.2,y-1.1),(x+1.2,y+1.1)],"29262b",1)


def studio_art(c):
    wood(c, 0, 96)
    c.box(8, 4, 80, 89, ["cca77a", "141515", "301309"], 5)
    c.box(9, 5, 78, 86, ["494644", "27272a", "101114"], 4)
    for x in (15, 81):
        for y in (12, 84):
            screw(c, x, y)
    for r, col in ((35, "0e0a09"), (33, ["ebd3b2", "605955", "f2debf"]),
                   (31, ["1b1612", "5c564d", "302c28"]), (26, "151519"),
                   (25, ["e27b1e", "ffb336", "f7c44c", "a44c14"]), (13, "503320"),
                   (11, ["736653","272625","181511"])):
        c.circle(48, 48, r, col)
    c.dial(48, 48, 25, 80, 12, alpha("713611", 94), width=.45)
    c.arc(48, 48, 9, 9, 204, 305, "968476", 1)
    c.circle(48, 48, 7, "282529")
    c.box(34, 85, 28, 3, "65533e", 1)
    c.box(37, 86, 22, 1, "ffcb5d")
    c.circle(48, 9, 2, "8f2c11")
    c.circle(48, 9, 1, "ff9031")


def cover(t, folder, side):
    c = Sheet(96, 96)
    {"stride":stride_art, "ion":ion_art, "pop":pop_art,
     "prism":prism_art, "studio":studio_art}[t.id](c)
    if folder:
        # One unmistakable directory tab, large enough for cover flow.
        col = {"stride":"ffca28", "ion":"4de3ff", "prism":"ffffff",
               "studio":"ffd481", "pop":"fff4aa"}[t.id]
        c.box(8, 56, 42, 33, "102034", 3)
        c.box(8, 50, 21, 13, "102034", 3)
        c.box(11, 53, 15, 9, col, 2)
        c.box(11, 59, 36, 26, col, 2)
        c.box(13, 62, 32, 2, "102034")
    return c.finish((side, side))

def meter(c, x, y, angle):
    """A warm incandescent meter with a fixed silk-screened scale."""
    c.box(x-1, y-1, 54, 29, "a1643b", 3)
    c.box(x, y, 52, 27, "0e1012", 2)
    c.box(x+2, y+2, 48, 22, ["764010", "ffb64b", "ffda82", "ebb057", "c78d34"], 1)
    c.arc(x+26, y+32, 25, 25, 224, 316, "412914", 1)
    c.arc(x+26, y+32, 25, 25, 294, 316, "cf3112", 2.2)
    c.dial(x+26, y+32, 25, 17, 3, "462e19", a=224, total=96, width=.7)
    c.dial(x+26, y+32, 25, 4, 5, "462e19", a=224, total=96)
    c.line([point(x+26, y+31, r, angle) for r in (8, 26)], "29221a", 1.1)
    c.box(x+3, y+3, 46, 4, alpha("ffffff", 52))
    c.box(x+18, y+21, 16, 3, "372519", 1)


def wallpaper(c, t, player):
    # Keep the text areas clear. Colour lives at the edges, in the
    # transport strip and behind the translucent information panels.
    if t.id == "stride":
        c.box(0, 0, 256, 192, t.bg)
        c.box(0, 0, 4, 192, "f44228")
        c.box(252, 0, 4, 192, "00bca5")
        if player:
            c.box(0, 74, 256, 64, "0c2b40")
            for k in range(-4, 32):
                x = k * 11
                c.poly([(x, 74), (x+4, 74), (x-29, 138), (x-33, 138)], "12334a")
            c.poly([(0, 74),(24, 74),(0, 114)], "ffc523")
            c.poly([(230, 138),(256, 98),(256, 138)], "ffad1e")
            c.box(8, 150, 49, 2, "da361e")
            c.box(199, 150, 49, 2, "069584")
    elif t.id == "ion":
        c.box(0, 0, 256, 192, ["04090d", "0b1825", "000508"])
        c.box(0, 18, 1, 172, "16658d")
        c.box(255, 18, 1, 172, "16658d")
        if player:
            for y in range(74, 138, 6):
                c.box(0, y, 256, .5, "163344")
            for x in range(2, 256, 6):
                c.box(x, 74, .5, 64, "163344")
            for k, col in enumerate(("123554", "16496e", "126f90", "1c95b8", "5feaff")):
                c.line([(x, 106+(3+k)*2*math.sin(x/14 + k*.18)) for x in range(257)], col, 1)
            c.box(8, 73, 240, 1, "1e455f")
            c.box(8, 137, 240, 1, "246689")
    elif t.id == "prism":
        c.box(0, 0, 256, 192, "ffffff")
        facets(c, 256, 192, 151 if not player else 197)
        if player:
            c.box(0, 22, 256, 52, alpha("ffffff", 175))
            c.box(0, 138, 256, 54, alpha("ffffff", 170))
            for x,y,r in [(89,92,16),(162,112,22),(240,77,10),(9,115,12)]:
                c.circle(x, y, r, alpha("ffffff", 51))
    elif t.id == "pop":
        c.box(0, 0, 256, 192, ["d2f8eb","faf5e5","dbfcf1"])
        if player:
            c.box(0, 74, 256, 64, "07ac9f")
            for x, y, r, col in ((3, 100, 15, "f8bd20"), (78, 122, 12, "24dcc2"),
                                 (173, 89, 10, "4bdcc9"), (252, 120, 17, "ffce35"),
                                 (93, 83, 6, "ff788f"), (168, 129, 5, "ff7d6e")):
                c.circle(x, y, r, col)
            for x, y in ((89,106), (161,83), (73,84), (175,118), (242,91)):
                c.circle(x, y, 2, "e5fff1")
            for x in (13, 230):
                c.box(x, 143, 13, 5, "ff4164", 2)
                c.box(x+16 if x<100 else x-16, 143, 13, 5, "04b4a2", 2)
    elif t.id == "studio":
        c.box(0, 0, 256, 192, ["343435","1e1d1c","131415"])
        for y in range(16, 192, 3):
            c.box(0, y, 256, .5, "393738")
        if player:
            wood(c, 74, 64)
            for y, tone in ((73, "080809"),(74,"b16b31"),(136,"190d08"),(137,"77716b")):
                c.box(0, y, 256, 1, tone)
            meter(c, 18, 78, 4.24)
            meter(c, 186, 78, 5.05)
            for x in (7, 249):
                for y in (82, 130):
                    screw(c,x,y)
            for start in (9, 183):
                for i in range(14):
                    c.box(start+5*i, 144, 3, 3, "ffb029" if i < 6 else "514139", .5)


def panel(c, t, x, y, w, h, art):
    if t.id == "stride":
        c.box(x, y, w, h, t.panel)
        if not art:
            c.box(x, y, 2, h, "0da892")
            c.box(x+2, y+h-1, w-2, 1, "c8d5d2")
    elif t.id == "ion":
        c.box(x, y, w, h, t.line, 2)
        c.box(x+1, y+1, w-2, h-2, ["0d1b28","08121c"], 1)
        for xx, yy in ((x, y), (x+w-12, y+h-1)):
            c.box(xx, yy, 12, 1, "42c6ff")
    elif t.id == "prism":
        c.box(x, y+1, w, h, alpha("67609a", 55), 4)
        c.box(x, y, w, h, alpha("ffffff", 206), 4)
        c.box(x+2, y, w-4, 1, "ffffff")
    elif t.id == "pop":
        r = 4 if art else 8
        c.box(x, y+.8, w, h, "8fccba", r)
        c.box(x, y, w, h-.7, t.panel, r)
    else:
        c.box(x, y+.9, w, h, "756350", 4)
        c.box(x, y, w, h, "0b0b0c", 4)
        c.box(x+2, y+2, w-4, h-4, ["161819","262528","1d1d1f"], 3)
        c.box(x+5, y+2, w-10, 1, "44372a")


def trim(c, t):
    if t.id == "stride":
        for i, col in enumerate(("17394b", "ffc428", "dc3522", "00a188")):
            c.box(117+i*9, 108, 7, 7, col)
        c.box(157,111,87,1,t.line)
    elif t.id == "ion":
        for i in range(33):
            c.box(117+i*4, 109, 1, 5 if i % 4 == 0 else 2, t.edge)
    elif t.id == "studio":
        for i in range(23):
            c.box(118+i*5.5,108,4,5,"56361e" if i < 18 else "5a2414", .6)
    elif t.id == "pop":
        for i, col in enumerate(("ffa32e", "fc3159", "0db39d")):
            c.circle(224+9*i,110,3.5,col)
    else:
        for i, col in enumerate(("8fd9fa","abaefa","ffabd2")):
            c.poly([(209+i*12,115),(222+i*12,102),(228+i*12,115)], col)


def groove(c, t, x, y, w, h):
    if t.id == "stride":
        c.box(x, y, w, h, t.line)
    elif t.id == "studio":
        c.box(x, y, w, h, "686461", 2)
        c.box(x+.5, y, w-1, h-1, "070708", 2)
        for j in range(4, w-2, 6):
            c.box(x+j, y+1, 1, h-3, "593515")
    elif t.id == "ion":
        c.box(x, y, w, h, "030910")
        c.box(x, y+h/2-1, w, 2, "2d485c")
    else:
        c.box(x, y, w, h, t.line, 3)
        c.box(x+1, y+1, w-2, h-2, "ffffff", 2)


def progress(c, t, w, h):
    if t.id == "studio":
        for x in range(0, w, 6):
            c.box(x+1, 1, 5, h-2, ["ffda63","ff8a19"], .7)
    elif t.id == "ion":
        c.box(0, h/2-2, w, 4, ["006bba","58ffff","03aafa"])
    elif t.id == "stride":
        c.box(0, 0, w, h, "e3381c")
    else:
        c.box(0, 0, w, h, "785dd9" if t.id == "prism" else "f73963", 3)


def handle(c, t):
    if t.id == "stride":
        c.box(3, 1, 7, 16, "153246")
    elif t.id == "ion":
        c.circle(6.5,9,6.5,"00729e")
        c.circle(6.5,9,4.5,"7dffff")
    elif t.id == "studio":
        c.box(1,1,11,16,"191817",1)
        c.box(2,2,9,14,["e2ddd1","8a8a83","373639","94908c"],1)
        c.box(6,3,1,12,"241a12")
    else:
        c.circle(6.5,9,6.5,t.accent)
        c.circle(6.5,9,4.75,"ffffff")

def key(t, w, h, on):
    c = t.sheet(w, h)
    col = t.active if on else t.key
    if t.id == "stride":
        c.box(0,0,w,h,col)
        c.box(0,h-2,w,2,"911e0e" if on else "96b0b2")
    elif t.id == "ion":
        c.box(0,0,w,h,t.accent if on else "295273",2)
        c.box(1,1,w-2,h-2,col,1)
        c.box(2,h-2,w-4,1,"ffffff" if on else "31b8ea")
    elif t.id == "studio":
        c.box(0,0,w,h,"090809",3)
        c.box(1,1,w-2,h-2,["ffcf79","f39224","ffc35b"] if on else
              ["717171","444648","353536","242326"],2)
        c.box(3,1,w-6,.7,"fff8c6" if on else "a6a39d")
        if h > 24:
            c.box(w/2-8,h-6,16,2,"422314" if on else "ffb23c",1)
    elif t.id == "pop":
        r = min(h*.45, 9)
        c.box(.5,.5,w-1,h-.5,"04423f" if on else "459c8d",r)
        c.box(.5,0,w-1,h-2,col,r)
    else:
        c.box(.5,0,w-1,h-.5,t.edge if on else "b7bce5", min(h/2,10))
        c.box(1.5,.5,w-3,h-2,col,min(h/2-1,9))
    return c


def tab(c, t, x, on):
    if t.id == "studio":
        c.box(x,0,63,22,["ffd792","ffac39"] if on else ["575453","303031","212122"])
        c.box(x+2,0,59,1,"fff1c2" if on else "77736d")
    elif t.id == "pop":
        c.box(x,0,64,22,"c2efdf")
        if on:
            c.box(x+1,1,61,20,t.active,9)
    else:
        c.box(x,0,63 if t.id == "stride" else 64,22,t.active if on else t.key)
        if t.id == "ion":
            c.box(x,20,64,2,"b2fcff" if on else "1f4962")
        elif t.id == "prism":
            c.box(x,20,64,2, "e646a2" if on else "b5b6e3")


def skip(c, t, x, direction, down):
    y = 106 + int(down)
    if t.id == "stride":
        c.box(x-29, y-26, 58, 51, "066464" if down else "038479")
        c.box(x-29, y+23, 58, 2, "28cfb8")
        col = "ffffff"
    elif t.id == "ion":
        c.circle(x,y,23,"0c608b" if down else "07131c")
        c.arc(x,y,22,22,0,360,"56dfff",1.5)
        col = "d3fbff"
    elif t.id == "prism":
        c.circle(x,y,24,alpha("ffffff",247 if down else 184))
        c.arc(x,y,23.5,23.5,0,360,"ffffff",1)
        col = "5244bc"
    elif t.id == "pop":
        c.box(x-24, y-20, 48, 43, "034a59", 15)
        c.box(x-24, y-22, 48, 42, "ffd645" if down else "fff6de", 15)
        col = "14324c"
    else:
        y += 14
        c.box(x-26,y-12,52,24,"160e0c",4)
        c.box(x-25,y-11,50,21,["64594c","d2cab8"] if down else
              ["fff7da","b9b6a9","777572","d6cfc2"],3)
        col = "231f1e"
    h = 6 if t.id == "studio" else 9
    for a in (-9, 0):
        c.poly([(x+a*direction,y-h), (x+(a+10)*direction, y), (x+a*direction,y+h)], col)
    c.box(x+11*direction-1.5,y-h,3,2*h,col,.5)


def play(c, t, down):
    y = 106 + int(down)
    if t.id == "stride":
        c.box(99,y-29,58,58,"b42a14" if down else "f33b20")
        c.box(99,y+26,58,3,"ffab2e")
        c.box(99,y-29,5,5,"ffcd37")
    elif t.id == "ion":
        for r,col in ((30,"0a446a"),(29,"60edff"),(28,"06284a"),(25,"0b78aa"),(24,"020c16")):
            c.circle(128,y,r,col)
        c.dial(128,y,28,44,3,"4dd8ff",width=.85)
        c.circle(128,y,22,["0687ac","031d37"] if down else ["0a354e","011625"])
    elif t.id == "prism":
        c.circle(128,y,30,alpha("ffffff",203))
        c.circle(128,y,27,["51459e","7972e4"] if down else ["ac59c7","645ce0","5d4cd1"])
        c.arc(128,y,28.8,28.8,167,303,"ffffff",1.5)
    elif t.id == "pop":
        c.box(99,80+int(down),58,57,"213054",19)
        c.box(99,y-29,58,56,"d51b4d" if down else "f32a55",19)
        c.box(108,y-23,15,3,"ff91a2",1.5)
    else:
        for r,col in ((30,"27140b"), (29,["f3e1bb","464340","aba190"]),
                      (27,"121211"), (25,"383532"), (22,"0e0c0a")):
            c.circle(128,y,r,col)
        c.dial(128,y,25,36,2.5,"ffbf67",width=1)
        c.circle(128,y,20,["ed821b","ffe7b1"] if down else ["ffe8af","ffbc57","ee8323"])
        c.arc(128,y,18.5,18.5,204,334,"fff2a3",1.3)
