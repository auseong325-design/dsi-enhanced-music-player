# A folding telephone of about 2004: 94 x 47 mm folded, 1.05 cm its lower half, .86 the lid, hinge 155 degrees; keys 12.4 x 8.6 mm,
# pitch 13.8 x 10.4 (measured on photographs of several telephones of those years, none of them copied). Screens: 128 x 128 dots
# inside, 48 x 27 outside. Keys carry the three strokes l . _ and the consonants, as standard letters of Korean telephones did.
# Sounds: the CC0 recordings 208700 (lid), 378083 to 378085 (rubber keys), 391557 (vibration), 398497 (beads), 248046 (table) and
# tones made from numbers. The melody was written for this toy.
import random
from mold import *
from sound import *

MINI.update({'0': '75557', '1': '26227', '2': '71747', '3': '71717', '4': '55711', '5': '74717', '6': '74757', '7': '71244', '8': '75757', '9': '75717', '*': '05250', '#': '57575', ' ': '00000', '.': '00002', '-': '00700'})
W, H, D = 4.7, 9.3, 1.05
PINK, PEARL, SIDE = (238, 150, 178), (226, 224, 232), (206, 212, 226)
KOR = ('ㅣ', 'ㆍ', 'ㅡ', 'ㄱㅋ', 'ㄴㄹ', 'ㄷㅌ', 'ㅂㅍ', 'ㅅㅎ', 'ㅈㅊ', '', 'ㅇㅁ', ''); LAT = ('', 'ABC', 'DEF', 'GHI', 'JKL', 'MNO', 'PQRS', 'TUV', 'WXYZ', '', '', '')

# ---- one picture of indices with several palettes, 512 bytes apart (+32 in palette words)
def palettes(*im):
    rows = np.concatenate([np.array(i) for i in im], 2).reshape(-1, 3 * len(im)); uq, ix = np.unique(rows, axis=0, return_inverse=True); assert len(uq) < 256, len(uq)
    t = Tex(Image.new('RGB', (8, 8))); t.w, t.h = im[0].size; t.data = (ix.reshape(-1) + 1).astype(np.uint8).tobytes(); t.clear = False
    t.pal = np.concatenate([np.array([0] + [c15(c) for c in uq[:, 3 * k:3 * k + 3]] + [0] * (255 - len(uq)), '<u2') for k in range(len(im))]); return t

# The letters on the caps, 7 x 9 dots, and the two signs, 12 wide. The middle column of a cap (19) is where
# its polygons meet and may be lost: nothing thin stands there.
JAMO = dict(zip('ㄱㅋㄴㄹㄷㅌㅂㅍㅅㅎㅈㅊㅇㅁㅣㆍㅡ', ('fe0202020202040408 fe0202027e02040408 8080808080808080fe fe020202fe808080fe fe80808080808080fe fe808080fc808080fe 828282fe82828282fe fe44444444444444fe '
    '101010102828444482 1000fe003844444438 fe1010102828444482 1000fe101028284482 384482828282824438 fe82828282828282fe 101010101010101010 000000383838000000 00000000fe00000000').split()))
SIGN = {'*': '060 c63 e67 3fc 0f0 0f0 3fc e67 c63 060'.split(), '#': '198 198 198 fff fff 198 198 198 fff fff 198 198 198'.split()}

def keypad():                                       # the caps: by day and lit from behind, in Korean and in English
    ims = [Image.new('RGB', (128, 256), c) for c in ((206, 210, 220), (30, 50, 116)) * 2]; ds = [ImageDraw.Draw(i) for i in ims]; K = []; navy, light = (34, 44, 84), (240, 250, 255)
    def fill(b, day, lit): [d.rectangle(b, fill=(day, lit)[k & 1]) for k, d in enumerate(ds)]
    def cell(x, y, w, h, tint=(236, 239, 245), glow=(92, 138, 226)):             # moulded: lighter above, a darker lower lip
        for i in range(h):
            k = 1.05 if i < h * .25 else .90 if i > h * .8 else 1.0; g = 1.25 if h * .25 < i < h * .7 else .95
            fill((x, y + i, x + w - 1, y + i), tuple(min(255, int(v * k)) for v in tint), tuple(min(255, int(v * g)) for v in glow))
    def word(x, y, ko, en, day=navy, lit=light, n=12, mid=False): [txt(d, x, y, ko if k < 2 else en, (day, lit)[k & 1], n, False, mid) for k, d in enumerate(ds)]
    def key(name, x, y, w, h, *c): K.append((name, x, y, w, h, c))
    for i, c in enumerate('123456789*0#'):
        x, y = i % 3 * 42 + 1, i // 3 * 28 + 1; cell(x, y, 40, 26); ko, la = KOR[i], LAT[i]
        if c in '*#': [d.point([(x + 4 + a, y + 6 + j) for j, r in enumerate(SIGN[c]) for a in range(12) if int(r, 16) >> 11 - a & 1], fill=(navy, light)[k & 1]) for k, d in enumerate(ds)]
        else: [d.point([(x + 4 + a, y + 4 + j) for j, r in enumerate(numeral(c, 10, 17, 2.1)) for a in range(10) if r >> a & 1], fill=(navy, light)[k & 1]) for k, d in enumerate(ds)]
        [ds[k].point([(x + (21 if len(ko) == 1 else 16 + 10 * n) + a, y + 5 + j) for n, z in enumerate(ko) for j in range(9) for a in range(8) if int(JAMO[z][j * 2:j * 2 + 2], 16) >> 7 - a & 1], fill=((120, 52, 92), (255, 226, 240))[k]) for k in (0, 1)]; [narrow(ds[k], x + (16 if len(la) > 3 else 18), y + 9, la, ((84, 60, 110), (255, 226, 240))[k & 1]) for k in (2, 3)]
        for k in (0, 1): tiny(ds[k], x + (16 if len(la) > 3 else 20), y + 17, la, ((84, 92, 120), (200, 224, 255))[k])
        key('K' + {'*': 'STAR', '#': 'HASH'}.get(c, c), (i % 3 - 1) * 1.38, -4.62 - i // 3 * 1.04, 1.24, .86, x, y, 40, 26)
    for i, (nm, ko, en, c, g) in enumerate((('SEND', '통화', 'CALL', (186, 226, 186), (60, 190, 120)), ('CLEAR', '취소', 'CLR', (236, 239, 245), (74, 122, 222)), ('END', '종료', 'END', (244, 190, 186), (226, 82, 92)))):
        x = i * 42 + 1; cell(x, 122, 40, 18, c, g); word(x + 20, 125, ko, en, mid=True); key(nm, (i - 1) * 1.38, -3.72, 1.24, .56, x, 122, 40, 18)
    for i, (nm, ko, en) in enumerate((('SOFTL', '메뉴', 'MENU'), ('SOFTR', '쪽지', 'MEMO'), ('SIDEL', '♪', '♪'), ('SIDER', '★', '★'))):
        x = i * 32; cell(x, 142, 30, 18); word(x + 15, 145, ko, en if len(en) < 4 else '', mid=True); [narrow(ds[k], x + 4, 147, en, (navy, light)[k & 1]) for k in (2, 3) if len(en) == 4]; key(nm, (-1.62, 1.62)[i % 2], (-1.32, -2.32)[i // 2], .96, .56, x, 142, 30, 18)
    fill((0, 162, 71, 233), (222, 226, 236), (60, 104, 206)); [d.ellipse((0, 162, 71, 233), fill=((236, 200, 212), (90, 140, 236))[k & 1]) for k, d in enumerate(ds)]
    for dx, dy, p in ((0, -27, ((-4, 3), (4, 3), (0, -3))), (0, 27, ((-4, -3), (4, -3), (0, 3))), (-27, 0, ((3, -4), (3, 4), (-3, 0))), (27, 0, ((-3, -4), (-3, 4), (3, 0)))):
        [d.polygon([(35 + dx + a, 197 + dy + b) for a, b in p], fill=(navy, light)[k & 1]) for k, d in enumerate(ds)]
    fill((74, 162, 113, 201), (222, 226, 236), (60, 104, 206)); cell(74, 162, 40, 40, (250, 246, 246), (110, 160, 246)); word(94, 176, '확인', 'OK', mid=True); fill((118, 162, 125, 169), (150, 154, 168), (34, 62, 150))
    return palettes(*ims), K

def far_pad(K):                                     # the same seen from further away: 64 x 128 for the whole field of keys, 9 dots to the centimetre
    ims = [Image.new('RGB', (64, 128), c) for c in ((150, 154, 168), (34, 62, 150))]; ds = [ImageDraw.Draw(i) for i in ims]; U = lambda x: 32 + x * 8.9; V = lambda y: -y * 7.8 - 2
    names = {'SEND': '', 'CLEAR': '', 'END': '', 'SOFTL': '', 'SOFTR': '', 'SIDEL': '', 'SIDER': '', 'KSTAR': '*', 'KHASH': '#'}; tint = {'SEND': ((186, 226, 186), (60, 190, 120)), 'END': ((244, 190, 186), (226, 82, 92))}
    for name, x, y, w, h, _ in K:
        a, b, c, d_ = round(U(x - w / 2)), round(V(y + h / 2)), round(U(x + w / 2)) - 1, round(V(y - h / 2)) - 1; day, lit = tint.get(name, ((236, 239, 245), (92, 138, 226)))
        for d, f, ink in ((ds[0], day, (60, 70, 110)), (ds[1], lit, (240, 250, 255))): d.rectangle((a, b, c, d_), fill=f); tiny(d, a + 2, (b + d_) // 2 - 2, names.get(name, name[1:]), ink)
        if name[0] == 'K': [d.line((a + 6, (b + d_) // 2, c - 2, (b + d_) // 2), fill=q) for d, q in ((ds[0], (180, 150, 176)), (ds[1], (180, 206, 250)))]
    for d, f, g, ink in ((ds[0], (236, 206, 216), (250, 246, 246), (60, 70, 110)), (ds[1], (90, 140, 236), (130, 176, 250), (240, 250, 255))):
        cx, cy = U(0), V(-2.1); d.ellipse((cx - 8.7, cy - 7.6, cx + 8.7, cy + 7.6), fill=f); d.ellipse((cx - 3.8, cy - 3.4, cx + 3.8, cy + 3.4), fill=g); [d.point((cx + a, cy + b), fill=ink) for a, b in ((0, -5.6), (0, 5.6), (-6.4, 0), (6.4, 0), (0, 0))]
    return palettes(*ims), U, V

def under():                                        # what is stuck on the back: the paper of the battery and a photograph from a booth
    im = Image.new('RGB', (64, 64), (226, 224, 232)); d = ImageDraw.Draw(im); d.rectangle((0, 0, 49, 25), fill=(238, 238, 232), outline=(170, 172, 180)); tiny(d, 3, 3, 'LI-ION 3.7V', (70, 74, 90)); tiny(d, 3, 10, '900 MAH', (70, 74, 90)); random.seed(4)
    for x in range(3, 34): random.random() < .55 and d.line((x, 17, x, 22), fill=(50, 52, 62))
    d.rectangle((38, 16, 46, 22), outline=(190, 60, 60)); d.line((40, 19, 41, 21), fill=(190, 60, 60)); d.line((41, 21, 44, 17), fill=(190, 60, 60))
    d.rectangle((0, 28, 27, 61), fill=(255, 255, 255)); d.rectangle((2, 30, 25, 59), fill=(250, 206, 224)); hair, skin = (70, 46, 40), (252, 220, 196)
    for x, c, top in ((9, (120, 176, 226), 41), (18, (246, 190, 84), 43)):
        d.rectangle((x - 5, top + 10, x + 5, 59), fill=c); d.ellipse((x - 4, top, x + 4, top + 9), fill=skin); d.pieslice((x - 5, top - 3, x + 5, top + 7), 180, 360, fill=hair); d.point([(x - 2, top + 5), (x + 2, top + 5)], fill=(40, 30, 40)); d.line((x - 1, top + 8, x + 1, top + 8), fill=(206, 90, 100))
    d.line((13, 44, 13, 52), fill=hair); d.line((23, 46, 23, 53), fill=hair)
    for x, y in ((5, 33), (21, 34), (14, 32)): d.point([(x, y), (x + 2, y), (x + 1, y + 2)], fill=(230, 70, 110)); d.line((x, y + 1, x + 2, y + 1), fill=(230, 70, 110))
    return Tex(im)

# ---- the lid shut and the lower half; the lid turns about its pin at (0, .16, .62) and its own numbers start there
def build():
    s = Set('phone'); pink = Mat(PINK, .42, .08, gloss=11); pearl = Mat(PEARL, .52, .3, gloss=4); dark = Mat((34, 36, 44), .5, .22, gloss=6); slot = Mat((60, 60, 70), .6); silver = Mat((206, 210, 218), .45, .7, gloss=13); ks = Mat(SIDE, .5, .2)
    tk, K = keypad(); tf, U, V = far_pad(K); tb = under(); s.image('CAPS', tk); s.image('FIELD', tf); s.texture(tb); gap = tagged(Mat((255, 255, 255), .55, tex=tk), 'GAP'); back = R('y', 180); face = Mat((255, 255, 255), .6, tex=tb)
    low = rbox(W, H, D, .85, pink, .2, 3, front=pearl).at(T(0, -H / 2, 0)) + quad(4.2, 4.4, gap, (118, 162, 125, 169)).at(T(0, -6.18, D / 2 + .012)) + quad(4.2, 2.62, gap, (118, 162, 125, 169)).at(T(0, -2.1, D / 2 + .012))
    for x in (-1.98, 1.98): low = low + lathe([(.43, -.36), (.43, -.36), (.43, .36), (.43, .36)], 10, pink).at(T(x, .16, .62) @ R('z', 90)) + disc(0, .43, 8, pink).at(T(x + math.copysign(.36, x), .16, .62) @ R('y', math.copysign(90, x)))
    low = low + rbox(.16, 1.5, .34, .07, pearl, .04, 1).at(T(-W / 2 - .03, -2.1, 0)) + rbox(.16, .6, .3, .07, pearl, .04, 1).at(T(W / 2 + .03, -1.9, 0))
    for i in range(3): low = low + quad(.5, .05, slot).at(T(0, -8.96 - i * .1, D / 2 + .03))
    # its back: the battery as a door of its own, a latch, two rubber plugs over the screws
    door = Mat((234, 160, 182), .55, .4, gloss=6); low = low + rbox(3.9, 5.6, .1, .3, door, .04, 1).at(T(0, -5.7, -D / 2 - .03) @ back) + quad(1.0, .3, slot).at(T(0, -2.62, -D / 2 - .03) @ back) + quad(2.95, 1.5, face, (0, 0, 50, 26)).at(T(0, -7.3, -D / 2 - .12) @ back) + quad(1.6, 2.0, face, (0, 28, 28, 62)).at(T(.86, -4.6, -D / 2 - .12) @ back @ R('z', 7))
    for x in (-1.7, 1.7): low = low + disc(0, .2, 6, slot).at(T(x, -1.0, -D / 2 - .03) @ back)
    s.part('BASE', low); grid = []
    for name, x, y, w, h, (cx, cy, cw, ch) in K:
        kt = tagged(Mat((255, 255, 255), .62, .2, tex=tk, gloss=6), 'KEY'); p, n = rrect(w, h, .2, 1); top = p - n * .05; hh = .17; m = Mesh(); us, vs = min(cw / w, 31), min(ch / h, 29.5)     # a little coarser than the display, so that no row of a letter is lost
        for i in range(len(p)): j = (i + 1) % len(p); m.add([(*p[i], -.10), (*p[j], -.10), (*top[j], hh), (*top[i], hh)], [(*n[i], .25), (*n[j], .25), (*n[j], .5), (*n[i], .5)], None, ks)
        cap(m, top, hh, 1, kt, lambda a, b: (cx + cw / 2 + a * us, cy + ch / 2 - b * vs), .30); s.part(name, m); grid.append((x, y, w / 2, h / 2, 'PHONE_' + name))
    rm = tagged(Mat((255, 255, 255), .62, .2, tex=tk, gloss=6), 'KEY'); m = Mesh(); ro, ri = .98, .46; ku = 34 / ro
    for k in range(16):
        a, b = 2 * math.pi * k / 16, 2 * math.pi * (k + 1) / 16; q = lambda r, t, z: (r * math.cos(t), r * math.sin(t), z); u = lambda r, t: (35.5 + r * ku * math.cos(t), 197.5 - r * ku * math.sin(t)); N = lambda t, o: norm(np.array((math.cos(t) * o, math.sin(t) * o, 1)))
        m.add([q(ri, a, .13), q(ro - .05, a, .18), q(ro - .05, b, .18), q(ri, b, .13)], [N(a, -.25), N(a, .25), N(b, .25), N(b, -.25)], [u(ri, a), u(ro, a), u(ro, b), u(ri, b)], rm); m.add([q(ro, a, -.1), q(ro, b, -.1), q(ro - .05, b, .18), q(ro - .05, a, .18)], [N(a, 3), N(b, 3), N(b, 1), N(a, 1)], None, ks)
    s.part('RING', m); grid.append((0., -2.1, ro, ro, 'PHONE_RING')); m = Mesh(); p = np.array([(.43 * math.cos(2 * math.pi * i / 10), .43 * math.sin(2 * math.pi * i / 10)) for i in range(10)]); ok = tagged(Mat((255, 255, 255), .62, .2, tex=tk, gloss=9), 'KEY')
    for i in range(10): j = (i + 1) % 10; m.add([(*p[i], -.1), (*p[j], -.1), (*p[j] * .93, .2), (*p[i] * .93, .2)], [(*p[i], .1), (*p[j], .1), (*p[j], .3), (*p[i], .3)], None, ks)
    cap(m, p * .93, .2, 1, ok, lambda a, b: (94 + a * 31, 182 - b * 29.5), .3); s.part('OK', m); grid.append((0., -2.1, .43, .43, 'PHONE_OK'))
    # all keys in one piece for the view from further away
    ft = tagged(Mat((255, 255, 255), .62, .2, tex=tf), 'FAR'); m = Mesh(); hh = .16
    for name, x, y, w, h, _ in K:
        a, b, c, d = x - w / 2, x + w / 2, y - h / 2, y + h / 2; m.add([(a, c, hh), (b, c, hh), (b, d, hh), (a, d, hh)], (0, 0, 1), [(U(a), V(c)), (U(b), V(c)), (U(b), V(d)), (U(a), V(d))], ft); m.add([(a, c, 0), (b, c, 0), (b, c, hh), (a, c, hh)], (0, -1, .2), None, ks); m.add([(b, c, 0), (b, d, 0), (b, d, hh), (b, c, hh)], (1, 0, .2), None, ks); m.add([(a, d, 0), (a, c, 0), (a, c, hh), (a, d, hh)], (-1, 0, .2), None, ks)
    q = [(.98 * math.cos(math.pi * i / 6), .98 * math.sin(math.pi * i / 6) - 2.1) for i in range(12)]
    for i in range(12): (ax, ay), (bx, by) = q[i], q[(i + 1) % 12]; m.add([(ax, ay, 0), (bx, by, 0), (bx, by, hh), (ax, ay, hh)], norm(np.array((ax + bx, ay + by + 4.2, .3))), None, ks)
    for i in range(0, 10, 2): m.add([(*q[0], hh), (*q[i + 1], hh), (*q[(i + 2) % 12], hh), (*q[(i + 3) % 12], hh)], (0, 0, 1), [(U(x), V(y)) for x, y in (q[0], q[i + 1], q[(i + 2) % 12], q[(i + 3) % 12])], ft)
    s.part('PAD', m, True)
    # the lid. Its inner glass faces +z.
    LD, LH, zc = .86, 8.6, .53; lcd, out = Paint(32, 32), Paint(64, 32); lcd.tag, out.tag = 'LCD', 'OUT'; s.texture(lcd, out); f, b0 = LD / 2 - zc, -LD / 2 - zc; clear = Mat((255, 255, 255), .9, .4, alpha=1, gloss=10, order=2)
    scr, osc = tagged(Mat((255, 255, 255), .95, tex=lcd, light=False), 'LCD'), tagged(Mat((255, 255, 255), .95, tex=out, light=False), 'OUT')
    up = rbox(W, LH, LD, .85, pink, .2, 3, front=pearl).at(T(0, LH / 2 + .2, -zc)) + rbox(3.92, 4.5, .06, .22, dark, .02, 1).at(T(0, 5.05, f + .02)) + quad(3.36, 3.36, scr, (0, 0, 32, 32)).at(T(0, 5.3, f + .07)) + quad(3.36, 3.36, clear, puff=.10).at(T(0, 5.3, f + .10)) + rbox(1.3, .16, .05, .07, slot, .02, 1).at(T(0, 7.95, f + .02))
    im = Image.new('RGBA', (32, 16), (0, 0, 0, 0)); tiny(ImageDraw.Draw(im), 2, 5, '64 POLY', (120, 90, 120, 255)); tp = Tex(im); s.texture(tp); up = up + quad(3.7, 1.85, Mat((255, 255, 255), .6, tex=tp), (0, 0, 32, 16)).at(T(0, 1.75, f + .03))
    for x in (-1.75, 1.75): up = up + disc(0, .16, 6, slot).at(T(x, 8.0, f + .03))
    up = up + rbox(3.5, 2.45, .08, .5, dark, .03, 2).at(T(0, 5.2, b0 - .03) @ back) + quad(2.9, 1.68, osc, (0, 0, 48, 27)).at(T(0, 5.2, b0 - .10) @ back @ R('z', 180)) + quad(2.9, 1.68, clear, puff=.1).at(T(0, 5.2, b0 - .13) @ back); lens = Mat((22, 25, 44), .5, .3, gloss=5)
    up = up + (lathe([(.46, 0), (.46, .1), (.46, .1), (.34, .13)], 14, silver) + disc(0, .34, 10, lens, twist=0).at(T(0, .11, 0) @ R('x', -90))).at(T(0, 7.35, b0) @ R('x', -90))
    for i in range(5): up = up + quad(.12, .5 - abs(i - 2) * .12, slot).at(T((i - 2) * .26, 2.6, b0 - .03) @ back)
    s.part('LID', up + lathe([(.43, -1.58), (.43, -1.58), (.43, 1.58), (.43, 1.58)], 12, pink).at(R('z', 90)))
    s.part('WHIP', lathe([(.07, -3.6), (.07, 0)], 6, steel) + lathe([(0, 0), (.17, 0), (.17, 0), (.17, .1), (.2, .16), (.2, .75), (.13, .9), (0, .92)], 8, pink)); s.part('COLLAR', lathe([(0, -.2), (.27, -.2), (.27, -.2), (.27, .42), (.27, .42), (.17, .46)], 8, pink))
    # beads on a string, and what hangs at its end
    for i, c in enumerate(((250, 204, 60), (86, 176, 222), (250, 250, 250), (240, 128, 160), (122, 194, 104))): s.part(f'BEAD{i}', ball(.24, 6, 3, Mat(c, .55, .6)), True)
    def flat(p, mat): q = Mesh(); n = len(p); [(q.flat([(0, 0, .26), (*p[(i + 1) % n], 0), (*p[i], 0)], mat), q.flat([(0, 0, -.26), (*p[i], 0), (*p[(i + 1) % n], 0)], mat)) for i in range(n)]; return q
    star = [(math.sin(math.radians(36 * i)) * (.86, .42)[i % 2], math.cos(math.radians(36 * i)) * (.86, .42)[i % 2]) for i in range(10)]; heart = [(0, .42), (.36, .78), (.76, .62), (.84, .18), (.5, -.36), (0, -.86), (-.5, -.36), (-.84, .18), (-.76, .62), (-.36, .78)]
    s.part('STAR', flat(star, Mat((252, 214, 72), .6, .5, gloss=8)).at(T(0, -.8, 0))); s.part('HEART', flat(heart, Mat((236, 84, 120), .6, .6, gloss=10)).at(T(0, -.72, 0))); s.part('SHADOW', shadow(11, 13), True)
    s.table('struct { float x, y, w, h; uint8_t part; }', 'spot', grid); s.const('KEYZ', D / 2); s.const('PINY', .16); s.const('PINZ', .62); s.const('TIP', 7.6); s.const('RING_STEPS', 64)
    for name, (w, h, t) in dict(big=(14, 24, 3.4), mid=(9, 16, 2.0), low=(7, 11, 1.5)).items(): s.table('uint16_t', name, [r for ch in '0123456789:-' for r in numeral(ch, w, h, t)])
    s.data('WALL', wall()); s.table('struct { uint8_t at; int8_t tone; uint8_t tool; }', 'ring', melody()); return s
LIMIT = dict(polys=1700, verts=6800)                # of all pieces: the single keys and the field of keys never stand in one picture

# ---- numerals for the two screens: strokes with round ends, one bit a dot, the lowest bit on the left
def numeral(ch, w, h, t):
    arc = lambda cx, cy, rx, ry, a, b: [(cx + rx * math.copysign(abs(math.cos(u)) ** .82, math.cos(u)), cy + ry * math.copysign(abs(math.sin(u)) ** .82, math.sin(u))) for u in (math.radians(a + (b - a) * i / 40) for i in range(41))]
    six = [[(.80, .03), (.55, .06), (.30, .22), (.10, .48), (.03, .68)], arc(.5, .69, .49, .31, 0, 360)]
    P = {'0': [arc(.5, .5, .5, .5, 0, 360)], '1': [[(.16, .20), (.58, 0), (.58, 1)]], '2': [arc(.5, .28, .48, .28, 180, 375) + [(.03, 1), (1, 1)]], '3': [arc(.46, .25, .46, .25, 200, 448), arc(.46, .73, .52, .27, 272, 515)], '4': [[(.76, 1), (.76, 0), (0, .70), (1, .70)]],
         '5': [[(.92, 0), (.14, 0), (.07, .45)] + arc(.46, .67, .52, .33, 232, 505)], '6': six, '7': [[(0, 0), (1, 0), (.38, 1)]], '8': [arc(.5, .24, .43, .24, 0, 360), arc(.5, .74, .5, .26, 0, 360)], '9': [[(1 - x, 1 - y) for x, y in q] for q in six], ':': [], '-': [[(.18, .52), (.82, .52)]]}
    k = 8; im = Image.new('L', (w * k, h * k)); d = ImageDraw.Draw(im); q = lambda p: ((t / 2 + p[0] * (w - t)) * k, (t / 2 + p[1] * (h - t)) * k); r = t * k / 2
    for line in P[ch]:
        pts = [q(p) for p in line]; d.line(pts, fill=255, width=round(t * k))
        for x, y in pts: d.ellipse((x - r, y - r, x + r, y + r), fill=255)
    if ch == ':': [d.rectangle((w * k / 2 - r * 1.1, y * h * k - r * 1.1, w * k / 2 + r * 1.1, y * h * k + r * 1.1), fill=255) for y in (.32, .70)]
    a = np.array(im.resize((w, h), Image.BOX)) > 118; return [int((row * (1 << np.arange(w))).sum()) for row in a]

def wall():                                         # behind the clock: an evening in town, 128 x 128, its palette first
    im = Image.new('RGB', (128, 128)); d = ImageDraw.Draw(im); r = random.Random(4)
    for y in range(128): k = min(1, y / 104); d.line((0, y, 127, y), fill=(int(40 + 214 * k ** 1.3), int(56 + 130 * k), int(120 + 30 * k)))
    for _ in range(26): d.point((r.randrange(128), r.randrange(14, 66)), fill=(220, 226, 250))
    d.ellipse((104, 17, 118, 31), fill=(255, 240, 196)); d.ellipse((99, 15, 113, 29), fill=(58, 74, 124)); d.rectangle((0, 100, 127, 127), fill=(60, 66, 92))
    for x, h in ((0, 20), (17, 32), (33, 15), (72, 26), (91, 37), (111, 18)):
        d.rectangle((x, 100 - h, x + 15, 100), fill=(70, 70, 108)); d.line((x, 100 - h, x + 15, 100 - h), fill=(96, 92, 134))
        for wy in range(103 - h, 98, 6): [d.rectangle((wx, wy, wx + 2, wy + 2), fill=(250, 214, 120) if r.random() < .5 else (90, 92, 130)) for wx in (x + 3, x + 9)]
    d.line((0, 101, 127, 101), fill=(120, 122, 150)); [d.line((x, 110, x + 7, 110), fill=(250, 226, 150)) for x in range(3, 128, 16)]
    x, y = 42, 84; ink = (70, 26, 34); d.rounded_rectangle((x, y, x + 43, y + 20), 4, fill=(214, 58, 56), outline=ink); d.rectangle((x + 1, y + 13, x + 42, y + 14), fill=(250, 236, 214)); d.rounded_rectangle((x + 2, y + 3, x + 41, y + 10), 1, fill=ink)
    for i in range(5): d.rectangle((x + 3 + i * 8, y + 4, x + 8 + i * 8, y + 9), fill=(255, 232, 156)); i in (1, 3) and d.rectangle((x + 5 + i * 8, y + 6, x + 6 + i * 8, y + 9), fill=(120, 84, 80))
    for wx in (x + 9, x + 33): d.ellipse((wx - 4, y + 16, wx + 4, y + 24), fill=(30, 30, 38)); d.ellipse((wx - 1, y + 19, wx + 1, y + 21), fill=(190, 194, 204))
    d.rectangle((x + 41, y + 14, x + 42, y + 16), fill=(255, 250, 200)); q = im.quantize(256, dither=0); p = (q.getpalette() + [0] * 768)[:768]; return np.array([c15(p[k:k + 3]) | 0x8000 for k in range(0, 768, 3)], '<u2').tobytes() + np.array(q).astype(np.uint8).tobytes()

def melody():                                       # four bars of sixteen steps. Tools: 0 piano, 1 bell, 2.. drums; half tones above c''
    pn = {f'{n}{o}': (o - 5) * 12 + v for o in (3, 4, 5) for n, v in zip('cdefgab', (0, 2, 4, 5, 7, 9, 11))}
    lead = 'e4 - g4 - c5 - - b4 a4 - g4 - e4 - - - f4 - a4 - d5 - - c5 b4 - a4 - g4 - - - e5 - e5 - d5 - c5 - a4 - - c5 g4 - - - f4 - a4 - c5 - b4 - g4 - b4 - c5 - - -'.split(); r = [(i, pn[n] + 12, 1) for i, n in enumerate(lead) if n != '-']
    for b, c in enumerate(((-12, -8, -5), (-10, -7, -3), (-15, -12, -8), (-17, -13, -10))): r += [(b * 16 + q, c[k % 3] + 12, 0) for k, q in enumerate((0, 3, 6, 8, 11, 14))] + [(b * 16 + q, 0, 2) for q in (0, 8, 10)] + [(b * 16 + q, 0, 3) for q in (4, 12)] + [(b * 16 + q, 0, 4) for q in range(2, 16, 4)]
    return sorted(r)

def sounds(b):
    p = F + '208700.wav'; shut = cut(p, .322, .42, b=.03); small = [cut(p, a, a + .05, b=.02) for a in (.055, .835, 1.20, 1.255)]; body = modes(70, (410, 1, 16), (690, .6, 12), (1180, .45, 9), (2350, .25, 6))
    b.group('LID_SHUT', 127, mix((shut, 1, 0), (body, .55, .001), (pitch(shut, 1.3), .25, .009)), mix((pitch(shut, .95), 1, 0), (body, .6, .0015), (small[1], .3, .012)), mix((pitch(shut, 1.05), 1, 0), (pitch(body, 1.04), .5, .001), (small[0], .28, .008)))
    b.group('LID_OPEN', 104, *[mix((pitch(s, k), 1, 0), (pitch(body, 1.35), .35, .001), (pitch(shut, 1.5), .3, .006)) for s, k in ((small[1], 1.1), (small[0], 1.15), (small[2], 1.0))]); b.group('HINGE', 30, *[pitch(s, 1.7) for s in small[:3]])
    key = lambda n, *t: cut(F + f'{n}.wav', *t, b=.012); dome = [key(378083, .036, .07), key(378084, .098, .135), key(378085, .098, .135)]; undo = [key(378083, .166, .195), key(378084, .207, .24), key(378085, .217, .25)]; rub = modes(22, (820, 1, 7), (1500, .5, 5))
    b.group('DOME', 74, *[mix((hp(pitch(d, k), 900), 1, 0), (rub, .30, .0006)) for d, k in zip(dome * 2, (1.55, 1.42, 1.48, 1.65, 1.5, 1.38))]); b.group('DOME_UP', 40, *[mix((hp(pitch(d, k), 1300), 1, 0), (pitch(rub, 1.3), .16, .0004)) for d, k in zip(undo * 2, (1.8, 1.62, 1.7, 1.92, 1.74, 1.55))])
    b.group('VIBRATE', 104, around(cut(F + '391557.wav', .50, .82), 70), loop=True); b.group('BUZZ', 84, cut(F + '391557.wav', 2.11, 2.36, b=.09))
    b.group('ANTENNA', 60, mix((bp(noise(120), 2500, 7000) * np.hanning(int(.12 * RATE)), .35, 0), (small[3], 1, .11)))
    b.group('BEAD', 52, *[decay(eq(pitch(cut(F + '398497.wav', a, a + .05, b=.02), k), (5200, 6, 1.2)), 28) for a, k in ((1.03, 1.35), (1.12, 1.5), (1.20, 1.62), (.12, 1.42))])
    tock = [mix((hp(pitch(d, k), 1600), 1, 0), (modes(26, (2350, 1, 5), (3900, .6, 3), (1250, .5, 7)), .8, .0003)) for d, k in zip(dome[:2], (1.2, 1.3))]; b.group('TOCK', 92, *tock)
    b.group('PLACE', 78, *[lp(mix((cut(F + '248046.wav', a, a + .06, b=.03), 1, 0), (modes(90, (180, 1, 30), (330, .7, 22), (720, .4, 14)), .9, 0)), 5200) for a in (.475, .525)])
    fade = lambda x, ms: x * np.minimum(1, np.arange(len(x))[::-1] / (ms / 1000 * RATE)); n = int(.17 * RATE); t = np.arange(n) / RATE        # a small FM chip, and its drums
    b.group('PIANO', 88, fade(fm(523.25, 400, 1.7, 1.0, 380) + .25 * fm(1046.5, 400, .8, 3.0, 160), 130)); b.group('BELL', 84, fade(fm(1318.5, 340, 1.2, 3.5, 280), 130))
    b.group('DRUM', 100, decay(np.sin(2 * np.pi * (52 * t + 6 * (1 - np.exp(-t * 34)))), 105), decay(noise(110), 40) * .8 + modes(110, (190, 1, 40)), decay(hp(noise(55), 6500), 24), decay(bp(noise(120), 900, 2600), 50))

FORM = dict(scale=.42, r=.98, half=.90, heavy=1.6, tall=.80)
def mini():                                         # folded, its outer screen up, the lens towards +x
    im = Image.new('RGB', (64, 32), PINK); d = ImageDraw.Draw(im); d.rounded_rectangle((22, 6, 43, 25), 4, fill=(40, 42, 50)); d.rectangle((25, 8, 40, 23), fill=(150, 200, 250)); ink = (16, 30, 80)
    for y, q in ((10, 3), (14, 1), (18, 3)): d.line((28, y, 28 + q, y), fill=ink); d.line((34, y, 37, y), fill=ink)
    d.ellipse((48, 11, 56, 19), fill=(206, 210, 218)); d.ellipse((50, 13, 54, 17), fill=(36, 40, 66)); [d.line((8 + i, 13 + abs(i - 4) // 2, 8 + i, 18 - abs(i - 4) // 2), fill=(120, 80, 100)) for i in range(0, 9, 2)]; d.line((0, 31, 63, 31), fill=(214, 140, 164)); t = Tex(im)
    pink = Mat(PINK, .55, .4); m = rbox(9.0, W, .95, .8, pink, .14, 1).at(T(0, 0, .48)) + rbox(8.8, W, .86, .8, pink, .14, 1, front=Mat((255, 255, 255), .62, tex=t), uvf=lambda x, y: ((x + 4.4) / 8.8 * 63.5, (W / 2 - y) / W * 31.5)).at(T(0, 0, 1.40)) + cube(.4, .5, .5, pink).at(T(4.6, 1.55, .5))
    for i, c in enumerate(((250, 204, 60), (86, 176, 222), (240, 128, 160))): m = m + cube(.42, .42, .42, Mat(c, .6, .4)).at(T(4.9 + i * .42, -1.5 - i * .34, .25) @ R('z', 35))
    st = [(math.sin(math.radians(72 * i)) * .7, math.cos(math.radians(72 * i)) * .7) for i in range(5)]; g = Mesh(); gold = Mat((252, 214, 72), .65, .4); [g.flat([(0, 0, .3), (*st[(i + 2) % 5], .1), (*st[i], .1)], gold) for i in range(5)]
    return m + g.at(T(6.1, -2.7, .1)), [t]
