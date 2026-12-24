# The telephone whose screen lies down, of about 2004: 84 x 50 mm folded and 22 thick, because the screen turns on an arm of
# its own. Every measure is in pocket/pack/basic/dims.json; it is of no maker's telephone. The big key in the middle calls the
# made-up service TENA. Its pictures (pocket/gen/art.bin) travel in this file. Sounds: the CC0 recordings of phone.py
# (208700 lid, 378083 to 378085 keys, 248046 table) and tones and noises made from numbers.
import json
import phone
from phone import JAMO, KOR, SIGN, numeral, palettes
from mold import *
from sound import *

D_ = json.load(open(PLAYER + '/pocket/pack/basic/dims.json', encoding='utf8')); L, A, CH, HD, C, G, HG, K_ = (D_[k] for k in ('low', 'arm', 'chin', 'head', 'disc', 'glass', 'hinge', 'keys'))
SILVER, INNER, CORAL = (208, 212, 220), (184, 189, 200), (234, 96, 62)
W, H, D = L['w'], L['h'], L['d']; NAVY, LIGHT = (36, 44, 78), (246, 250, 255)
LETTER_A = ('0001000', '0001000', '0011100', '0010100', '0111110', '0100010', '1100011')      # the A of TENA, with waves from its tip

def layout():                                       # name, middle, size
    K = []; k = K_
    for i, c in enumerate('123456789*0#'): K.append(('K' + {'*': 'STAR', '#': 'HASH'}.get(c, c), (i % 3 - 1) * k['x'], k['top'] - i // 3 * k['y'], k['w'], k['h']))
    r = k['ring_y']; return K + [('SEND', -1.78, r - .78, .92, .56), ('CLEAR', 0., r - 1.40, 1.36, .40), ('END', 1.78, r - .78, .92, .56), ('SOFTL', -1.78, r + .72, .92, .46), ('SOFTR', 1.78, r + .72, .92, .46)]

def keypad():                                       # the caps by day and lit from behind; 24 dots to the centimetre, a little less than the display shows
    ims = [Image.new('RGB', (128, 256), c) for c in ((198, 203, 214), (56, 84, 150))]; ds = [ImageDraw.Draw(i) for i in ims]; at = {}
    def fill(b, day, lit): [d.rectangle(b, fill=(day, lit)[k]) for k, d in enumerate(ds)]
    def dots(p, day, lit): [d.point(p, fill=(day, lit)[k]) for k, d in enumerate(ds)]
    def cell(x, y, w, h, tint=(242, 244, 249), glow=(150, 186, 246)):
        for i in range(h): k = 1.04 if i < 2 else .90 if i > h - 3 else 1.; g = 1.2 if h * .25 < i < h * .7 else .95; fill((x, y + i, x + w - 1, y + i), tuple(min(255, int(v * k)) for v in tint), tuple(min(255, int(v * g)) for v in glow))
    for i, c in enumerate('123456789*0#'):
        x, y = i % 3 * 36 + 1, i // 3 * 22 + 1; cell(x, y, 33, 19); at['K' + {'*': 'STAR', '#': 'HASH'}.get(c, c)] = (x, y, 33, 19); ko = KOR[i]
        if c in '*#': dots([(x + 11 + a, y + 4 + j) for j, r in enumerate(SIGN[c]) for a in range(12) if int(r, 16) >> 11 - a & 1], NAVY, (20, 34, 90))
        else: dots([(x + (4 if ko else 12) + a, y + 3 + j) for j, r in enumerate(numeral(c, 8, 13, 1.9)) for a in range(8) if r >> a & 1], NAVY, (20, 34, 90))
        for n, z in enumerate(ko): dots([(x + (18 if len(ko) == 1 else 14 + 9 * n) + a, y + 5 + j) for j in range(9) for a in range(8) if int(JAMO[z][j * 2:j * 2 + 2], 16) >> 7 - a & 1], (190, 82, 52), (150, 40, 20))
    def horn(x, y, up, day, lit): dots([(x + a, y + b) for b, r in enumerate(('0111110', '1111111', '1100011', '1100011') if up else ('0111110', '1111111', '1100011')) for a, q in enumerate(r) if q == '1'], day, lit)
    for i, (n, c, g) in enumerate((('SEND', (170, 218, 172), (90, 214, 130)), ('END', (240, 158, 150), (246, 104, 96)))): x = 1 + i * 26; cell(x, 90, 22, 14, c, g); at[n] = (x, 90, 22, 14); horn(x + 7, 94 + i, 1 - i, ((30, 96, 44), (140, 34, 30))[i], (255, 255, 255))
    cell(54, 90, 33, 10); at['CLEAR'] = (54, 90, 33, 10); dots([(66 + a, 95) for a in range(9)] + [(67, 94), (67, 96), (68, 93), (68, 97)], NAVY, (20, 34, 90))
    for i, n in enumerate(('SOFTL', 'SOFTR')): x = 1 + i * 26; cell(x, 106, 22, 11); at[n] = (x, 106, 22, 11)
    for j in range(3): dots([(8 + a, 109 + j * 2) for a in range(8)], NAVY, (20, 34, 90))
    dots([(36, 108), (37, 108), (38, 108), (39, 108), (40, 108), (41, 108), (36, 109), (41, 109), (36, 110), (41, 110), (36, 111), (41, 111), (36, 112), (41, 112), (35, 112), (40, 112), (34, 113), (35, 113), (39, 113), (40, 113), (34, 112), (39, 112), (35, 114), (40, 114), (34, 114), (39, 114)], NAVY, (20, 34, 90))
    fill((0, 122, 55, 177), (214, 219, 230), (110, 150, 232)); [d.ellipse((1, 123, 54, 176), fill=((226, 230, 239), (130, 170, 246))[k]) for k, d in enumerate(ds)]     # the ring, 26.5 dots to its edge
    for dx, dy, p in ((0, -21, ((-3, 2), (3, 2), (0, -2))), (0, 21, ((-3, -2), (3, -2), (0, 2))), (-21, 0, ((2, -3), (2, 3), (-2, 0))), (21, 0, ((-2, -3), (-2, 3), (2, 0)))): [d.polygon([(27.5 + dx + a, 149.5 + dy + b) for a, b in p], fill=(NAVY, LIGHT)[k]) for k, d in enumerate(ds)]
    fill((60, 122, 91, 153), CORAL, (255, 122, 74)); ax, ay = 72, 136; big = [(ax + i, ay + j) for j, r in enumerate(LETTER_A) for i, b in enumerate(r) if b == '1']; dots(big, (255, 250, 244), (255, 255, 255))
    dots([(ax + 1, ay - 2), (ax + 1, ay - 1), (ax + 5, ay - 2), (ax + 5, ay - 1), (ax - 1, ay - 4), (ax - 1, ay - 3), (ax - 1, ay - 2), (ax + 7, ay - 4), (ax + 7, ay - 3), (ax + 7, ay - 2), (ax + 3, ay - 3), (ax + 3, ay - 4)], (255, 226, 140), (255, 240, 170))
    fill((96, 122, 103, 129), INNER, (56, 84, 150)); return palettes(*ims), at

def far_pad(K, at):                                 # all of it from further away: 64 x 128, 11 dots to the centimetre
    ims = [Image.new('RGB', (64, 128), c) for c in (INNER, (56, 84, 150))]; ds = [ImageDraw.Draw(i) for i in ims]; U = lambda x: 32 + x * 11.6; V = lambda y: -y * 12.6 - 4; tint = {'SEND': ((150, 206, 150), (90, 214, 130)), 'END': ((236, 132, 128), (246, 104, 96))}
    for name, x, y, w, h in K:
        a, b, c, d_ = round(U(x - w / 2)), round(V(y + h / 2)), round(U(x + w / 2)) - 1, round(V(y - h / 2)) - 1; day, lit = tint.get(name, ((242, 244, 249), (150, 186, 246))); t = {'KSTAR': '*', 'KHASH': '#'}.get(name, name[1:] if name[0] == 'K' else '')
        for d, f, rim, ink in ((ds[0], day, (138, 146, 168), NAVY), (ds[1], lit, (90, 124, 200), (20, 34, 90))): d.rounded_rectangle((a, b, c, d_), 2, fill=f, outline=rim); tiny(d, (a + c) // 2 - 1, (b + d_) // 2 - 2, t, ink)
    cx, cy = U(0), V(K_['ring_y'])
    for d, f, g, ink in ((ds[0], (226, 230, 239), CORAL, (90, 100, 130)), (ds[1], (130, 170, 246), (255, 122, 74), LIGHT)):
        d.ellipse((cx - 11.8, cy - 12.8, cx + 11.8, cy + 12.8), fill=f, outline=(140, 148, 170)); d.ellipse((cx - 6.4, cy - 7, cx + 6.4, cy + 7), fill=g, outline=(150, 54, 34)); [d.point((cx + a, cy + b), fill=ink) for a, b in ((0, -10), (0, 10), (-9, 0), (9, 0))]
        d.point([(round(cx) + a, round(cy) + b) for a, b in ((0, -3), (-1, -1), (1, -1), (-1, 0), (0, 0), (1, 0), (-2, 2), (2, 2), (-2, 1), (2, 1), (-1, -2), (1, -2))], fill=(255, 250, 244))
    return palettes(*ims), U, V

def back_face():                                    # what is printed on the back of the arm: a grid of holes, and paper under the battery's door
    im = Image.new('RGB', (64, 32), SILVER); d = ImageDraw.Draw(im); d.rectangle((0, 0, 39, 21), fill=(238, 238, 232), outline=(170, 172, 180)); tiny(d, 3, 3, 'LI-ION', (70, 74, 90)); tiny(d, 3, 10, '3.7V', (70, 74, 90)); r = __import__('random').Random(9)
    for x in range(20, 37): r.random() < .55 and d.line((x, 10, x, 17), fill=(50, 52, 62))
    for j in range(4):
        for i in range(5 if j & 1 else 4): d.point([(43 + i * 4 + (0 if j & 1 else 2), 3 + j * 4), (44 + i * 4 + (0 if j & 1 else 2), 3 + j * 4), (43 + i * 4 + (0 if j & 1 else 2), 4 + j * 4), (44 + i * 4 + (0 if j & 1 else 2), 4 + j * 4)], fill=(70, 74, 88))
    return Tex(im)

def build():
    s = Set('lie'); silver = Mat(SILVER, .48, .5, gloss=11); inner = Mat(INNER, .52, .25, gloss=4); dark = Mat((40, 42, 50), .5, .3, gloss=8); slot = Mat((60, 62, 72), .6); ks = Mat((196, 202, 214), .55, .2); rim = Mat((150, 156, 170), .5, .5, gloss=8)
    K = layout(); tk, at = keypad(); tf, U, V = far_pad(K, at); tb = back_face(); s.texture(tk, tf, tb); s.image('CAPS', tk); s.image('FIELD', tf); back = R('y', 180); face = Mat((255, 255, 255), .6, tex=tb); gap = tagged(Mat((255, 255, 255), .55, tex=tk), 'GAP')
    # the lower half: a tray for the keys, a hole to speak into, on its back the battery's door
    low = rbox(W, H, D, L['r'], silver, .18, 4, front=inner).at(T(0, -H / 2, 0)) + quad(4.5, 6.9, gap, (96, 122, 103, 129)).at(T(0, -4.0, D / 2 + .012)) + rbox(3.7, 5.0, .1, .3, Mat((196, 200, 210), .5, .4, gloss=6), .04, 1).at(T(0, -5.0, -D / 2 - .03) @ back) + quad(2.0, 1.05, face, (0, 0, 40, 22)).at(T(0, -6.3, -D / 2 - .12) @ back) + quad(1.0, .24, slot).at(T(0, -2.1, -D / 2 - .03) @ back)
    for x in (-.16, .16): low = low + quad(.1, .1, slot).at(T(x, -7.86, D / 2 + .03))
    for x in (-1.98, 1.98): low = low + (lathe([(HG['r'], -.46), (HG['r'], -.46), (HG['r'], .46), (HG['r'], .46)], 10, silver) + disc(0, HG['r'], 8, silver).at(T(0, .46, 0) @ R('x', -90)) + disc(0, HG['r'], 8, silver).at(T(0, -.46, 0) @ R('x', 90))).at(T(x, HG['y'], HG['z']) @ R('z', 90))
    for y in (-2.0, -2.6): low = low + rbox(.14, .46, .3, .06, rim, .04, 1).at(T(-W / 2 - .02, y, 0))
    s.part('BASE', low); grid = []
    for name, x, y, w, h in K:                      # caps with a flat top and leaning sides
        cx, cy, cw, ch = at[name]; kt = tagged(Mat((255, 255, 255), .62, .2, tex=tk, gloss=6), 'KEY'); p, n = rrect(w, h, .2, 1); top = p - n * .05; hh = .15; m = Mesh(); us, vs = cw / w, ch / h
        for i in range(len(p)): j = (i + 1) % len(p); m.add([(*p[i], -.08), (*p[j], -.08), (*top[j], hh), (*top[i], hh)], [(*n[i], .25), (*n[j], .25), (*n[j], .5), (*n[i], .5)], None, ks)
        cap(m, top, hh, 1, kt, lambda a, b, q=(cx + cw / 2, cy + ch / 2, us, vs): (q[0] + a * q[2], q[1] - b * q[3]), .30); s.part(name, m); grid.append((float(x), float(y), w / 2, h / 2, 'LIE_' + name))
    ro, ri, ry = K_['ring'], K_['ok'] + .03, K_['ring_y']; rm = tagged(Mat((255, 255, 255), .62, .2, tex=tk, gloss=6), 'KEY'); m = Mesh(); ku = 26.5 / ro
    for k in range(18):
        a, b = 2 * math.pi * k / 18, 2 * math.pi * (k + 1) / 18; q = lambda r, t, z: (r * math.cos(t), r * math.sin(t), z); u = lambda r, t: (27.5 + r * ku * math.cos(t), 149.5 - r * ku * math.sin(t)); N = lambda t, o: norm(np.array((math.cos(t) * o, math.sin(t) * o, 1)))
        m.add([q(ri, a, .12), q(ro - .05, a, .17), q(ro - .05, b, .17), q(ri, b, .12)], [N(a, -.25), N(a, .25), N(b, .25), N(b, -.25)], [u(ri, a), u(ro, a), u(ro, b), u(ri, b)], rm); m.add([q(ro, a, -.08), q(ro, b, -.08), q(ro - .05, b, .17), q(ro - .05, a, .17)], [N(a, 3), N(b, 3), N(b, 1), N(a, 1)], None, ks)
    s.part('RING', m); grid.append((0., ry, ro, ro, 'LIE_RING')); m = Mesh(); ok = tagged(Mat((255, 255, 255), .62, .35, tex=tk, gloss=12), 'KEY'); side = Mat((190, 72, 46), .55, .3); r1 = K_['ok']
    for k in range(14):                             # the key in the middle: a coral dome, the only colour on the telephone
        a, b = 2 * math.pi * k / 14, 2 * math.pi * (k + 1) / 14; e = lambda r, t, z: (r * math.cos(t), r * math.sin(t), z); N = lambda t, o: norm(np.array((math.cos(t) * o, math.sin(t) * o, 1))); u = lambda r, t: (76 + r * 29 * math.cos(t), 138 - r * 29 * math.sin(t)); r2 = r1 * .62
        m.add([e(r1, a, -.08), e(r1, b, -.08), e(r1, b, .15), e(r1, a, .15)], [N(a, 4), N(b, 4), N(b, 2), N(a, 2)], None, side); m.add([e(r2, a, .235), e(r1, a, .15), e(r1, b, .15), e(r2, b, .235)], [N(a, .3), N(a, .8), N(b, .8), N(b, .3)], [u(r2, a), u(r1, a), u(r1, b), u(r2, b)], ok); m.add([e(r2, a, .235), e(r2, b, .235), (0, 0, .25)], [N(a, .3), N(b, .3), (0, 0, 1)], [u(r2, a), u(r2, b), u(0, 0)], ok)
    s.part('OK', m); grid.append((0., ry, r1, r1, 'LIE_OK'))
    ft = tagged(Mat((255, 255, 255), .62, .2, tex=tf), 'FAR'); fr = Mat((176, 182, 196), .55); hh = .14; m = quad(4.5, 6.9, ft, (U(-2.25), V(-.55), U(2.25), V(-7.45))).at(T(0, -4.0, .03))     # from afar the caps are drawn on the tray, only the round key stands out
    q = [(ro * math.cos(math.pi * i / 6), ro * math.sin(math.pi * i / 6) + ry) for i in range(12)]
    for i in range(12): (ax, ay), (bx, by) = q[i], q[(i + 1) % 12]; m.add([(ax, ay, 0), (bx, by, 0), (bx, by, hh), (ax, ay, hh)], norm(np.array((ax + bx, ay + by - 2 * ry, .3))), None, fr)
    for i in range(0, 10, 2): m.add([(*q[0], hh), (*q[i + 1], hh), (*q[(i + 2) % 12], hh), (*q[(i + 3) % 12], hh)], (0, 0, 1), [(U(x), V(y)) for x, y in (q[0], q[i + 1], q[(i + 2) % 12], q[(i + 3) % 12])], ft)
    s.part('PAD', m, True)
    # the arm turns about its pin and its own numbers start there; the head turns about the disc in front of the arm
    arm = rbox(A['w'], A['h'], A['d'], A['r'], silver, .14, 4, front=inner).at(T(0, A['y'], A['z'])) + rbox(CH['w'] - .3, CH['h'], CH['d'], .2, silver, .1, 2).at(T(0, CH['y'], CH['z'])) + lathe([(HG['r'], -HG['len'] / 2), (HG['r'], -HG['len'] / 2), (HG['r'], HG['len'] / 2), (HG['r'], HG['len'] / 2)], 12, silver).at(R('z', 90))
    f, b0 = A['z'] + A['d'] / 2, A['z'] - A['d'] / 2; arm = arm + disc(1.12, C['r'], 20, rim, twist=.8).at(T(0, HD['y'], f + C['h'])) + disc(0, 1.12, 14, dark).at(T(0, HD['y'], f + C['h']))
    lens = Mat((22, 25, 44), .5, .3, gloss=6); arm = arm + (lathe([(.62, 0), (.62, .12), (.62, .12), (.46, .16)], 14, rim) + disc(0, .46, 12, lens).at(T(0, .13, 0) @ R('x', -90))).at(T(0, 4.9, b0) @ R('x', -90)) + quad(1.0, .85, face, (42, 1, 64, 19)).at(T(0, 2.4, b0 - .012) @ back) + quad(.34, .2, Mat((250, 246, 226), .9, .5, gloss=8)).at(T(1.15, 4.9, b0 - .012) @ back)
    lamp = tagged(Mat((90, 200, 120), .7, .4), 'LAMP'); arm = arm + quad(.3, .09, lamp).at(T(0, CH['y'], CH['z'] + CH['d'] / 2 + .012)); s.part('ARM', arm)
    lcd = Paint(64, 64); lcd.tag = 'LCD'; s.texture(lcd); scr = tagged(Mat((255, 255, 255), .95, tex=lcd, light=False), 'LCD'); clear = Mat((255, 255, 255), .9, .4, alpha=1, gloss=10, order=2); z = HD['d'] / 2; gw, gh = G['w'], G['h']
    head = rbox(HD['w'], HD['h'], HD['d'], HD['r'], silver, .14, 4, front=dark) + quad(gw + .1, gh + .1, clear, puff=.10).at(T(0, 0, z + .035)) + rbox(1.1, .12, .04, .05, slot, .02, 1).at(T(0, gh / 2 + .33, z + .01))
    s.part('HEAD', head); s.part('GLASS_UP', quad(gw, gh, scr, (0, 0, 36, 48)).at(T(0, 0, z + .02))); s.part('GLASS_LIE', quad(gh, gw, scr, (0, 0, 64, 48)).at(T(0, 0, z + .02) @ R('z', -90))); s.part('SHADOW', shadow(11, 13), True)
    s.table('struct { float x, y, w, h; uint8_t part; }', 'spot', grid); s.const('KEYZ', D / 2); s.data('ART', open(PLAYER + '/pocket/gen/art.bin', 'rb').read()); return s
LIMIT = dict(polys=1700, verts=6800)                # of all pieces: the single keys and the field of keys never stand in one picture

class Some:                                         # of another toy's sounds only these
    def __init__(s, bank, names): s.bank, s.names = bank, names
    def group(s, name, *a, **k): name in s.names and s.bank.group(name, *a, **k)
def sounds(b):
    phone.sounds(Some(b, ('LID_SHUT', 'LID_OPEN', 'HINGE', 'DOME', 'DOME_UP', 'PLACE', 'PIANO', 'BELL')))
    # the head turning: grease and a cam, then the catch
    p = F + '208700.wav'; shut = cut(p, .322, .42, b=.03); small = [cut(p, a, a + .05, b=.02) for a in (.055, .835, 1.20)]; body = modes(60, (620, 1, 14), (1040, .7, 10), (1900, .45, 7), (3100, .2, 5)); n = int(.15 * RATE); ramp = np.sin(np.linspace(0, np.pi, n)) ** .7
    b.group('TURN', 44, *[bp(noise(150, 80 + i), 500 * k, 2600 * k)[:n] * ramp * (1 + .35 * np.sin(2 * np.pi * 95 * k * np.arange(n) / RATE)) for i, k in enumerate((1, 1.12, .92))])
    b.group('CATCH', 104, *[mix((pitch(shut, k), 1, 0), (pitch(body, k), .6, .0008), (small[i % 3], .4, .011)) for i, k in enumerate((1.5, 1.62, 1.4, 1.55))])
    # paper: air over a wing, a wing against a wall
    air = lambda ms, lo, hi, s, a: bp(noise(ms, s), lo, hi) * np.hanning(int(ms / 1000 * RATE)) ** a; crisp = lambda ms, s, k: hp(noise(ms, s), 2200) * (np.random.default_rng(s).random(int(ms / 1000 * RATE)) < k) * 3
    b.group('FLAP', 62, *[mix((air(95, 420 * k, 1900 * k, 90 + i, 1.2), 1, 0), (decay(lp(crisp(40, 60 + i, .02), 7000), 26), .30, .006)) for i, k in enumerate((1, 1.12, .9, 1.06, .96))])
    b.group('CRASH', 96, *[mix((decay(lp(crisp(170, 40 + i, .05), 8000), 90), .9, .004), (modes(80, (210 * k, 1, 28), (390 * k, .5, 18)), .7, 0), (decay(bp(noise(120, 50 + i), 700, 3600), 60), .8, 0)) for i, k in enumerate((1, 1.1, .92))])

FORM = dict(scale=.34, r=.98, half=.90, heavy=1.6, tall=.60)       # the place in the drawer is the folding telephone's: the same outline
def mini():                                         # open, its screen across: nothing else in the drawer has this outline
    im = Image.new('RGB', (64, 32), SILVER); d = ImageDraw.Draw(im); d.rectangle((1, 2, 32, 21), fill=(62, 88, 154)); cap = (206, 224, 252)
    for i in range(4):
        for j in range(3): d.rectangle((2 + i * 5, 3 + j * 6 + (j > 1), 5 + i * 5, 7 + j * 6 + (j > 1)), fill=cap)
    d.ellipse((22, 6, 32, 17), fill=(150, 180, 240)); d.ellipse((24, 8, 30, 15), fill=(250, 104, 64)); d.point([(24, 3), (25, 3), (24, 20), (25, 20)], fill=cap); d.point([(22, 3), (22, 4)], fill=(110, 220, 140)); d.point([(22, 19), (22, 20)], fill=(246, 104, 96))
    pic = Image.new('RGB', (30, 20), (38, 40, 48)); q = ImageDraw.Draw(pic)                         # upright: the evening of its first picture
    for y in range(2, 18): k = (y - 2) / 15; q.line((2, y, 27, y), fill=tuple(int(a + (c - a) * min(1, k * 1.5)) for a, c in zip((44, 60, 134), (250, 176, 170))))
    [q.rectangle((x, y, x + 3, 15), fill=(58, 60, 104)) for x, y in ((3, 11), (8, 9), (13, 12), (18, 8), (23, 10))]; q.rectangle((2, 16, 27, 17), fill=(44, 50, 84)); q.rectangle((11, 13, 18, 15), fill=(232, 70, 54)); q.line((12, 13, 17, 13), fill=(255, 240, 200))
    q.line((9, 4, 9, 7), fill=LIGHT); q.rectangle((12, 4, 14, 7), outline=LIGHT); q.rectangle((17, 4, 19, 7), outline=LIGHT); q.rectangle((24, 3, 25, 4), fill=(255, 236, 160))
    im.paste(pic.transpose(Image.Transpose.ROTATE_270), (40, 1)); t = Tex(im); sv, dk = Mat(SILVER, .55, .5), Mat((44, 46, 54), .5, .4)
    face = lambda x0, y0, w, h, u, v, un, vn: lambda x, y: (u + (x + w / 2) / w * un, v + (h / 2 - y) / h * vn); white = Mat((255, 255, 255), .72, tex=t)
    low = rbox(7.4, W, 1.0, .7, sv, .16, 1, front=white, uvf=face(0, 0, 7.4, W, 0, 1, 33.5, 22)).at(T(-2.0, 0, .5)); arm = cube(3.4, 3.2, .4, sv).at(T(1.7, 0, 0))
    head = rbox(4.6, 6.9, .7, .5, dk, .14, 1, front=white, uvf=face(0, 0, 4.6, 6.9, 40, 1, 19.6, 29.6)).at(T(2.6, 0, .55))
    return low + (arm + head).at(T(1.6, 0, .62) @ R('y', -9)), [t]
