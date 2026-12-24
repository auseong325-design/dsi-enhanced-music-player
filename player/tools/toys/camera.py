# A one-time-use film camera in its cardboard sleeve, about 1998. Here 1 unit = 1.1 cm: 118 x 58 x 25 mm without the lens
# barrel (sold ones with flash are listed at about 120 x 59 x 35 mm and 117 g with film and battery). 27 pictures, a 32 mm
# f/10 lens of fixed focus, 1/140 s, from 1 m on (a maker's own table of such a camera). A frame of 35 mm film is 38 mm of
# way: with a thumb wheel of 23 mm that turns the spool directly it is about one turn; 24 clicks are counted on no real one,
# they are an estimate. The flash: 1.5 V up to more than 300 V, with an inverter that is heard, and a lamp when it is full.
# No maker's look, name or colours. Recordings (all CC0, SOURCES.md): 414260 alarm clock winding, 252015 plastic ratchet,
# 272065 thrown object, 398499 plastic bricks, 208700 phone lid, 236294 pill bottle, 378083 to 378085 a key.
from mold import *
from sound import *

BLUE, CREAM, CORAL, DARK = (62, 116, 160), (248, 236, 210), (228, 100, 90), (46, 48, 55)
W, H, D = 10.7, 5.3, 2.3
CARD_LO, CARD_HI = -2.72, 1.42                      # the sleeve, below the plastic top
LX, LY = -.2, -.62                                  # lens
VX, VY = -.2, 2.03                                  # finder
FX_, FY = 3.55, 1.42                                # flash
KX, KY = 3.55, -.22                                 # its button
SX, SZ = -2.25, .25                                 # shutter button, on top
WX, WY, WZ = -3.95, 2.60, -.78                      # thumb wheel
NX, NZ = 1.05, .1                                   # counter window
PX, PZ = 2.55, .35                                  # ready lamp
U = 16.1                                            # dots to the unit on the card: as many as are shown
XL = -5.22                                          # left edge of the front's picture
CELL = 17
# The pixel letters are sharp at 12, 24 and 36 only: at 11 or 22 they lose strokes.

def crease(d, x0, y0, x1, y1, rnd, n=26):           # white paper where the print has gone from the edges
    for _ in range(n):
        s = rnd.randrange(4); t = rnd.random(); x, y = (x0 + t * (x1 - x0), (y0, y1)[s & 1]) if s < 2 else ((x0, x1)[s & 1], y0 + t * (y1 - y0)); k = rnd.randrange(1, 4)
        d.line((x, y, x + (k if s < 2 else 0), y + (0 if s < 2 else k)), fill=(226, 224, 214))
def bolt(d, x, y, c, k=1): d.polygon([(x + 3 * k, y), (x, y + 5 * k), (x + 2 * k, y + 5 * k), (x + 1 * k, y + 9 * k), (x + 5 * k, y + 3 * k), (x + 3 * k, y + 3 * k), (x + 5 * k, y)], fill=c)
def sleeve():
    im = Image.new('RGB', (256, 128), BLUE); d = ImageDraw.Draw(im); rnd = random.Random(27)
    # ---- front, 168 x 67
    for y in range(67): d.line((0, y, 167, y), fill=tuple(int(c * (1.05 - .0016 * y)) for c in BLUE))
    d.polygon([(0, 55), (167, 27), (167, 42), (0, 66)], fill=CREAM); d.polygon([(0, 66), (167, 42), (167, 48), (28, 66)], fill=CORAL)
    d.fontmode = '1'; txt(d, 6, -2, '27', (250, 244, 226), 36, True); txt(d, 6, 34, 'ISO400', (206, 224, 236), 12)
    txt(d, 121, 51, '사진기', (250, 244, 226), 12, True); bolt(d, 158, 17, (250, 214, 90)); bolt(d, 124, 17, (250, 214, 90))
    # somebody's label, written with a felt pen
    lab = Image.new('RGBA', (46, 22), (0, 0, 0, 0)); e = ImageDraw.Draw(lab); e.rectangle((1, 2, 43, 18), fill=(250, 250, 244), outline=(216, 214, 204)); e.fontmode = 'L'
    e.text((9, -1), '소풍', font=ImageFont.truetype(font_file('NanumPen.ttf'), 21), fill=(40, 46, 96)); lab = lab.rotate(4, resample=Image.NEAREST); im.paste(lab, (3, 46), lab)
    crease(d, 0, 0, 167, 66, rnd)
    for _ in range(7): x, y = rnd.uniform(4, 160), rnd.uniform(4, 60); d.line((x, y, x + rnd.uniform(-5, 5), y + rnd.uniform(-1, 2)), fill=(108, 152, 186))
    # ---- back, 168 x 60: how to take a picture
    d.rectangle((0, 68, 167, 127), fill=CREAM); d.rectangle((0, 68, 167, 81), fill=CORAL); txt(d, 6, 68, '찍는 법', (255, 250, 236), 12, True); txt(d, 99, 68, '27장 · 135', (255, 236, 216), 12)
    for i, (n, t) in enumerate((('1', '톱니를 끝까지 감는다'), ('2', '1 m 밖에서 들여다본다'), ('3', '단추를 살짝 누른다'))):
        y = 84 + i * 15; d.rectangle((5, y, 15, y + 11), fill=BLUE); txt(d, 11, y - 1, n, (255, 255, 255), 12, True, True); txt(d, 20, y - 1, t, (56, 58, 70), 12)
    crease(d, 0, 68, 167, 127, rnd, 30)
    # ---- the two narrow sides, 37 x 67
    for x0, bar in ((170, 0), (210, 1)):
        d.rectangle((x0, 0, x0 + 37, 66), fill=tuple(int(c * .98) for c in BLUE)); d.rectangle((x0, 44, x0 + 37, 56), fill=CREAM); d.rectangle((x0, 57, x0 + 37, 60), fill=CORAL)
        if bar:
            d.rectangle((x0 + 6, 8, x0 + 31, 36), fill=(250, 250, 244)); q = x0 + 8
            while q < x0 + 28: k = rnd.choice((1, 1, 2)); d.rectangle((q, 10, q + k - 1, 30), fill=(30, 30, 36)); q += k + rnd.choice((1, 1, 2))
            for i in range(8): d.point((x0 + 9 + i * 3, 33), fill=(60, 60, 70)); d.point((x0 + 9 + i * 3, 34), fill=(60, 60, 70))
        else: txt(d, x0 + 19, 11, '27', (250, 244, 226), 24, True, True)
        crease(d, x0, 0, x0 + 37, 66, rnd, 12)
    # ---- signs on the plastic top, sunk in and filled with white
    d.rectangle((170, 68, 255, 127), fill=DARK); c = (196, 198, 204); d.line((174, 76, 190, 76), fill=c); d.polygon([(172, 76), (177, 72), (177, 80)], fill=c); bolt(d, 196, 71, (240, 196, 84))
    return im
def reflector():                                    # the dish of the flash behind its ribbed window
    im = Image.new('RGB', (32, 16)); d = ImageDraw.Draw(im)
    for x in range(32):
        for y in range(16): v = 236 - abs(y - 7.5) * 9 - abs(x - 15.5) * 2.2 - (18 if x % 2 else 0); d.point((x, y), fill=(int(v * .97), int(v), int(min(255, v * 1.02))))
    d.rectangle((3, 7, 28, 8), fill=(250, 252, 250)); d.line((3, 9, 28, 9), fill=(150, 156, 164)); d.point((3, 7), fill=(120, 120, 124)); d.point((28, 7), fill=(120, 120, 124)); return im
def dial():                                         # S 27 26 ... 14 and 14 ... 1 0, as they pass below the window
    im = Image.new('RGB', (256, 32), (244, 242, 232)); d = ImageDraw.Draw(im)
    for i in range(29):
        for row in range(2):
            j = i - row * 14
            if not 0 <= j < 15: continue
            x = j * CELL; y = row * 16; n = 28 - i
            for k in range(2): d.point((x + 16, y + k), fill=(150, 146, 136))
            txt(d, x + 9, y + 2, 'S' if n == 28 else str(n), (188, 48, 42) if n in (28, 0) else (40, 42, 52), 12, True, True)
    return im
def tunnel():                                       # what the eye sees around the picture of a small finder: soft, dark, rounded
    im = Image.new('RGBA', (64, 64), (14, 14, 18, 0)); p = im.load()
    for y in range(64):
        for x in range(64):
            u, v = abs((x + .5) / 32 - 1), abs((y + .5) / 32 - 1); r = (u ** 5 + v ** 5) ** .2; a = clamp01((r - .83) / .15); a = a * a * (3 - 2 * a); a = max(a, clamp01((math.hypot(u, v) - .75) * .55)); p[x, y] = (14, 14, 18, int(a * 255))
    return im
def clamp01(v): return max(0., min(1., v))

def gear(r, n, h, mat, top, deep=.09):              # a wheel with ribs for the thumb, axis y, its middle at 0
    m = Mesh(); q = []
    for k in range(n * 2): a = math.pi * k / n; rr = r if k % 2 else r - deep; q.append((rr * math.sin(a), rr * math.cos(a)))
    for k in range(n * 2):
        (ax, az), (bx, bz) = q[k], q[(k + 1) % (n * 2)]; m.flat([(ax, -h / 2, az), (bx, -h / 2, bz), (bx, h / 2, bz), (ax, h / 2, az)], mat)
    ring = lathe([(r - deep, h / 2), (r * .72, h / 2 + .02), (r * .72, h / 2 + .02), (r * .30, h / 2 - .05), (r * .30, h / 2 - .05), (0, h / 2 + .03)], 12, top); return m + ring

def build():
    s = Set('camera'); tx, tf, td, tt = Tex(sleeve()), Tex(reflector()), Tex(dial()), Tex(tunnel(), 'a5i3'); s.texture(tx, tf, td, tt)
    black = Mat(DARK, .50, .40, gloss=9); deep = Mat((22, 22, 26), .6); grey = Mat((92, 96, 106), .5, .45); paper = Mat((255, 255, 255), .60, .12, tex=tx); edge = Mat((226, 220, 200), .6); blue = Mat(BLUE, .55, .1)
    fu = lambda x, y: ((x - XL) * U, (CARD_HI - y) * U); bu = lambda x, y: ((-x - XL) * U, 68 + min(59.4, (CARD_HI - y) * U))
    # ---- the plastic: only its top is seen, the rest is inside the card
    m = Mesh(); top = extrude(rrect(W, D, .62, 3), H / 2 - CARD_HI + .3, black, .16).at(T(0, (H / 2 + CARD_HI - .3) / 2, 0) @ R('x', -90))
    m.f += [f for f in top.f if f[0][:, 1].max() > CARD_HI + .01]
    # ---- the card, folded round it; its corners are pressed soft
    w, d, r = W / 2 + .05, D / 2 + .05, .22; o = [(-w + r, d), (w - r, d), (w, d - r), (w, -d + r), (w - r, -d), (-w + r, -d), (-w, -d + r), (-w, d - r)]
    for i in range(8):
        a, b = o[i], o[(i + 1) % 8]; q = [(a[0], CARD_LO, a[1]), (b[0], CARD_LO, b[1]), (b[0], CARD_HI, b[1]), (a[0], CARD_HI, a[1])]
        na, nb = (norm(np.array((v[0] / w * (abs(v[0]) > w - .01 or i % 2), 0, v[1] / d * (abs(v[1]) > d - .01 or i % 2)))) for v in (a, b))
        # Narrow columns: the circuit cuts the way across a face into 256 steps, a wide one with letters on it loses some of them.
        cols = [(a[0] + (b[0] - a[0]) * k / 4, a[0] + (b[0] - a[0]) * (k + 1) / 4) for k in range(4)]
        if i == 0:
            for x0, x1 in cols: e = [(x0, CARD_LO, d), (x1, CARD_LO, d), (x1, CARD_HI, d), (x0, CARD_HI, d)]; m.add(e, [(p[0] / w * .10, -.10 if p[1] < 0 else .12, 1) for p in e], [fu(p[0], p[1]) for p in e], paper)
        elif i == 4:                                # its print dot for dot, below it a strip without any
            k = CARD_HI - 59.4 / U
            for x0, x1 in cols: e = [(x0, k, -d), (x1, k, -d), (x1, CARD_HI, -d), (x0, CARD_HI, -d)]; m.add(e, [(p[0] / w * .10, -.10 if p[1] == k else .12, -1) for p in e], [bu(p[0], p[1]) for p in e], paper)
            e = [(p[0], k if p[1] > 0 else CARD_LO, p[2]) for p in q]; m.add(e, [(p[0] / w * .10, -.10, -1) for p in e], [bu(p[0], p[1]) for p in e], paper)
        elif i in (2, 6): x0 = 210 if i == 2 else 170; m.add(q, na * 0 + (1 if i == 2 else -1, 0, 0), [(x0, 67), (x0 + 37, 67), (x0 + 37, 0), (x0, 0)], paper)
        else: k = norm(np.array((np.sign(a[0]), 0, np.sign(a[1])))); m.add(q, k, None, blue)
    m.flat([(x, CARD_LO, z) for x, z in ((-w, -d + r), (w, -d + r), (w, d - r), (-w, d - r))], blue)
    m.flat([(x, CARD_HI, z) for x, z in ((-w + r, d), (w - r, d), (w - r, d - .16), (-w + r, d - .16))], edge)
    z = D / 2 + .05
    # ---- lens: a deep barrel with rings, a very small glass at its end
    m = m + lathe([(1.66, 0), (1.62, .40), (1.62, .40), (1.40, .52), (1.40, .52), (1.05, .30), (1.05, .30), (.80, .22), (.80, .22), (.46, .08)], 16, black).at(T(LX, LY, z) @ R('x', 90))
    # ---- finder, flash and its button, the back's eyepiece
    m = m + rbox(1.75, 1.02, .34, .16, black, .07, 1).at(T(VX, VY, z - .10)) + quad(1.30, .62, Mat((54, 66, 92), .6, .9, gloss=20)).at(T(VX, VY, z + .08))
    m = m + rbox(2.75, 1.62, .34, .2, black, .08, 1).at(T(FX_, FY, z - .02))
    m = m + rbox(1.20, .80, .30, .16, black, .06, 1).at(R('y', 180) @ T(-VX, VY, z - .06)) + quad(.74, .40, Mat((40, 46, 62), .6, .9, gloss=20)).at(R('y', 180) @ T(-VX, VY, z + .10))
    m = m + disc(.44, .62, 12, black).at(T(KX, KY, z + .015))
    # ---- on top: the collar of the button, the frame of the counter, the lamp's rim, signs
    y = H / 2 + .012; up = lambda x, zz: T(x, y, zz) @ R('x', -90)
    m = m + disc(.56, .74, 14, grey).at(up(SX, SZ)) + disc(0, .57, 14, deep).at(up(SX, SZ))
    m = m + quad(16 / U * 1.15, 12 / U * 1.1, Mat((255, 255, 255), .62, tex=tx), (171, 70, 191, 82)).at(up(-2.45, -.72)) + quad(.44, .72, Mat((255, 255, 255), .62, tex=tx), (194, 70, 203, 82)).at(up(PX + .42, PZ))
    m = m + rbox(1.62, 1.22, .16, .12, grey, .05, 1).at(T(NX, H / 2 + .03, NZ) @ R('x', -90)) + disc(.20, .32, 8, deep).at(up(PX, PZ))
    # ---- where the strap is tied
    m = m + cube(.34, .16, .30, black).at(T(W / 2 + .14, 2.18, 0)) + cube(.34, .16, .30, black).at(T(W / 2 + .14, 1.62, 0)) + cube(.14, .5, .30, black).at(T(W / 2 + .26, 1.90, 0))
    s.part('BODY', m)
    s.part('GLASS', dome_(.46, Mat((66, 78, 128), .6, .9, gloss=22)).at(T(LX, LY, z + .10) @ R('x', 90)))
    s.part('FLASH', rbox(2.32, 1.20, .16, .12, tagged(Mat((200, 206, 212), .75, .6), 'FLASH'), .05, 1, front=tagged(Mat((255, 255, 255), .86, .6, tex=tf, gloss=14), 'FLASH'), uvf=lambda x, q: ((x + 1.16) / 2.32 * 32, (.6 - q) / 1.2 * 16)).at(T(FX_, FY, z + .16)))
    s.part('KEY', lathe([(.44, 0), (.44, .20), (.44, .20), (.36, .28), (.36, .28), (0, .24)], 12, Mat((226, 224, 214), .55, .4, gloss=9)).at(R('x', 90)))
    s.part('BUTTON', lathe([(.53, -.2), (.53, .22), (.53, .22), (.42, .32), (.42, .32), (0, .24)], 14, Mat(CORAL, .5, .45, gloss=10)))
    wheel = gear(1.12, 20, .46, Mat((108, 112, 124), .45, .5), Mat((96, 100, 112), .5, .4, gloss=8)); s.part('WHEEL', wheel)
    s.part('LAMP', dome_(.21, tagged(Mat((150, 74, 34), .6, .5), 'LAMP'), 8, 2))
    s.part('SLIT', quad(1.36, .94, Mat((236, 244, 250), .9, .9, alpha=5, gloss=16, order=2)))
    s.part('SHADOW', shadow(1, 1), True)
    s.image('DIAL', td); s.image('TUNNEL', tt)
    a = Paint(128, 128); a.tag = 'VIEW'; b = Paint(64, 64); b.tag = 'SMALL'; s.image('VIEW', a); s.image('SMALL', b)
    for k, v in dict(WIDE=W, HIGH=H, DEEP=D, LX=LX, LY=LY, VX=VX, VY=VY, FX=FX_, FY=FY, KX=KX, KY=KY, SX=SX, SZ=SZ, WX=WX, WY=WY, WZ=WZ, NX=NX, NZ=NZ, PX=PX, PZ=PZ, FACE=z).items(): s.const(k, float(v))
    s.const('CELL', CELL); return s
def dome_(r, mat, n=10, rows=3): return ball(r, n, rows, mat, .55, lo=0)
LIMIT = dict(tex=72000)

def whirr(ms, seed):                                # a small motor pulls the film back through its light trap: gears, brushes, the film's edge
    r = np.random.default_rng(seed); n = int(ms / 1000 * RATE); t = np.arange(n) / RATE; x = np.zeros(n)
    rat = [cut(F + '252015.wav', a, a + .034, b=.014) for a in (.281, .355, .511, .621, .74)]; teeth = 62; step = n / (round(teeth * ms / 1000))
    for i in range(round(teeth * ms / 1000)):
        g = pitch(rat[r.integers(5)], r.uniform(1.15, 1.4))[:int(.012 * RATE)]; g = g * np.linspace(1, 0, len(g)); a = int(i * step + r.uniform(-.04, .04) * step) % n; q = (np.arange(len(g)) + a) % n; np.add.at(x, q, g * r.uniform(.7, 1))
    f = lambda hz: 2 * np.pi * round(hz * ms / 1000) / (ms / 1000) * t
    hum = .5 * np.sin(f(187)) + .35 * np.sin(f(374) + .4) + .3 * np.sin(f(1122) + 1) + .16 * np.sin(f(2244) + 2); wob = 1 + .16 * np.sin(f(5)) ; film = np.fft.irfft(np.fft.rfft(r.standard_normal(n)) * np.exp(-((np.fft.rfftfreq(n, 1 / RATE) - 3100) / 1900) ** 2), n)
    return unit(x) * .75 + hum * wob * .34 + unit(film) * .22 * wob
def sounds(b):
    tick = [cut(F + '414260.wav', a - .002, a + .03, b=.012) for a in (.325, .381, .428, .474, .527, .561)]; rat = [cut(F + '252015.wav', a, a + .034, b=.014) for a in (.281, .355, .511, .621, .74)]; brick = [cut(F + '398499.wav', a, a + .035, b=.015) for a in (1.21, 1.28, 2.42, .21)]
    thud = [cut(F + '272065.wav', a, a + .09, b=.04) for a in (.258, .505, .597)]; lidc = [cut(F + '208700.wav', a, z, b=.02) for a, z in ((.322, .42), (.835, .90), (1.165, 1.205), (1.255, 1.31))]; pill = [cut(F + '236294.wav', a, a + .03, b=.012) for a in (.10, .87)]
    key = [(cut(F + n + '.wav', a, z), cut(F + n + '.wav', c, e)) for n, a, z, c, e in (('378083', .036, .07, .166, .195), ('378084', .098, .135, .207, .24), ('378085', .098, .135, .217, .25))]
    shell = lambda k, ms=26: modes(ms, (860 * k, .7, 9), (1490 * k, 1, 8), (2600 * k, .6, 6), (4100 * k, .25, 4))          # a hollow box of thin plastic in a paper sleeve: dull
    box_ = lambda k: modes(44, (310 * k, 1, 15), (560 * k, .7, 11), (1080 * k, .4, 8))
    b.group('RATCHET', 66, *[lp(mix((pitch(r, .92), 1, 0), (pitch(t, .8), .35, .0006), (shell(k), .6, .0003)), 7800)[:int(.030 * RATE)] * np.r_[np.ones(int(.018 * RATE)), np.linspace(1, 0, int(.030 * RATE) - int(.018 * RATE))] for r, t, k in zip(rat, tick, (1, 1.06, .95, 1.1, .92))])
    b.group('LOCK', 92, *[lp(mix((pitch(l, 1.15), .7, 0), (pitch(r, .66), .8, .003), (shell(k * .8, 34), .9, .0005)), 6200)[:int(.06 * RATE)] for l, r, k in zip((lidc[1], lidc[3], lidc[2], lidc[1]), rat, (1, 1.07, .93, 1.12))])
    b.group('KNOCK', 66, *[lp(mix((bp(pitch(h, .7), 300, 3000), .6, 0), (box_(k), 1, .0004)), 2600)[:int(.045 * RATE)] for h, k in zip(brick, (1, 1.1, .92, 1.05))])
    b.group('PRESS', 60, *[lp(mix((pitch(p, .8), .8, 0), (shell(k), .6, .001)), 3600) for (p, _), k in zip(key + key[:1], (.9, 1, .84, 1.08))])
    b.group('RELEASE', 46, *[lp(mix((pitch(u, .9), .8, 0), (shell(k), .4, .001)), 4800) for (_, u), k in zip(key + key[:1], (1.1, 1.2, 1.02, 1.3))])
    # The blade: a spring lets a leaf of thin metal go, it opens and is back after 1/140 s. One bright click with a little tail.
    leaf = lambda k: modes(30, (3300 * k, .6, 8), (5200 * k, 1, 6), (7900 * k, .5, 4), (1900 * k, .4, 9))
    b.group('SHUTTER', 104, *[mix((pitch(t, 1.12), .8, 0), (leaf(k), .8, .0002), (leaf(k * .94), .45, .0071), (shell(k * .9, 34), .7, .0010), (pitch(r, 1.0), .35, .0074))[:int(.05 * RATE)] for t, r, k in zip(tick, rat, (1, 1.05, .95, 1.09))])
    b.group('FLASH_KEY', 66, *[lp(mix((pitch(p, 1.0), 1, 0), (shell(k * 1.1), .5, .001)), 6500) for (p, _), k in zip(key[::-1] + key[:1], (1, 1.1, .92, 1.18))])
    def puff(k, q): n = int(.044 * RATE); t = np.arange(n) / RATE; return mix((lp(noise(44, q)[:n], 5200) * 10 ** (-t / .010), 1, 0), (np.sin(2 * np.pi * 150 * k * t) * 10 ** (-t / .018), .8, 0), (tick[q % 6], .5, 0))    # the tube: air struck by the light
    b.group('FLASH', 84, *[puff(k, q) for q, k in enumerate((1, 1.12, .9, 1.05), 40)])
    b.group('REWIND', 62, whirr(500, 5), loop=True)
    b.group('REWIND_END', 84, *[lp(mix((pitch(l, .95), .8, 0), (pitch(r, .8), .7, .021), (box_(k), .9, .001)), 5600)[:int(.08 * RATE)] for l, r, k in zip((lidc[0], lidc[1], lidc[3], lidc[0]), rat, (1, 1.08, .94, 1.12))])
    b.group('RATTLE', 48, *[lp(mix((bp(pitch(h, .85), 500, 5200), .8, 0), (box_(k), .7, .0003), (shell(k * .7), .5, .0004)), 4200)[:int(.04 * RATE)] for h, k in zip(brick + pill, (1, 1.1, .9, 1.16, .95, 1.06))])
    b.group('CARD', 50, *[lp(mix((bp(noise(70, 60 + i), 900, 5200) * np.hanning(int(.07 * RATE)) ** 1.5, .5, 0), (bp(pitch(t, .8), 200, 2600), 1, .004)), 4600)[:int(.075 * RATE)] for i, t in enumerate(thud + thud[:1])])
    pap = lambda q: (lambda n, r: lp(np.convolve(r.standard_normal(n) * (r.random(n) > .985), np.hanning(9), 'same') * np.hanning(n) ** .7, 7000))(int(.09 * RATE), np.random.default_rng(q))
    b.group('PRINT', 46, *[mix((pap(q), 1, 0), (bp(pitch(h, .7), 900, 5000), .4, .03)) for q, h in zip((81, 82, 83, 84), brick)])
    b.group('CORD', 30, *[lp(mix((bp(pitch(h, 1.1), 700, 5000), .7, 0), (shell(k), .4, 0)), 5000)[:int(.028 * RATE)] for h, k in zip(brick, (1.3, 1.45, 1.2, 1.6))])

FORM = dict(scale=.255, r=.70, half=.72, heavy=2.3, tall=.8)
def mini():
    im = Image.new('RGB', (64, 32), DARK); d = ImageDraw.Draw(im); d.rectangle((0, 9, 63, 31), fill=BLUE); d.polygon([(0, 26), (63, 17), (63, 23), (0, 31)], fill=CREAM); d.polygon([(0, 31), (63, 23), (63, 26), (20, 31)], fill=CORAL)
    d.fontmode = '1'; txt(d, 1, 8, '27', (250, 244, 226), 12, True); d.rectangle((43, 3, 58, 12), fill=(22, 22, 26)); d.rectangle((45, 5, 56, 10), fill=(226, 232, 236)); d.rectangle((26, 1, 35, 7), fill=(22, 22, 26)); d.rectangle((28, 3, 33, 5), fill=(74, 88, 118)); d.ellipse((49, 15, 53, 19), fill=(226, 224, 214))
    t = Tex(im); face = Mat((255, 255, 255), .62, .2, tex=t); blk, blue = Mat(DARK, .5, .3), Mat(BLUE, .55, .1); z = 2.5
    m = box(W, H, z, blk, .18, front=face, uvf=lambda x, y: ((x + W / 2) / W * 63.5, (H / 2 - y) / H * 31.5)).at(T(0, 0, z / 2))
    m = m + lathe([(1.7, 0), (1.6, .5), (1.6, .5), (1.05, .25)], 10, blk).at(T(LX, LY, z) @ R('x', 90)) + disc(0, 1.08, 8, Mat((60, 70, 112), .6, .8)).at(T(LX, LY, z + .24))
    m = m + quad(1.1, .5, Mat(CORAL, .55, .3)).at(T(SX, H / 2 + .16, z / 2 + .3)) + cube(1.1, .3, .8, Mat(CORAL, .5, .3)).at(T(SX, H / 2 + .1, z / 2)) + cube(2.0, .3, .5, Mat((108, 112, 124), .5, .4)).at(T(WX, H / 2 + .1, .8))
    c = Mat((222, 74, 66), .6, .2); P = [(W / 2, 1.9, 1.2), (W / 2 + 1.0, 1.4, .5), (W / 2 + 1.35, -.4, .22), (W / 2 + .7, -1.6, .2), (W / 2 + .35, -.2, .25), (W / 2, 1.3, 1.2)]
    for a, q in zip(P, P[1:]): a, q = np.array(a), np.array(q); n = norm(np.cross(q - a, (0, 0, 1))) * .13; m.add([a - n, q - n, q + n, a + n] if np.cross(q - a, n)[2] > 0 else [a + n, q + n, q - n, a - n], (0, .2, 1), None, c)
    return m, [t]

def preview():                                      # for a look without the console
    s = build(); p = {n: g for n, g, *_ in s.parts}; out = []
    for h in (R('x', 24) @ R('y', -12), R('x', 20) @ R('y', 168)):
        q = T(0, .35, 0) @ h
        out.append([(p['BODY'], q), (p['GLASS'], q), (p['FLASH'], q), (p['KEY'], q @ T(KX, KY, D / 2 + .05)), (p['BUTTON'], q @ T(SX, H / 2 + .1, SZ)), (p['WHEEL'], q @ T(WX, WY, WZ)), (p['LAMP'], q @ T(PX, H / 2, PZ)),
                    (quad(1.36, .94, Mat((255, 255, 255), .7, tex=Tex(dial())), (17, 1, 34, 14)), q @ T(NX, H / 2 + .12, NZ) @ R('x', -90))])
    return out
