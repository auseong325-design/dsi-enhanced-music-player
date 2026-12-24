# The rainbow spring: 24 flat coils of plastic, here half as large as a real one so that all of its ways fit on the display. 1 unit = 1 cm.
# Real ones: 80 mm across, 65 mm closed, a band 7.3 x 1.6 mm, 38 coils of 2.42 g (table 1 of Holmes, Borum, Moore, Plaut and Dillard,
# "Equilibria and Instabilities of a Slinky", 2014, arXiv:1403.6809, plastic M2); sold ones 60 to 75 mm. On stairs it takes about half a
# second for each (Cunningham 1947; Longuet-Higgins 1954 measured 0.8). The stairs are a step chest: drawers under every step.
# The coils are drawn by the program (toys.twl/spring.c) from the thirteen rings that phys_spring.c moves; their picture is painted there too.
# Recordings (CC0, SOURCES.md): 398499 and 398497 plastic bricks, 252015 plastic ratchet, 272065 a thrown object.
from mold import *
from sound import *

DEEP, HIGH, FRONT, BACK, ROWS = 4.4, 2.2, 2.7, -2.8, 7      # one step, as in phys_spring.c
WOOD, DARK = (190, 130, 80), (108, 66, 42)
LABELS = ('양말', '엽서', '단추', '실')

def grain(d, box, base, seed, along=True):
    x0, y0, x1, y1 = box; r = random.Random(seed); a = [r.uniform(0, 6.28) for _ in range(4)]
    for y in range(y0, y1):
        for x in range(x0, x1):
            u, v = (x - x0, y - y0) if along else (y - y0, x - x0); s = math.sin(v * .9 + 1.6 * math.sin(u * .045 + a[0]) + a[1]) * .5 + math.sin(v * 2.3 + math.sin(u * .08 + a[2]) + a[3]) * .3; k = 1 + .055 * s
            d.point((x, y), fill=tuple(int(min(255, c * k)) for c in base))
def chest():
    im = Image.new('RGB', (128, 128), WOOD); d = ImageDraw.Draw(im); rnd = random.Random(4)
    for i in range(4):                              # four drawers, 64 x 32 dots each
        y = i * 32; grain(d, (0, y, 64, y + 32), tuple(int(c * .86) for c in WOOD), i + 2); grain(d, (3, y + 3, 61, y + 29), tuple(int(c * (1.02 + .02 * (i % 2))) for c in WOOD), i + 9)
        d.rectangle((2, y + 2, 61, y + 29), outline=(74, 44, 28)); d.line((3, y + 3, 60, y + 3), fill=(224, 170, 116)); d.line((3, y + 28, 60, y + 28), fill=(142, 92, 56)); d.line((0, y, 63, y), fill=(214, 158, 104)); d.line((0, y + 31, 63, y + 31), fill=(120, 76, 48))
        # a brass frame with a paper label, a round pull below it
        d.rectangle((17, y + 5, 46, y + 19), fill=(176, 136, 62)); d.rectangle((18, y + 6, 45, y + 18), fill=(244, 234, 202)); d.line((17, y + 5, 46, y + 5), fill=(240, 208, 120)); txt(d, 32, y + 6, LABELS[i], (64, 60, 84), 12, False, True)
        d.ellipse((27, y + 20, 36, y + 28), fill=(112, 82, 40)); d.ellipse((28, y + 20, 35, y + 26), fill=(222, 178, 86)); d.line((30, y + 21, 32, y + 21), fill=(255, 240, 190)); d.point((30, y + 22), fill=(255, 240, 190))
        for _ in range(4): x = rnd.randrange(5, 58); q = rnd.randrange(5, 27); d.line((x, y + q, x + rnd.randrange(2, 5), y + q), fill=(158, 104, 64)) if not 16 < x < 48 else None
    grain(d, (64, 0, 128, 80), (208, 150, 96), 21)      # a step from above, its edge worn pale
    for x in range(122, 128): d.line((x, 0, x, 79), fill=(int(214 + (x - 122) * 5), int(160 + (x - 122) * 6), int(108 + (x - 122) * 7)))
    for x, y, r in ((80, 20, 9), (84, 23, 8)): d.arc((x - r, y - r * .8, x + r, y + r * .8), 20, 300, fill=(188, 132, 82))                     # where a cup once stood
    for _ in range(12): x, y = rnd.randrange(68, 118), rnd.randrange(4, 76); d.line((x, y, x + rnd.randrange(3, 9), y + rnd.randrange(-1, 2)), fill=(226, 172, 118))
    grain(d, (64, 80, 128, 112), (150, 98, 60), 31)     # the side of a step
    d.line((64, 80, 127, 80), fill=(206, 152, 100)); d.line((64, 111, 127, 111), fill=(92, 56, 36))
    for y in range(112, 128):                           # wool of the mittens, eight stitches wide
        for x in range(64, 128):
            if x < 96: a, b = x % 4, (y + (1 if x % 4 in (1, 2) else 0)) % 3; k = .80 if b == 0 else 1.06 if a in (1, 2) and b == 1 else .96      # knitted
            else: k = .86 if x % 3 == 0 else 1
            d.point((x, y), fill=tuple(int(min(255, q * k)) for q in ((214, 70, 64) if x < 96 else (246, 240, 226))))
    return im

def build():
    s = Set('spring'); tc = Tex(chest()); s.texture(tc); pic = Mat((255, 255, 255), .6, .12, tex=tc); dim = Mat((255, 255, 255), .52, tex=tc); edge = Mat((222, 166, 112), .56, .2)
    # one step with its drawers; the step chest has four kinds of columns, so that no two neighbours look alike
    for k in range(4):
        m = Mesh(); X = DEEP
        m.flat([(0, 0, FRONT), (X, 0, FRONT), (X, 0, BACK), (0, 0, BACK)], pic, [(64.5, 79), (127.5, 79), (127.5, .5), (64.5, .5)])
        m.flat([(X, -HIGH, FRONT), (X, -HIGH, BACK), (X, 0, BACK), (X, 0, FRONT)], dim, [(64.5, 111.5), (127.5, 111.5), (127.5, 80.5), (64.5, 80.5)])
        r = 0
        while r < ROWS:                             # up to four drawers in one face: they lie one below the other in the picture
            a = (k * 3 + r) % 4; n = min(4 - a, ROWS - r); m.flat([(0, -HIGH * (r + n), FRONT), (X, -HIGH * (r + n), FRONT), (X, -HIGH * r, FRONT), (0, -HIGH * r, FRONT)], pic, [(.2, (a + n) * 32 - .2), (63.8, (a + n) * 32 - .2), (63.8, a * 32 + .2), (.2, a * 32 + .2)]); r += n
        e, F_ = .1, FRONT + .1                      # the worn edge of the board, in front and at the side
        m.flat([(0, -.16, F_), (X + e, -.16, F_), (X + e, 0, F_), (0, 0, F_)], edge); m.flat([(0, 0, F_), (X + e, 0, F_), (X + e, 0, FRONT), (0, 0, FRONT)], edge)
        m.flat([(X + e, -.16, F_), (X + e, -.16, BACK), (X + e, 0, BACK), (X + e, 0, F_)], edge); m.flat([(X, 0, FRONT), (X + e, 0, FRONT), (X + e, 0, BACK), (X, 0, BACK)], edge)
        s.part(f'STEP{k}', m)
    # a mitten, palm up, its middle at the origin where the coils lie; the arm comes from the right
    red, sleeve = Mat((255, 255, 255), .6, tex=tc), Mat((74, 96, 132), .55); m = Mesh(); N = 14
    def rim(i, k, y): t = 2 * math.pi * i / N; c, q = math.cos(t), math.sin(t); f = lambda v, p: math.copysign(abs(v) ** p, v); return np.array((-.35 + 2.35 * k * f(c, .8), y, -1.75 * k * f(q, .8))), norm(np.array((c, 0, -q * 1.3)))
    for i in range(N):
        for (k0, y0, n0), (k1, y1, n1) in (((.84, -.42, -.9), (1, .06, .1)), ((1, .06, .1), (.84, .47, 1.6))):
            q = [(i, k0, y0, n0), (i + 1, k0, y0, n0), (i + 1, k1, y1, n1), (i, k1, y1, n1)]; u = 65 + i % 7 * 4; v = lambda y: 120 - y * 8
            m.add([rim(a, k, y)[0] for a, k, y, _ in q], [norm(rim(a, k, y)[1] + (0, up, 0)) for a, k, y, up in q], [(u, v(y0)), (u + 4, v(y0)), (u + 4, v(y1)), (u, v(y1))], red)
    top = [rim(i, .84, .47)[0] for i in range(N)]
    for i in range(1, N - 2, 2): q = [top[0], top[i], top[i + 1], top[i + 2]]; m.add(q, np.array((0, 1., 0)), [(80 + p[0] * 5.5, 120 + p[2] * 4.2) for p in q], red)
    def oval(at, size, turn, n=8, rows=4):          # an egg with right normals
        M_ = T(*at) @ R('y', turn); o = Mesh()
        for p, nn, _, _ in ball(1, n, rows, red).f:
            w = np.array([norm(v / np.array(size)) for v in nn]); o.f.append(((p * size) @ M_[:3, :3].T + M_[:3, 3], w @ M_[:3, :3].T, np.array([(80 + p_[0] * 12, 120 + p_[1] * 5) for p_ in p]), red))
        return o
    m = m + oval((.35, .16, 1.75), (1.2, .46, .52), 24)
    ring = lambda x, r, i: (np.array((x, -.02 + .60 * r * math.sin(2 * math.pi * i / 10), r * math.cos(2 * math.pi * i / 10))), np.array((0, 1.5 * math.sin(2 * math.pi * i / 10), math.cos(2 * math.pi * i / 10))))
    for x0, r0, x1, r1, mt_ in ((1.75, 1.12, 2.0, 1.34, red), (2.0, 1.34, 2.9, 1.34, red), (2.9, 1.34, 3.1, 1.05, red), (3.0, 1.08, 6.2, 1.2, sleeve)):       # the cuff with its ribs; the sleeve
        for i in range(10): q = [ring(x0, r0, i), ring(x1, r1, i), ring(x1, r1, i + 1), ring(x0, r0, i + 1)]; u = 97 + i % 5 * 6; m.add([p for p, _ in q], [norm(n_) for _, n_ in q], None if mt_ is sleeve else [(u + 6, 114), (u + 6, 126), (u, 126), (u, 114)], mt_)
    s.part('MITTEN', m); s.image('SHADE', __import__('art').SHADE)
    p = Paint(64, 16); p.tag = 'BAND'; s.image('BAND', p)
    for k, v in (('DEEP', DEEP), ('HIGH', HIGH)): s.const(k, v)
    hue = lambda i: tuple(int(255 * c) for c in __import__('colorsys').hsv_to_rgb(i / 16, .70 - .08 * math.cos(i / 16 * 6.28 * 2), .97))
    s.table('uint16_t', 'rainbow', [c15(hue(i)) for i in range(16)]); return s

LIMIT = dict(polys=1000)

def tail(x, a, z): n = min(len(x), int(z / 1000 * RATE)); q = int(a / 1000 * RATE); return x[:n] * np.r_[np.ones(q), np.linspace(1, 0, n - q) ** 1.5]
def coil(k, soft=0): return modes(26, (2380 * k, 1, 6 - soft), (3710 * k, .62, 4.5 - soft), (5240 * k, .3 / (1 + soft), 3), (1190 * k, .5, 9), (690 * k, .32, 12))      # two plastic bands of 1.6 mm meet: short, bright, a little body
def sounds(b):
    brick = [cut(F + '398499.wav', a, a + .03, b=.012) for a in (1.21, 1.28, 2.42, .21)] + [cut(F + '398497.wav', a, a + .03, b=.012) for a in (1.03, 1.12, 1.20)]; rat = [cut(F + '252015.wav', a, a + .03, b=.012) for a in (.281, .355, .511, .621, .74)]
    # two coils each time: the second one follows after two to five milliseconds
    def clack(i, k, g): q = mix((bp(pitch(brick[i % 7], 1.15 * k), 900, 9000), .55, 0), (coil(k), 1, .0003), (bp(pitch(rat[i % 5], 1.3 * k), 1200, 9000), .4, g), (coil(k * 1.04), .75, g)); return tail(q, 14, 29)
    b.group('CLACK', 84, *[clack(i, k, g) for i, (k, g) in enumerate(((1, .0031), (1.06, .0042), (.95, .0024), (1.11, .0037), (.9, .0048), (1.03, .0028), (.98, .0053), (1.15, .0034)))])
    def tick(i, k): return tail(lp(mix((bp(pitch(brick[(i + 3) % 7], k), 700, 6000), .4, 0), (coil(k, 2), 1, .0002)), 6500), 4, 16)
    b.group('TICK', 50, *[tick(i, k) for i, k in enumerate((1, 1.08, .93, 1.15, .97, 1.04))])
    thud = [cut(F + '272065.wav', a, a + .08, b=.04) for a in (.258, .505, .597)]
    def land(i, k, wood): return tail(lp(mix((modes(80, (wood * k, 1, 34), (wood * 2.3 * k, .55, 20), (wood * 4.6 * k, .25, 10)), 1, 0), (lp(pitch(thud[i % 3], k), 2600), .6, 0), (coil(k * .9), .55, .001), (coil(k), .35, .007)), 6500), 40, 75)
    b.group('LAND', 96, *[land(i, k, 168) for i, k in enumerate((1, 1.07, .94, 1.03))])          # on the desk
    b.group('STEP', 100, *[land(i, k, 262) for i, k in enumerate((1, 1.06, .93, 1.10))])         # on a box of thin boards
    b.group('PALM', 70, *[lp(mix((modes(46, (128 * k, 1, 22), (240 * k, .4, 12)), 1, 0), (coil(k * .8, 1), .4, .001)), 2600) for k in (1, 1.09, .93, 1.04)])
    b.group('GRAB', 44, *[mix((tick(i, k), 1, 0), (tick(i + 2, k * 1.05), .7, .011), (bp(noise(24, 5 + i), 1500, 5000) * np.hanning(int(.024 * RATE)), .10, 0)) for i, k in enumerate((.9, .97, 1.03, 1.1))])

FORM = dict(scale=.42, r=1.25, half=.75, heavy=.7, tall=1.0)
def mini():                                         # closed, on its side, bent a little
    import colorsys
    im = Image.new('RGB', (64, 32)); d = ImageDraw.Draw(im)
    for x in range(64):
        for y in range(32): v = (.99, .86, .52)[x % 3]; d.point((x, y), fill=tuple(int(255 * c * v) for c in colorsys.hsv_to_rgb(y / 32, .70, 1)))
    t = Tex(im); band = Mat((255, 255, 255), .62, .2, tex=t); inner = Mat((190, 176, 150), .5, both=True); m = Mesh(); n, k = 6, 10; R0 = 2.3
    def at(i): a = math.radians(-34 + 68 * i / n); return np.array((6.2 * math.sin(a), 6.2 * math.cos(a) - 5.6, 0)), np.array((math.cos(a), -math.sin(a), 0)), np.array((math.sin(a), math.cos(a), 0))
    def p(i, j, r): c, ax, nn = at(i); b_ = 2 * math.pi * j / k; o = nn * math.cos(b_) + np.array((0, 0, 1.)) * math.sin(b_); return c + o * r + (0, 0, R0), o
    for i in range(n):
        for j in range(k): q = [p(i, j, R0), p(i + 1, j, R0), p(i + 1, j + 1, R0), p(i, j + 1, R0)]; m.add([a for a, _ in q][::-1], [o for _, o in q][::-1], [(i * 10.5, j * 3.2), ((i + 1) * 10.5, j * 3.2), ((i + 1) * 10.5, j * 3.2 + 3.1), (i * 10.5, j * 3.2 + 3.1)][::-1], band)
    for e, sg in ((0, -1), (n, 1)):
        ax = at(e)[1] * sg
        for j in range(k): q = [p(e, j, R0)[0], p(e, j + 1, R0)[0], p(e, j + 1, R0 * .78)[0], p(e, j, R0 * .78)[0]]; u = [(1, j * 3.2), (1, j * 3.2 + 3.1), (.2, j * 3.2 + 3.1), (.2, j * 3.2)]; m.add(q[::sg], ax, u[::sg], band)
        for j in range(0, k, 2): m.add([p(e, j, R0 * .78)[0], p(e, j + 1, R0 * .78)[0], p(e, j + 2, R0 * .78)[0], at(e)[0] - ax * .5 + (0, 0, R0)], ax, None, Mat((66, 52, 48), .5, both=True))
    return m, [t]
