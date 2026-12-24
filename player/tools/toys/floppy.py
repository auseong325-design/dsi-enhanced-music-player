# A 3.5-inch floppy disk. ECMA-125 (ISO 9529), drawings 1 to 5, millimetres: case 90.0 x 94.0 x 3.3, three corners of
# radius 2, the fourth cut by 5 at 45 degrees; reference axes 40 left of the middle and 17.5 below the shutter edge; hub
# 31.0 below that axis, seen through a hole of 26.5, its middle 25.0 with a square of 4 and a slot of 8 x 4.5 at 10.0;
# head windows 9.0 wide from 12.3 above to 11.5 below the axis; shutter path 61, its window 12.0 wide; write-inhibit
# hole 3.5 x 4.0 on the left axis and the hole of the dense kind on the right one, 67.75 below; label 73 wide from 20.0
# below the axis round the lower edge; the disk itself 85.8 across, turning 300 times a minute. The width of the shutter
# (47.5) is scaled from the drawing. The drive: 101.6 x 25.4 at its front, the common size of that time.
# Front = side 1, the label. The program writes the two or three lines on it (INK).
from mold import *
from sound import *

W, H, D = 9.0, 9.4, .33
AX, AY, HUB = 4.0, 2.95, -.15                       # the holes' axes and the middle of the hub
SHUT_W, SHUT_X, SHUT_Y, SHUT_MAX = 4.75, 2.42, 1.45, 1.30       # right edge when closed, lower edge, how far it slides
LAB_W, LAB_Y, LAB_B = 7.1, .86, -3.15               # the paper: width, upper edge in front, upper edge behind
KX, KY, KB = 14.7, 12.8, 12.2                       # dots to the centimetre: across in front, down, across behind
LX, LY = 14.9, 14.6                                 # of the label, which is a picture of its own: as the display shows it at rest
LIFT = .045                                         # what lies on another face: the depth of the circuit is this coarse on large faces
BLUE, PAPER, RED = (46, 78, 156), (246, 241, 226), (210, 78, 62)
def dim(c, k): return tuple(max(0, min(255, int(v * k))) for v in c)

def sheet():
    im = Image.new('RGBA', (256, 128), (*BLUE, 255)); d = ImageDraw.Draw(im); rnd = random.Random(35)
    X = lambda x: (x + W / 2) * KX + 1; Y = lambda y: (H / 2 - y) * KY + .5; Z = lambda x: 143 + (W / 2 - x) * KB
    deep, lit, dark = (*dim(BLUE, .72), 255), (*dim(BLUE, 1.28), 255), (18, 24, 44, 255)
    for F, side in ((X, 1), (Z, -1)):
        def box(x0, y0, x1, y1, **k): a, b = sorted((F(x0), F(x1))); d.rectangle((round(a), round(Y(y1)), round(b), round(Y(y0))), **k)
        box(-3.65, 1.30, 2.45, H / 2, fill=(*dim(BLUE, .84), 255)); box(-3.65, 1.24, 2.45, 1.30, fill=lit)      # the shutter's bed
        box(-3.72, 1.30, -3.65, H / 2, fill=deep); box(2.45, 1.30, 2.52, H / 2, fill=deep)
        for i in range(26):                                                                                    # rubbed by the shutter
            y = 1.45 + rnd.random() * 3.0; x = -3.5 + rnd.random() * 1.6; a, b = sorted((F(x), F(x + .5 + rnd.random() * 1.6))); d.line((a, Y(y), b, Y(y)), fill=(*dim(BLUE, .90 + rnd.random() * .08), 255))
        box(-.50, 1.72, .50, 4.24, fill=deep)
        # two kinds of holes: through, and only dents
        for s in (-1, 1): box(s * AX - .24, AY - 6.775 - .22, s * AX + .24, AY - 6.775 + .22, fill=deep)
        if side < 0:
            box(-AX - .27, -4.56, -AX + .27, -3.56, fill=dark); box(-AX - .27, -4.62, -AX + .27, -4.56, fill=lit)           # the groove of the little slider
            for x, w in ((-AX, .18), (AX, .22)): a, b = sorted((F(x - w), F(x + w))); d.ellipse((a, Y(AY + .18), b, Y(AY - .18)), fill=dark, outline=deep)
            for s in (-1, 1): box(min(s * 4.5, s * 4.22), AY + .55, max(s * 4.5, s * 4.22), AY + .95, fill=deep)
            cx, cy, r = F(0), Y(HUB), 1.46; d.ellipse((cx - r * KB, cy - r * KY, cx + r * KB, cy + r * KY), fill=deep); r = 1.40; d.ellipse((cx - r * KB, cy - r * KY + 1, cx + r * KB, cy + r * KY), fill=lit)
            box(-LAB_W / 2, -H / 2, LAB_W / 2, LAB_B, fill=(240, 235, 218, 255)); box(-LAB_W / 2, LAB_B - .10, LAB_W / 2, LAB_B, fill=(222, 214, 192, 255))
            box(-3.2, -3.62, 3.2, -3.55, fill=(*RED, 255))
        else:
            d.polygon([(F(-4.24), Y(4.35)), (F(-3.84), Y(4.35)), (F(-4.04), Y(4.35) + 6)], fill=lit)           # this way in
            for o, c in ((1, deep), (0, lit)): txt(d, F(2.90), round(Y(3.02)) + o, 'HD', c, 12, True)
            # the label: a recess and the paper; what is printed and written on it are pictures of their own
            x0, y0 = round(F(-LAB_W / 2)), round(Y(LAB_Y)); x1 = round(F(LAB_W / 2)); d.rectangle((x0 - 2, y0 - 2, x1 + 2, 128), fill=deep); d.rectangle((x0 - 1, y0 - 1, x1 + 1, 128), fill=(*dim(BLUE, .88), 255))
            d.rounded_rectangle((x0, y0, x1, 140), 3, fill=PAPER)
        for i in range(34):                                                                                    # years in a drawer
            x, y, a, l = rnd.uniform(-4.4, 4.4), rnd.uniform(-4.6, 4.6), rnd.uniform(-.5, .5), rnd.uniform(.15, .9)
            if (abs(x) < 4.6 and y < 1.1 and side > 0) or (abs(x) < 3.8 and y > 1.2) or (abs(x) < 3.7 and y < LAB_B + .1): continue
            u, v = F(x), Y(y); d.line((u, v, u + l * KX * math.cos(a), v + l * KY * math.sin(a)), fill=(*dim(BLUE, rnd.choice((.93, 1.07, 1.10))), 255))
        def cut(x0, y0, x1, y1): a, b = sorted((F(x0), F(x1))); d.rectangle((round(a), round(Y(y1)), round(b) - 1, round(Y(y0)) - 1), fill=(0, 0, 0, 0))
        cut(-.45, 1.80, .45, 4.18)
        for s in (-1, 1): cut(s * AX - .20, AY - 6.775 - .175, s * AX + .20, AY - 6.775 + .175)
        if side < 0: cx, cy, r = F(0), Y(HUB), 1.325; d.ellipse((cx - r * KB, cy - r * KY, cx + r * KB, cy + r * KY), fill=(0, 0, 0, 0))
    return im, X, Y, Z

def steel_sheet():                                  # 70 x 42 dots of the shutter's front, beside them bare metal for its back
    im = Image.new('RGB', (128, 64), (196, 199, 204)); d = ImageDraw.Draw(im); rnd = random.Random(7)
    for i in range(200): x, y, l, v = rnd.randrange(128), rnd.randrange(64), rnd.randrange(8, 40), rnd.choice((-7, -5, -3, 3, 5, 7)); d.line((x, y, x + l, y), fill=(196 + v, 199 + v, 204 + v))
    for i in range(9): x, y, l = rnd.randrange(60), rnd.randrange(8, 40), rnd.randrange(6, 26); d.line((x, y, x + l, y + rnd.choice((0, 0, 1))), fill=(172, 175, 182))
    for x0, x1 in ((0, 72), (74, 127)): d.line((x0, 41, x1, 41), fill=(160, 163, 170)); d.line((x0, 40, x1, 40), fill=(214, 217, 222))
    d.line((0, 0, 0, 41), fill=(216, 219, 224)); d.line((69, 0, 69, 41), fill=(164, 167, 174))
    txt(d, 3, 25, 'MF2HD', (92, 98, 112)); d.line((3, 22, 32, 22), fill=(120, 126, 140))
    # below: the printed band of the label
    d.rectangle((0, 45, 127, 63), fill=PAPER); d.rectangle((0, 45, 105, 59), fill=RED); txt(d, 5, 46, 'HIGH DENSITY', (250, 240, 226))
    for y in (50, 54): d.line((96, y, 100, y), fill=(250, 240, 226))
    return im
def hub_face():
    im = Image.new('RGBA', (64, 64), (24, 24, 30, 255)); d = ImageDraw.Draw(im); k = 14.5; c = 32; e = lambda r, f: d.ellipse((c - r * k, c - r * k, c + r * k, c + r * k), fill=f)
    e(1.60, (30, 28, 32, 255)); e(1.25, (128, 132, 140, 255)); e(1.20, (186, 190, 196, 255)); e(.92, (174, 178, 186, 255)); e(.88, (190, 194, 200, 255))
    for i in range(30): a = i * 2.39996; r = .3 + .85 * (i / 30) ** .5; d.arc((c - r * k, c - r * k, c + r * k, c + r * k), math.degrees(a) % 360, math.degrees(a) % 360 + 24, fill=(178, 182, 190, 255))
    d.rectangle((c - 3, c - 3, c + 2, c + 2), fill=(26, 34, 62, 255)); d.line((c - 3, c + 3, c + 3, c + 3), fill=(220, 224, 228, 255)); d.line((c + 3, c - 3, c + 3, c + 3), fill=(220, 224, 228, 255))
    s = Image.new('L', (64, 64), 0); ImageDraw.Draw(s).rounded_rectangle((c - 6, c + .70 * k - 1, c + 5, c + .70 * k + 5), 1, fill=255); s = s.rotate(-15, center=(c, c)); im.paste((26, 34, 62, 255), (0, 0), s.point(lambda v: 255 if v > 127 else 0))
    return im
def media():                                        # the brown sheet with its liner's fine circles and one fingerprint
    im = Image.new('RGB', (64, 64), (54, 42, 38)); d = ImageDraw.Draw(im); rnd = random.Random(3)
    for r in range(6, 32): v = rnd.choice((-5, -3, 0, 0, 3, 5)); d.ellipse((32 - r, 32 - r, 31 + r, 31 + r), outline=(54 + v, 42 + v, 38 + v))
    for a in (20, 95, 170, 260, 318): t = math.radians(a); d.line((32 + 14 * math.cos(t), 32 + 14 * math.sin(t), 32 + 31 * math.cos(t + .06), 32 + 31 * math.sin(t + .06)), fill=(76, 61, 54))
    for r in (2, 4): d.arc((48 - r, 40 - r, 48 + r, 40 + r), 0, 300, fill=(86, 72, 66))
    return im

def drive():
    # Lying on the desk with its front towards us: a zinc-plated cover, a beige front that has yellowed. y = 0 is the front.
    BW, BH, LONG = 10.16, 2.54, 10.0; beige = (218, 206, 172); s = Mesh()
    top = Image.new('RGB', (64, 64), (168, 172, 174)); d = ImageDraw.Draw(top); rnd = random.Random(11)
    for i in range(80): x, y, r, v = rnd.randrange(64), rnd.randrange(64), rnd.randrange(3, 7), rnd.choice((-6, -4, 4, 6)); d.polygon([(x, y - r), (x + r, y), (x + 1, y + r), (x - r, y + 2)], fill=(168 + v, 172 + v, 174 + v))
    for x in (5, 58): d.ellipse((x - 2, 52, x + 2, 56), fill=(120, 124, 126)); d.line((x - 1, 54, x + 1, 54), fill=(70, 72, 76))
    d.rectangle((18, 22, 45, 40), fill=(238, 234, 220)); [d.line((21, 26 + i * 4, 21 + n, 26 + i * 4), fill=(110, 112, 120)) for i, n in enumerate((18, 12, 20))]
    d.line((0, 62, 63, 62), fill=(96, 98, 102)); tt = Tex(top)
    fr = Image.new('RGB', (128, 32), beige); d = ImageDraw.Draw(fr); X = lambda x: (x + BW / 2) / BW * 127
    d.line((0, 0, 127, 0), fill=dim(beige, 1.1)); d.line((0, 31, 127, 31), fill=dim(beige, .72)); d.rectangle((X(-4.65), 10, X(4.65), 14), fill=(26, 24, 24)); d.line((X(-4.65), 15, X(4.65), 15), fill=dim(beige, 1.12))
    d.rectangle((X(-1.4), 7, X(1.4), 17), fill=dim(beige, .9)); d.rectangle((X(-1.2), 10, X(1.2), 14), fill=(26, 24, 24)); d.rectangle((X(3.0), 20, X(4.4), 27), fill=dim(beige, .62)); d.rectangle((X(-4.4), 21, X(-3.7), 25), fill=dim(beige, .6))
    for i in range(12): x, y = rnd.randrange(128), rnd.randrange(18, 31); d.point((x, y), fill=dim(beige, .9))
    # From below: the frame, the brown board with its parts, and the flat motor that turns the disk by its hub.
    K = 6.3; un = Image.new('RGB', (64, 64), (134, 138, 142)); d = ImageDraw.Draw(un); U = lambda x: 32 - x * K; V = lambda y: 63.5 - y * K
    for i in range(50): x, y, v = rnd.randrange(64), rnd.randrange(64), rnd.choice((-5, -3, 3, 5)); d.line((x, y, x + rnd.randrange(3, 9), y), fill=(134 + v, 138 + v, 142 + v))
    d.rectangle((5, V(9.5), 58, V(1.3)), fill=(74, 58, 34), outline=(52, 42, 28)); d.rectangle((8, V(9.2), 24, V(7.7)), fill=(96, 100, 104), outline=(60, 62, 66))
    for i in range(22): x, y = rnd.randrange(7, 56), rnd.randrange(6, 54); d.line((x, y, x + rnd.randrange(3, 10), y), fill=(104, 84, 46)); d.point((x, y), fill=(206, 190, 128))
    for x, y, w_, h_ in ((40, 8, 12, 7), (46, 45, 8, 5), (10, 46, 6, 6)): d.rectangle((x, y, x + w_, y + h_), fill=(26, 26, 30)); d.line((x, y - 1, x + w_, y - 1), fill=(196, 198, 202)); d.line((x, y + h_ + 1, x + w_, y + h_ + 1), fill=(196, 198, 202))
    cx, cy = U(0), V(4.5); e = lambda r, f: d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=f); e(17.5, (44, 36, 24)); e(16.5, (170, 174, 180)); e(14.5, (188, 192, 198)); e(6, (166, 170, 176)); e(4.5, (196, 200, 206)); e(1.6, (70, 72, 78))
    for i in range(6): a = i * math.pi / 3; x, y = cx + 10.5 * math.cos(a), cy + 10.5 * math.sin(a); d.ellipse((x - 1.4, y - 1.4, x + 1.4, y + 1.4), fill=(96, 98, 104))
    for x, y in ((2, 8), (61, 8), (2, 52), (61, 52)): d.ellipse((x - 1.5, y - 1.5, x + 1.5, y + 1.5), fill=(70, 72, 76))
    # And from behind: the broad plug for the data, the small white one for the current.
    bk = Image.new('RGB', (64, 16), (126, 130, 134)); d = ImageDraw.Draw(bk); d.rectangle((0, 0, 63, 1), fill=(150, 154, 158)); d.rectangle((0, 10, 63, 11), fill=(74, 58, 34))
    d.rectangle((6, 5, 36, 10), fill=(22, 22, 26)); d.rectangle((44, 5, 54, 10), fill=(232, 228, 214)); [d.point((8 + 2 * i, y), fill=(214, 186, 96)) for i in range(14) for y in (7, 9)]; [d.point((46 + 2 * i, 8), fill=(150, 150, 154)) for i in range(4)]
    tu, tb = Tex(un), Tex(bk)
    tf = Tex(fr); plate = Mat((255, 255, 255), .6, .3, tex=tt, gloss=6); front = Mat((255, 255, 255), .66, tex=tf, gloss=5); side = Mat((120, 124, 128), .5, .4); w = BW / 2; z0, z1 = -BH / 2, BH / 2
    # Closed on all six sides: it is turned about in the hand, and the disk is inside.
    zt, lip = z1 - .08, .6; below, behind = Mat((255, 255, 255), .6, .2, tex=tu, gloss=4), Mat((255, 255, 255), .6, .2, tex=tb)
    s.add([(-w, lip, zt), (w, lip, zt), (w, LONG, zt), (-w, LONG, zt)], (0, 0, 1), [(0, 63), (63, 63), (63, 0), (0, 0)], plate)
    s.add([(-w, 0, z0), (w, 0, z0), (w, 0, z1), (-w, 0, z1)], (0, -1, .12), [(0, 31.5), (127.5, 31.5), (127.5, 0), (0, 0)], front)
    bz = Mat(beige, .62, .2, gloss=6); s.add([(-w, 0, z1), (w, 0, z1), (w, lip, z1), (-w, lip, z1)], (0, 0, 1), None, bz)
    s.flat([(-w, lip, zt), (-w, lip, z1), (w, lip, z1), (w, lip, zt)], bz); s.flat([(-w, 0, z0), (-w, lip, z0), (w, lip, z0), (w, 0, z0)], bz)
    for q in (-1, 1): s.flat([(q * w, 0, z0), (q * w, lip, z0), (q * w, lip, z1), (q * w, 0, z1)][::q], bz); s.flat([(q * w, lip, z0), (q * w, LONG, z0), (q * w, LONG, zt), (q * w, lip, zt)][::q], side)
    s.add([(-w, lip, z0), (-w, LONG, z0), (w, LONG, z0), (w, lip, z0)], (0, 0, -1), [(63.5, 59.5), (63.5, .5), (.5, .5), (.5, 59.5)], below)
    s.add([(-w, LONG, z0), (-w, LONG, zt), (w, LONG, zt), (w, LONG, z0)], (0, 1, 0), [(63.5, 15.5), (63.5, .5), (.5, .5), (.5, 15.5)], behind)
    return s, (tt, tf, tu, tb), X

def build():
    s = Set('floppy'); im, X, Y, Z = sheet(); t = Tex(im); tm, th, tg = Tex(steel_sheet()), Tex(hub_face()), Tex(media()); s.texture(t, tm, th, tg)
    body = Mat(BLUE, .5, .3, gloss=9); face = Mat((255, 255, 255), .62, tex=t, gloss=6); w, h, z = W / 2, H / 2, D / 2
    arc = lambda cx, cy, a0, r=.2: [(cx + r * math.cos(math.radians(a0 + a)), cy + r * math.sin(math.radians(a0 + a))) for a in (0, 45, 90)]
    out = arc(-w + .2, -h + .2, 180) + arc(w - .2, -h + .2, 270) + [(w, h - .5), (w - .5, h), (3.0, h), (2.8, h - .2), (1.7, h - .2), (1.7, h - .5), (1.55, h - .5), (1.1, h - .05), (-3.65, h - .05), (-3.65, h)] + arc(-w + .2, h - .2, 90)
    m = extrude(poly(out), D, body, .045, caps=False)
    pieces = (arc(-w + .2, -h + .2, 180) + arc(w - .2, -h + .2, 270) + [(w, h - .5), (-w, h - .5)], [(-w, h - .5), (1.55, h - .5), (1.1, h - .05), (-3.65, h - .05), (-3.65, h)] + arc(-w + .2, h - .2, 90)[:2],
              [(1.7, h - .5), (w, h - .5), (2.8, h - .2), (1.7, h - .2)], [(2.8, h - .2), (w, h - .5), (w - .5, h), (3.0, h)])
    for pc in pieces:
        cap(m, np.array(pc), z, 1, face, lambda x, y: (X(x), Y(y)), .10); cap(m, np.array(pc), -z, -1, face, lambda x, y: (Z(x), Y(y)), .10)
    s.part('SHELL', m)
    # Seen through a hole: how thick the plastic is.
    rim = Mat(dim(BLUE, .62), .55); v = Mesh()
    for x0, x1, y0, y1 in ((-.45, .45, 1.80, 4.18), (-AX - .2, -AX + .2, -4.0, -3.65), (AX - .2, AX + .2, -4.0, -3.65)):
        for a, b in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))): v.flat([(*a, -z + .01), (*a, z - .01), (*b, z - .01), (*b, -z + .01)], rim)
    s.part('RIM', v, True)
    # The shutter: one bent sheet, 0.2 mm, over both sides and the edge. x = 0 is its right edge.
    sh = Mat((255, 255, 255), .5, .6, tex=tm, gloss=14); plain = Mat((186, 190, 196), .5, .7, gloss=14); q = Mesh(); zz = z + LIFT; top = h + .014; hx = -(SHUT_X - 1.045); wl, wr, wy0, wy1 = hx - .6, hx + .6, 1.66, 4.30; bend = lambda x, y, f: norm(np.array(((x + SHUT_W / 2) * .03, (y - 3) * .05, f)))
    for f in (1, -1):
        uv = (lambda x, y: ((x + SHUT_W) * KX, (top - y) * KY)) if f > 0 else (lambda x, y: (76 + (0 - x) * 10.4, (top - y) * KY))
        for x0, x1, y0, y1 in ((-SHUT_W, wl, SHUT_Y, top), (wr, 0, SHUT_Y, top), (wl, wr, wy1, top), (wl, wr, SHUT_Y, wy0)):
            p = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)][::f]; q.add([(*a, f * zz) for a in p], [bend(*a, f) for a in p], [uv(*a) for a in p], sh)
        for a, b in (((wl, wy0), (wl, wy1)), ((wl, wy1), (wr, wy1)), ((wr, wy1), (wr, wy0)), ((wr, wy0), (wl, wy0))): q.flat([(*b, f * zz), (*a, f * zz), (*a, f * (z - .02)), (*b, f * (z - .02))][::f], plain)
        q.flat([(-SHUT_W, SHUT_Y, f * (zz - .03)), (0, SHUT_Y, f * (zz - .03)), (0, SHUT_Y, f * zz), (-SHUT_W, SHUT_Y, f * zz)][::f], plain)
    q.add([(-SHUT_W, top, zz), (0, top, zz), (0, top, -zz), (-SHUT_W, top, -zz)], (0, 1, .15), None, plain)
    s.part('SHUTTER', q)
    # The magnetic sheet with the steel hub, turning about their middle.
    disk = Mat((255, 255, 255), .55, .3, tex=tg, gloss=4); g = Mesh(); N = 20
    for f in (1, -1):
        for k in range(N):
            a, b = 2 * math.pi * k / N, 2 * math.pi * (k + 1) / N; p = [(r * math.cos(t_), r * math.sin(t_)) for r, t_ in ((1.2, a), (4.29, a), (4.29, b), (1.2, b))][::f]
            g.add([(*c, f * .012) for c in p], (0, 0, f), [(32 + c[0] * 7.3, 32 - c[1] * 7.3) for c in p], disk)
    s.part('DISK', g)
    hm = Mat((255, 255, 255), .55, .7, tex=th, gloss=13); s.part('HUB', disc(0, 1.60, 16, hm, (14.5, 32, 32)).at(T(0, 0, z - .035) @ R('y', 0)).at(R('y', 180)))
    tab = Mat((44, 44, 52), .55, .4, gloss=8); tb = cube(.44, .42, .22, tab).at(T(0, 0, -.045)) + quad(.44, .42, tab).at(T(0, 0, -.155) @ R('y', 180))
    for i in (-1, 0, 1): tb = tb + cube(.34, .045, .05, Mat((78, 78, 88), .6)).at(R('y', 180) @ T(0, i * .11, .175))
    s.part('TAB', tb)
    # The label: a printed band, below it 64 rows the program writes on, ruled lines and all.
    x0, x1, y1 = -LAB_W / 2, LAB_W / 2, LAB_Y; ym = y1 - 15 / LY; y0 = ym - 64 / LY; zl = z + LIFT; print(f'    label: {(x1 - x0) * LX:.0f} dots across, ends at {y0:.2f}')
    s.part('BAND', Mesh().add([(x0 + .06, ym, zl), (x1 - .06, ym, zl), (x1 - .06, ym + 14 / LY, zl), (x0 + .06, ym + 14 / LY, zl)], (0, 0, 1), [(0, 61), (106, 61), (106, 47), (0, 47)], Mat((255, 255, 255), .62, tex=tm)), True)
    px = Paint(128, 64); px.tag = 'LABEL'; px.clear = True; s.texture(px); ink = Mat((255, 255, 255), .62, tex=px)
    s.part('INK', Mesh().add([(x0 + .06, y0, zl), (x1 - .06, y0, zl), (x1 - .06, ym, zl), (x0 + .06, ym, zl)], (0, 0, 1), [(0, 64), (106, 64), (106, 0), (0, 0)], ink), True)
    dr, tx, DX = drive(); s.texture(*tx); s.part('DRIVE', dr)
    lamp = tagged(Mat((70, 90, 60), .7, emit=.2), 'LAMP'); s.part('LED', quad(.5, .22, lamp).at(T(-4.05, -.012, -.55) @ R('x', 90)), True)
    s.part('EJECT', cube(1.0, .5, .35, Mat((208, 194, 158), .62, .2)).at(R('x', 90) @ T(3.7, -.58, .12)), True)
    s.part('SHADOW', shadow(12.4, 12.6), True); s.part('DARK', shadow(14.5, 14.0), True)
    for k, v_ in (('W', W), ('H', H), ('D', D), ('HUB_Y', HUB), ('SHUT_X', SHUT_X), ('SHUT_W', SHUT_W), ('SHUT_Y', SHUT_Y), ('SHUT_MAX', SHUT_MAX), ('TAB_X', -AX), ('TAB_Y', AY - 6.775), ('LAB_Y', LAB_Y), ('LAB_W', LAB_W)): s.const(k, float(v_))
    return s

# ---- Sounds
def sheet_metal(k, d=1.0): return modes(70, (2350 * k, .45, 13 * d), (3480 * k, 1, 11 * d), (4910 * k, .8, 9 * d), (6630 * k, .55, 7 * d), (8420 * k, .3, 5 * d))     # a bent sheet of 47 x 32 x 0.2 mm, held in plastic
def spring_ring(k): return modes(120, (5230 * k, 1, 42), (7110 * k, .6, 30), (3890 * k, .4, 36))
def shell(k): return modes(60, (760 * k, .8, 13), (1310 * k, 1, 11), (2080 * k, .5, 8), (430 * k, .5, 15))
def trim(x, floor=.009):                             # what can still be heard of it
    e = env(x, RATE, 2); k = np.nonzero(e > e.max() * floor)[0][-1] + 60; y = x[:k].copy(); m = min(len(y) // 3, 260); y[-m:] *= np.linspace(1, 0, m) ** 2; return y
def sounds(b):
    add = b.group; b.group = lambda name, vol, *takes, loop=False: add(name, vol, *(takes if loop else map(trim, takes)), loop=loop)
    grit = lambda ms, a, z, seed=5: bp(noise(ms, seed), a, z)
    hit = [hp(cut(F + '398499.wav', a, a + .035, b=.015), 700) for a in (1.21, 1.28, 2.42, 3.50, 4.585)]
    ks = (1, 1.05, .96, 1.09, .92, 1.02)
    # Let go: the sheet runs home in some 20 ms, hits the plastic and rings for a moment.
    b.group('SHUT', 92, *[mix((grit(16, 2600, 9000, i) * np.linspace(.3, 1, int(.016 * RATE)), .22, 0), (pitch(hit[i % 5], 1.05), .75, .015), (sheet_metal(k), 1, .0152), (shell(k), .55, .0155), (spring_ring(k), .10, .017)) for i, k in enumerate(ks)])
    b.group('SHUT_SOFT', 46, *[lp(mix((pitch(hit[i], .9), .5, 0), (sheet_metal(k, .7), .7, .0003), (shell(k), .8, .0004)), 6500) for i, k in enumerate(ks[:4])])
    b.group('STOP', 66, *[mix((pitch(hit[i + 1], .85), .7, 0), (shell(k * .92), 1, .0003), (sheet_metal(k * .8, .6), .4, .0004)) for i, k in enumerate(ks[:4])])
    slide = grit(260, 1900, 7600, 9) * (1 + .35 * np.sin(2 * np.pi * 31 * np.arange(int(.26 * RATE)) / RATE)); b.group('SLIDE', 34, around(slide, 50), loop=True)
    b.group('TIN', 44, *[mix((sheet_metal(k * 1.12, .55), 1, 0), (hit[i % 5][:700], .35, 0), (spring_ring(k), .12, .001)) for i, k in enumerate(ks[:5])])
    # The thin sheet and its fleece: no knock, a dry flutter.
    flap = lambda i, ms: grit(ms, 380, 3400, 40 + i) * np.hanning(int(ms / 1000 * RATE)) ** .7 * (1 + .6 * np.sin(2 * np.pi * (46 + 7 * i) * np.arange(int(ms / 1000 * RATE)) / RATE))
    b.group('RUSTLE', 58, *[mix((flap(i, 52 + 7 * i), 1, 0), (shell(.8), .16, .012)) for i in range(5)])
    fleece = lp(grit(290, 700, 4200, 21), 3200) * (1 + .3 * np.sin(2 * np.pi * 12.5 * np.arange(int(.29 * RATE)) / RATE)); b.group('FLEECE', 30, around(fleece, 50), loop=True)
    click = [hp(cut(F + '252015.wav', a, a + .03, b=.014), 600) for a in (.281, .355, .511, .621)]
    b.group('TAB', 70, *[mix((pitch(c, k), 1, 0), (shell(1.5 * k), .5, .0004)) for c, k in zip(click, (1.0, 1.08, .94, 1.13))])
    b.group('DOWN', 84, *[lp(mix((cut(F + '272065.wav', a, a + .09, b=.04), 1, 0), (shell(.82), .7, .0006), (sheet_metal(.9, .5), .12, .003)), 7000) for a in (.258, .505, .597)], lp(mix((cut(F + '272065.wav', .505, .585, b=.04), 1, 0), (shell(.9), .8, .001)), 6200))
    b.group('PAPER', 34, *[grit(56 + 9 * i, 1500, 6200, 60 + i) * np.hanning(int((56 + 9 * i) / 1000 * RATE)) for i in range(4)])
    # The drive: its lever, the motor, one step of the head, and quick runs of 3 ms a step.
    latch = cut(F + '208700.wav', .322, .42, b=.03)
    b.group('IN', 96, *[mix((pitch(latch, k), .9, 0), (shell(.6 * k), 1, .004), (sheet_metal(.6 * k, .8), .3, .005), (pitch(hit[i], .7), .6, .045)) for i, k in enumerate((.85, .9, .8, .95))])
    b.group('EJECT', 98, *[mix((pitch(click[i], .8), .5, 0), (shell(.55 * k), 1, .018), (sheet_metal(.55 * k, 1.2), .55, .0185), (spring_ring(.7 * k), .25, .019), (pitch(hit[i], .75), .7, .052)) for i, k in enumerate((1, 1.05, .95, 1.09))])
    t = np.arange(int(.25 * RATE)) / RATE; hum = np.sin(2 * np.pi * 120 * t) * .5 + np.sin(2 * np.pi * 240 * t + 1) * .3 + np.sin(2 * np.pi * 1060 * t) * .06 + unit(bp(noise(250, 77), 250, 1700)) * .55 * (1 + .3 * np.sin(2 * np.pi * 10 * t)); b.group('MOTOR', 30, around(hum, 50), loop=True)
    knock = lambda k, i=0: mix((modes(28, (212 * k, 1, 9), (468 * k, .8, 7), (905 * k, .7, 5), (1840 * k, .4, 3.5), (3120 * k, .2, 2)), 1, 0), (grit(6, 900, 5200, 80 + i) * np.linspace(1, 0, int(.006 * RATE)), .3, 0))
    b.group('STEP', 78, *[knock(k, i) for i, k in enumerate((1, 1.04, .96, 1.08, .93))])
    b.group('SEEK', 84, *[mix(*[(knock(1 + .02 * ((j * 7) % 5 - 2), j), .8 + .2 * (j % 2), j * .003) for j in range(n)]) for n in (8, 14, 22, 32)])

LIMIT = dict(tex=96000)
FORM = dict(scale=.42, r=1.66, half=.30, heavy=.5, tall=.3)
def mini():
    im = Image.new('RGB', (64, 64), BLUE); d = ImageDraw.Draw(im)
    d.rectangle((10, 40 - 13, 53, 63), fill=(246, 241, 226)); d.rectangle((10, 27, 53, 32), fill=(210, 78, 62))
    for y in (41, 49, 57): d.line((13, y, 50, y), fill=(186, 196, 204))
    pen(d, 14, 27, '노래', (24, 44, 120), 19); d.line((14, 53, 34, 54), fill=(196, 50, 44)); d.line((37, 53, 45, 52), fill=(196, 50, 44))
    d.rectangle((6, 0, 48, 23), fill=dim(BLUE, .84)); d.rectangle((14, 0, 47, 22), fill=(198, 201, 206)); d.rectangle((35, 3, 43, 20), fill=dim(BLUE, .72)); d.line((14, 22, 47, 22), fill=(160, 163, 170)); d.line((14, 0, 14, 22), fill=(222, 225, 230))
    d.rectangle((1, 57, 4, 59), fill=(24, 30, 52)); d.rectangle((59, 57, 62, 59), fill=(24, 30, 52)); d.polygon([(2, 3), (5, 3), (3, 6)], fill=dim(BLUE, 1.3))
    t = Tex(im); m = Mat(BLUE, .5, .35); f = Mat((255, 255, 255), .62, tex=t); w, h = W / 2, H / 2
    return extrude(poly([(-w, -h), (w, -h), (w, h - .5), (w - .5, h), (-w, h)]), .45, m, .08, front=f, uvf=lambda x, y: ((x + w) / W * 63.5, (h - y) / H * 63.5)).at(T(0, 0, .225)), [t]
