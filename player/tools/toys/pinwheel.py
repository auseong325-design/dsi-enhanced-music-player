# A paper pinwheel. A quarter of a 15 cm sheet of coloured paper = 7.5 cm square, about 75 g/m2 = 0.42 g; cut from the
# corners towards the middle, every second point rolled over to the pin. Half the diagonal is 5.30 cm: that is the
# radius of the wheel. A round stick of 5 mm or a drinking straw of 6 mm, a pin with a bead of 8 mm.
# Paper can bend but not stretch, so a rolled point is a cylinder: one curve, solved below, drawn by the program.
# Recordings (public domain): "Old book.ogg" (cori), "Windy breath.ogg" (stilgar), pdsounds.org by way of Wikimedia Commons.
from scipy.optimize import fsolve
from mold import *
from sound import *

L = 7.5 / 2 ** .5; HUB = .55; N = 13; K = 11.3      # points of the curve; texels per cm (the display shows about 12.6)
def curve(s1, power=1.0, n=N):
    """The rolled point from the pin outwards and back over it: x, z and the normal of the printed side at n places."""
    q = np.linspace(0, L, 400)
    def run(p):
        s0, turn = p; t = np.clip((q - s0) / (s1 - s0), 0, 1); a = turn * (t * t * (3 - 2 * t)) ** power
        dx, dz = np.cos(a), np.sin(a); h = q[1]; x = np.concatenate([[0], np.cumsum((dx[1:] + dx[:-1]) / 2 * h)]); z = np.concatenate([[0], np.cumsum((dz[1:] + dz[:-1]) / 2 * h)]); return x, z, a
    s0, turn = fsolve(lambda p: (run(p)[0][-1], run(p)[1][-1] - HUB), (1.2, 3.4)); x, z, a = run((s0, turn)); i = np.linspace(0, 399, n).round().astype(int)
    return np.stack([q[i], x[i], z[i], -np.sin(a[i]), np.cos(a[i])], 1), (s0, turn)
REST, FULL = curve(4.6), curve(4.0)                 # as folded; pressed together by a fast turn

# ---------------------------------------------------------------- printed paper
COLOURS = dict(red=(224, 70, 66), yellow=(248, 204, 74), blue=(66, 150, 204), green=(112, 182, 96), cream=(250, 242, 222), pink=(244, 156, 170), navy=(52, 78, 140), mint=(158, 216, 196))
def tone(c, k): return tuple(int(min(255, max(0, v * k))) for v in c)
def paint(front, back, seed):
    """One vane, both sides in one picture of 64 x 64: the printed side from the left lower corner, the other from the right upper.
    front, back: colour(u, v) in centimetres from the middle: u towards the rolled point, v towards the flat one."""
    im = Image.new('RGB', (64, 64)); p = im.load(); rnd = np.random.default_rng(seed); grain = rnd.normal(0, 1, (64, 64)); grain = (grain + np.roll(grain, 1, 0) + np.roll(grain, 1, 1)) / 2
    for ty in range(64):
        for tx in range(64):
            one = tx + ty <= 63; u, v = ((tx - 1) / K, (ty - 1) / K) if one else ((63 - tx - 1) / K, (63 - ty - 1) / K); u, v = max(0, u), max(0, v)
            c = np.array((front if one else back)(u, v), float); k = 1 + grain[ty, tx] * .012
            edge = L - u - v                        # what the scissors left: the white core of the paper
            if edge < .12: c = c * .35 + np.array((252, 250, 242)) * .65
            if one:
                near = max(0, 1 - max(u - 1.6, 0) / .8) * max(0, 1 - max(v - .9, 0) / 1.5); k *= 1 - .30 * near        # the shadow under the rolled point
            else: k *= 1 - .10 * max(0, 1 - u / 1.4)
            for r, a, w in ((2.75, .05, .07), (3.1, -.045, .06)): k += a * max(0, 1 - abs(u + v * .06 - r) / w)      # creases where fingers held it
            d = abs(v * .8 - u * .35 - .5) ; k += (.04 if u + v < 2.2 else 0) * max(0, 1 - d / .06)
            rr = math.hypot(u, v); k *= 1 - .16 * max(0, 1 - rr / .5) + .05 * math.exp(-((rr - .75) / .12) ** 2)     # pressed in round the pin
            p[tx, ty] = tone(c, k)
    return im
def plain(c): return lambda u, v: c
def on(u): return int(round(u * K))                 # whole dots of the picture: a print stays even
def dots(ground, ink, step=10):
    def f(u, v):
        a, b = on(u) + 2, on(v) + 2; odd = (a // (step // 2) + b // (step // 2)) & 1; i, j = a % (step // 2), b % (step // 2)
        return ink if not odd and i < 4 and j < 4 and (i, j) not in ((0, 0), (0, 3), (3, 0), (3, 3)) else ground
    return f
def stripes(ground, ink, step=9, w=4): return lambda u, v: ink if (on(u) + on(v)) % step < w else ground
def check(ground, a, step=6):
    mid = tuple((np.array(ground) + a) / 2)
    return lambda u, v: (ground, mid, a)[(on(u) // step & 1) + (on(v) // step & 1)]
C = COLOURS
PAPERS = [('FOUR', [paint(plain(C[k]), dots(tuple(int(v * .55 + 112) for v in C[k]), (253, 250, 240)), i) for i, k in enumerate(('red', 'yellow', 'blue', 'green'))]),
          ('DOTS', [paint(plain((214, 58, 60)), dots(C['cream'], (222, 74, 72)), 7)]),
          ('LINES', [paint(plain((62, 126, 188)), stripes((246, 244, 234), (92, 156, 206)), 8)]),
          ('CHECK', [paint(plain((250, 206, 84)), check((252, 246, 226), np.array((238, 150, 84))), 9)])]

def seen(papers, size=176):
    """The resting wheel from the front, drawn here once: its colour and how much of the ring it covers, by radius. For the blur."""
    pts, _ = REST; zb = np.full((size, size), -9.); img = np.zeros((size, size, 4)); s = size / 2 / (L + .1); fine, _ = curve(4.6, n=120); im = [np.array(t).astype(float) for t in papers]
    for k in range(4):
        a = k * math.pi / 2; t = im[k % len(im)]
        for u, x, z, nx, nz in fine:
            for v in np.arange(0, L - u, .03):
                X, Y = x * math.cos(a) - v * math.sin(a), x * math.sin(a) + v * math.cos(a); i, j = int(size / 2 + X * s), int(size / 2 - Y * s)
                if z > zb[j, i]:
                    zb[j, i] = z; tx, ty = (1 + u * K, 1 + v * K) if nz > 0 else (62 - u * K, 62 - v * K); light = .84 + .30 * abs(nz) * (1 if nz > 0 else .96)
                    img[j, i] = (*(t[int(min(63, ty)), int(min(63, tx))] * light), 1)
    y, x = np.mgrid[:size, :size]; r = np.hypot(x - size / 2 + .5, y - size / 2 + .5) / s; out = Image.new('RGBA', (32, 8)); q = out.load()
    for i in range(32):
        w = np.exp(-((r - i * L / 31) / .55) ** 2 / 2); cover = (img[:, :, 3] * w).sum() / w.sum(); c = (img[:, :, :3] * w[:, :, None]).sum((0, 1)) / (img[:, :, 3] * w).sum()
        for j in range(8): q[i, j] = (*(int(min(255, v)) for v in c), int(235 * cover * min(1, (31 - i) / 5)))      # softened: no eye sees an edge in it
    return out

def rod(r, y0, y1, k, mat, turns=0):
    """A round stick along y with a picture round it: 64 dots of it are 5.3 cm, then it begins again."""
    m = Mesh(); n = math.ceil((y1 - y0) / 5.3)
    for i in range(n):
        a, b = y0 + i * 5.3, min(y1, y0 + (i + 1) * 5.3); v = (b - a) / 5.3 * 64
        for j in range(k):
            p, q = (2 * math.pi * (j + e) / k for e in (0, 1)); f = lambda t, y: ((r * math.sin(t), y, r * math.cos(t)), (math.sin(t), 0, math.cos(t)))
            c = [f(p, a), f(q, a), f(q, b), f(p, b)]; m.add([x[0] for x in c], [x[1] for x in c], [(j * 16 / k, v), ((j + 1) * 16 / k, v), ((j + 1) * 16 / k, 0), (j * 16 / k, 0)], mat)
    return m
def stick_pictures():
    wood = Image.new('RGB', (16, 64)); p = wood.load(); rnd = np.random.default_rng(4); lines = [(rnd.random() * 16, .6 + rnd.random(), .05 + .07 * rnd.random()) for _ in range(6)]
    for y in range(64):
        for x in range(16):
            k = 1 + .015 * rnd.normal()
            for at, w, d in lines: q = abs((x - at - .8 * math.sin(y * 2 * math.pi / 64 + at)) % 16); k -= d * max(0, 1 - min(q, 16 - q) / w)
            p[x, y] = tone((226, 194, 146), k)
    straw = Image.new('RGB', (16, 64)); p = straw.load()
    for y in range(64):
        for x in range(16): t = (y + x * 2) % 32; p[x, y] = (232, 92, 92) if t < 9 else (250, 248, 242) if t != 9 else (240, 180, 176)
    return wood, straw

def soft_shadow():
    # Thin paper high above the table: no hard edge, darkest where the points come together.
    im = Image.new('RGBA', (64, 64)); p = im.load()
    for y in range(64):
        for x in range(64): r = min(1, math.hypot(x - 31.5, y - 31.5) / 31.5); p[x, y] = (12, 18, 28, int(104 * (.5 + .5 * math.cos(math.pi * r)) ** .8))
    return im
def build():
    s = Set('pinwheel')
    for name, papers in PAPERS:
        for i, im in enumerate(papers): s.image(f'{name}{i}', Tex(im))
        s.image(f'{name}_BLUR', Tex(seen(papers), 'a5i3'))
    for tag, (c, _) in (('rest', REST), ('full', FULL)):    # 1/2048 cm, normals in 1/511
        s.table('struct { int16_t at[5]; }', tag, ['{{' + ', '.join(str(int(round(v * k))) for v, k in zip(r, (2048, 2048, 2048, 511, 511))) + '}}' for r in c])
    # The stick: its middle is 0.85 behind the paper; the pin goes through it.
    wood, straw = (Tex(t) for t in stick_pictures()); s.texture(wood, straw); wm, sm = Mat((255, 255, 255), .52, .15, tex=wood), Mat((255, 255, 255), .55, .4, tex=straw, gloss=5); end = Mat((214, 178, 128), .55); hole = Mat((120, 60, 60), .5)
    z = -.95; top = .62; low = -15.2
    s.part('WOOD', (rod(.25, low, top, 8, wm) + lathe([(.25, top), (.19, top + .06), (0, top + .06)], 8, end) + lathe([(0, low), (.25, low)], 8, end)).at(T(0, 0, z)))
    s.part('STRAW', (rod(.30, low, top, 10, sm) + lathe([(.30, top), (.25, top), (.25, top), (.25, top - .5), (0, top - .5)], 10, hole) + lathe([(0, low + .3), (.25, low), (.30, low)], 10, hole)).at(T(0, 0, z)))
    bead = Mat((250, 248, 238), .62, .5, gloss=12); small = Mat((228, 88, 84), .5, .4, gloss=7)
    s.part('PIN', lathe([(.045, -1.36), (.045, 1.0)], 5, steel).at(R('x', 90)) + ball(.40, 12, 6, bead).at(T(0, 0, 1.12) @ R('x', 90)))
    s.part('SPACER', ball(.24, 8, 4, small, .8).at(T(0, 0, -.44) @ R('x', 90)))
    dark = Tex(soft_shadow(), 'a5i3'); s.texture(dark); s.part('SHADOW', quad(16, 16, Mat((255, 255, 255), tex=dark, order=1, light=False), (0, 0, 64, 64)), True)
    bar = Mat((255, 255, 255), tex=dark, order=1, light=False); s.part('SHADOW_STICK', quad(2.0, 17, bar, (0, 31, 64, 32)), True)
    s.const('POINTS', N); s.const('R', L); s.const('HUB', HUB); s.const('PAPERS', len(PAPERS))
    return s

def sounds(b):
    O = SRC + '/new/'; bk, br = O + 'book.wav', O + 'breath.wav'
    # Single leaves flicked with a thumb. A vane of 1/20 the weight is all rustle: the thump of the book goes out.
    leaf = [hp(cut(bk, a - .004, a + .052, b=.03), 850, 3) for a in (3.560, 3.675, 3.819, 4.334, 4.431, 4.515, 4.709, 4.931)]
    b.group('FLAP', 34, *[decay(lp(x, 9500), 34, .006) for x in leaf[:6]])
    b.group('SLAP', 74, *[mix((hp(cut(bk, a - .003, a + .075, b=.04), 480, 2), 1, 0), (leaf[i], .4, .004)) for i, a in enumerate((11.62, 11.80, 12.03, 12.21, 5.292))])
    # Many a second run together into a whirr: 12 flaps in 0.4 s, going round.
    n = int(.4 * RATE); o = np.zeros(n + int(.08 * RATE)); rnd = np.random.default_rng(3)
    for i in range(12): x = decay(leaf[i * 5 % 8], 20, .005); at = int(i * n / 12 + rnd.normal() * 30) % n; o[at:at + len(x)] += unit(x) * (1 + .15 * rnd.normal())
    o[:len(o) - n] += o[n:]; b.group('WHIRR', 30, o[:n], loop=True)
    air = bp(cut(br, 6.0, 7.1), 260, 3400) + .25 * bp(noise(1100, 5), 300, 1800) * .05; air = air / (lp(np.abs(air), 6) + np.abs(air).mean() * .3); b.group('WHOOSH', 26, around(air[2000:int(.9 * RATE)], 160), loop=True)
    # The bead and the wheel tap on the pin: wood and plastic of a gram, over in 10 ms.
    tap = [cut(F + '398499.wav', a, a + .022, b=.012) for a in (1.21, 1.28, 2.42, .21)]
    b.group('TICK', 40, *[decay(mix((hp(pitch(t, 1.5), 1400), .5, 0), (modes(26, (3300 * k, 1, 8), (5100 * k, .5, 6), (2050 * k, .45, 9)), 1, .0003)), 14) for t, k in zip(tap * 2, (1, 1.1, .93, 1.17, .97))])
    # Paper between the fingers.
    b.group('PAPER', 46, *[hp(cut(bk, a, a + d, a=.004, b=.05), 600) for a, d in ((10.10, .16), (10.62, .14), (11.02, .17), (12.30, .15))])

FORM = dict(scale=.34, r=1.1, half=1.75, heavy=.12, tall=.45, soft=True)
def mini():
    big = Image.new('RGB', (64, 64))
    for i, im in enumerate(PAPERS[0][1]): big.paste(im.resize((32, 32), Image.BOX), (i % 2 * 32, i // 2 * 32))
    t = Tex(big); pm = Mat((255, 255, 255), .62, tex=t); c, _ = curve(4.6, n=6); m = Mesh()
    for k in range(4):
        ox, oy = k % 2 * 32, k // 2 * 32; vane = Mesh()
        for one in (True, False):
            uv = (lambda r, v: (ox + (1 + r[0] * K) / 2, oy + (1 + v * K) / 2)) if one else (lambda r, v: (ox + (62 - r[0] * K) / 2, oy + (62 - v * K) / 2)); sg = 1 if one else -1
            for a, b in zip(c, c[1:]):
                q = [(a, 0), (b, 0), (b, L - b[0]), (a, L - a[0])]
                if L - b[0] < 1e-6: del q[2]
                q = q[::sg]; vane.add([(r[1], v, r[2]) for r, v in q], [(r[3] * sg, 0, r[4] * sg) for r, v in q], [uv(r, v) for r, v in q], pm)
        m = m + vane.at(R('z', 90 * k + 12))
    stick = lathe([(.25, -13.5), (.25, .6)], 5, Mat((226, 194, 146), .55)).at(T(0, 0, .28) @ R('z', 90)); bead = ball(.4, 6, 3, Mat((250, 248, 238), .65)).at(T(0, 0, 1.6) @ R('x', 90))
    return (m.at(T(0, 0, .55)) + stick + bead).at(T(-5.2, 0, 0)), [t]
