# The water game for the hand: a flat tank of clear plastic in a coloured case, two soft buttons, pegs and thin rings. 1 unit = 1 cm.
# 7.6 x 9.8 x 2.2 cm, between what is sold (15.2 x 10.2 x 2.5 cm; 10.2 x 3.7 x 17.8 cm; the smallest 8.3 x 7.0 cm). How it works:
# US 4,032,141 (rings only a little heavier than water, a bellows, a tube, spiked goals) and US 4,142,715 (bellows under the floor;
# one port lets the water out and in again). The rings are 11 mm across and 1.8 mm thick: no table was found, estimated from pictures.
# The printed sea, the label and the writing are the project's own.
# Sounds: water from 386426 (giddster, CC0: a bottle shaken); bubbles after Minnaert (f = 3.26 / radius); the rest is made from numbers.
from mold import *
from sound import *

BLUE, YEL = (62, 136, 206), (250, 206, 66)
COLS = [(226, 62, 62), (250, 204, 62), (82, 182, 104), (238, 116, 166), (240, 140, 52), (246, 244, 236), (134, 104, 196), (226, 62, 62)]
W, H, D, DY, DZ = 7.6, 9.8, 2.2, -1.55, .28         # DY, DZ: where the middle of the tank's floor lies
BX, BY, BR = 2.35, -3.42, 1.04
SX, SY = 15.2, 13.8                                 # dots to the centimetre
POSE, LAID = (-15, -10, .9), (104, 129)             # how it rests (as in rings.c); the dot of the screen where its label begins
SEGS, SIDES = 12, 4
PEGS = [(-1.22, 1.75), (.02, 2.55), (1.24, 1.75)]     # as in phys_rings.c

def card():                                         # behind the water: a printed sea bottom, its colours a little beside each other
    im = Image.new('RGBA', (128, 128), (0, 0, 0, 0)); d = ImageDraw.Draw(im); rnd = random.Random(5)
    for y in range(88): k = y / 87; d.line((0, y, 95, y), fill=(int(160 - 104 * k), int(226 - 78 * k), int(238 - 46 * k)))
    for x, w in ((14, 10), (40, 7), (70, 12)):      # light from above
        for y in range(0, 62):
            for q in range(w):
                u = int(x + q - y * .32)
                if 0 <= u < 96 and (y + q) % 2 == 0 and y < 58 - q: r, g, b, _ = im.getpixel((u, y)); d.point((u, y), fill=(min(255, r + 22), min(255, g + 18), min(255, b + 12)))
    for x, y, w in ((0, 58, 34), (30, 66, 30), (62, 56, 40)): d.ellipse((x, y, x + w, y + 40), fill=(58, 142, 176))     # far rocks
    d.ellipse((-22, 74, 62, 108), fill=(232, 210, 150)); d.ellipse((38, 77, 122, 110), fill=(240, 220, 162))
    for _ in range(40): d.point((rnd.randrange(96), rnd.randrange(80, 88)), fill=(206, 178, 116))
    def weed(x, h, c, w=2.2):
        for y in range(h): u = x + 2.2 * math.sin(y * .28 + x); d.ellipse((u - w * (1 - y / h * .5), 85 - y - 1, u + w * (1 - y / h * .5), 85 - y + 1), fill=c)
    weed(7, 34, (46, 140, 108)); weed(12, 22, (74, 172, 112)); weed(88, 40, (46, 140, 108)); weed(82, 24, (74, 172, 112)); weed(50, 15, (60, 156, 116), 1.8)
    for x, y in ((66, 80), (68, 74), (71, 79), (63, 75)): d.line((67, 86, x, y), fill=(230, 104, 110), width=2)          # coral
    p = [(26 + (4.6 if i % 2 == 0 else 2) * math.sin(math.radians(36 * i + 8)), 81 - (4.2 if i % 2 == 0 else 1.8) * math.cos(math.radians(36 * i + 8))) for i in range(10)]; d.polygon(p, fill=(238, 128, 76))
    def fish(x, y, s, a, b):
        d.ellipse((x - 7, y - 4, x + 6, y + 4), fill=a); d.polygon([(x - 6 * s, y), (x - 11 * s, y - 4), (x - 11 * s, y + 4)], fill=a); d.rectangle((x - 1, y - 3, x, y + 3), fill=b); d.rectangle((x + 3 * s, y - 1, x + 3 * s + 1, y), fill=(28, 40, 60))
    fish(76, 26, 1, (250, 176, 66), (250, 236, 200)); fish(22, 44, -1, (236, 110, 120), (250, 226, 214)); fish(60, 50, 1, (250, 206, 96), (240, 132, 70))
    for x, y, r in ((85, 18, 2), (88, 11, 1), (12, 36, 2), (10, 29, 1), (70, 43, 1)): d.ellipse((x - r, y - r, x + r, y + r), outline=(226, 246, 250))
    for x in range(96): d.point((x, 0), fill=(196, 236, 240))
    d.rectangle((0, 88, 127, 127), fill=(0, 0, 0, 0)); d.rectangle((96, 0, 127, 88), fill=(0, 0, 0, 0))
    # the air: silver where it meets the water, clear in its middle
    for x in range(98, 126):
        k = (x - 111.5) / 14.5; h = 9 * math.sqrt(max(0, 1 - k * k)); y1 = int(2 + h)
        d.line((x, 2, x, y1), fill=(214, 240, 248)); d.point((x, y1), fill=(120, 170, 196)); d.point((x, max(2, y1 - 1)), fill=(250, 254, 255)); d.point((x, 2), fill=(250, 254, 255))
    d.line((103, 5, 110, 4), fill=WHITE); d.line((103, 6, 107, 6), fill=WHITE); d.point((119, 7), fill=WHITE)
    # three small bubbles that hang in a corner for good
    for x, y, r in ((103, 22, 4), (110, 19, 2.5), (108, 27, 1.5)):
        d.ellipse((x - r, y - r, x + r, y + r), outline=(222, 244, 250)); d.arc((x - r, y - r, x + r, y + r), 20, 160, fill=(112, 164, 190)); r > 2 and d.point((x - 1, y - 2 + (r < 3)), fill=WHITE)
    # a screw
    d.ellipse((98, 90, 109, 101), fill=(150, 156, 164)); d.ellipse((99, 91, 107, 99), fill=(198, 202, 208)); d.rectangle((100, 95, 107, 96), fill=(74, 80, 90)); d.rectangle((103, 92, 104, 99), fill=(74, 80, 90))
    return im
# The label. The display does not filter: strokes two dots thick, and at rest one dot of it is one of the screen (see build).
LW, LH = 38, 43
INK = {     # rectangles x0, y0, x1, y1, both ends included
    '고': (14, [(1, 0, 12, 1), (11, 2, 12, 7), (6, 8, 7, 13), (0, 14, 13, 15)]),
    '리': (14, [(0, 0, 8, 1), (7, 2, 8, 6), (0, 7, 8, 8), (0, 9, 1, 13), (0, 14, 8, 15), (12, 0, 13, 15)]),
    '걸': (14, [(0, 0, 7, 1), (6, 2, 7, 4), (12, 0, 13, 4), (10, 2, 11, 3), (2, 6, 13, 7), (12, 8, 13, 9), (2, 10, 13, 11), (2, 12, 3, 13), (2, 14, 13, 15)]),
    '기': (14, [(0, 0, 8, 1), (7, 2, 8, 6), (6, 7, 7, 9), (5, 10, 6, 11), (3, 12, 5, 13), (1, 14, 3, 15), (12, 0, 13, 15)]),
    'R': (7, [(0, 1, 1, 14), (2, 1, 5, 2), (5, 2, 6, 6), (2, 7, 5, 8), (4, 9, 5, 10), (5, 11, 6, 14)]),
    'I': (2, [(0, 1, 1, 14)]),
    'N': (8, [(0, 1, 1, 14), (6, 1, 7, 14), (2, 3, 2, 6), (3, 5, 3, 8), (4, 7, 4, 10), (5, 9, 5, 12)]),
    'G': (7, [(1, 1, 5, 2), (0, 2, 1, 13), (1, 13, 5, 14), (5, 3, 6, 4), (5, 8, 6, 13), (3, 8, 4, 9)]),
    'T': (6, [(0, 1, 5, 2), (2, 3, 3, 14)]),
    'O': (6, [(1, 1, 4, 2), (0, 2, 1, 13), (4, 2, 5, 13), (1, 13, 4, 14)]),
    'S': (6, [(1, 1, 4, 2), (0, 2, 1, 6), (4, 3, 5, 4), (1, 7, 4, 8), (4, 8, 5, 13), (0, 11, 1, 12), (1, 13, 4, 14)])}
def label(d, x, y, lines, gap):
    d.rounded_rectangle((x, y, x + LW - 1, y + LH - 1), 5, fill=(206, 62, 50)); d.rounded_rectangle((x + 2, y + 2, x + LW - 3, y + LH - 3), 3, fill=(250, 214, 84))
    d.polygon([(x + LW - 3, y + 21), (x + LW - 3, y + LH - 6), (x + LW - 6, y + LH - 3), (x + 15, y + LH - 3)], fill=(252, 224, 122))      # the sun came from there
    for n, s in enumerate(lines):
        u = x + (LW - sum(INK[c][0] for c in s) - gap * (len(s) - 1)) // 2; v = y + 4 + n * 19
        for c in s:
            for r in INK[c][1]: d.rectangle((u + r[0], v + r[1], u + r[2], v + r[3]), fill=(196, 44, 42))
            u += INK[c][0] + gap
def signs():
    im = Image.new('RGBA', (128, 64), (0, 0, 0, 0)); d = ImageDraw.Draw(im); label(d, 1, 1, ('고리', '걸기'), 2); label(d, 42, 1, ('RING', 'TOSS'), 2)
    # on the back
    c = (222, 236, 248); txt(d, 30, 48, '물 넣는 곳', c, 12, True, True); [txt(d, u, 48, k, c, 12, True) for u, k in ((69, 'W'), (83, 'A'), (93, 'T'), (103, 'E'), (111, 'R'))]; d.polygon([(84, 44), (90, 44), (87, 40)], fill=c)
    # over the buttons in white: a whale and its waves
    c = (232, 244, 250)
    for y, r in enumerate(('....#.#', '.....#...........#...#', '.....#...........##.##', '..#######.........###', '.###########......##', '###.###########..###', '###.################', '####################', '.##################')):
        for x, k in enumerate(r): k == '#' and d.point((85 + x, 1 + y), fill=c)
    for y, x0 in ((23, 86), (29, 90)):
        for x in range(x0, x0 + 18): v = y + round(1.2 * math.sin((x - x0) * 2 * math.pi / 9)); d.rectangle((x, v, x, v + 1), fill=c)
    return im
def used():                                         # the window after some years: fine scratches, a rim of lime where the water stood
    im = Image.new('RGBA', (64, 64), (255, 255, 255, 0)); d = ImageDraw.Draw(im); rnd = random.Random(11)
    for x, y, q, r in ((38, 44, 57, 33), (41, 47, 55, 39), (7, 51, 19, 57)): d.line((x, y, q, r), fill=(255, 255, 255, 120))
    for _ in range(12):
        x, y, a, l = rnd.uniform(4, 60), rnd.uniform(4, 60), rnd.uniform(-.9, .5), rnd.uniform(5, 17); d.line((x, y, x + l * math.cos(a), y + l * math.sin(a)), fill=(255, 255, 255, rnd.choice((44, 60, 84))))
    for x in range(64):
        y = 3 + .7 * math.sin(x * .21) + .5 * math.sin(x * .53); d.point((x, y), fill=(255, 255, 255, 104)); d.point((x, y + 1), fill=(255, 255, 255, 52))
    for x, y in ((9, 7), (12, 9), (47, 6), (50, 8), (52, 11)): d.point((x, y), fill=(255, 255, 255, 120))
    return im

def build():
    s = Set('rings'); tc, ts, tu = Tex(card()), Tex(signs()), Tex(used(), 'a5i3'); s.texture(tc, ts, tu); z = D / 2
    blue, flat_, side = Mat(BLUE, .52, .35, gloss=11), Mat(BLUE, .54, .3, gloss=5), Mat(BLUE, .5, .25); clear = Mat((180, 216, 222), .86, .2); yel = Mat(YEL, .58, .35, gloss=11); collar = Mat((232, 184, 52), .52, .3)
    pic = Mat((255, 255, 255), .86, tex=tc); ink, sign = (Mat((255, 255, 255), .62, .2, tex=t) for t in (tc, ts)); zin = DZ - .72
    # ---- the case: front with the opening, rounded edges, walls
    b = .24; p, n = rrect(W, H, 1.25, 4); ins = p - n * b; ow = rrect(6, 6, .45, 4)[0] + (0, DY + 3); m = Mesh(); q = len(p); up = np.array((0, 0, 1.))
    for i in range(q):
        j = (i + 1) % q
        if not np.allclose(p[i], p[j]):
            ni, nj = (np.array((*n[k], 0.)) for k in (i, j)); mi, mj = norm(ni * .8 + up * .6), norm(nj * .8 + up * .6)
            m.add([(*p[i], z - b), (*p[j], z - b), (*ins[j], z), (*ins[i], z)], [ni * .95 + up * .3, nj * .95 + up * .3, mj, mi], None, blue)
        lean_ = lambda v: norm(np.array((v[0] * .035, v[1] * .03, 1)))
        m.add([(*ow[i], z), (*ins[i], z), (*ins[j], z), (*ow[j], z)], [lean_(ow[i]), lean_(ins[i]), lean_(ins[j]), lean_(ow[j])], None, flat_)
    s.part('FRONT', m); m = Mesh()
    for i in range(q):
        j = (i + 1) % q
        if not np.allclose(p[i], p[j]): ni, nj = ((*n[k], 0.) for k in (i, j)); m.add([(*p[i], -z + b), (*p[j], -z + b), (*p[j], z - b), (*p[i], z - b)], [ni, nj, nj, ni], None, side)
    s.part('WALL', m)
    # ---- the tank: its walls, the picture behind it, the floor with two nozzles
    m = Mesh(); o2 = rrect(6, 6, .45, 2)[0] + (0, DY + 3)
    for i in range(len(o2)):
        j = (i + 1) % len(o2); m.flat([(*o2[j], z), (*o2[i], z), (*o2[i], zin), (*o2[j], zin)], clear)
    m = m + quad(6, 6, pic, (0, 0, 96, 88), zin + .005).at(T(0, DY + 3, 0))
    for x in (-2, 2): m = m + lathe([(.24, 0), (.18, .17), (.18, .17), (.09, .17)], 7, collar).at(T(x, DY, DZ) @ R('z', 8 if x < 0 else -8)) + disc(0, .1, 5, Mat((38, 74, 104), .6)).at(T(x, DY + .165, DZ) @ R('x', -90))
    peg = Mat((226, 212, 166), .72, .25)            # clear and white plastic turns yellow first
    for x, h in PEGS: m = m + lathe([(.32, 0), (.32, .10), (.32, .10), (.13, .17), (.11, h - .1), (.0, h)], 6, peg).at(T(x, DY, DZ - .02))
    s.part('TANK', m + quad(1, 1, pic, (98, 16, 114, 32), D / 2 - .1).at(T(2.46, DY + 5.42, 0)))
    # The label's corners are where whole dots of the screen lie at rest (rot_rest(*POSE[:2]), then POSE[2] about z): letters stay whole.
    R0 = R('x', POSE[0]) @ R('y', POSE[1]); R0 = R0 @ R('z', -math.degrees(math.atan2(R0[1, 0], R0[1, 1])) + POSE[2]); R0 = R0[:3, :3]
    def seen(x, y, k=.2309): return R0.T @ (0, -.12, 26.6), R0.T @ ((x - 128) / 96 * k, ((96 - y) / 96 + .12) * k, -1)
    def under(x, y): o, v = seen(x, y); return o + v * ((z + .012 - o[2]) / v[2])
    x0, y0 = LAID; at = [under(x + .5, y + .5) for x, y in ((x0, y0 + LH), (x0 + LW, y0 + LH), (x0 + LW, y0), (x0, y0))]
    for k, u in (('KO', 1), ('EN', 42)): s.part('LABEL_' + k, Mesh().add(at, (0, 0, 1), [(u + .5, LH + 1.5), (u + LW + .5, LH + 1.5), (u + LW + .5, 1.5), (u + .5, 1.5)], sign), True)
    s.part('PRINT', quad(24 / 16, 11 / 15.2, sign, (84, 0, 108, 11)).at(T(-2.4, -1.99, z + .012)) + quad(24 / 16, 11 / 15.2, sign, (85, 21, 109, 32)).at(T(2.42, -1.98, z + .012)), True)
    m = Mesh()
    for x in (-BX, BX): m = m + lathe([(BR, 0), (BR * .97, .15), (BR * .97, .15), (.86, .17)], 14, collar).at(T(x, BY, z - .01) @ R('x', 90))
    s.part('COLLARS', m)
    # pressed, it goes 3.6 mm into its collar
    s.part('BUTTON', lathe([(.85, .10), (.83, .42), (.70, .61), (.40, .73), (0, .77)], 12, yel).at(R('x', 90) @ R('y', 15)))
    # ---- behind
    m = Mesh(); cap(m, ins, -z, -1, blue, None, .1)
    for i in range(q):
        j = (i + 1) % q
        if not np.allclose(p[i], p[j]): ni, nj = (np.array((*n[k], 0.)) for k in (i, j)); m.add([(*ins[i], -z), (*ins[j], -z), (*p[j], -z + b), (*p[i], -z + b)], [norm(ni * .7 - up * .7), norm(nj * .7 - up * .7), ni, nj], None, side)
    back = R('y', 180) @ T(0, 0, z + .012)
    # What is printed, stuck or let in there, for rings.c to bring nearer
    f = quad(8 / SX, 6 / SY, sign, (83, 39, 91, 45)).at(back @ T(0, 1.75, 0))
    for x, y in ((-3.0, 4.1), (3.0, 4.1), (-3.0, -4.1), (3.0, -4.1)): f = f + quad(.6, .64, ink, (98, 90, 110, 102)).at(back @ T(x, y, 0) @ R('z', x * 21 + y * 8))
    for k, u in (('KO', 0), ('EN', 64)): s.part('FILL_' + k, f + quad(60 / SX, 15 / SY, sign, (u, 47, u + 60, 62)).at(back @ T(0, 2.45, 0)), True)
    m = m + lathe([(.62, 0), (.62, .10), (.62, .10), (.46, .13), (.46, .04), (0, .04)], 12, Mat((242, 236, 212), .6, .4)).at(back @ T(0, 3.55, 0) @ R('x', 90)) + cube(.6, .16, .12, Mat((242, 236, 212), .6, .4)).at(back @ T(0, 3.55, .09))
    s.part('BACK', m)
    # ---- the window: water has a colour of its own only on its edges
    s.part('PANE', quad(6, 6, Mat((196, 232, 246), .95, .6, alpha=4, order=1), None, z - .09, .28).at(T(0, DY + 3, 0)) + quad(6, 6, Mat((255, 255, 255), .95, tex=tu, order=2), (0, 0, 64, 64), z - .085).at(T(0, DY + 3, 0)))
    s.part('SHEEN', quad(5.9, 5.9, Mat((196, 232, 246), .95, .6, alpha=1, gloss=13, order=3), None, z - .08, .5).at(T(0, DY + 3, 0)))
    # what was left in when it was filled: a flat lens of air
    s.part('AIR', quad(32 / SX * .82, 14 / SY * .62, Mat((255, 255, 255), .95, tex=tc, alpha=23, order=4), (96, 0, 128, 14)).at(T(0, -.23, .1)), True)
    s.part('SHADOW', shadow(10.6, 12.6), True)
    # ---- a ring: SIDES strips once round, each point a normal and a place
    P = []
    for j in range(SIDES):
        for i in range(SEGS + 1):
            for k in (0, 1):
                a, t = 2 * math.pi * i / SEGS, 2 * math.pi * (j + 1 - k) / SIDES + .4; u = (math.cos(t) * math.cos(a), math.cos(t) * math.sin(a), math.sin(t)); v = (( .46 + .105 * math.cos(t)) * math.cos(a), (.46 + .105 * math.cos(t)) * math.sin(a), .105 * math.sin(t))
                w = sum((int(round(c * 511)) & 0x3FF) << (10 * e) for e, c in enumerate(u)); x, y, zz = (int(round(c * 2048)) for c in v); P.append((f'0x{w:08X}u', f'0x{(x & 0xFFFF) | (y & 0xFFFF) << 16:08X}u', zz & 0xFFFF))
    s.table('uint32_t', 'tube', [c for r in P for c in r])
    s.table('uint16_t', 'color', [c15(c) for c in COLS])
    for k, v in (('DY', DY), ('DZ', DZ), ('BX', BX), ('BY', BY), ('FACE', z), ('SEGS', SEGS), ('SIDES', SIDES)): s.const(k, v)
    return s

LIMIT = dict(polys=1100, verts=4300)                # the sum of all parts: front and back are never drawn together

def fade(x, a, b): n, m = int(a / 1000 * RATE), int(b / 1000 * RATE); x = x.copy(); x[:n] *= np.linspace(0, 1, n); x[-m:] *= np.linspace(1, 0, m) ** 1.5; return x
def drop(mm, ms=34, rise=.10, d=13):                # a bubble of that radius: it rings, a little higher as it comes up
    n = int(ms / 1000 * RATE); t = np.arange(n) / RATE; f = 3260 / mm * (1 + rise * t / (ms / 1000)); return fade(np.sin(2 * np.pi * np.cumsum(f) / RATE) * 10 ** (-t / (d / 1000)), .6, 6)
def glug(ms, seed, r0, r1, n):                      # many of them, as they come from a nozzle
    r = np.random.default_rng(seed); x = np.zeros(int(ms / 1000 * RATE))
    for i in range(n):
        q = drop(r.uniform(r0, r1), 30, r.uniform(.05, .3), r.uniform(7, 14)) * r.uniform(.25, 1); a = int(r.uniform(0, max(1, len(x) - len(q)))); x[a:a + len(q)] += q[:len(x) - a]
    return x
def squelch(ms, seed, f0, f1):                      # soft plastic pushes water through a narrow hole
    r = np.random.default_rng(seed); n = int(ms / 1000 * RATE); t = np.linspace(0, 1, n); f = f0 * (f1 / f0) ** t; e = np.minimum(1, t * 7) * (1 - t) ** 1.2
    body = np.sin(2 * np.pi * np.cumsum(f) / RATE + 1.3 * np.sin(2 * np.pi * np.cumsum(f * .37) / RATE)) * e; wet = bp(r.standard_normal(n), 420, 2300) * e * (.55 + .45 * np.sin(2 * np.pi * np.cumsum(38 + 40 * t) / RATE + seed)); return body, wet
def dull(k, *m): return lambda q: lp(mix((modes(24, *[(f * q, l, d) for f, l, d in m]), 1, 0), (bp(noise(5, int(q * 100)), 700, 3000) * np.linspace(1, 0, int(.005 * RATE)) ** 2, k, 0)), 4200)
def sounds(b):
    # in: the dome gives way (a low bump), then the water; out: it sucks itself full again
    def press(i, f0, f1, ms): body, wet = squelch(ms, i, f0, f1); return fade(lp(mix((body, .8, 0), (wet, .32, .004), (glug(ms * .8, i + 20, 1.6, 4.2, 7), .5, .012), (modes(40, (128, 1, 26), (212, .5, 16)), .7, 0)), 3600), 1.5, 25)
    b.group('PRESS', 96, *[press(i, a, z, ms) for i, a, z, ms in ((1, 330, 190, 88), (2, 300, 170, 82), (3, 360, 215, 90), (4, 315, 205, 78))])
    def suck(i, f0, f1, ms): body, wet = squelch(ms, i, f0, f1); return fade(lp(mix((body[::-1], .34, 0), (wet[::-1], .55, 0), (glug(ms * .9, i + 40, 1.1, 2.6, 9), .55, .006)), 4600), 9, 16)
    b.group('SUCK', 62, *[suck(i, a, z, ms) for i, a, z, ms in ((11, 640, 330, 80), (12, 580, 360, 74), (13, 700, 380, 77), (14, 610, 300, 82))])
    r = np.random.default_rng(3); n = int(.335 * RATE); rush = bp(r.standard_normal(n + 8000), 260, 1500)[4000:4000 + n] * (1 + .35 * np.sin(np.arange(n) * 2 * np.pi * 9 / n)); b.group('JET', 70, around(mix((rush, 1, 0), (glug(360, 71, 1.2, 4.5, 26), 1.4, 0))[:n], 60), loop=True)
    b.group('BUBBLE', 60, *[mix((drop(a), 1, 0), (drop(c, 24), .5, at)) for a, c, at in ((3.4, 2.1, .010), (2.7, 1.7, .012), (3.9, 2.6, .008), (2.2, 1.4, .009), (3.1, 1.9, .013), (4.4, 2.4, .011))])
    # a light ring of 0.6 g against the clear wall, a peg, another ring: water takes the ringing away within some milliseconds
    b.group('WALL', 58, *[dull(.5, (1240, 1, 7), (2060, .6, 5), (3150, .3, 3), (420, .5, 9))(k) for k in (1, 1.08, .93, 1.15, .97)])
    b.group('PEG', 62, *[dull(.4, (1720, 1, 6), (2840, .5, 4), (640, .6, 8))(k) for k in (1, 1.09, .94, 1.04)])
    b.group('RING', 46, *[dull(.6, (2310, 1, 5), (3480, .5, 3), (980, .4, 6))(k) for k in (1, 1.07, .92, 1.12)])
    b.group('ON', 76, *[mix((dull(.4, (1650, 1, 8), (930, .8, 10), (2700, .4, 4))(k), 1, 0), (dull(.4, (1980, 1, 6), (1100, .5, 8))(k), .55, g)) for k, g in ((1, .031), (1.06, .026), (.94, .036), (1.1, .029))])
    b.group('SLOSH', 88, *[hp(cut(F + '386426.wav', a, z, .015, .09), 200) for a, z in ((.20, .42), (3.58, 3.80), (5.92, 6.15), (6.98, 7.20))])

FORM = dict(scale=.34, r=1.34, half=.42, heavy=1.6, tall=.75)
def mini():                                         # flat on its back, lying on its side
    im = Image.new('RGB', (64, 32), (150, 220, 236)); d = ImageDraw.Draw(im)
    for y in range(32): k = y / 31; d.line((0, y, 31, y), fill=(int(150 - 80 * k), int(220 - 70 * k), int(236 - 40 * k)))
    d.ellipse((-6, 27, 38, 44), fill=(236, 214, 152)); d.line((4, 27, 4, 17), fill=(52, 146, 110), width=2); d.line((28, 27, 28, 14), fill=(52, 146, 110), width=2)
    for x, h in ((9, 11), (16, 16), (22, 11)): d.line((x, 28 - h, x, 28), fill=(250, 250, 246)); d.rectangle((x - 1, 27, x + 1, 28), fill=(250, 250, 246))
    for x, y, c in ((9, 25, COLS[0]), (9, 23, COLS[2]), (16, 25, COLS[1]), (6, 9, COLS[3]), (20, 6, COLS[4]), (26, 20, COLS[0])): d.ellipse((x - 3, y - 1, x + 3, y + 2), outline=c)
    d.ellipse((12, 0, 22, 2), fill=(236, 250, 255)); d.rectangle((33, 1, 50, 20), fill=BLUE); d.rounded_rectangle((34, 2, 49, 19), 2, fill=(250, 214, 84), outline=(206, 62, 50)); d.rectangle((37, 6, 46, 8), fill=(204, 52, 46)); d.rectangle((37, 12, 46, 14), fill=(204, 52, 46)); t = Tex(im)
    blue, pic, yel, col = Mat(BLUE, .54, .3), Mat((255, 255, 255), .72, .3, tex=t), Mat(YEL, .6, .4), Mat((232, 184, 52), .54)
    m = rbox(W, H, 1.7, 1.25, blue, .22, 2).at(T(0, 0, .85)); m = m + quad(6, 6, pic, (0, 0, 31.5, 31.5)).at(T(0, DY + 3, 1.715)) + quad(LW / 16.4, LH / 16.4, pic, (34, 2, 50, 20)).at(T(0, -3.06, 1.72))
    for x in (-BX, BX): m = m + (lathe([(1.02, 0), (1.0, .16)], 8, col) + lathe([(1.0, .16), (.74, .62), (0, .78)], 8, yel)).at(T(x, BY, 1.70) @ R('x', 90))
    return m.at(R('z', 90)), [t]            # its long side along x, as everything there
