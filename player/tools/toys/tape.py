# A sixty-minute cassette. ECMA-34: 100.4 x 63.8 mm, 8.6 thick and 12.0 at the head end; hubs 42.5 apart,
# 34.8 from the open edge. The two lines of handwriting are pictures the program writes (TITLE, TITLE_B).
from mold import *
from sound import *

def build():
    s = Set('tape'); W, H, D = 10.04, 6.38, .86; HX, HY = 2.125, 3.48 - H / 2; TW, TH, TD = 6.8, 1.5, 1.2
    # Dots to the centimetre: a little fewer than the display shows of it in its resting pose. A dot may then come
    # out twice, but none is left out, and letters stay whole.
    KX, KY = 15.6, 14.2
    def label(side):
        im = Image.new('RGBA', (256, 128), (56, 58, 64, 255)); d = ImageDraw.Draw(im); kx, ky = KX, KY; X = lambda x: (x + W / 2) * kx + 3; Y = lambda y: (H / 2 - y) * ky + 2
        d.rounded_rectangle((X(-4.55), Y(2.72), X(4.55), Y(-1.52)), 6, fill=(244, 236, 210))                     # 91 x 42.5 mm of paper
        for i, c in enumerate(((196, 58, 40), (236, 116, 44), (242, 178, 58))): d.rectangle((X(-4.55), Y(-.72) + i * 3, X(4.55), Y(-.72) + 2 + i * 3), fill=c)
        d.rounded_rectangle((X(-3.0), Y(1.04), X(3.0), Y(-.46)), 9, fill=(38, 40, 46)); d.rounded_rectangle((X(-3.0), Y(1.04), X(3.0), Y(-.46)), 9, outline=(20, 20, 24))
        d.rectangle((X(-4.38), Y(2.56), X(-4.38) + 11, Y(2.56) + 13), fill=(30, 30, 36)); txt(d, X(-4.38) + 6, Y(2.56) + 1, side, WHITE, 12, True, True)
        for y in (1.86, 1.10): d.line((X(-3.4), Y(y), X(4.35), Y(y)), fill=(182, 176, 158))
        txt(d, X(-4.45), Y(.55), '60', INK, 12, True); txt(d, X(3.35), Y(.55), 'NR', INK)
        for i in range(-4, 5): d.line((X(i * .28), Y(1.04) + 3, X(i * .28), Y(1.04) + (8 if i % 4 == 0 else 5)), fill=(226, 226, 220))
        for i, t in ((-4, '100'), (0, '50'), (4, '0')): pass
        for x, y in ((-4.7, 2.9), (4.7, 2.9), (-4.7, -2.9), (4.7, -2.9)): cx, cy = X(x), Y(y); d.ellipse((cx - 2, cy - 2, cx + 2, cy + 2), fill=(150, 154, 160), outline=(28, 28, 32)); d.point((cx, cy), fill=(60, 62, 68))
        d.polygon([(X(-4.75), Y(.35)), (X(-4.75), Y(-.05)), (X(-4.62), Y(.15))], fill=(230, 230, 224))
        clear(im, X, Y, kx, ky); return im
    def clear(im, X, Y, kx, ky):                        # openings: two of 11.1 mm for the hubs, one window
        d = ImageDraw.Draw(im); q = 5.55 / 10
        for sx in (-1, 1): d.ellipse((X(sx * HX) - q * kx, Y(HY) - q * ky, X(sx * HX) + q * kx, Y(HY) + q * ky), fill=(0, 0, 0, 0))
        d.rounded_rectangle((X(-1.28), Y(HY + .36), X(1.28), Y(HY - .52)), 2, fill=(0, 0, 0, 0))
    inn = Image.new('RGBA', (128, 64), (34, 34, 40, 255)); clear(inn, lambda x: (x + W / 2) * 125 / W + 1.5, lambda y: (H / 2 - y) * 62 / H + 1, 125 / W, 62 / H)
    d = ImageDraw.Draw(inn); d.ellipse((0, 0, 0, 0))
    ta, tb, ti = Tex(label('A')), Tex(label('B')), Tex(inn)
    ed = Image.new('RGB', (128, 16), (52, 54, 60)); d = ImageDraw.Draw(ed); ex = lambda x: (x + TW / 2) / TW * 127
    for x, w in ((0, 1.4), (-1.55, .62), (1.55, .62), (-2.75, 1.0), (2.75, 1.0)): d.rectangle((ex(x - w / 2), 3, ex(x + w / 2), 12), fill=(14, 14, 16)); d.rectangle((ex(x - w / 2), 5, ex(x + w / 2), 10), fill=(104, 68, 46))
    d.rectangle((ex(-.3), 3, ex(.3), 4), fill=(206, 160, 70)); te = Tex(ed); s.texture(ta, tb, ti, te)
    shell = Mat((62, 64, 70), .5, .35, gloss=9); fa, fb = Mat((255, 255, 255), .62, tex=ta, gloss=5), Mat((255, 255, 255), .62, tex=tb, gloss=5); inside = Mat((255, 255, 255), .7, tex=ti); edge = Mat((255, 255, 255), .6, tex=te, gloss=5)
    p, n = rrect(W, H, .3, 2); ins = p - n * .07; z = D / 2; m = extrude((p, n), D, shell, .07, caps=False)
    ku, kv = KX, KY; uv = lambda x, y: ((x + W / 2) * ku + 3, (H / 2 - y) * kv + 2); ub = lambda x, y: ((W / 2 - x) * ku + 3, (H / 2 - y) * kv + 2); ui = lambda x, y: ((x + W / 2) * 125 / W + 1.5, (H / 2 - y) * 62 / H + 1)
    cap(m, ins, z, 1, fa, uv, .10); cap(m, ins, -z, -1, fb, ub, .10); cap(m, ins, z - .09, -1, inside, ui, 0); cap(m, ins, -z + .09, 1, inside, ui, 0)
    y0 = -H / 2; a = TH * math.tan(math.radians(12)); trap = poly([(-TW / 2, y0), (TW / 2, y0), (TW / 2 - a, y0 + TH), (-TW / 2 + a, y0 + TH)])      # 68 mm at the open edge, sides at 12 degrees
    hole = Image.new('RGBA', (128, 32), (62, 64, 70, 255)); d = ImageDraw.Draw(hole); hx = lambda x: (x + TW / 2) / TW * 127; hy = lambda y: 31 - (y - y0) / TH * 30
    for x, r, yy in ((-2.4, .225, .55), (2.4, .225, .55), (-1.4, .19, .95), (1.4, .19, .95)): d.ellipse((hx(x) - r * 18.7, hy(y0 + yy) - r * 20, hx(x) + r * 18.7, hy(y0 + yy) + r * 20), fill=(10, 10, 12, 255))
    d.ellipse((hx(0) - 3, hy(y0 + 1.1) - 3, hx(0) + 3, hy(y0 + 1.1) + 3), fill=(150, 154, 160, 255)); th = Tex(hole); s.texture(th); trm = Mat((255, 255, 255), .5, .35, tex=th, gloss=9)
    for sg in (1, -1):
        t = Mesh(); zz = TD / 2; q, nn, mi = trap; inr = q - mi * .06
        for i in range(len(q)):
            j = (i + 1) % len(q)
            if np.allclose(q[i], q[j]): continue
            t.add([(*q[i], z * .9), (*q[j], z * .9), (*q[j], zz - .06), (*q[i], zz - .06)], [(*nn[i], 0)] * 2 + [(*nn[j], 0)] * 2, None, shell)
            t.add([(*q[i], zz - .06), (*q[j], zz - .06), (*inr[j], zz), (*inr[i], zz)], [(*nn[i], .4), (*nn[j], .4), (0, 0, 1), (0, 0, 1)], None, shell)
        cap(t, inr, zz, 1, trm, lambda x, y: (hx(x), hy(y)), .1); m = m + (t if sg > 0 else t.at(R('y', 180)))
    m.add([(-TW / 2 + .05, y0 - .004, -TD / 2 + .08), (TW / 2 - .05, y0 - .004, -TD / 2 + .08), (TW / 2 - .05, y0 - .004, TD / 2 - .08), (-TW / 2 + .05, y0 - .004, TD / 2 - .08)], (0, -1, 0), [(0, 0), (127, 0), (127, 15), (0, 15)], edge)
    s.part('SHELL', m)
    # what is written on the two lines of paper, dot for dot
    for side, tag, sg in (('INK_A', 'TITLE_A', 1), ('INK_B', 'TITLE_B', -1)):
        px = Paint(128, 32); px.tag = tag; px.clear = True; ink = Mat((255, 255, 255), .62, tex=px); q = quad(120 / 15.2, 24 / 14., ink, (0, 0, 120, 24)).at(T(.36, 2.72 - 12 / 14., z + .02)); s.texture(px)
        s.part(side, q if sg > 0 else q.at(T(0, 0, 0) @ R('y', 180)), True)
    hm = Mat((248, 246, 238), .62, .2); h = Mesh(); k = 12                                                          # bore 10 mm, six teeth 1.5 mm wide
    h = h + lathe([(1.02, -.2), (1.02, .2)], 16, hm).at(R('x', 90)) + disc(.5, 1.02, 14, hm).at(T(0, 0, .2)) + disc(.5, 1.02, 14, hm).at(T(0, 0, -.2) @ R('y', 180)); inner = Mat((214, 212, 204), .5, both=True)
    h = h + lathe([(.5, -.2), (.5, .2)], 12, inner).at(R('x', 90))
    for i in range(6): h = h + cube(.15, .16, .4, hm).at(R('z', 60 * i) @ T(0, .43, 0))
    s.part('HUB', h, True)
    gl = Mat((214, 232, 240), .9, .5, alpha=5, gloss=12, order=2); g = quad(2.56, .9, gl).at(T(0, HY - .08, z - .02)); s.part('PANE', g + g.at(T(0, 0, 0) @ R('y', 180)))
    s.part('PENCIL', pencil(4.6).at(np.diag([1, 1, 1, 1.]), .82)); s.part('SHADOW', shadow(13.0, 9.0), True)
    for k_, v in (('HX', HX), ('HY', HY), ('W', W), ('H', H), ('D', D)): s.const(k_, v)
    return s

LIMIT = dict(tex=96000)
def shell(k): return modes(60, (1130 * k, .7, 17), (1690 * k, 1, 17), (2380 * k, .5, 12), (3650 * k, .28, 8), (520 * k, .35, 14))
def sounds(b):
    # A hub knocking in its shell: energy at 1-2 kHz, 20 dB down in about 17 ms
    hit = [cut(F + '398499.wav', a, a + .035, b=.015) for a in (1.21, 1.28, 2.42, .21)] + [cut(F + '236294.wav', a, a + .03, b=.012) for a in (.10, .87)]
    b.group('KNOCK', 84, *[mix((bp(pitch(h, .9), 700, 6500), .75, 0), (shell(k), 1, .0004)) for h, k in zip(hit, (1, 1.06, .94, 1.12, .9, 1.02))])
    b.group('KNOCK_SOFT', 40, *[lp(mix((bp(pitch(h, .8), 500, 4200), .5, 0), (shell(k), 1, .0004)), 3600) for h, k in zip(hit, (1.03, .96, 1.1, .91))])
    tooth = [cut(F + '252015.wav', a, a + .03, b=.014) for a in (.281, .355, .511, .621, .74)]
    b.group('TOOTH', 50, *[lp(mix((pitch(t, k), 1, 0), (shell(1.2), .25, .0005)), 6500) for t, k in zip(tooth, (1.15, 1.3, 1.22, 1.4, 1.1))])
    tape = bp(noise(420), 1400, 5200) * (1 + .5 * np.sin(2 * np.pi * 9.5 * np.arange(int(.42 * RATE)) / RATE)); b.group('TAPE', 16, around(tape, 50), loop=True)
    b.group('CASE_DOWN', 88, *[lp(mix((cut(F + '272065.wav', a, a + .09, b=.04), 1, 0), (pitch(shell(1), .62), .8, .0006)), 7000) for a in (.258, .505, .597)])
    shut = cut(F + '208700.wav', .322, .42, b=.03)
    b.group('CLUNK', 92, mix((shell(.7), 1, 0), (tooth[1], .6, .0), (pitch(shut, .8), .7, .035)), mix((pitch(shut, .9), .9, 0), (shell(.8), .8, .004), (tooth[2], .4, .03)))
    b.group('SLIP', 70, mix((tooth[0], .8, 0), (pitch(tooth[3], .8), 1, .012), (bp(noise(40), 1500, 6000) * np.linspace(1, 0, int(.04 * RATE)), .3, .004)))
    b.group('BEAD', 52, *[decay(eq(pitch(cut(F + '398497.wav', a, a + .05, b=.02), k), (5200, 6, 1.2)), 28) for a, k in ((1.03, 1.35), (1.12, 1.5), (1.20, 1.62), (.12, 1.42))])

FORM = dict(scale=.46, r=1.36, half=1.0, heavy=.8, tall=.5)
def mini():
    im = Image.new('RGB', (64, 32), (50, 52, 58)); d = ImageDraw.Draw(im); d.rectangle((3, 2, 60, 23), fill=(244, 236, 210))
    for i, c in enumerate(((196, 58, 40), (236, 116, 44), (242, 178, 58))): d.rectangle((3, 18 + i * 2, 60, 19 + i * 2), fill=c)
    d.rectangle((13, 9, 50, 16), fill=(38, 40, 46)); d.rectangle((25, 10, 38, 15), fill=(96, 62, 44)); d.rectangle((3, 2, 8, 8), fill=(30, 30, 36)); d.line((11, 5, 52, 5), fill=(120, 126, 160))
    for x in (18, 45): d.ellipse((x - 3, 9, x + 3, 16), fill=WHITE); d.point((x, 12), (60, 60, 66)); d.point((x, 13), (60, 60, 66))
    t = Tex(im); dark = Mat((62, 64, 70), .5, .35); face = Mat((255, 255, 255), .62, tex=t); W, H, D = 10.04, 6.38, .9
    m = rbox(W, H, D, .4, dark, .1, 1, front=face, uvf=lambda x, y: ((x + W / 2) / W * 63.5, (H / 2 - y) / H * 31.5)).at(T(0, 0, D / 2))
    return m + box(6.4, 1.4, .3, dark, .1).at(T(0, -2.4, D + .1)), [t]
