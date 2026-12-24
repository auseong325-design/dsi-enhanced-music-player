# A snow globe, 60 mm of glass on a turned foot of 63 mm, 76 mm high, with a wind-up movement of eighteen teeth in the
# foot: one turn of the key plays for about half a minute, five and a half turns fill it. The size, the sinking speed of
# the snow (3 to 8 mm/s) and the sound of the water were measured for the first version, Toys.md chapter 12.
# Water and glass make a lens: what stands inside looks a good tenth larger across (toys.twl/globe.c does that).
# Recordings (tools/toys/SOURCES.md): 386432 386427 water, 427389 51038 glass, 336608 414260 winding, 157263 a comb, 248046.
# Tunes: Stille Nacht (Gruber, 1818), Jingle Bells (Pierpont, 1857), our own setting for eighteen teeth.
import types
from mold import *
from sound import *

SILENT = '0,-12 0,7 4,0 6,9 8,7 12,-12 12,4 16,0 24,-12 24,7 28,0 30,9 32,7 36,-12 36,4 40,0 48,-5 48,14 52,-1 56,14 60,-5 60,11 64,-1 72,-12 72,12 76,0 80,12 84,-12 84,7 88,0 96,-7 96,9 100,0 104,9 108,-7 108,12 112,0 114,11 116,9 120,-12 120,7 124,0 126,9 128,7 132,-12 132,4 136,0 144,-7 144,9 148,0 152,9 156,-7 156,12 160,0 162,11 164,9 168,-12 168,7 172,0 174,9 176,7 180,-12 180,4 184,0 192,-5 192,14 196,-1 200,14 204,-5 204,17 208,-1 210,14 212,11 216,-12 216,12 220,0 228,-12 228,16 232,0 240,-12 240,12 244,0 246,7 248,4 252,-5 252,7 256,-1 258,5 260,2 264,-12 264,0'
BELLS = '0,-12 0,4 4,4 8,-5 8,4 16,-12 16,4 20,4 24,-5 24,4 32,-12 32,4 36,7 40,-5 40,0 46,2 48,-12 48,4 56,-5 64,-7 64,5 68,5 72,-7 72,5 78,5 80,-12 80,5 84,4 88,-12 88,4 94,4 96,-5 96,4 100,2 104,-5 104,2 108,4 112,-5 112,2 120,-5 120,7 128,-12 128,4 132,4 136,-5 136,4 144,-12 144,4 148,4 152,-5 152,4 160,-12 160,4 164,7 168,-5 168,0 174,2 176,-12 176,4 184,-5 192,-7 192,5 196,5 200,-7 200,5 206,5 208,-12 208,5 212,4 216,-12 216,4 222,4 224,-5 224,7 228,7 232,-5 232,5 236,2 240,-12 240,0'
notes = lambda t: [tuple(int(v) for v in n.split(',')) for n in t.split()]

def turned(profile, n, mat, height):
    """A lathe with a picture round it: 64 dots for a quarter, v by the way along the profile."""
    m = Mesh(); P = [np.array(p, float) for p in profile]; way = np.concatenate([[0], np.cumsum([np.linalg.norm(b - a) for a, b in zip(P, P[1:])])]); way = height * (1 - way / way[-1]); fn = [norm(np.array(((b - a)[1], -(b - a)[0]))) for a, b in zip(P, P[1:])]
    for i, (a, b) in enumerate(zip(P, P[1:])):
        if np.allclose(a, b): continue
        lo = fn[i] if i == 0 or np.allclose(P[i - 1], a) else norm(fn[i] + fn[i - 1]); hi = fn[i] if i == len(fn) - 1 or np.allclose(P[i + 2], b) else norm(fn[i] + fn[i + 1])
        for k in range(n):
            t = [2 * math.pi * (k + e) / n for e in (0, 1)]; u0 = k % (n // 4) * 256 / n; u = (u0, u0 + 256 / n); f = lambda p, nr, a: ((p[0] * math.sin(a), p[1], p[0] * math.cos(a)), (nr[0] * math.sin(a), nr[1], nr[0] * math.cos(a)))
            q = [f(a, lo, t[0]), f(a, lo, t[1]), f(b, hi, t[1]), f(b, hi, t[0])]; m.add([x[0] for x in q], [x[1] for x in q], [(u[0], way[i]), (u[1], way[i]), (u[1], way[i + 1]), (u[0], way[i + 1])], mat)
    return m
def wood_picture():
    im = Image.new('RGB', (64, 32)); p = im.load(); rnd = np.random.default_rng(11)
    rings = [(rnd.random() * 34 - 1, .5 + rnd.random() * .8, .06 + rnd.random() * .10, rnd.random() * 6.28, .5 + rnd.random() * 1.6) for _ in range(15)]
    for y in range(32):
        for x in range(64):
            k = 1.0 + .012 * rnd.normal(); w = 2 * math.pi * x / 64
            for at, wide, deep, ph, amp in rings: k -= deep * max(0, 1 - abs(y - at - amp * math.sin(w + ph) - .5 * math.sin(2 * w + ph * 2)) / wide)
            k *= 1 - .35 * (y in (9, 20)) + .10 * (y in (10, 21)) - .10 * max(0, (y - 27) / 5)            # two grooves of the lathe, dust at the bottom
            p[x, y] = tuple(int(max(0, min(255, c * k))) for c in (166, 88, 58))
    for x, y in ((12, 15), (13, 15), (14, 16), (40, 25), (41, 24), (55, 5)): p[x, y] = (196, 122, 86)       # knocks
    return im
def plate_picture():
    im = Image.new('RGB', (64, 16), (222, 178, 92)); d = ImageDraw.Draw(im)
    for y in range(16): d.line((0, y, 63, y), fill=tuple(int(c * (1.05 - .012 * y + (.03 if y % 3 == 0 else 0))) for c in (214, 170, 86)))
    d.rectangle((0, 0, 63, 15), outline=(150, 104, 40)); txt(d, 32, 1, '첫눈 2007', (84, 50, 18), mid=True)
    for x, y in ((1, 1), (62, 1), (1, 14), (62, 14)): d.point((x, y), (120, 84, 34))
    return im
def label_picture():
    im = Image.new('RGB', (64, 16), (238, 228, 200)); d = ImageDraw.Draw(im); txt(d, 1, 1, '오르골', (92, 60, 50)); txt(d, 38, 1, '18음', (92, 60, 50)); d.point((6, 13), (206, 190, 160)); d.point((51, 3), (206, 190, 160)); return im
def front_picture():
    # The front of the house, 32 x 32 for 1.5 x 1.6 cm: boards, a door with a wreath, a window with a cross
    im = Image.new('RGB', (32, 32), (222, 110, 80)); d = ImageDraw.Draw(im)
    for y in range(0, 32, 4): d.line((0, y, 31, y), fill=(200, 94, 68))
    d.rectangle((6, 13, 14, 31), fill=(98, 56, 40)); d.rectangle((7, 14, 13, 31), fill=(124, 72, 48)); d.rectangle((8, 16, 12, 20), fill=(60, 116, 74)); d.rectangle((9, 17, 11, 19), fill=(124, 72, 48)); d.point((10, 20), (214, 60, 56)); d.point((12, 24), (232, 196, 96))
    d.rectangle((4, 11, 16, 12), fill=(248, 250, 255)); d.rectangle((18, 23, 29, 24), fill=(248, 250, 255))
    return im

def build():
    s = Set('globe'); tw, tp, tl, tf = Tex(wood_picture()), Tex(plate_picture()), Tex(label_picture()), Tex(front_picture()); s.texture(tw, tp, tl, tf)
    wood = Mat((255, 255, 255), .5, .3, tex=tw, gloss=6); snow = Mat((244, 248, 255), .74); plate = Mat((255, 255, 255), .6, .4, tex=tp, gloss=9); felt = Mat((44, 92, 72), .6)
    prof = [(2.72, -4.6), (3.06, -4.52), (3.15, -4.3), (3.15, -4.3), (2.98, -4.06), (2.86, -3.5), (2.62, -2.94), (2.62, -2.94), (2.58, -2.74), (2.36, -2.58), (2.1, -2.56)]
    m = turned(prof, 16, wood, 31.5); pm = Mesh(); lo, hi = (3.02, -4.10), (2.81, -3.14)
    for i in range(6):                              # bent brass, turned to the eye; its dots are even as seen from there, so the letters stay whole
        x = [-1.76 + 3.52 * (i + e) / 6 for e in (0, 1)]; a, b = (math.asin(v / 2.93) for v in x); f = lambda p, a: (p[0] * math.sin(a), p[1], p[0] * math.cos(a)); n = lambda a: (math.sin(a), .23, math.cos(a)); u, v = 2 + 60 * i / 6, 2 + 60 * (i + 1) / 6
        pm.add([f(lo, a), f(lo, b), f(hi, b), f(hi, a)], [n(a), n(b), n(b), n(a)], [(u, 15.9), (v, 15.9), (v, .1), (u, .1)], plate)
    pm = pm.at(R('y', 12))
    m = m + pm + disc(0, 2.72, 16, felt).at(T(0, -4.6, 0) @ R('x', 90)) + quad(3.6, 1.0, Mat((255, 255, 255), .62, tex=tl), (0, 0, 64, 16)).at(T(.27, -4.65, 1.4) @ R('x', 90) @ R('z', -11)); s.part('BASE', m)
    s.part('SNOW', lathe([(2.12, -2.56), (2.42, -2.15), (2.36, -2.08), (1.7, -1.93), (.9, -1.75), (0, -1.68)], 14, snow), True)

    # ---- What stands inside. It turns slowly with the movement.
    wall, roof, lit = Mat((222, 110, 80), .55), Mat((248, 250, 255), .76, both=True), tagged(Mat((255, 224, 130), .9, emit=.4), 'WINDOW'); under = Mat((150, 84, 62), .5); front = Mat((255, 255, 255), .58, tex=tf)
    g = Mesh(); W, H, D, e = .75, .56, .6, .92
    for q in ([(W, -H, D), (W, -H, -D), (W, H, -D), (W, H, D)], [(-W, -H, -D), (-W, -H, D), (-W, H, D), (-W, H, -D)], [(W, -H, -D), (-W, -H, -D), (-W, H, -D), (W, H, -D)]): g.flat(q, wall)
    g.add([(-W, -H, D), (W, -H, D), (W, H, D), (-W, H, D)], (0, 0, 1), [(0, 32), (32, 32), (32, 8), (0, 8)], front)
    y, r = H - .04, .86
    for z in (1, -1):
        t = .10; a = [(-e, y, .80 * z), (e, y, .80 * z), (e, y + r, 0), (-e, y + r, 0)]; g.flat(a[::z], roof); g.flat([(p[0], p[1] - t, p[2]) for p in a][::-z], under); g.flat([(-e, y - t, .80 * z), (e, y - t, .80 * z), (e, y, .80 * z), (-e, y, .80 * z)][::z], roof)
    for x in (1, -1): g.flat([(W * x, H, .6), (W * x, H, -.6), (W * x, H + .70, 0)][::x], wall); g.flat([(e * x, y, .8), (e * x, y - .10, .8), (e * x, y + r - .10, 0), (e * x, y + r, 0)][::x], roof); g.flat([(e * x, y, -.8), (e * x, y + r, 0), (e * x, y + r - .10, 0), (e * x, y - .10, -.8)][::x], roof)
    g = g + box(.30, .62, .30, wall, .02).at(T(.36, 1.18, -.18)) + box(.38, .12, .38, snow, .03).at(T(.36, 1.52, -.18)) + quad(.46, .40, lit).at(T(.36, -.02, .606)); bar = Mat((248, 250, 255), .7); g = g + quad(.05, .40, bar).at(T(.36, -.02, .612)) + quad(.46, .05, bar).at(T(.36, -.02, .612))
    s.part('HOUSE', g.at(T(-.5, -1.22, -.22) @ R('y', 20)), True)
    pine, dark, trunk = Mat((58, 128, 94), .5), Mat((32, 78, 60), .5), Mat((108, 72, 48), .5)
    def tree(x, z, k, turn):
        t = lathe([(.1, 0), (.1, .4)], 5, trunk)
        for i in range(3):
            q = lathe([(0, .34 + i * .42), (.64 - i * .14, .28 + i * .42), (.64 - i * .14, .28 + i * .42), (.30 - i * .06, .66 + i * .42), (.30 - i * .06, .66 + i * .42), (.03, 1.02 + i * .42)], 7, pine, mats=[dark, dark, pine, pine, pine if i < 2 else snow]); t = t + q
        for i in range(3):                          # snow that stayed on the branches, not all round
            for j in (0, 2, 5):
                a, b = (math.radians(360 / 7 * (j + i) + f) for f in (4, 47)); r0, r1, y0, y1 = .645 - i * .14, .46 - i * .10, .29 + i * .42, .48 + i * .42; f = lambda a, r, y: ((r + .012) * math.sin(a), y + .012, (r + .012) * math.cos(a)); n = lambda a: (math.sin(a) * .7, .7, math.cos(a) * .7)
                t.add([f(a, r0, y0), f(b, r0, y0), f(b, r1, y1), f(a, r1, y1)], [n(a), n(b), n(b), n(a)], None, snow)
        return t.at(T(x, -1.86, z) @ R('y', turn), k)
    s.part('TREES', tree(1.28, -.35, 1.25, 10) + tree(-1.62, -.55, 1.0, 30) + tree(1.38, .72, .72, 0), True)
    coal, carrot, scarf = Mat((44, 42, 48), .5, .3), Mat((240, 138, 60), .6), Mat((206, 62, 62), .55); white = Mat((236, 242, 252), .72); f = Mesh()
    f = f + ball(.36, 8, 5, white, .92, lo=-60).at(T(0, .22, 0)) + ball(.25, 8, 5, white, .95).at(T(0, .70, 0)) + lathe([(.19, .50), (.245, .555), (.20, .61)], 8, scarf) + cube(.10, .26, .05, scarf).at(T(.13, .42, .25) @ R('z', -8)) + lathe([(.055, 0), (0, .26)], 5, carrot).at(T(0, .70, .22) @ R('x', 90))
    f = f + lathe([(.24, .86), (.24, .90), (.15, .90), (.15, .90), (.14, 1.13), (0, 1.13)], 8, coal)
    for x, y_, z in ((-.085, .78, .225), (.085, .78, .225), (0, .34, .355), (0, .20, .365)): f = f + quad(.055, .055, coal, z=.0).at(T(x, y_, z + .012))
    for sx in (1, -1): f = f + tube([(.24 * sx, .32, 0), (.46 * sx, .50, .04), (.56 * sx, .64, .04)], .022, 3, trunk)
    s.part('SNOWMAN', f.at(T(.42, -1.86, 1.10) @ R('y', 14), .98), True)

    # A sticker of the user's own as a standing cut-out: 19 dots to the centimetre, its foot in the middle of the lower edge.
    a, b = Paint(64, 64), Paint(64, 64); a.tag, b.tag = 'CUT', 'CUT_BACK'; a.clear = b.clear = True; s.texture(a, b); K = 64 / 19
    ma, mb = Mat((255, 255, 255), .74, tex=a), Mat((255, 255, 255), .70, tex=b); q = quad(K, K, ma, (0, 0, 64, 64)).at(T(0, K / 2, .03)) + quad(K, K, mb, (0, 0, 64, 64)).at(R('y', 180) @ T(0, K / 2, .03))
    foot = lathe([(.62, -.06), (.44, .06), (0, .12)], 9, snow).at(np.diag([1, 1, .62, 1])); s.part('CUTOUT', (q.at(T(0, -.02, 0)) + foot).at(T(.22, -1.84, 1.02) @ R('y', 6)), True)

    s.part('GLASS', ball(3.0, 16, 8, Mat((204, 228, 246), .9, .5, alpha=4, gloss=20, order=3), lo=-61)); bub = Mat((236, 246, 255), 1, .9, alpha=9, gloss=26, order=2, both=True); s.part('BUBBLE', ball(.34, 7, 3, bub, .5))
    kb = Mat((214, 180, 92), .45, .8, gloss=14); dk = Mat((90, 70, 30), .6); s.part('KEY', lathe([(.13, 0), (.13, .8)], 5, kb).at(R('x', 90)) + rbox(1.02, .92, .15, .44, kb, .04, 2).at(T(.60, 0, 1.0)) + rbox(1.02, .92, .15, .44, kb, .04, 2).at(T(-.60, 0, 1.0)) + disc(0, .2, 7, dk).at(T(.66, 0, 1.08)) + disc(0, .2, 7, dk).at(T(-.66, 0, 1.08)) + lathe([(.34, 0), (.34, .1), (0, .12)], 10, kb).at(R('x', 90)))
    s.part('SHADOW', shadow(9.6, 9.6), True)
    # Where small lights hang in one month of the year: along the eaves and round the tall tree (globe.c).
    L_ = []; hm = T(-.5, -1.22, -.22) @ R('y', 20)
    for i in range(9): x = -.90 + 1.8 * i / 8; L_.append(tuple(float(v) for v in (hm @ (x, y - .13 - .05 * (i % 2), .84, 1))[:3]))
    for i in range(12): a = math.radians(10 + 95 * i); h = i / 11; r = (.70 - .52 * h) * 1.25; L_.append((float(1.28 + r * math.sin(a)), float(-1.86 + 1.25 * (.34 + 1.35 * h)), float(-.35 + r * math.cos(a))))
    s.table('struct { float x, y, z; }', 'light', L_)
    s.table('struct { uint16_t at; int8_t tone; }', 'silent', notes(SILENT)); s.table('struct { uint16_t at; int8_t tone; }', 'bells', notes(BELLS))
    s.table('struct { int8_t tone, clip, twice; }', 'comb', [(t, *clip_of(t)) for t in sorted({n[1] for n in notes(SILENT) + notes(BELLS)})])
    return s

# One clip for every tooth, at half the rate of the circuit; an octave higher is the same clip at its full rate, exactly twice.
CLIPS = [-12, -7, -5, -1, 2, 4, 9, 12, 17]
def clip_of(t): return (CLIPS.index(t), 0) if t in CLIPS else (CLIPS.index(t - 12), 1)
def half(b, *names):
    """These groups at 23.8 kHz also when new: comb and water have nothing above 10 kHz."""
    whole = b.bake
    def bake(self):
        whole(); line = np.load(self.work + '/line.npy').astype(float); pos = json.load(open(self.work + '/pos.json')); q = len(self.clips); todo = []
        for w in (0, 1):
            for i, ((a, m), (name, _, v)) in enumerate(zip(pos, self.clips)):
                if name in names: n = int((m + 512) * 33513982 / 2 / 704 / RATE); y = signal.resample(np.concatenate([line[w][a:a + m], np.zeros(512)]), n)[:int(m * 33513982 / 2 / 704 / RATE)]; todo.append((w * q + i, (unit(y) * .97, 704, v)))
        for i, j in todo: self.jobs[i] = j; self.enc[i] = adpcm(j[0])
        return self
    b.bake = types.MethodType(bake, b)

def sounds(b):
    R_ = RATE; half(b, 'COMB', 'SLOSH', 'FAN')
    b.group('SLOSH', 92, *[hp(cut(F + p, a, e, .02, .12), 220) for p, a, e in (('386432.wav', .46, .96), ('386432.wav', .78, 1.28), ('386427.wav', .42, .90), ('386427.wav', 1.80, 2.28), ('386427.wav', 2.92, 3.38))])
    b.group('GLASS', 88, cut(F + '427389.wav', .088, .25, b=.09), cut(F + '51038.wav', .388, .54, b=.09), cut(F + '51038.wav', .72, .795, b=.03), cut(F + '51038.wav', 1.389, 1.55, b=.09))
    click = [cut(F + '336608.wav', a, a + .05, b=.03) for a in (.168, .408, 3.758, 3.878, 4.058)]
    b.group('WIND', 86, *[mix((c, 1, 0), (cut(F + '414260.wav', a, a + .03, b=.015), .3, .001)) for c, a in zip(click, (.321, .432, .475, .533, .643))])
    # A recorded tooth of a real comb, its partials followed one by one: the hiss of the room stays behind.
    x, r = read(F + '157263.wav'); s = x[int(.036 * R_):int(2.55 * R_)]; f0 = max(np.arange(655, 680, .25), key=lambda f: abs(np.exp(-2j * np.pi * f * np.arange(R_) / R_) @ (s[:R_] * np.hanning(R_))))
    S = np.abs(np.fft.rfft(s[:16384] * np.hanning(16384))); fr = np.fft.rfftfreq(16384, 1 / R_); pk = [i for i in range(3, len(S) - 3) if S[i] == S[i - 3:i + 4].max() and S[i] > S.max() * .004 and fr[i] < 14000][:24]; part_ = []
    for i in pk:
        w = lambda a, n: abs(np.exp(-2j * np.pi * fr[i] * np.arange(n) / R_) @ (s[a:a + n] * np.hanning(n))) / n * 4
        e0, e1 = w(0, 2048), w(5000, 2048); part_.append((fr[i], e0, max(25., min(2400., 5000 / R_ * 1000 / max(.02, np.log10(e0 / (e1 + 1e-9)))))))
    pick = hp(cut(F + '157263.wav', .034, .05, b=.01), 2500); takes = []
    for i, t in enumerate(CLIPS):
        k = 523.25 * 2 ** (t / 12) / f0 * (1 + ((i * 7 % 5) - 2) * .0009); ms = 680 * 2 ** (-(t + 12) / 29); q = np.arange(int(ms / 1000 * R_)) / R_; o = np.zeros(len(q))   # filed by hand: never quite in tune
        for f, e, d in part_:
            if f * k < 9500: o += e * np.sin(2 * np.pi * f * k * q) * 10 ** (-q / (d / 1000 / k ** .35)) * (1 - np.exp(-q * 1800))
        o[:len(pick)] += pick * .8; n = len(o) // 3; o[-n:] *= np.linspace(1, 0, n) ** 1.5; takes.append(o)
    b.group('COMB', 74, *takes)
    fan = bp(noise(560), 900, 3800); fan *= 1 + .55 * np.sin(2 * np.pi * 70 * np.arange(len(fan)) / R_); b.group('FAN', 7, around(fan, 100), loop=True)
    thud = [lp(mix((cut(F + '248046.wav', a, a + .06, b=.03), 1, 0), (modes(90, (180 * k, 1, 30), (330 * k, .7, 22), (720 * k, .4, 14)), .9, 0)), 5200) for a, k in ((.475, 1), (.525, 1.05), (.475, .94), (.525, .98))]; b.group('PLACE', 78, *thud)
    # A piece of card pushed into the snow.
    tap = [cut(F + '398499.wav', a, a + .03, b=.015) for a in (1.21, 1.28, 2.42, .21)]; b.group('CARD', 50, *[mix((bp(noise(60, 20 + i), 1200, 7000) * np.hanning(int(.06 * R_)), .35, 0), (lp(pitch(t, .9), 4200), 1, .035)) for i, t in enumerate(tap)])

# All parts together. The key and the town are never seen at once, nor both figures: a picture holds at most 800.
LIMIT = dict(polys=1400, verts=5400)
FORM = dict(scale=.46, r=1.38, half=0., heavy=2.4, tall=1.5)
def mini():
    # It lies on its side, the foot to the left.
    wood, snow, brass_ = Mat((150, 78, 52), .5, .3), Mat((244, 248, 255), .74), Mat((222, 178, 92), .5, .4); m = lathe([(0, -4.6), (3.05, -4.6), (3.05, -4.6), (3.0, -4.1), (2.6, -2.9), (2.3, -2.56)], 10, wood, mats=[Mat((44, 92, 72), .6), wood, wood, wood, wood])
    m = m + lathe([(2.3, -2.5), (1.4, -1.9), (0, -1.7)], 7, snow) + cube(1.5, 1.1, 1.2, Mat((222, 110, 80), .55)).at(T(-.4, -1.25, .2)); g = Mesh()
    for z in (1, -1): g.flat([(-1.3, -.7, .2 + .9 * z), (.5, -.7, .2 + .9 * z), (.5, .2, .2), (-1.3, .2, .2)][::z], Mat((248, 250, 255), .76, both=True))
    m = m + g + lathe([(.8, -1.7), (0, .9)], 6, Mat((58, 128, 94), .5)).at(T(1.2, 0, 0)) + ball(3.0, 8, 4, Mat((206, 230, 246), .9, .5, alpha=9, order=3), lo=-55)
    return m.at(T(.8, 0, 3.0) @ R('z', -78) @ R('y', 30)), []
