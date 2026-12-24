# The capsule machine in front of a stationery shop, about 2000. Here 1 unit = 4 cm: 22 cm wide, 18 deep, 37 high, capsules of
# 48 mm (the common small size, 48 to 50 mm, as empty ones are sold). The coin is 24 mm across, as a 100 won coin is; its two
# faces are plain. The turn: one round with a clicking ratchet, and the capsule falls when it is complete (US 7,516,829 and
# older ones tell it so). Outer sizes of the box are estimated from the capsules and the coin mechanism, no table was found.
# Recordings (all CC0, SOURCES.md): 414260 alarm clock winding, 252015 plastic ratchet, 272065 thrown object, 398499 and
# 398497 plastic bricks, 208700 phone lid, 236294 pill bottle, 248036 and 248046 keys, 51038 glass.
from mold import *
from sound import *

RED, CREAM = (206, 52, 46), (246, 236, 208)
CAPS = [(248, 200, 62), (84, 170, 216), (236, 124, 154), (120, 188, 104), (238, 144, 66), (168, 132, 204)]
W, D = 5.4, 4.5                                     # the cabinet
CX, CY, CR = 1.45, -2.52, .95                       # the coin mechanism
OX, OY, OW, OH = -1.35, -3.52, 1.8, 1.36            # the way out
KX, KY = 16.5, 15.2                                 # dots to the unit on the front, as many as are shown; 5 to 80 are flat
F0X, F0Y = -W / 2 + .15, -.76                       # left upper corner of the front's picture

def dome(r, a, b, n, rows, mat, y0=0):              # a part of a ball between two heights (degrees)
    return lathe([(max(0, r * math.cos(math.radians(t))) if t < 89.9 else 0, y0 + r * math.sin(math.radians(t))) for t in (a + (b - a) * i / rows for i in range(rows + 1))], n, mat)

def front():
    im = Image.new('RGBA', (128, 64), (*RED, 255)); d = ImageDraw.Draw(im); X = lambda x: (x - F0X) * KX + 1; Y = lambda y: (F0Y - y) * KY + 1; rnd = random.Random(8)
    for y in range(64): d.line((0, y, 83, y), fill=tuple(int(c * (1.04 - .0022 * y)) for c in RED))
    # the paper sign, sun-bleached, its corner lifted
    x0, y0 = 5, 2; d.rectangle((x0, y0, x0 + 43, y0 + 25), fill=(250, 240, 206)); d.rectangle((x0, y0 + 25, x0 + 43, y0 + 25), fill=(196, 170, 120)); d.line((x0 + 43, y0, x0 + 43, y0 + 25), fill=(214, 194, 146))
    txt(d, x0 + 1, y0, '뽑', (200, 40, 40), 24, True); txt(d, x0 + 23, y0, '기', (200, 40, 40), 24, True)
    for a, c in (((x0, y0), (232, 212, 160)), ((x0 + 1, y0), (232, 212, 160)), ((x0, y0 + 1), (232, 212, 160))): d.point(a, fill=c)
    # the price, on a blue strip above the coin
    d.rectangle((49, 1, 83, 13), fill=(38, 72, 138)); txt(d, 50, 1, '100', (252, 246, 220), 12, True); txt(d, 70, 1, '원', (252, 246, 220), 12, True)
    # turn this way: an arrow round the mechanism, painted with a stencil
    for a in range(214, 326, 3):
        for r in (17.2, 18.2): d.point((X(CX) + r * math.cos(math.radians(a)), Y(CY) - r * .95 * math.sin(math.radians(a))), fill=(250, 232, 200))
    ax, ay = X(CX) + 17.7 * math.cos(math.radians(212)), Y(CY) - 16.8 * math.sin(math.radians(212)); d.polygon([(ax - 3, ay + 1), (ax + 3, ay + 1), (ax - 1, ay - 4)], fill=(250, 232, 200))
    # worn to the metal where hands and coins were, scratches, dirt below
    for _ in range(15):
        a = rnd.uniform(0, 360); r = rnd.uniform(16, 20); y = Y(CY) + r * math.sin(a)
        if y > 14: d.point((X(CX) + r * math.cos(a), y), fill=(228, 108, 92))
    for _ in range(9):
        x, y = rnd.uniform(4, 78), rnd.uniform(30, 55); d.line((x, y, x + rnd.uniform(-4, 4), y + rnd.uniform(0, 2)), fill=(224, 92, 80))
    for x in range(0, 84): d.point((x, 54), fill=(160, 38, 36)); d.point((x, 55), fill=(140, 34, 32))
    for x, y in ((42, 53), (78, 53)): d.rectangle((x - 1, y - 1, x + 1, y + 1), fill=(168, 172, 178)); d.point((x, y), fill=(92, 96, 104))
    # the way out: cut through, with a cream frame
    b = (X(OX - OW / 2), Y(OY + OH / 2), X(OX + OW / 2), Y(OY - OH / 2)); d.rectangle((b[0] - 2, b[1] - 2, b[2] + 2, b[3] + 1), fill=CREAM); d.rectangle((b[0] - 2, b[1] - 2, b[2] + 2, b[1] - 2), fill=(206, 190, 150)); d.rectangle(b, fill=(0, 0, 0, 0))
    # beside it in the same picture: the strip of tape with the shop's pen on the back, and the two sides' stickers
    d.rectangle((86, 1, 126, 18), fill=(232, 212, 150)); pen(d, 106, -1, '별문방구', (52, 58, 110), 15, True); d.line((86, 18, 126, 18), fill=(198, 176, 116))
    d.rectangle((86, 22, 109, 45), fill=(92, 176, 214)); d.ellipse((88, 24, 107, 43), fill=(250, 238, 190)); txt(d, 98, 28, '꽝', (214, 60, 52), 12, True, True)
    for k in range(5): d.point((87 + k * 5, 44), fill=(206, 214, 214))
    d.rectangle((112, 22, 127, 37), fill=(178, 182, 188)); d.ellipse((115, 25, 124, 34), fill=(120, 124, 132)); d.rectangle((119, 28, 120, 33), fill=(30, 30, 34))     # the lock
    return im
def card():                                         # what might be inside, on a card behind the capsules
    im = Image.new('RGB', (64, 64), (252, 244, 214)); d = ImageDraw.Draw(im); d.rectangle((0, 0, 63, 13), fill=(246, 196, 62)); txt(d, 31, 1, '뭐 나올까', (150, 44, 40), 12, True, True)
    d.ellipse((4, 19, 16, 31), outline=(222, 172, 60), width=2); d.polygon([(7, 19), (10, 15), (13, 19), (10, 22)], fill=(226, 84, 120))
    d.ellipse((23, 19, 35, 31), fill=(94, 176, 150)); d.arc((25, 21, 33, 29), 20, 200, fill=(250, 250, 240)); d.line((26, 27, 32, 22), fill=(240, 220, 110))
    p = [(48 + (7 if i % 2 == 0 else 3.4) * math.sin(math.radians(36 * i)), 25 - (7 if i % 2 == 0 else 3.4) * math.cos(math.radians(36 * i))) for i in range(10)]; d.polygon(p, fill=(238, 142, 168))
    d.rectangle((3, 39, 19, 44), fill=(222, 70, 60)); d.rectangle((7, 35, 15, 39), fill=(150, 206, 230)); d.ellipse((4, 43, 8, 47), fill=INK); d.ellipse((13, 43, 17, 47), fill=INK)
    d.ellipse((25, 35, 37, 47), fill=(96, 120, 206)); d.arc((25, 33, 41, 45), 90, 180, fill=(244, 212, 90)); d.line((27, 45, 35, 37), fill=(244, 212, 90))
    for x, y, c in ((44, 38, (240, 180, 60)), (50, 36, (92, 184, 120)), (47, 43, (228, 96, 110)), (54, 42, (96, 156, 216))): d.rectangle((x, y, x + 4, y + 3), fill=c)
    d.line((0, 51, 63, 51), fill=(214, 194, 146)); return im
def rotor():                                        # the plate at the bottom that carries the capsules round to the hole
    im = Image.new('RGBA', (32, 32), (214, 210, 200, 255)); d = ImageDraw.Draw(im); d.ellipse((0, 0, 31, 31), fill=(196, 198, 200), outline=(150, 152, 156))
    for i in range(5): a = 2 * math.pi * i / 5; x, y = 15.5 + 9 * math.cos(a), 15.5 + 9 * math.sin(a); d.ellipse((x - 4, y - 4, x + 4, y + 4), fill=(70, 66, 66), outline=(128, 130, 134))
    d.ellipse((13, 13, 18, 18), fill=(236, 236, 230), outline=(130, 132, 136)); return im

def build():
    s = Set('capsule'); red = Mat(RED, .5, .35, gloss=8); cream = Mat(CREAM, .6); dark = Mat((58, 26, 26), .7); chrome = Mat((168, 172, 180), .42, .5, gloss=15); rim = Mat((128, 132, 140), .42, .5)
    tf, tc, tr = Tex(front()), Tex(card()), Tex(rotor()); s.texture(tf, tc, tr)
    face = Mat((255, 255, 255), .6, .2, tex=tf, gloss=7); uv = lambda x, y: ((x - F0X) * KX + 1, (F0Y - y) * KY + 1)
    # ---- the machine
    p, n = rrect(W, D, .4, 2); m = Mesh(); y0, y1 = -4.35, -.66
    inner = [q for q in p]
    for i in range(len(p)):                         # walls; the front is a picture with a hole in it
        j = (i + 1) % len(p)
        if np.allclose(p[i], p[j]): continue
        a, b = p[i], p[j]; q = [(a[0], y0, -a[1]), (b[0], y0, -b[1]), (b[0], y1, -b[1]), (a[0], y1, -a[1])]; nn = [(n[i][0], 0, -n[i][1]), (n[j][0], 0, -n[j][1])]
        if -a[1] > D / 2 - .01 and -b[1] > D / 2 - .01: m.add(q, [(nn[0][0] - .12, -.1, 1), (nn[1][0] + .12, -.1, 1), (nn[1][0] + .12, .12, 1), (nn[0][0] - .12, .12, 1)], [uv(q[k][0], q[k][1]) for k in range(4)], face)
        else: m.add(q, [nn[0], nn[1], nn[1], nn[0]], None, red)
    def slab(w, d, r, y, h, mat, bevel=.08, seg=2, top=True):
        g = extrude(rrect(w, d, r, seg), h, mat, bevel).at(R('x', -90)); return g.at(T(0, y + h / 2, 0))
    m = m + slab(5.75, 4.85, .4, -4.75, .42, black, .06, 1) + slab(5.55, 4.65, .4, -.68, .42, cream, .09, 1)
    m = m + slab(5.35, 4.45, .42, 3.52, .58, red, .14, 2) + slab(1.5, 1.15, .2, 4.08, .26, red, .07, 1) + lathe([(.26, 4.32), (.26, 4.42), (.26, 4.42), (0, 4.42)], 8, chrome)
    for sx in (-1, 1):
        for sz in (-1, 1): m = m + cube(.13, 3.82, .13, rim).at(T(sx * 2.44, 1.62, sz * 1.99) @ (np.eye(4) if sz > 0 else R('y', 180)))
    z = D / 2
    m = m + quad(40 / 15., 17 / 14.5, Mat((255, 255, 255), .62, tex=tf), (86, 1, 127, 19)).at(R('y', 180) @ T(0, -1.8, z + .012) @ R('z', 3))
    m = m + quad(1.0, 1.05, Mat((255, 255, 255), .62, .5, tex=tf, gloss=8), (112, 22, 128, 38)).at(R('y', 180) @ T(1.6, -2.5, z + .012))
    m = m + quad(1.5, 1.55, Mat((255, 255, 255), .62, tex=tf), (86, 22, 110, 46)).at(R('y', -90) @ T(.75, -3.1, W / 2 + .012) @ R('z', -9))
    s.part('BOX', m)
    # the chute, seen through the hole
    c = Mesh(); x0, x1, a0, a1, zb = OX - OW / 2, OX + OW / 2, OY - OH / 2, OY + OH / 2, z - 1.7
    c.flat([(x0, a0, zb), (x1, a0, zb), (x1, a1, zb), (x0, a1, zb)], dark).flat([(x0, a0, z), (x0, a0, zb), (x0, a1, zb), (x0, a1, z)], dark).flat([(x1, a0, zb), (x1, a0, z), (x1, a1, z), (x1, a1, zb)], dark)
    c.flat([(x0, a0, z), (x1, a0, z), (x1, a0, zb), (x0, a0, zb)], Mat((116, 60, 54), .6)); lip = box(OW + .1, .1, .3, cream, .03).at(T(OX, a0 - .04, z + .12)); s.part('CHUTE', c + lip, True)
    flap = Mat((232, 238, 236), .7, .5, alpha=19, gloss=12, both=True, order=2); fr = Mat((206, 214, 214), .6, .4)
    s.part('FLAP', cube(OW - .08, .1, .1, fr).at(T(0, -.03, 0)) + quad(OW - .12, OH - .12, flap).at(T(0, -OH / 2 + .02, .02)) + cube(.7, .12, .1, fr).at(T(0, -OH + .16, .06)))
    # ---- the mechanism: a cover with a notch, the coin that lies in it, the handle that takes it round
    g = Mesh(); n_ = 16
    for k in range(n_):
        a, b = 90 + 28 + (360 - 56) * k / n_, 90 + 28 + (360 - 56) * (k + 1) / n_; a, b = math.radians(a), math.radians(b)
        P = lambda r, t, zz: (r * math.cos(t), r * math.sin(t), zz); N = lambda t, f: norm(np.array((math.cos(t) * f, math.sin(t) * f, 1)))
        g.add([P(.30, a, .20), P(.82, a, .20), P(.82, b, .20), P(.30, b, .20)], [N(a, .05), N(a, .3), N(b, .3), N(b, .05)], None, chrome)
        g.add([P(.82, a, .20), P(CR, a, .02), P(CR, b, .02), P(.82, b, .20)], [N(a, 1.2)] * 2 + [N(b, 1.2)] * 2, None, chrome)
    g = g + disc(0, .84, 12, Mat((98, 100, 108), .5, .4)).at(T(0, 0, .06)) + disc(.84, CR, 6, rim).at(T(0, 0, .03))
    s.part('COVER', g.at(T(CX, CY, z)))
    coin = Mat((206, 208, 206), .45, .8, gloss=15); s.part('COIN', lathe([(.30, .0), (.30, .045), (.30, .045), (0, .05)], 12, coin).at(R('x', 90)))
    h = lathe([(.40, .0), (.40, .16), (.40, .16), (.31, .26), (.31, .26), (0, .28)], 12, chrome).at(R('x', 90))
    for sg in (0, 180): h = h + extrude(poly([(.0, -.2), (.95, -.25), (1.12, -.15), (1.12, .15), (.95, .25), (0, .2)]), .24, chrome, .06).at(R('z', sg) @ T(0, 0, .36))
    s.part('CRANK', h.at(T(0, 0, .22)))
    s.part('GLASS', extrude(rrect(5.0, 4.1, .3, 1), 3.8, Mat((214, 232, 238), .9, .5, alpha=4, gloss=11, order=2), .02, caps=False).at(T(0, 1.63, 0) @ R('x', 90)))
    s.part('CARD', quad(3.9, 63 / 14.6 * 51 / 63, Mat((255, 255, 255), .66, tex=tc), (0, 0, 63.5, 51)).at(T(0, 1.02, -1.96)), True)
    s.part('ROTOR', quad(3.7, 3.7, Mat((255, 255, 255), .6, tex=tr), (0, 0, 32, 32)).at(R('x', -90)), True)
    # ---- one capsule: a coloured cup, a milky lid
    r = .60; bc = cup = tagged(Mat(CAPS[0], .46, .2), 'BALL'); lid = Mat((218, 218, 208), .5, .2)
    s.part('BALL', (dome(r, -90, 0, 8, 2, cup) + dome(r, 0, 90, 8, 2, lid)), True)
    # and large, in the hand: the cup with its rim and two air holes, the lid with a ring that slips over it
    R_ = 2.6; cup = tagged(Mat(CAPS[0], .5, .4, gloss=9), 'CUP'); cin = tagged(Mat(CAPS[0], .42), 'CUP'); milk = Mat((236, 240, 238), .75, .5, alpha=11, gloss=13, order=2, both=False); ring = Mat((244, 246, 242), .7, .5, alpha=22, gloss=10, order=2)
    c = lathe([(0, -R_), (R_ * .5, -R_ * .866), (R_ * .5, -R_ * .866), (R_ * .809, -R_ * .588), (R_ * .97, -R_ * .24), (R_ * .97, 0), (R_ * .97, 0), (R_ * .91, .0)], 16, cup)
    c = c + lathe([(R_ * .91, 0), (R_ * .91, 0), (R_ * .88, -R_ * .3), (R_ * .62, -R_ * .68), (0, -R_ * .9)], 12, cin)
    hole = Mat((60, 44, 40), .7)
    for sx in (-1, 1): c = c + disc(0, .13, 6, hole).at(T(sx * .5, -R_ * .955, 0) @ R('x', 90) @ R('y', sx * 9))
    s.part('CUP', c)
    d = lathe([(R_ * 1.0, -.30), (R_ * 1.02, -.12), (R_ * 1.0, .10)], 16, ring) + lathe([(R_ * 1.0, .10), (R_ * .92, R_ * .40), (R_ * .69, R_ * .72), (R_ * .36, R_ * .93), (0, R_)], 16, milk)
    for k in range(8): d = d + cube(.10, .34, .12, ring).at(R('y', 45 * k) @ T(0, -.08, R_ * 1.02))
    s.part('LID', d)
    inner = Mat((214, 220, 218), .7, .2, alpha=8, both=True, order=1); s.part('LID_IN', lathe([(R_ * .97, -.28), (R_ * .90, R_ * .40), (R_ * .60, R_ * .76), (0, R_ * .97)], 12, inner), True)
    # ---- the little things, as large as the hand shows them
    for n, f in (('MARBLE', marble), ('RING', jewel), ('STAR', star), ('CAR', car), ('WHEELS', wheels), ('RUBBER', rubber), ('STONE', stone), ('TOP', top_), ('HAND', hand)):
        s.part(n, f()); s.part('S_' + n, f(1).at(np.eye(4), .36), n != 'MARBLE')    # and small beside the machine: a scaled matrix would dim its light
    s.part('SHADOW', shadow(1, 1), True)
    a = Paint(128, 128); a.tag = 'ART'; b = Paint(64, 64); b.tag = 'SMALL'; b.clear = True; s.image('ART', a); s.image('SMALL', b)
    for k, v in (('W', W), ('D', D), ('CX', CX), ('CY', CY), ('CR', CR), ('OX', OX), ('OY', OY), ('OW', OW), ('OH', OH), ('FLOOR', -.26), ('ROOM_X', 2.43), ('ROOM_Z', 1.95), ('ROOM_Y', 3.74), ('BIG', R_ / r)): s.const(k, v)
    def word(m): return c15(m.rgb) | 0x8000 | c15([v * m.amb for v in m.rgb]) << 16
    for k, m in (('BALL_WORD', bc), ('CUP_WORD', cup), ('CUP_IN_WORD', cin), ('STONE_WORD', Mat((240, 180, 60), .55))): s.num.append((k, f'0x{word(m):08X}u'))
    s.table('uint16_t', 'color', [c15(c) for c in CAPS]); return s

def marble(small=0):                                       # clear glass with a twisted leaf of two colours
    m = Mesh(); a, b = Mat((244, 196, 60), .75, .3, both=True), Mat((222, 74, 66), .75, .3, both=True)
    for k, mt in ((0, a), (1, b), (2, a)):
        P = []
        for i in range(4 if small else 7):
            t = i / (3 if small else 6); y = (t - .5) * 2.0; w = .75 * math.sin(math.pi * (t * .86 + .07)); an = k * math.pi / 3 + t * 2.4; P.append(((-w * math.cos(an), y, -w * math.sin(an)), (w * math.cos(an), y, w * math.sin(an)), (-math.sin(an), .2, math.cos(an))))
        for p, q in zip(P, P[1:]): m.add([p[0], p[1], q[1], q[0]], [p[2], p[2], q[2], q[2]], None, mt)
    return m + ball(1.45, *((9, 5) if small else (14, 8)), Mat((190, 232, 214), .8, .9, alpha=9, gloss=20, order=2))
def jewel(small=0):
    g = Mat((234, 190, 72), .45, .8, gloss=15); m = torus(1.15, .17, *((10, 4) if small else (14, 5)), g); st = Mat((238, 70, 118), .6, .9, alpha=24, gloss=20, order=2); m = m + lathe([(.42, 0), (.58, .12), (.58, .12), (.52, .22)], 6 if small else 8, g).at(T(0, 1.22, 0))
    P = [(.0, .05), (.62, .42), (.62, .42), (.36, .74), (.36, .74), (0, .78)]
    return m + lathe(P, 6 if small else 8, st).at(T(0, 1.24, 0))
def star(small=0):                                         # folded from a strip of paper, puffed with the nails
    m = Mesh(); a, b = Mat((240, 150, 176), .62, .15), Mat((250, 214, 222), .66, .15); q = [((1.75 if i % 2 == 0 else .88) * math.sin(math.radians(36 * i)), (1.75 if i % 2 == 0 else .88) * math.cos(math.radians(36 * i))) for i in range(10)]
    for sg in (1, -1):
        for i in range(10):
            j = (i + 1) % 10; z = lambda k: 0 if k % 2 == 0 else sg * .22; tri = [(0, 0, sg * .62), (*q[j], z(j)), (*q[i], z(i))]; m.flat(tri if sg > 0 else tri[::-1], a if (i // 2 + (sg < 0)) % 2 else b)
    return m
def car(small=0):
    red = Mat((212, 64, 56), .5, .5, gloss=11); pane = Mat((66, 92, 118), .55, .8, gloss=18); lamp = Mat((250, 232, 150), .8, .3); grey = Mat((74, 76, 84), .5)
    side = poly([(-1.75, -.42), (1.75, -.42), (1.8, .12), (1.05, .28), (-1.8, .34)]); m = extrude(side, 1.7, red, 0 if small else .12); cab = poly([(-1.2, .28), (.78, .26), (.35, .92), (-.92, .95)]); m = m + extrude(cab, 1.36, pane, 0 if small else .06) + box(1.24, .1, 1.3, red, .04).at(T(-.28, .96, 0))
    for z in (-.55, .55): m = m + quad(.34, .24, lamp).at(T(1.80, -.12, z) @ R('y', 90))
    return m + cube(3.2, .16, 1.3, grey).at(T(0, -.48, 0))
def wheels(small=0):                                       # one pair, turning about z
    t, h = Mat((44, 44, 50), .5, .2), Mat((226, 226, 220), .6, .5); m = Mesh()
    if small: return lathe([(.40, -1.0), (.40, 1.0)], 7, t).at(R('x', 90)) + (disc(.2, .40, 7, t) + disc(0, .22, 6, h)).at(T(0, 0, 1.0)) + (disc(.2, .40, 7, t) + disc(0, .22, 6, h)).at(R('y', 180) @ T(0, 0, 1.0))
    for sg in (1, -1): m = m + (lathe([(.40, -.14), (.40, .14), (.40, .14), (.22, .15)], 10, t) + lathe([(.22, .15), (0, .17)], 6, h) + cube(.3, .05, .06, t).at(T(0, .17, 0))).at(R('x', 90 * sg) @ T(0, .86, 0))
    return m
def rubber(small=0):                                       # two colours kneaded together, dull, with the seam of the mould
    a, b, c = Mat((70, 104, 200), .55, .5), Mat((246, 206, 84), .6, .5), Mat((232, 96, 116), .58, .5); m = Mesh(); o = ball(1.35, *((9, 5) if small else (14, 8)), a)
    for f in o.f:
        q = f[0].mean(0); k = math.sin(q[1] * 2.6 + 1.7 * math.atan2(q[0], q[2])) + .4 * math.sin(q[0] * 3); m.f.append((f[0], f[1], f[2], b if k > .55 else c if k < -.95 else a))
    return m
def stone(small=0):                                      # gonggi: plastic, filled with a few grains of metal
    c = tagged(Mat((240, 180, 60), .55, .6, gloss=11), 'S_STONE' if small else 'STONE'); return lathe([(0, -.40), (.30, -.40), (.30, -.40), (.52, 0), (.52, 0), (.30, .40), (.30, .40), (0, .40)], 6, c)
def top_(small=0):
    a, b, k = Mat((62, 150, 132), .5, .5, gloss=11), Mat((250, 220, 110), .6, .4), Mat((206, 170, 110), .55, .3)
    return lathe([(0, -1.35), (.16, -1.1), (.16, -1.1), (1.0, -.35), (1.3, .02), (1.3, .02), (1.3, .26), (1.3, .26), (.95, .42), (.95, .42), (.2, .5)], 9 if small else 14, a, mats=[k, k, a, a, a, b, a, a, b, a]) + lathe([(.17, .5), (.17, 1.35), (.17, 1.35), (0, 1.4)], 5 if small else 8, k)
def hand(small=0):                                         # the sticky hand: soft, half clear, on a band
    g = Mat((120, 214, 120), .8, .8, alpha=23, gloss=13, order=2); f = Mat((120, 214, 120), .8, .8, alpha=23, order=2); e, n = (0, 1) if small else (.07, 1); m = rbox(1.25, 1.2, .3, .3, g, 0 if small else .1, 1 if small else 2).at(T(0, .5, 0))
    for x, a, l in ((-.48, 14, .82), (-.17, 4, .98), (.16, -5, .95), (.47, -15, .76)): m = m + rbox(.29, l, .26, .13, f, e, n).at(T(x, 1.0, 0) @ R('z', a) @ T(0, l / 2, 0))
    return m + rbox(.30, .85, .26, .13, f, e, n).at(T(.55, .35, 0) @ R('z', -58) @ T(0, .4, 0))

LIMIT = dict(polys=3800, verts=14500)                # the sum of all parts; machine, capsule and content are never drawn together

def sheet(k): return modes(120, (212 * k, 1, 34), (348 * k, .8, 28), (592 * k, .6, 20), (985 * k, .4, 15), (1640 * k, .25, 10))         # the sheet metal of the cabinet
def hollow(k): return modes(36, (930 * k, .7, 13), (1540 * k, 1, 12), (2420 * k, .6, 9), (3480 * k, .3, 6))                                 # an empty capsule
def coin_(k): return modes(150, (4800 * k, .35, 60), (11900 * k, .8, 90), (8100 * k, .5, 70), (1250 * k, .5, 16), (2300 * k, .4, 14))      # 24 mm of cupronickel, and the tin box
def crackle(ms, seed, dens=1.0):                    # paper: many small breaks, from loud to soft in no order
    r = np.random.default_rng(seed); n = int(ms / 1000 * RATE); x = np.zeros(n)
    for t in r.uniform(0, n * .92, int(ms * .55 * dens)): x[int(t)] += r.choice((-1, 1)) * r.pareto(1.6) * .2
    e = np.interp(np.arange(n), np.linspace(0, n, 7), np.r_[.15, r.uniform(.4, 1, 4), .5, 0]); return bp(np.clip(x, -2, 2), 1300, 8200, 1) * e + bp(noise(ms, seed)[:n], 2000, 7000) * e * .035
def creak(ms, seed, f):                             # plastic that sticks and slips
    r = np.random.default_rng(seed); n = int(ms / 1000 * RATE); x = np.zeros(n); t = 0.; gap = 1 / f
    while t < ms / 1000 - .008:
        x[int(t * RATE)] += r.uniform(.5, 1); gap = np.clip(gap * r.uniform(.86, 1.12), .0035, .014); t += gap
    k = modes(14, (1180, .8, 7), (2050, 1, 6), (3300, .7, 4), (4700, .35, 3)); e = np.minimum(1, np.arange(n) / (n * .25)) * np.linspace(1, .55, n); return signal.fftconvolve(x, k)[:n] * e
def sounds(b):
    tick = [cut(F + '414260.wav', a - .002, a + .032, b=.012) for a in (.325, .381, .428, .474, .527, .561)]; rat = [cut(F + '252015.wav', a, a + .034, b=.014) for a in (.281, .355, .511, .621, .74)]; brick = [cut(F + '398499.wav', a, a + .035, b=.015) for a in (1.21, 1.28, 2.42, .21)]
    thud = [cut(F + '272065.wav', a, a + .09, b=.04) for a in (.258, .505, .597)]; lidc = [cut(F + '208700.wav', a, z, b=.02) for a, z in ((.322, .42), (.835, .90), (1.165, 1.205), (1.255, 1.31))]
    b.group('TOOTH', 78, *[lp(mix((pitch(t, .62), .8, 0), (pitch(r, .72), .8, .0008), (sheet(k)[:int(.04 * RATE)] * np.linspace(1, 0, int(.04 * RATE)), .42, .0006)), 9000) for t, r, k in zip(tick, rat + rat[:1], (1, 1.05, .96, 1.09, .93, 1.02))])
    b.group('PAWL', 70, *[lp(mix((pitch(r, .55), 1, 0), (sheet(k)[:int(.045 * RATE)] * np.linspace(1, 0, int(.045 * RATE)), .8, .0005)), 3800) for r, k in zip(rat, (1, .94, 1.07, .9))])
    b.group('CLUNK', 108, *[lp(mix((pitch(l, .8), .75, 0), (sheet(k), 1, .001), (pitch(t, .7), .6, .004), (r, .4, .018)), 6500)[:int(.1 * RATE)] * np.r_[np.ones(int(.06 * RATE)), np.linspace(1, 0, int(.1 * RATE) - int(.06 * RATE))] for l, t, r, k in zip((lidc[0], lidc[1], lidc[0], lidc[3]), thud + thud[:1], rat, (.86, .93, .80, .98))])
    pill = [cut(F + '236294.wav', a, a + .03, b=.012) for a in (.10, .87)]; hits = brick + pill
    b.group('BALL', 82, *[lp(mix((bp(pitch(h, .95), 700, 7000), .7, 0), (hollow(k), 1, .0004)), 7000) for h, k in zip(hits, (1, 1.07, .93, 1.14, .88, 1.03))])
    b.group('BALL_SOFT', 44, *[lp(mix((bp(pitch(h, .8), 500, 4000), .5, 0), (hollow(k), 1, .0005)), 3400)[:int(.036 * RATE)] for h, k in zip(hits, (1.03, .95, 1.1, .9))])
    jing = [cut(F + '248036.wav', a, a + .13, b=.05) for a in (.97, 1.31, 1.42, 1.62)]; tin = [cut(F + '248046.wav', a, a + .06, b=.03) for a in (.475, .535, .593, .667)]
    b.group('COIN', 74, *[mix((hp(j, 2500), .6, 0), (coin_(k), .9, 0), (coin_(k * 1.01)[:int(.09 * RATE)], .5, g), (lp(t, 3000), .5, .001))[:int(.115 * RATE)] * np.r_[np.ones(int(.08 * RATE)), np.linspace(1, 0, int(.115 * RATE) - int(.08 * RATE))] for j, t, k, g in zip(jing, tin, (1, .97, 1.02, .985), (.046, .058, .039, .066))])
    b.group('FLAP', 66, *[lp(mix((pitch(l, 1.25), 1, 0), (hollow(k * .62), .6, .001), (pitch(h, 1.1), .3, .002)), 5200)[:int(.05 * RATE)] for l, h, k in zip(lidc, brick, (1, 1.1, .92, 1.05))])
    b.group('CREAK', 50, *[creak(ms, q, f) for ms, q, f in ((62, 3, 96), (70, 4, 120), (54, 5, 142), (66, 6, 108), (58, 7, 160))])
    def pop(k, l): n = int(.05 * RATE); t = np.arange(n) / RATE; p = np.sin(2 * np.pi * np.cumsum(np.linspace(330, 720, n) * k) / RATE) * 10 ** (-t / .021); return mix((pitch(l, 1.1), .8, 0), (hollow(k * .8), .7, 0), (p, 1, .003))[:int(.075 * RATE)]
    b.group('POP', 100, *[pop(k, l) for k, l in zip((1, 1.12, .9, 1.05), (lidc[1], lidc[3], lidc[1], lidc[2]))])
    b.group('PAPER', 56, *[crackle(ms, q) for ms, q in ((86, 11), (98, 12), (78, 13), (90, 14))])
    gl = [cut(F + '51038.wav', a, a + .062, b=.03) for a in (.0025, .389, .719, 1.388)]; b.group('GLASS', 74, *[mix((g, 1, 0), (modes(60, (3540 * k, .5, 34), (7100 * k, .35, 22)), .5, .0003)) for g, k in zip(gl, (1, 1.04, .97, 1.02))])
    b.group('RUBBER', 96, *[lp(mix((modes(75, (178 * k, 1, 34), (330 * k, .7, 22), (640 * k, .35, 12)), 1, 0), (lp(noise(16, 30 + i), 1800) * np.linspace(1, 0, int(.016 * RATE)) ** 2, .5, 0)), 2600) for i, k in enumerate((1, 1.12, .92, 1.05))])
    b.group('BITS', 62, *[mix((pitch(cut(F + '398497.wav', a, a + .045, b=.02), k), 1, 0), (bp(noise(30, 50 + i), 5000, 11000) * np.linspace(1, 0, int(.03 * RATE)) ** 2, .22, .003)) for i, (a, k) in enumerate(((1.03, 1.2), (1.12, 1.35), (1.20, 1.28), (.12, 1.42)))])
    zipp = lambda k, q: np.concatenate([decay(pitch(rat[(q + i) % 5], k * (1 + i * .02)), 9)[:int(.0125 * RATE)] * (.6 + .06 * i) for i in range(7)]); b.group('ZIP', 40, *[zipp(k, q) for q, k in enumerate((1.9, 2.1, 2.0, 2.25))])

FORM = dict(scale=.30, r=1.15, half=.95, heavy=3.0, tall=1.4)
def mini():                                         # lying on its back: a key ring's size, but the same machine
    im = Image.new('RGB', (32, 32), RED); d = ImageDraw.Draw(im); d.rectangle((2, 3, 17, 13), fill=(250, 240, 206)); d.rectangle((4, 5, 8, 11), fill=(200, 40, 40)); d.rectangle((11, 5, 15, 11), fill=(200, 40, 40)); d.rectangle((3, 18, 14, 29), fill=(70, 30, 30)); d.rectangle((3, 28, 14, 29), fill=CREAM); d.rectangle((19, 3, 30, 7), fill=(38, 72, 138)); t = Tex(im)
    red, cream, face = Mat(RED, .5, .3), Mat(CREAM, .6), Mat((255, 255, 255), .6, tex=t); m = Mesh(); chrome = Mat((196, 200, 206), .45, .7)
    m = Mesh(); up = R('z', -90)                    # its head to the right
    m = m + box(5.2, 4.0, 4.2, red, .15, front=face, uvf=lambda x, y: ((x + 2.6) / 5.2 * 31.5, (2.0 - y) / 4.0 * 31.5)).at(up @ T(0, -2.6, 2.1)) + box(5.3, .5, 4.3, cream, .06).at(up @ T(0, -.4, 2.15)) + box(5.2, .8, 4.2, red, .15).at(up @ T(0, 4.1, 2.1))
    m = m + (lathe([(.8, 0), (.8, .2), (.8, .2), (0, .22)], 8, chrome).at(R('x', 90)) + cube(1.7, .4, .4, chrome).at(T(0, 0, .4))).at(up @ T(1.3, -2.8, 4.2))
    for i, (x, y) in enumerate(((-1.7, .75), (-.25, .7), (1.3, .75), (-1.0, 1.9), (.5, 1.95), (1.8, 2.1), (-.2, 2.95))):         # capsules: two halves of six corners
        H = [(.84 * math.cos(math.radians(60 * k)), .84 * math.sin(math.radians(60 * k)), 0) for k in range(6)]; at = up @ T(x, y, 3.1 + i % 2 * .35 - (i > 2) * .5) @ R('z', 35 + i * 47)
        m = m + (Mesh().add([H[0], H[1], H[2], H[3]], (0, -.2, 1), None, Mat(CAPS[i % 6], .6)).add([H[3], H[4], H[5], H[0]], (0, -.2, 1), None, Mat((232, 232, 224), .6))).at(at)
    return m + quad(4.9, 3.6, Mat((226, 240, 244), .8, .6, alpha=9, order=2)).at(up @ T(0, 1.75, 4.1)), [t]
