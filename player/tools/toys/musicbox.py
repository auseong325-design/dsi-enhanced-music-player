# The 18-note movement with a hand crank on a small wooden box.
#
# Measures. Frame of the common 18-note movement about 40 x 50 mm (US 5,949,004: "conventional ones, 40 x 50 mm
# frame size"); a shop lists the whole movement as 51 x 44 x 19 mm. A worm on the crank, a wheel on the cylinder.
# The toy keeps the arrangement and the proportions of the frame but is drawn 1.7 times as large as life with a comb
# somewhat wider still (18 teeth at 3 mm instead of about 1.3), so that a stylus finds one tooth.
# The comb is one piece of steel, its teeth longer towards the bass, held by three screws; the pins rise between
# comb and cylinder and lift the teeth from below (US 3,013,460 on the teeth and the 'beard' that damps them).
#
# Sound. One clip a tooth, computed. The model was measured on a CC0 recording of one tooth, freesound 157263
# (E5, 670 Hz): the tone falls 16 dB in a second, its octave stands 29 dB below, and the second mode of the
# clamped bar lies at 11.84 times the tone, 14 dB below, gone (20 dB) after 110 ms. A bar without weight has it at
# 6.27 and the next one at 17.55; teeth of the bass carry weight at the tip and move away from that. So here:
# 12.5 at the lowest tooth, 6.4 at the highest. Decay in a wooden box is faster than on the bare plate: 0.6 to
# 0.35 s for 20 dB. Contacts are cut from CC0 recordings: 336608 and 414260 (winding), 272065 and 248046 (wood).
import types
from mold import *
from sound import *
from musicbox_tunes import NOTES, TUNES

W, H, D, WALL = 9.6, 3.0, 5.2, .4                       # the box, outside; the origin is its middle
AY, AZ, R0 = .42, -1.22, .92                            # the axis of the cylinder and its radius
CY, TIP, X0, PITCH = .86, -.44, -3.0, .30               # height of the comb, where its teeth end, its left edge, one tooth
CX, CRY, ARM = 2.86, 1.22, 1.42                         # the crank: where its shaft lies, and its arm
LID_D = D

def grain(d, box, base, seed, k=1.0):                   # wood: long uneven lines, a few darker ones, pores
    x0, y0, x1, y1 = box; r = random.Random(seed); im = d._image; p = im.load(); n = x1 - x0
    ph = [r.random() * 6.28 for _ in range(6)]
    for y in range(y0, y1):
        for x in range(x0, x1):
            u, v = x - x0, y - y0; w = v + 2.2 * math.sin(u * .021 + ph[0]) + 1.1 * math.sin(u * .057 + ph[1])
            c = 1 + k * (.075 * math.sin(w * .62 + ph[2]) + .055 * math.sin(w * 1.37 + ph[3]) + .045 * math.sin(w * 2.9 + ph[4]) * math.sin(u * .013 + ph[5]))
            p[x, y] = tuple(int(max(0, min(255, b * c))) for b in base) + (255,)
    for _ in range(int(n * (y1 - y0) * .012)):
        x, y = r.randrange(x0, x1 - 6), r.randrange(y0, y1); q = p[x, y]
        for i in range(r.randrange(2, 7)): p[min(x1 - 1, x + i), y] = tuple(int(v * .84) for v in q[:3]) + (255,)
def shade_edge(im, box, w, f):                          # darker towards the rim
    x0, y0, x1, y1 = box; p = im.load()
    for y in range(y0, y1):
        for x in range(x0, x1):
            e = min(x - x0, x1 - 1 - x, y - y0, y1 - 1 - y)
            if e < w: k = f + (1 - f) * (e + .5) / w; p[x, y] = tuple(int(v * k) for v in p[x, y][:3]) + (255,)
def scratch(d, box, seed, n, c):
    r = random.Random(seed); x0, y0, x1, y1 = box
    for _ in range(n): x, y, l = r.uniform(x0 + 3, x1 - 12), r.uniform(y0 + 3, y1 - 3), r.uniform(3, 11); d.line((x, y, min(x1 - 2, x + l), max(y0 + 1, min(y1 - 2, y + r.uniform(-3, 3)))), fill=c)

WOOD = (158, 92, 54)
def build():
    s = Set('musicbox')
    # ---- pictures. All wood in one: front, side, lid outside, lid inside, rim
    a = Image.new('RGBA', (256, 128)); d = ImageDraw.Draw(a)
    FR, SI, LO, LI, RI = (0, 0, 136, 40), (136, 0, 210, 40), (0, 40, 128, 100), (128, 40, 256, 100), (0, 100, 256, 112)
    for b, sd, base in ((FR, 3, WOOD), (SI, 5, WOOD), (LO, 8, WOOD), (LI, 11, (178, 116, 74)), (RI, 17, (134, 76, 44))): grain(d, b, base, sd)
    STRING, DARK = (226, 190, 130), (92, 48, 28)
    def inlay(b, g):                                    # a light string between two dark ones
        x0, y0, x1, y1 = b
        for k, c in ((g - 1, DARK), (g, STRING), (g + 1, DARK)): d.rectangle((x0 + k, y0 + k, x1 - 1 - k, y1 - 1 - k), outline=c)
    for b in (FR, SI): inlay(b, 5)
    inlay(LO, 6)
    cx, cy = 64, 70                                     # a small star of two woods on the lid
    for i in range(8):
        t0, t1, t2 = (math.radians(45 * i + q) for q in (-22.5, 0, 22.5)); L = 17 if i % 2 == 0 else 11; o = (cx, cy); e = (cx + L * math.sin(t1), cy - L * math.cos(t1) * .8)
        for t, c in ((t0, STRING), (t2, (116, 62, 36))): d.polygon([o, (cx + 5 * math.sin(t), cy - 4 * math.cos(t)), e], fill=c)
    d.ellipse((cx - 22, cy - 18, cx + 22, cy + 18), outline=DARK); d.ellipse((cx - 23, cy - 19, cx + 23, cy + 19), outline=STRING)
    for b in (FR, SI, LO): shade_edge(a, b, 2, .72)
    shade_edge(a, LI, 5, .66)
    p = a.load()                                        # corners rubbed bare over the years
    for x0, y0, x1, y1 in (FR, LO):
        for qx, qy in ((x0, y0), (x1 - 1, y0), (x0, y1 - 1), (x1 - 1, y1 - 1)):
            for i in range(-5, 6):
                for j in range(-4, 5):
                    x, y = qx + i, qy + j
                    if x0 <= x < x1 and y0 <= y < y1 and abs(i) + abs(j) < 4 + (i * 7 + j * 3) % 3: p[x, y] = (198, 146, 98, 255)
    for b, sd in ((FR, 21), (LO, 22), (SI, 23)): scratch(d, b, sd, 9, (188, 124, 80)); scratch(d, b, sd + 9, 6, (112, 62, 36))
    # the sheet with the tune in the lid: cream paper, a double frame; the name is written by the program
    PX = (134, 44, 250, 96); d.rectangle((135, 46, 251, 97), fill=(122, 74, 46)); d.rectangle(PX, fill=(240, 228, 196)); d.rectangle((136, 46, 248, 94), outline=(150, 92, 60)); d.rectangle((138, 48, 246, 92), outline=(196, 154, 112))
    for x, y in ((138, 48), (246, 48), (138, 92), (246, 92)): d.rectangle((x - 2, y - 2, x + 2, y + 2), fill=(240, 228, 196)); d.rectangle((x - 1, y - 1, x + 1, y + 1), fill=(150, 92, 60))
    for x in (150, 234): d.line((x - 6, 48, x + 6, 48), fill=(240, 228, 196)); d.line((x - 6, 92, x + 6, 92), fill=(240, 228, 196)); [d.polygon([(x - 3, q), (x, q - 2), (x + 3, q), (x, q + 2)], fill=(150, 60, 44)) for q in (48, 92)]
    r = random.Random(6)
    for _ in range(26): x, y = r.randrange(136, 249), r.randrange(46, 95); d.point((x, y), fill=(222, 204, 164))
    for q in ((134, 44), (250, 96)): d.line((q[0] - 3 if q[0] > 200 else q[0], q[1], q[0] + (0 if q[0] > 200 else 4), q[1]), fill=(214, 194, 152))
    ta = Tex(a)
    # inside: lining, its walls, the bedplate with its screws, the comb's back
    b = Image.new('RGBA', (128, 128), (118, 26, 40, 255)); d = ImageDraw.Draw(b); p = b.load(); r = random.Random(31)
    FL, WL, BP, CB, WM, TR = (0, 0, 128, 44), (0, 44, 128, 62), (0, 62, 104, 100), (0, 100, 104, 116), (104, 62, 128, 86), (0, 116, 128, 128)
    for y in range(62):
        for x in range(128):
            nap = r.choice((-5, -2, 0, 0, 2, 4)); v = 1.0
            if y < 44: v = .60 + .40 * min(1, min(x, 127 - x, y, 43 - y) / 9)
            else: v = 1.06 - .5 * (y - 44) / 18
            p[x, y] = tuple(int(max(0, min(255, (q + nap) * v))) for q in (142, 34, 50)) + (255,)
    def metal(box, base, sd, step=1):
        q = random.Random(sd)
        for y in range(box[1], box[3]):
            k = q.uniform(-7, 7)
            for x in range(box[0], box[2]): p[x, y] = tuple(int(max(0, min(255, v + k + q.uniform(-2, 2)))) for v in base) + (255,)
    metal(BP, (196, 172, 120), 40); metal(CB, (176, 180, 186), 41)
    def screw(x, y, r_, an, c=(214, 206, 186)):
        d.ellipse((x - r_ - 1, y - r_, x + r_ + 1, y + r_ + 1), fill=(74, 66, 52)); d.ellipse((x - r_, y - r_, x + r_, y + r_), fill=c); dx, dy = math.cos(math.radians(an)) * (r_ - .6), math.sin(math.radians(an)) * (r_ - .6); d.line((x - dx, y - dy, x + dx, y + dy), fill=(70, 62, 50))
    shade_edge(b, BP, 2, .7)
    for x, y, an in ((8, 69, 20), (95, 69, 75), (8, 93, 130), (95, 93, 40)): screw(x, y, 3, an)
    d.rectangle((22, 84, 82, 97), outline=(150, 126, 80)); txt(d, 53, 84, '18 NOTES', (120, 98, 58), mid=True)
    for _ in range(16): x, y = r.randrange(2, 100), r.randrange(64, 98); d.point((x, y), fill=(150, 118, 70)); d.point((x + 1, y), fill=(162, 130, 82))
    for x in range(CB[0], CB[2]): p[x, CB[1]] = (222, 226, 230, 255); p[x, CB[3] - 1] = (110, 114, 122, 255)
    for x, an in ((14, 15), (52, 100), (89, 60)): screw(x, 108, 4, an, (206, 176, 108))
    for y in range(24):                                 # the thread of the worm: lines aslant, so that turning moves them along
        for x in range(24): k = (y + x // 4) % 6; p[104 + x, 62 + y] = ((120, 84, 36), (196, 150, 70), (246, 208, 120), (252, 224, 150), (206, 160, 78), (128, 92, 40))[k] + (255,)
    for x in range(128):                                # the skin of the cylinder: fine lines from the lathe, a dull seam
        for y in range(116, 128): k = (x * 37 % 11 - 5) * 1.6 + (6 if x % 7 == 3 else 0); p[x, y] = tuple(int(max(0, min(255, v + k))) for v in (222, 176, 88)) + (255,)
    d.line((0, 127, 127, 127), fill=(182, 138, 62)); tb = Tex(b); s.texture(ta, tb)

    wood = Mat((255, 255, 255), .56, .25, tex=ta, gloss=6); woodin = Mat((255, 255, 255), .6, .1, tex=ta); lining = Mat((255, 255, 255), .66, tex=tb); plate = Mat((255, 255, 255), .5, .5, tex=tb, gloss=7)
    gold = Mat((224, 178, 88), .42, .7, gloss=10); dull = Mat((206, 164, 88), .46, .4); st = Mat((190, 194, 200), .44, .7); iron = Mat((120, 124, 132), .44, .5); skin = Mat((255, 255, 255), .5, .6, tex=tb, gloss=9)
    uv = lambda b, i=.5: (b[0] + i, b[1] + i, b[2] - i, b[3] - i)
    X, Y, Z = W / 2, H / 2, D / 2; ix, iz = X - WALL, Z - WALL; yf = -.62
    def face(p4, m, box, o): x0, y0, x1, y1 = uv(box); o.flat(p4, m, [(x0, y1), (x1, y1), (x1, y0), (x0, y0)])
    m = Mesh()
    # ---- the box
    face([(-X, -Y, Z), (X, -Y, Z), (X, Y, Z), (-X, Y, Z)], wood, FR, m); face([(X, -Y, -Z), (-X, -Y, -Z), (-X, Y, -Z), (X, Y, -Z)], wood, FR, m)
    face([(X, -Y, Z), (X, -Y, -Z), (X, Y, -Z), (X, Y, Z)], wood, SI, m); face([(-X, -Y, -Z), (-X, -Y, Z), (-X, Y, Z), (-X, Y, -Z)], wood, SI, m); face([(-X, -Y, -Z), (X, -Y, -Z), (X, -Y, Z), (-X, -Y, Z)], woodin, RI, m)
    r0, r1, r2, r3 = RI
    for q in ([(-X, Y, Z), (X, Y, Z), (ix, Y, iz), (-ix, Y, iz)], [(X, Y, Z), (X, Y, -Z), (ix, Y, -iz), (ix, Y, iz)], [(X, Y, -Z), (-X, Y, -Z), (-ix, Y, -iz), (ix, Y, -iz)], [(-X, Y, -Z), (-X, Y, Z), (-ix, Y, iz), (-ix, Y, -iz)]):
        L_ = 128 if abs(q[0][0] - q[1][0]) > 1 else 72; i = 6 if L_ > 100 else 5; m.flat(q, woodin, [(r0 + 1, r3 - 1), (r0 + L_, r3 - 1), (r0 + L_ - i, r1 + 1), (r0 + i, r1 + 1)])
    for q in ([(ix, yf, iz), (-ix, yf, iz), (-ix, Y, iz), (ix, Y, iz)], [(ix, yf, -iz), (ix, yf, iz), (ix, Y, iz), (ix, Y, -iz)], [(-ix, yf, -iz), (ix, yf, -iz), (ix, Y, -iz), (-ix, Y, -iz)], [(-ix, yf, iz), (-ix, yf, -iz), (-ix, Y, -iz), (-ix, Y, iz)]): face(q, lining, WL, m)
    face([(-ix, yf, iz), (ix, yf, iz), (ix, yf, -iz), (-ix, yf, -iz)], lining, FL, m)
    for sx in (-1, 1): m = m + box(.9, .16, .34, dull, .04).at(T(sx * 3.1, Y + .02, -Z - .10))                       # hinges
    m = m + box(.62, .56, .10, gold, .03).at(T(0, Y - .52, Z + .04)) + cube(.16, .22, .06, iron).at(T(0, Y - .56, Z + .11))      # the plate of the lock
    for sx in (-1, 1):
        for sz in (-1, 1): m = m + cube(1.0, .22, .9, Mat((96, 54, 32), .5)).at(T(sx * (X - .5), -Y - .06, sz * (Z - .45)))
    # ---- the movement: bedplate, comb, bearings, spring, governor
    bx0, bx1, bz0, bz1, by = -4.05, 3.45, -2.05, 1.95, -.40
    face([(bx0, by, bz1), (bx1, by, bz1), (bx1, by, bz0), (bx0, by, bz0)], plate, BP, m); m.flat([(bx0, yf, bz1), (bx1, yf, bz1), (bx1, by, bz1), (bx0, by, bz1)], dull); m.flat([(bx1, yf, bz1), (bx1, yf, bz0), (bx1, by, bz0), (bx1, by, bz1)], dull)
    x1 = X0 + 18 * PITCH; zb = 1.72; q0, q1 = 1.02, .50   # the comb: its back is one piece, the slits end on a slant
    c0, c1, c2, c3 = uv(CB); m.flat([(X0 - .06, CY, zb), (x1 + .06, CY, zb), (x1 + .06, CY, q1), (X0 - .06, CY, q0)], Mat((255, 255, 255), .5, .7, tex=tb, gloss=11), [(c0, c3), (c2, c3), (c2, c1), (c0, c1)])
    m.flat([(X0, CY - .14, q0), (x1, CY - .14, q0), (x1, CY - .14, TIP + .1), (X0, CY - .14, TIP + .1)], Mat((44, 40, 38), .5))         # the dark under the teeth
    m.flat([(X0 - .06, by, zb), (x1 + .06, by, zb), (x1 + .06, CY, zb), (X0 - .06, CY, zb)], iron); m.flat([(x1 + .06, by, zb), (x1 + .06, by, q1), (x1 + .06, CY, q1), (x1 + .06, CY, zb)], iron)
    for x in (-3.28, 2.52): m = m + cube(.12, 1.5, .62, dull).at(T(x, AY - .08, AZ))
    m = m + lathe([(.62, 0), (.74, .06), (.74, .5), (.66, .58), (.16, .58), (.16, .66), (0, .66)], 12, gold).at(T(-3.72, AY - .1, AZ - .62) @ R('x', 90))    # the drum of the spring, its axis to the back
    m = m + cube(.70, .10, .70, dull).at(T(-3.68, .06, .62)) + cube(.10, .9, .16, dull).at(T(-3.98, .42, .62)) + cube(.5, .08, .16, dull).at(T(-3.76, .90, .62))    # the governor's frame
    m = m + lathe([(.24, 0), (.24, .10), (.16, .14)], 8, gold).at(T(CX, CRY, Z) @ R('x', 90))                          # the bush of the crank in the front wall
    m = m + cube(.36, 1.62, .12, dull).at(T(CX, .40, -.35))
    s.part('BOX', m)
    # ---- the lid: its hinge is the origin, closed it lies along +z. Open: turned back
    m = Mesh(); LT = .42; z0, z1 = 0, LID_D
    face([(-X, LT, z1), (X, LT, z1), (X, LT, z0), (-X, LT, z0)], wood, LO, m)
    x0, y0, xx1, y1 = uv(LI); m.flat([(-X, 0, z0), (X, 0, z0), (X, 0, z1), (-X, 0, z1)], Mat((255, 255, 255), .66, 0, .22, tex=ta), [(x0, y1), (xx1, y1), (xx1, y0), (x0, y0)])
    for q in ([(-X, 0, z1), (X, 0, z1), (X, LT, z1), (-X, LT, z1)], [(X, 0, z0), (-X, 0, z0), (-X, LT, z0), (X, LT, z0)], [(X, 0, z1), (X, 0, z0), (X, LT, z0), (X, LT, z1)], [(-X, 0, z0), (-X, 0, z1), (-X, LT, z1), (-X, LT, z0)]): face(q, woodin, RI, m)
    m = m + box(.42, .5, .10, gold, .03).at(T(0, .10, z1 + .04))
    s.part('LID', m)
    ink = Paint(128, 32); ink.tag = 'TITLE'; ink.clear = True; s.texture(ink)                                            # two lines on the sheet
    KX, KY = 128 / W, 60 / LID_D; w, h = 98 / KX * 1.14, 30 / KY * 1.25; cx, cz = 0, LID_D - (70 - 40) / KY
    im = Mat((255, 255, 255), .7, 0, .25, tex=ink); g = Mesh(); y = -.10; g.flat([(cx - w / 2, y, cz - h / 2), (cx + w / 2, y, cz - h / 2), (cx + w / 2, y, cz + h / 2), (cx - w / 2, y, cz + h / 2)], im, [(0, 30), (98, 30), (98, 0), (0, 0)]); s.part('NAME', g, True)
    # ---- the cylinder with its wheel, along x, axis at the origin; the pins are drawn by the program
    c = Mesh(); n = 18; xa, xb = -3.18, 2.40; t0 = TR
    for k in range(n):
        a0, a1 = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n; f = lambda a, x, r=R0: (x, r * math.sin(a), r * math.cos(a)); nn = lambda a: (0, math.sin(a), math.cos(a)); v = 116.5 + (10.6 if k == 0 else 9.0 * (k % 2)); w_ = 116.5 + 9.0 * ((k + 1) % 2)
        c.add([f(a0, xa), f(a0, xb), f(a1, xb), f(a1, xa)], [nn(a0)] * 2 + [nn(a1)] * 2, [(.5, v), (127.5, v), (127.5, w_), (.5, w_)], skin)
        c.add([f(a0, xb), f(a0, xb, 0), f(a1, xb)], (1, 0, 0), None, dull)
    N = 16; rw = .70; x0, x1_ = 2.66, 2.96
    for k in range(N):                                  # a tooth: two flanks and its faces
        t = [2 * math.pi * (k + q) / N for q in (0, .28, .56, .78)]; ra = [.56, rw, rw, .56]; P = [(r_ * math.sin(u), r_ * math.cos(u)) for r_, u in zip(ra, t)]; e = 2 * math.pi * (k + 1) / N; P.append((.56 * math.sin(e), .56 * math.cos(e)))
        c.flat([(x1_, *P[0]), (x1_, *P[3]), (x1_, *P[2]), (x1_, *P[1])], gold) if False else c.add([(x1_, *P[0]), (x1_, *P[3]), (x1_, *P[2]), (x1_, *P[1])], (1, 0, 0), None, dull)
        for i in (0, 1, 2): u = (t[i] + t[i + 1]) / 2 + (-.9 if i == 0 else .9 if i == 2 else 0); c.add([(x0, *P[i]), (x0, *P[i + 1]), (x1_, *P[i + 1]), (x1_, *P[i])][::-1], (0, math.sin(u), math.cos(u)), None, dull)
    c = c + lathe([(.56, 0), (.56, 0), (.2, 0), (.2, .10), (0, .10)], 12, dull).at(T(x1_, 0, 0) @ R('z', -90)) + cube(.30, .20, .20, iron).at(T(2.52, 0, 0))
    s.part('CYLINDER', c)
    # ---- the crank, along z, its shaft at the origin, the arm downwards; it turns against the clock from behind
    k = lathe([(.09, -.9 + AZ), (.09, Z + .62)], 6, st).at(R('x', 90)); wm = Mesh(); rr = .20; z0, z1 = AZ - .55, AZ + .55
    for i in range(8):
        a0, a1 = 2 * math.pi * i / 8, 2 * math.pi * (i + 1) / 8; f = lambda a, z: (rr * math.sin(a), rr * math.cos(a), z); u0, u1 = 104.5 + i * 2.9, 104.5 + (i + 1) * 2.9
        wm.add([f(a0, z0), f(a0, z1), f(a1, z1), f(a1, z0)], [(math.sin(a0), math.cos(a0), 0)] * 2 + [(math.sin(a1), math.cos(a1), 0)] * 2, [(u0, 62.5), (u0, 85.5), (u1, 85.5), (u1, 62.5)], Mat((255, 255, 255), .5, .7, tex=tb))
    zc = Z + .50; arm = rbox(.36, ARM + .36, .11, .17, st, .03, 2).at(T(0, -ARM / 2, zc)); knob = lathe([(.10, 0), (.10, .12), (.20, .16), (.30, .34), (.31, .52), (.25, .72), (.12, .82), (0, .84)], 10, Mat((238, 226, 196), .56, .5, gloss=10)).at(T(0, -ARM, zc + .05) @ R('x', 90))
    k = k + wm + arm + knob + lathe([(.17, 0), (.17, .10), (0, .13)], 8, gold).at(T(0, 0, zc + .06) @ R('x', 90)); s.part('CRANK', k)
    s.part('KNOB', lathe([(.12, .82), (0, .84)], 6, st).at(T(0, -ARM, zc + .055) @ R('x', 90)), True)
    # ---- the two wings of the governor, around y
    f = Mesh(); wing = Mat((226, 188, 104), .5, .6, both=True)
    for sg in (-1, 1): f.flat([(sg * .05, -.18, 0), (sg * .40, -.18, .05), (sg * .40, .16, .05), (sg * .05, .16, 0)], wing)
    s.part('FAN', f + cube(.08, .62, .08, iron).at(T(0, .02, 0)), True)
    # ---- the key at the back, around z, towards -z
    g = lathe([(.13, 0), (.13, .55)], 6, st).at(R('x', -90)); b2 = Mesh()
    for sg in (-1, 1): b2 = b2 + rbox(.72, .62, .14, .28, gold, .04, 2).at(T(sg * .42, 0, -.62))
    s.part('KEY', g + b2 + cube(.3, .34, .16, dull).at(T(0, 0, -.60)), True)
    s.part('SHADOW', shadow(13.6, 9.6), True)
    for k_, v in (('W', W), ('H', H), ('D', D), ('AY', AY), ('AZ', AZ), ('R', R0), ('CY', CY), ('TIP', TIP), ('X0', X0), ('PITCH', PITCH), ('CX', CX), ('CRY', CRY), ('ARM', ARM), ('CZ', zc), ('SLIT0', q0), ('SLIT1', q1), ('ZB', zb), ('KEYX', -3.72), ('KEYY', AY - .1), ('FANX', -3.68), ('FANY', .52), ('FANZ', .62)): s.const(k_, float(v))
    word = Paint(256, 16); word.tag = 'WORDS'; word.clear = True; s.image('WORDS', word)                                 # the board's own letters
    # the names of the teeth for the board, letters of 3 x 5 dots, a row of seven for each; white, so that the program gives the ink
    tiny_ = {'A': '25755', 'B': '65656', 'C': '34443', 'D': '65556', 'E': '74647', 'F': '74644', 'G': '34553', '4': '55711', '5': '74616', '6': '34752', '#': '57575'}
    nm = Image.new('RGBA', (32, 128), (255, 255, 255, 0)); d = ImageDraw.Draw(nm)
    for i, name in enumerate(reversed(NOTES)):
        x = 0
        for ch in name:
            for r_, h_ in enumerate(tiny_[ch]):
                for c_ in range(3):
                    if int(h_, 16) >> (2 - c_) & 1: d.point((x + c_, i * 7 + 1 + r_), (255, 255, 255, 255))
            x += 4
    for n_, rows in enumerate(('75557', '26227', '61247', '61216', '55711', '74616', '34752', '71244', '75757', '25716')):    # numbers of the bars
        for r_, h_ in enumerate(rows):
            for c_ in range(3):
                if int(h_, 16) >> (2 - c_) & 1: d.point((20 + c_, n_ * 7 + 1 + r_), (255, 255, 255, 255))
    s.image('NAMES', Tex(nm, 'a5i3'))
    s.const('TUNES', len(TUNES)); at = [0]
    for t in TUNES: at.append(at[-1] + len(t.encode()))
    s.table('uint16_t', 'tune', at); s.data('TUNE', ''.join(TUNES).encode())
    return s

# ------------------------------------------------------------------------------------------------ sounds
HZ = [440 * 2 ** ((n - 69) / 12) for n in (67, 69, 71, 72, 74, 76, 77, 79, 80, 81, 83, 84, 86, 87, 88, 89, 90, 91)]
# cents: a comb filed by hand is never quite in tune; the worn one has lost a little more, and one tooth is cracked
OFF = (3, -4, 2, 0, -5, 4, -2, 3, 6, -3, 2, -4, 5, -6, 1, 4, -5, 3); WORN = (-14, 9, -22, 6, -11, 13, -26, 8, 17, -9, -19, 11, -31, 15, -8, -24, 12, -17)
def second(f): return 6.4 + 6.1 * min(1, max(0, math.log(1568 / f) / math.log(1568 / 440))) ** .8
def ring(i, worn=False):
    f = HZ[i] * 2 ** ((WORN if worn else OFF)[i] / 1200); u = i / 17; t20 = .60 - .25 * u; n = int((.92 - .36 * u) * RATE); t = np.arange(n) / RATE
    o = np.sin(2 * np.pi * f * t) * 10 ** (-t / t20)
    o += .036 * np.sin(2 * np.pi * 2.001 * f * t + 1) * 10 ** (-t / .42) + .010 * np.sin(2 * np.pi * 3.003 * f * t) * 10 ** (-t / .3)
    o += .05 * np.sin(2 * np.pi * f * 1.0032 * t + 2) * 10 ** (-t / (t20 * 1.3))                                        # the neighbour that hums along
    o += modes(n / RATE * 1000 + 1, (186, .10, 60), (311, .13, 44), (452, .07, 34))[:n]                                # the box answers
    o *= 1 - np.exp(-t * (900 + 700 * u))
    if worn:                                            # a loose tooth: it touches its neighbour while it swings far
        k = 10 ** (-t / (t20 * .35)); o += .22 * k * bp(noise(n / RATE * 1000 + 1, 90 + i)[:n], 1700, 5200) / 2.2 * np.maximum(0, np.sin(2 * np.pi * f / 2 * t)) ** 6
    fade = np.clip((n / RATE - t) / (n / RATE * .38), 0, 1); return o * (.5 - .5 * np.cos(np.pi * fade))
def pluck(i, worn=False):
    f = HZ[i]; r = second(f); hit = cut(F + '157263.wav', .034, .052, b=.012); hit = hp(pitch(hit, .86 + .02 * i), 2600)
    m = modes(66, (f * r, 1, 70 if r * f < 9000 else 45), (f * r * 1.23, .16, 40), (f * r * .55, .22, 26), (min(11000, f * 17.55), .10, 22), (f * 4.98, .12, 30))
    o = mix((m, 1, .0004), (hit, .8, 0), (modes(30, (210, 1, 14), (520, .6, 9)), .25, 0)); k = int(.024 * RATE); o[-k:] *= np.linspace(1, 0, k); return o

def bake(b):
    """As Bank.bake, but each clip has its own rate, a third or a half of the circuit's, and the worn state is
    another comb, not only another recording."""
    gap = np.zeros(int(.08 * RATE))
    def lay(clips): return np.concatenate([gap] + [q for x in clips for q in (x * .8, gap)])
    fresh = [c[1] for c in b.clips]; old = [unit(b.worn.get(i, x)) * .97 for i, x in enumerate(fresh)]; pos = []; n = len(gap)
    for x in fresh: pos.append((n, len(x))); n += len(x) + len(gap)
    line, used = lay(fresh), lay(old)
    mid = b.wear(line, ['-ar 22050 -c:a wmav1 -b:a 64k a.wma', '-ar 22050 -c:a adpcm_ima_wav b.wav'])
    end = b.wear(used, ['-ar 16000 -c:a wmav1 -b:a 24k b.wma', '-ar 11025 -c:a adpcm_ima_wav c.wav'])
    jobs = []
    for w, src in enumerate((line, mid, end)):
        for (a, m), (name, _, v), (k, x0) in zip(pos, b.clips, enumerate(fresh)):
            timer = b.timer.get(k, 704); rate = 33513982 / 2 / timer; x = src[a:a + m]
            if w and m < .3 * RATE: x = punch((line, line, used)[w][a:a + m], x, *((1.2, -40, .25, 8500) if w == 1 else (3.0, -30, .12, 4200)))
            y = signal.resample(np.concatenate([x, np.zeros(512)]), int((m + 512) * rate / RATE))[:int(m * rate / RATE)]
            if w and name == 'RING': y[-40:] *= np.linspace(1, 0, 40)
            jobs.append((unit(y) * .97, timer, v))
    with cf.ProcessPoolExecutor(5) as ex: b.enc = list(ex.map(adpcm, [j[0] for j in jobs]))
    b.jobs = jobs; q = len(b.clips); np.save(b.work + '/line.npy', np.stack([line, mid, end]).astype(np.float32)); json.dump(pos, open(b.work + '/pos.json', 'w'))
    for w in range(3): print(f'    state {w}: 4-bit SNR of the notes ' + ' '.join(f'{10 * np.log10(b.enc[w * q + i][2] / max(1, b.enc[w * q + i][1])):.0f}' for i in range(18)))
    return b

def sounds(b):
    b.bake = types.MethodType(bake, b); b.worn = {i: ring(i, True) for i in range(18)}
    b.timer = {i: 1056 for i in range(14)}              # the lower teeth at a third of the rate: what the circuit adds lies above 14 kHz
    b.group('RING', 110, *[ring(i) for i in range(18)])
    b.group('PLUCK', 70, *[pluck(i) for i in range(18)])
    def buzz(sd, f, ms):                                # the damper on a tooth that still swings: one tick for every swing
        n = int(ms / 1000 * RATE); t = np.arange(n) / RATE; g = np.maximum(0, np.sin(2 * np.pi * f * t)) ** 8; return bp(noise(ms, sd)[:n] * g, 1500, 7000) * 10 ** (-t / (ms / 1000 * .7)) + .15 * np.sin(2 * np.pi * f * t) * 10 ** (-t / .02)
    b.group('BUZZ', 46, buzz(1, 520, 46), buzz(2, 560, 40), buzz(3, 490, 52), buzz(4, 540, 36))
    tick = lambda k, s_: mix((modes(34, (2620 * k, 1, 8), (4310 * k, .7, 6), (7150 * k, .5, 4), (980 * k, .35, 7)), 1, 0), (bp(noise(9, s_), 2500, 9000) * np.linspace(1, 0, int(.009 * RATE)) ** 2, .5, 0))
    b.group('CLACK', 40, *[tick(k, 50 + i) for i, k in enumerate((1, 1.12, .91, 1.21, .84, 1.05))])
    gear = [cut(F + '414260.wav', a - .002, a + .026, b=.014) for a in (.638, .752, .895, 1.317, 1.63)]
    b.group('GEAR', 26, *[lp(mix((pitch(g, .8), 1, 0), (modes(30, (640, 1, 9), (1450, .5, 6)), .4, 0)), 5200) for g in gear])
    click = [cut(F + '336608.wav', a, a + .05, b=.025) for a in (.168, .408, 3.758, 3.878, 4.058)]
    b.group('WIND', 78, *[mix((c, 1, 0), (cut(F + '414260.wav', a, a + .03, b=.015), .3, .001)) for c, a in zip(click, (.321, .432, .475, .533, .643))])
    fan = bp(noise(520, 8), 900, 3600); t = np.arange(len(fan)) / RATE; fan *= 1 + .5 * np.sin(2 * np.pi * 50 * t) + .25 * np.sin(2 * np.pi * 100 * t); b.group('WHIRR', 13, around(fan, 100), loop=True)
    wood = lambda k: modes(130, (172 * k, 1, 46), (318 * k, .75, 32), (540 * k, .45, 20), (905 * k, .28, 12))
    fall = [cut(F + '272065.wav', a, a + .07, b=.04) for a in (.258, .505, .597)] + [cut(F + '248046.wav', .475, .53, b=.03)]
    b.group('SHUT', 96, *[lp(mix((wood(k), 1, .0005), (pitch(x, .8), .6, 0), (tick(.8, 60), .12, .012)), 5200) for x, k in zip(fall, (1, 1.07, .95, 1.03))])
    b.group('KNOCK', 80, *[lp(mix((wood(k), .9, .0004), (x, .6, 0)), 6000)[:int(.09 * RATE)] * np.linspace(1, 0, int(.09 * RATE)) for x, k in zip(fall, (1.3, 1.42, 1.22, 1.5))])

FORM = dict(scale=.42, r=1.15, half=.85, heavy=1.6, tall=1.3)
def mini():
    im = Image.new('RGBA', (64, 64)); d = ImageDraw.Draw(im); grain(d, (0, 0, 64, 22), WOOD, 3); grain(d, (0, 22, 64, 64), WOOD, 8)
    for y0, y1 in ((0, 21), (22, 63)): d.rectangle((0, y0, 63, y1), outline=(110, 60, 34)); d.rectangle((3, y0 + 3, 60, y1 - 3), outline=(226, 190, 130))
    for i in range(8): t = math.radians(45 * i); L = 11 if i % 2 == 0 else 7; d.polygon([(32, 43), (32 + 3 * math.sin(t - .4), 43 - 3 * math.cos(t - .4)), (32 + L * math.sin(t), 43 - L * math.cos(t)), (32 + 3 * math.sin(t + .4), 43 - 3 * math.cos(t + .4))], fill=(226, 190, 130) if i % 2 else (116, 62, 36))
    t = Tex(im); w = Mat((255, 255, 255), .58, .2, tex=t); g = Mat((224, 178, 88), .45, .6); st = Mat((190, 194, 200), .45, .6); m = Mesh(); X, Y, Z = W / 2, D / 2, 1.9
    m.flat([(-X, -Y, 2 * Z), (X, -Y, 2 * Z), (X, Y, 2 * Z), (-X, Y, 2 * Z)], w, [(0, 64), (64, 64), (64, 22), (0, 22)])
    for q in ([(-X, -Y, 0), (X, -Y, 0), (X, -Y, 2 * Z), (-X, -Y, 2 * Z)], [(X, -Y, 0), (X, Y, 0), (X, Y, 2 * Z), (X, -Y, 2 * Z)], [(X, Y, 0), (-X, Y, 0), (-X, Y, 2 * Z), (X, Y, 2 * Z)], [(-X, Y, 0), (-X, -Y, 0), (-X, -Y, 2 * Z), (-X, Y, 2 * Z)]): m.flat(q, w, [(0, 21), (64, 21), (64, 0), (0, 0)])
    m = m + cube(.7, .1, .9, g).at(T(0, -Y - .03, 2 * Z - 1.0)) + cube(.34, .12, 1.5, st).at(T(CX, -Y - .5, 1.5)) + cube(.14, .6, .14, st).at(T(CX, -Y - .3, 2.15)) + lathe([(0, 0), (.3, .05), (.32, .5), (0, .65)], 6, Mat((238, 226, 196), .6, .4)).at(T(CX, -Y - .55, .95) @ R('x', 180))
    return m, [t]
