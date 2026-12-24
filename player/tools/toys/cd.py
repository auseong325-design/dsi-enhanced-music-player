# A jewel case with a disc in it. The disc: ECMA-130 (IEC 60908), millimetres: 120 across, hole 15, 1.2 thick, clamped between
# 26 and 33, the programme from 50 to 116 across, tracks 1.6 micrometres apart, read at 1.2 to 1.4 m/s. The case as sold:
# 142 x 125 x 10.4, booklet 120 x 120, the card in the back 118 high with a spine of 6.5 at either side.
# Lying closed, front up: x to the right, the hinge at the left, y up, z = 0 the bottom of the tray. The colours in the disc are
# computed: a grating of 1.6 micrometres under the two lamps of the picture (SPECTRUM, and rainbow() in cd.c).
# The program draws the cover (COVER, and SMALL on the last page), the title on the disc (TITLE) and the spines (SPINE).
from mold import *
from sound import *

W, H = 14.2, 12.46
Z0, Z1 = -.52, .52                                  # its back and its front
CX = .65                                            # the hub: the hinge takes 13 mm of the tray at the left
PIVX, PIVZ = -6.75, -.05
BOOK_X, BOOK, BOOK_Z = .72, 12.0, .40               # middle and size of the booklet, its front
DISC_Z = .17                                        # the middle of the disc when it sits on the hub
R_IN, R_DATA, R_END, R_OUT = 2.25, 2.5, 5.2, 5.94   # mirror, first track, end of what is recorded, edge of the metal
TRAY = (48, 50, 57)
def dim(c, k): return tuple(max(0, min(255, int(v * k))) for v in c)
def polar(s, half): p = (np.arange(s) + .5) / s * 2 - 1; x, y = np.meshgrid(p * half, -p * half); return np.hypot(x, y), np.arctan2(y, x)
def picture(a, alpha): return Image.fromarray(np.dstack([np.clip(a, 0, 255), alpha * 255]).astype(np.uint8), 'RGBA')

def tray_face():
    im = Image.new('RGB', (128, 128), TRAY); d = ImageDraw.Draw(im); kx, ky = 127 / W, 127 / H; X = lambda x: (x + W / 2) * kx; Y = lambda y: (H / 2 - y) * ky
    def ring(r, c, w=1, a0=0, a1=360): d.arc((X(CX - r), Y(r), X(CX + r), Y(-r)), a0, a1, fill=c, width=w)
    d.ellipse((X(CX - 6.2), Y(6.12), X(CX + 6.2), Y(-6.12)), fill=dim(TRAY, .80))
    for r, k in ((5.6, .86), (4.4, .76), (3.2, .84)): ring(r, dim(TRAY, k))
    ring(6.2, dim(TRAY, .5), 1, 180, 300); ring(6.2, dim(TRAY, 1.7), 1, 0, 110); ring(6.12, dim(TRAY, .62), 1, 185, 285)
    for a in (45, 135, 225, 315):                   # where a finger gets under the edge
        x, y = CX + 6.05 * math.cos(math.radians(a)), 6.05 * math.sin(math.radians(a)); d.ellipse((X(x - .8), Y(y + .8), X(x + .8), Y(y - .8)), fill=dim(TRAY, .62), outline=dim(TRAY, 1.35)); d.ellipse((X(x - .55), Y(y + .55), X(x + .6), Y(y - .62)), fill=dim(TRAY, .7))
    d.ellipse((X(CX - 1.75), Y(1.75), X(CX + 1.75), Y(-1.75)), fill=dim(TRAY, 1.12), outline=dim(TRAY, 1.6)); d.ellipse((X(CX - 1.15), Y(1.15), X(CX + 1.15), Y(-1.15)), fill=dim(TRAY, .7))
    d.rectangle((0, 0, X(-5.78), 127), fill=dim(TRAY, 1.08)); d.line((X(-5.78), 0, X(-5.78), 127), fill=dim(TRAY, .55)); d.line((X(-5.78) - 1, 0, X(-5.78) - 1, 127), fill=dim(TRAY, 1.6))
    for y in range(5, 124, 3): d.line((3, y, 8, y), fill=dim(TRAY, 1.55)); d.line((3, y + 1, 8, y + 1), fill=dim(TRAY, .62))
    rnd = random.Random(4)
    for i in range(16): x, y, l, a = rnd.randrange(16, 124), rnd.randrange(4, 124), rnd.randrange(3, 12), rnd.uniform(-.6, .6); d.line((x, y, x + l * math.cos(a), y + l * math.sin(a)), fill=dim(TRAY, rnd.choice((1.15, 1.25, .9))))
    return im

SAND, NIGHT, CORAL = (240, 232, 210), (40, 62, 92), (226, 112, 84)
def inlay():                                        # the card in the back: a list of songs, as nobody can read it
    im = Image.new('RGB', (128, 128), NIGHT); d = ImageDraw.Draw(im); rnd = random.Random(12)
    d.rectangle((0, 0, 127, 13), fill=CORAL); txt(d, 6, 0, 'STEREO', SAND); d.ellipse((108, 2, 118, 12), outline=SAND); d.ellipse((112, 6, 114, 8), fill=SAND)
    for i in range(7):
        y = 17 + i * 14; txt(d, 6, y - 1, f'{i + 1}', (232, 190, 120)); x = 18
        for k in range(rnd.randrange(2, 5)): w = rnd.randrange(7, 19); d.line((x, y + 7, min(90, x + w), y + 7), fill=(202, 210, 214)); d.line((x + 1, y + 5, min(90, x + w - 1), y + 5), fill=(118, 134, 152)); x += w + 4
        txt(d, 95, y - 1, f'{rnd.randrange(3, 6)}:{rnd.randrange(60):02d}', (150, 166, 182))
    d.rectangle((96, 117, 122, 126), fill=SAND); x = 98
    while x < 120: w = rnd.choice((1, 1, 2)); d.rectangle((x, 118, x + w - 1, 125), fill=(30, 30, 36)); x += w + rnd.choice((1, 1, 2))
    d.line((6, 122, 60, 122), fill=(118, 134, 152)); d.line((6, 125, 44, 125), fill=(92, 108, 128))
    return im
def page():                                         # the last page of the booklet, seen in the open lid; the cover comes on it once more, small
    im = Image.new('RGB', (64, 64), SAND); d = ImageDraw.Draw(im); rnd = random.Random(8)
    for i, y in enumerate((38, 41, 44, 49, 52, 55)): d.line((8, y, 8 + rnd.randrange(24, 48), y), fill=(150, 150, 146))
    d.rectangle((49, 56, 57, 58), fill=CORAL); d.line((62, 0, 62, 63), fill=dim(SAND, .93)); d.line((63, 0, 63, 63), fill=dim(SAND, .82))
    return im

def metal(s, half, base, seed):
    r, a = polar(s, half); rnd = np.random.default_rng(seed); rings = np.interp(r, np.linspace(0, 6.2, 90), rnd.normal(0, 2.2, 90)); g = np.dstack([np.full(r.shape, c, float) for c in base]) + rings[..., None]; return r, a, g
def label_face():
    r, a, g = metal(128, 6.0, (212, 214, 220), 5); g[r < 2.42] = (190, 194, 204); im = picture(g, (r > R_IN) & (r < R_OUT)); q = Image.new('RGBA', (128, 128), (0, 0, 0, 0)); d = ImageDraw.Draw(q); C = lambda v: (v + 6) / 12 * 128
    def ring(rr, c, w=1, a0=0, a1=360): d.arc((C(-rr), C(-rr), C(rr), C(rr)), a0, a1, fill=c, width=w)
    ring(5.6, (*CORAL, 255), 7, 200, 340); ring(5.0, (*NIGHT, 255), 2, 200, 340); ring(2.62, (150, 158, 178, 255), 2)
    tiny(d, round(C(-4.95)), 61, 'STEREO', (*NIGHT, 255)); txt(d, C(3.0), C(-.56) - 2, '74\'', (*NIGHT, 255))
    d.line((C(-4.95), 68, C(-2.9), 68), fill=(*CORAL, 255)); d.line((C(3.0), 71, C(4.6), 71), fill=(*CORAL, 255))
    im.alpha_composite(q); p = np.array(im); p[(r <= R_IN) | (r >= R_OUT)] = 0; return Image.fromarray(p, 'RGBA')
def data_face():
    r, a, g = metal(128, 6.0, (196, 200, 212), 9); g[r < R_DATA] = (216, 219, 226); g[(r > R_DATA - .04) & (r < R_DATA + .08)] = (160, 164, 178)
    g[r > R_END] += 13; g[(r > R_END - .05) & (r < R_END + .05)] -= 16; im = picture(g, (r > R_IN) & (r < R_OUT)); q = Image.new('RGBA', (128, 128), (0, 0, 0, 0)); d = ImageDraw.Draw(q); C = lambda v: (v + 6) / 12 * 128; rnd = random.Random(21)
    for cx, cy, tilt_ in ((3.5, -2.6, 25), (-3.9, 1.7, -50)):                                                      # somebody took it by its face
        for k in range(1, 6): e = Image.new('L', (128, 128), 0); w, h = k * .13, k * .19; ImageDraw.Draw(e).arc((64 + (-w) * 10.6, 64 + (-h) * 10.6, 64 + w * 10.6, 64 + h * 10.6), 20 * k, 300 + 10 * k, fill=70); e = e.rotate(tilt_).transform((128, 128), Image.AFFINE, (1, 0, 64 - C(cx), 0, 1, 64 - C(cy))); q.paste((120, 126, 142, 255), (0, 0), e)
    for i in range(11):                             # fine scratches: most run round, as from a careless sleeve
        rr, a0, w = rnd.uniform(2.8, 5.7), rnd.uniform(0, 360), rnd.uniform(6, 34); c = rnd.choice(((228, 232, 240, 190), (160, 164, 178, 190))); o = rnd.uniform(-.25, .25); d.arc((C(o - rr), C(-rr), C(o + rr), C(rr)), a0, a0 + w, fill=c)
    d.line((C(-1.7), C(4.4), C(.3), C(3.1)), fill=(232, 236, 244, 220)); d.line((C(3.0), C(2.1), C(4.1), C(3.3)), fill=(158, 162, 176, 220))
    im.alpha_composite(q); p = np.array(im); p[(r <= R_IN) | (r >= R_OUT)] = 0; return Image.fromarray(p, 'RGBA')
def spun(im):                                       # the same face, turning too fast to be read
    p = np.array(im).astype(float); r, _ = polar(128, 6.0); rr, _ = polar(64, 6.0); k = np.round(r * 9).astype(int); mean = np.array([p[(k == i) & (p[..., 3] > 0)][:, :3].mean(0) if ((k == i) & (p[..., 3] > 0)).any() else (200, 203, 210) for i in range(k.max() + 1)])
    return picture(mean[np.clip(np.round(rr * 9).astype(int), 0, len(mean) - 1)], (rr > R_IN) & (rr < R_OUT))

S_MAX = 2.56                                        # micrometres: grating constant times the sine it is seen under
def spectrum():
    """What a grating sends to the eye, by path difference (across) and by how far from its plane (down: from the middle of
    the band to its edge). All orders that are visible lie over one another: first pure colours, then pastel, then white."""
    def rgb(nm):                                    # an eye in three curves, near enough for five bits
        g = lambda m, a, b: math.exp(-.5 * ((nm - m) / (a if nm < m else b)) ** 2)
        x, y, z = 1.056 * g(599.8, 37.9, 31.0) + .362 * g(442.0, 16.0, 26.7) - .065 * g(501.1, 20.4, 26.2), .821 * g(568.8, 46.9, 40.5) + .286 * g(530.9, 16.3, 31.1), 1.217 * g(437.0, 11.8, 36.0) + .681 * g(459.0, 26.0, 13.8)
        return np.array((3.24 * x - 1.54 * y - .50 * z, -.97 * x + 1.88 * y + .04 * z, .06 * x - .20 * y + 1.06 * z))
    im = Image.new('RGBA', (128, 16)); p = im.load(); fine = np.array([sum(rgb((k + .5) * .005 / m * 1000) * m ** -.35 for m in range(1, 8)) for k in range(600)]); at = (np.arange(600) + .5) * .005
    for u in range(128):
        s = (u + .5) / 128 * S_MAX; g = np.exp(-.5 * ((at - s) / .035) ** 2); c = (fine * g[:, None]).sum(0) / g.sum()         # a lamp is no point
        c = np.maximum(c + .16 * c.max(), 0); top = c.max(); near = math.exp(-(s / .11) ** 2)            # s = 0: the lamp itself in the mirror
        power = min(1, top * .85) if s > .3 else top * .8; hue = 70 + 185 * (c / (top + 1e-6)) ** .6; k = max(near, .02); hue = hue * (1 - near) + 255 * near; power = max(power, near)
        for v in range(16): t = (v + .5) / 16; p[u, v] = (*(int(q) for q in hue), int(255 * min(1, power * (1 - t ** 1.7) * .92)))
    return im

def build():
    s = Set('cd'); tt, ti, tp = Tex(tray_face()), Tex(inlay()), Tex(page()); lf, df = label_face(), data_face(); tl, td, sl, sd, sp = Tex(lf), Tex(df), Tex(spun(lf)), Tex(spun(df)), Tex(spectrum(), 'a3i5'); s.texture(tt, ti, tp)
    for n, t in (('LABEL', tl), ('DATA', td), ('LABEL_FAST', sl), ('DATA_FAST', sd), ('SPECTRUM', sp)): s.image(n, t)
    cover, title, spine, small = Paint(128, 128), Paint(128, 32), Paint(128, 16), Paint(32, 32); cover.tag, title.tag, spine.tag, small.tag = 'COVER', 'TITLE', 'SPINE', 'SMALL'; title.clear = True; s.texture(cover, title, spine, small)
    w, h = W / 2, H / 2; tray = Mat((255, 255, 255), .55, .35, tex=tt, gloss=6); dark = Mat(TRAY, .5, .4, gloss=7); back = Mat((255, 255, 255), .62, tex=ti, gloss=9); clear = Mat((226, 240, 246), .9, .6, alpha=2, gloss=5, order=2, both=True); edge = Mat((232, 246, 250), .95, .5, alpha=13, order=3, both=True)
    # The lower half: the tray, the card in its back, a spine at either side.
    b = extrude(rrect(W, H, .14, 1) + (rrect(W, H, .14, 1)[1],), .52, dark, .05, front=tray, back=back, uvf=lambda x, y: ((x + w) / W * 127.5, (h - y) / H * 127.5), uvb=lambda x, y: ((w - x) / W * 127.5, (h - y) / H * 127.5)).at(T(0, 0, -.26))
    sm = Mat((255, 255, 255), .62, .2, tex=spine)
    for q in (-1, 1): b.add([(q * (w + .02), q * -5.8, -.47), (q * (w + .02), q * 5.8, -.47), (q * (w + .02), q * 5.8, -.04), (q * (w + .02), q * -5.8, -.04)][::1], (q, 0, 0), [(0, 15), (127, 15), (127, 1), (0, 1)], sm)
    strip = Mesh(); x0, x1, zt = -w + .1, -5.80, .22; uv = lambda x, y: ((x + w) / W * 127.5, (h - y) / H * 127.5)
    strip.add([(x0, -h + .15, zt), (x1, -h + .15, zt), (x1, h - .15, zt), (x0, h - .15, zt)], (0, 0, 1), [uv(x0, -h + .15), uv(x1 - .1, -h + .15), uv(x1 - .1, h - .15), uv(x0, h - .15)], tray); strip.flat([(x1, -h + .15, 0), (x1, h - .15, 0), (x1, h - .15, zt), (x1, -h + .15, zt)], dark)
    s.part('BASE', b + strip)
    # The hub: twelve fingers of polystyrene that give way.
    hub = lathe([(1.12, 0), (1.05, .10), (.80, .10)], 16, dark).at(R('x', 90)); tooth = Mat(dim(TRAY, 1.35), .55, .5, gloss=9)
    for k in range(12):
        a = k * 30; hub = hub + Mesh().flat([(.30, -.13, .36), (.70, -.17, .33), (.70, .17, .33), (.30, .13, .36)], tooth).flat([(.70, -.17, .33), (.735, -.18, .24), (.735, .18, .24), (.70, .17, .33)], tooth).flat([(.735, -.18, .24), (.70, -.17, .05), (.70, .17, .05), (.735, .18, .24)], dark).at(R('z', a))
    s.part('HUB', hub + disc(0, .32, 8, Mat(dim(TRAY, .45), .5)).at(T(0, 0, .2)))
    # The lid, drawn about its hinge: a pane, three walls, tongues that hold the booklet.
    L = Mesh(); px, pz = -PIVX, -PIVZ; at = T(px, 0, pz); y = h - .04
    L.add([(-5.7, -y, Z1), (w, -y, Z1), (w, y, Z1), (-5.7, y, Z1)], (0, 0, 1), None, clear); L.add([(-w, -y, Z1 - .02), (-5.7, -y, Z1), (-5.7, y, Z1), (-w, y, Z1 - .02)], (-.1, 0, 1), None, clear)
    for q in (-1, 1): L.add([(-w, q * y, .05), (w, q * y, .05), (w, q * y, Z1), (-w, q * y, Z1)], (0, q, 0), None, clear); L.add([(-w, q * y, Z1 + .005), (w, q * y, Z1 + .005), (w, q * (y - .12), Z1 + .005), (-w, q * (y - .12), Z1 + .005)], (0, 0, 1), None, edge)
    L.add([(w, -y, .05), (w, y, .05), (w, y, Z1), (w, -y, Z1)], (1, 0, 0), None, clear); L.add([(w - .12, -y, Z1 + .005), (w, -y, Z1 + .005), (w, y, Z1 + .005), (w - .12, y, Z1 + .005)], (0, 0, 1), None, edge)
    for q in (-1, 1):
        for x in (-2.6, 4.1): L.add([(x - .75, q * (y - .02), .22), (x + .75, q * (y - .02), .22), (x + .5, q * (y - .55), .22), (x - .5, q * (y - .55), .22)], (0, 0, -1), None, edge)
        L.add([(-w, q * (y - .1), -.35), (-5.9, q * (y - .1), -.35), (-5.7, q * (y - .1), .1), (-w, q * (y - .1), .1)], (0, q, 0), None, edge)
    s.part('LID', L.at(at)); k = BOOK / 2; bx = BOOK_X
    s.part('BOOK', Mesh().add([(bx - k, -k, BOOK_Z), (bx + k, -k, BOOK_Z), (bx + k, k, BOOK_Z), (bx - k, k, BOOK_Z)], (0, 0, 1), [(0, 127.5), (127.5, 127.5), (127.5, 0), (0, 0)], Mat((255, 255, 255), .68, tex=cover)).at(at), True)
    inner = Mesh().add([(bx + k, -k, BOOK_Z - .07), (bx - k, -k, BOOK_Z - .07), (bx - k, k, BOOK_Z - .07), (bx + k, k, BOOK_Z - .07)], (0, 0, -1), [(0, 63.5), (63.5, 63.5), (63.5, 0), (0, 0)], Mat((255, 255, 255), .66, tex=tp))
    inner.add([(bx + k - 1.5, .1, BOOK_Z - .19), (bx + k - 6.5, .1, BOOK_Z - .19), (bx + k - 6.5, 5.1, BOOK_Z - .19), (bx + k - 1.5, 5.1, BOOK_Z - .19)], (0, 0, -1), [(0, 31.5), (31.5, 31.5), (31.5, 0), (0, 0)], Mat((255, 255, 255), .66, tex=small)); s.part('PAGE', inner.at(at), True)
    # The disc without its faces, which the program draws: the rim, the clear middle, the title.
    s.part('RIM', lathe([(6.0, -.06), (6.0, .06)], 28, Mat((206, 226, 232), .8, .5, both=True)).at(R('x', 90)))
    ring = Mat((214, 228, 236), .9, .6, alpha=11, gloss=12, order=1, both=True); s.part('MIDDLE', disc(.75, 2.27, 16, ring) + lathe([(.75, -.06), (.75, .06)], 12, Mat((196, 214, 222), .8, .4, alpha=20, order=1, both=True)).at(R('x', 90)))
    s.part('TITLE', quad(12, 3, Mat((255, 255, 255), .7, tex=title), (0, 0, 128, 32)).at(T(0, -3.85, .06 + .045)), True)
    skin = Mat((236, 188, 156), .6, .15); s.part('FINGER', lathe([(.95, -6.5), (.86, -3.2), (.80, -.5), (.70, .02), (.45, .30), (0, .42)], 12, skin).at(R('x', 90)))
    s.part('SHADOW', shadow(18.5, 16.5), True); s.part('SHADOW2', shadow(16, 15), True)
    for k_, v in (('W', W), ('H', H), ('CX', CX), ('PIVX', PIVX), ('PIVZ', PIVZ), ('DISC_Z', DISC_Z), ('R_IN', R_IN), ('R_DATA', R_DATA), ('R_END', R_END), ('R_OUT', R_OUT), ('Z1', Z1), ('S_MAX', S_MAX)): s.const(k_, float(v))
    return s

# ---- Sounds. The case is polystyrene, brittle and bright; the disc polycarbonate, 15 g, dull in itself: its first bending
# modes lie at 120, 210, 290, 480, 510 and 770 Hz (free plate, 1.2 mm, E = 2.4 GPa) and die within some 20 ms.
def trim(x, floor=.009): e = env(x, RATE, 2); k = np.nonzero(e > e.max() * floor)[0][-1] + 60; y = x[:k].copy(); m = min(len(y) // 3, 260); y[-m:] *= np.linspace(1, 0, m) ** 2; return y
def plate(k, d=1.0): return modes(90, (412 * k, .55, 22 * d), (690 * k, .7, 18 * d), (1180 * k, 1, 14 * d), (1930 * k, .9, 10 * d), (2870 * k, .7, 8 * d), (4120 * k, .5, 6 * d), (5650 * k, .3, 4 * d))
def dish(k, d=1.0): return modes(110, (212 * k, 1, 30 * d), (285 * k, .8, 26 * d), (505 * k, .7, 20 * d), (773 * k, .5, 15 * d), (1240 * k, .35, 10 * d), (2350 * k, .2, 6 * d))
def sounds(b):
    add = b.group; b.group = lambda name, vol, *takes, loop=False: add(name, vol, *(takes if loop else map(trim, takes)), loop=loop)
    grit = lambda ms, a, z, seed=5: bp(noise(ms, seed), a, z); snap = lambda ms, seed, lo=2600, hi=11000: grit(ms, lo, hi, seed) * np.exp(-np.arange(int(ms / 1000 * RATE)) / RATE * 1000 / (ms * .16))
    hit = [hp(cut(F + '398499.wav', a, a + .035, b=.015), 500) for a in (1.28, 2.42, 3.50, 4.585, 1.21)]; click = [hp(cut(F + '252015.wav', a, a + .03, b=.014), 600) for a in (.281, .355, .511, .621)]; latch = cut(F + '208700.wav', .322, .42, b=.03); drop = [cut(F + '272065.wav', a, a + .09, b=.04) for a in (.258, .505, .597)]; ks = (1, 1.06, .95, 1.1, .91)
    # The lid: its nose jumps out of the notch; it falls shut on three edges, never on all at once; it meets its stop.
    b.group('UNLATCH', 66, *[mix((snap(7, 10 + i), .8, 0), (pitch(click[i], 1.15 * k), .8, .0006), (plate(1.25 * k, .7), .6, .001)) for i, k in enumerate(ks[:4])])
    b.group('SHUT', 98, *[mix((pitch(hit[i], .95 * k), .9, 0), (plate(k), 1, .0004), (snap(6, 20 + i), .4, .0002), (pitch(hit[(i + 2) % 5], 1.05), .5, .0062 + .0011 * i), (plate(1.07 * k, .7), .45, .0066 + .0011 * i), (pitch(latch, 1.1 * k), .45, .010)) for i, k in enumerate(ks)])
    b.group('STOP', 60, *[mix((plate(.86 * k), 1, 0), (pitch(hit[i], .85), .6, 0), (snap(5, 30 + i, 1800, 7000), .35, .003)) for i, k in enumerate(ks[:4])])
    t = np.arange(int(.3 * RATE)) / RATE; rnd = np.random.default_rng(6); creak = np.zeros(len(t)); n = 0      # stick and slip in the hinge
    while n < len(t) - 400: g = modes(8, (1750, 1, 3), (3100, .8, 2), (5200, .5, 1.5)) * rnd.uniform(.4, 1); creak[n:n + len(g)] += g; n += int(rnd.uniform(.0035, .0072) * RATE)
    b.group('HINGE', 26, around(creak + .05 * noise(300, 8) * creak.std() * 8, 50), loop=True)
    # The hub lets go of the disc: a dry crack of all its fingers, and the plate bends back.
    b.group('CRACK', 100, *[mix((snap(5, 40 + i, 3000, 12000), 1, 0), (pitch(click[i], .92 * k), .9, .0008), (snap(4, 50 + i), .6, .0034 + .0006 * i), (plate(1.18 * k, .8), .8, .001), (dish(1.05 * k), .75, .0036)) for i, k in enumerate(ks[:4])])
    b.group('SEAT', 94, *[mix((dish(k), .8, 0), (pitch(hit[i], .9 * k), .6, .0002), (snap(5, 60 + i), .8, .019 + .002 * i), (pitch(click[(i + 1) % 4], 1.02 * k), .9, .0195 + .002 * i), (plate(1.05 * k), .7, .020 + .002 * i)) for i, k in enumerate(ks[:4])])
    b.group('TICK', 52, *[mix((snap(4, 70 + i, 1800, 8000), .5, 0), (dish(1.3 * k, .7), 1, .0002), (pitch(hit[i], 1.3), .3, 0)) for i, k in enumerate(ks[:4])])
    b.group('FLICK', 58, *[mix((grit(34, 900, 5200, 80 + i) * np.hanning(int(.034 * RATE)), .5, 0), (dish(1.15 * k, .6), .8, .012)) for i, k in enumerate(ks[:4])])
    b.group('RATTLE', 62, *[mix((pitch(hit[i], 1.1 * k), .8, 0), (dish(1.2 * k, .5), .7, .0002), (plate(1.3 * k, .5), .7, .0004), (pitch(hit[(i + 1) % 5], 1.25), .4, .011 + .003 * i)) for i, k in enumerate(ks)])
    b.group('CASE', 86, *[lp(mix((drop[i % 3], .9, 0), (plate(.9 * k), 1, .0006), (hit[i], .4, 0)), 8500) for i, k in enumerate(ks[:4])])
    # Air dragged along by the disc and its hole rubbing on the finger: one swell a turn.
    m = int(.42 * RATE); w = np.arange(m) / RATE; air = unit(bp(noise(420, 90), 260, 1500)) + .35 * unit(bp(noise(420, 91), 2200, 5200)); b.group('WHIRR', 40, around(air * (1 + .55 * np.sin(2 * np.pi * 8.108 * w)), 50), loop=True)
    b.group('RUB', 30, around(unit(grit(260, 900, 3800, 95)) * (1 + .4 * np.sin(2 * np.pi * 19 * np.arange(int(.26 * RATE)) / RATE)), 50), loop=True)

LIMIT = dict(tex=96000)
FORM = dict(scale=.40, r=2.25, half=.55, heavy=.8, tall=.4)
def mini():
    im = Image.new('RGB', (64, 64), TRAY); d = ImageDraw.Draw(im); lf = data_face().resize((56, 56), Image.BICUBIC); rnd = random.Random(1)
    for y in range(2, 62, 3): d.line((1, y, 3, y), fill=dim(TRAY, 1.6))
    d.line((5, 0, 5, 63), fill=dim(TRAY, .5)); d.ellipse((6, 2, 63, 61), fill=dim(TRAY, .7)); r, a = polar(56, 6.0); p = np.array(lf).astype(float); sp = np.array(spectrum().resize((128, 1), Image.BOX)).astype(float)[0]
    for a0, wide, s0 in ((25, 21, .62), (205, 21, .86), (112, 12, 1.5), (292, 12, 1.7)):
        e = np.abs((np.degrees(a) - a0 + 180) % 360 - 180) / wide; k = np.clip(1 - e, 0, 1) ** .7 * .85; c = sp[np.clip((s0 + (r - 4) * .11) / S_MAX * 128, 0, 127).astype(int)][..., :3]; p[..., :3] = p[..., :3] * (1 - k[..., None]) + c * k[..., None]
    p[..., 3] = np.where((r > 2.2) & (r < 5.95), 255, np.where((r > .8) & (r <= 2.2), 120, 0)); p[(r > .8) & (r <= 2.2), :3] = (206, 218, 226); q = Image.fromarray(np.clip(p, 0, 255).astype(np.uint8), 'RGBA'); im = im.convert('RGBA'); im.alpha_composite(q, (6, 4)); d = ImageDraw.Draw(im); d.ellipse((31, 29, 37, 35), fill=(*dim(TRAY, 1.4), 255), outline=(*dim(TRAY, .5), 255)); t = Tex(im.convert('RGB'))
    m = Mat(TRAY, .5, .4); f = Mat((255, 255, 255), .64, tex=t); return box(W, H, .9, m, .08, front=f, uvf=lambda x, y: ((x + W / 2) / W * 63.5, (H / 2 - y) / H * 63.5)).at(T(0, 0, .45)), [t]
