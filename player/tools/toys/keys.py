# Four key switches on a ring: linear, tactile, clicky and double click-bar. Common 14 mm switches: pitch 19.05 mm, hole
# 14.0 mm, housing 15.6 mm, travel 4.0 mm (maker's data sheets); the caps are 18 mm at the foot, 12.4 x 14.2 on top, 9.2 high.
# Force against travel: phys.c. Sounds: the packs in sources/mech ("Keyboard sounds from Mechvibes", Hai Nguyen, CC BY 4.0),
# cut into their single contacts, and the CC0 recordings 248036 (key ring) and 248046 (plastic tray).
import json
from mold import *
from sound import *

P = 1.905
CAPS = ((248, 244, 232), (240, 116, 92), (250, 208, 84), (116, 190, 214))
INKS = ((40, 48, 70), (250, 248, 240), (120, 70, 20), (30, 60, 110))
STEMS = ((206, 52, 52), (140, 92, 62), (62, 118, 206), (240, 240, 236))
# Dots to the centimetre on top of a cap, a little fewer than the display shows there (see TOY_GUIDE.md).
KX, KY = 21.8, 15.0
SIGNS = {                                           # what stands on the caps: toys, or the keys of a player
    'note': '.....XX.....,.....XXXX...,.....XX.XXX.,.....XX...XX,.....XX...XX,.....XX..XX.,.....XX.....,..XXXXX.....,.XXXXXX.....,XXXXXXX.....,XXXXXX......,.XXXX.......',
    'play': '.XX........,.XXXX......,.XXXXXX....,.XXXXXXXX..,.XXXXXXXXXX,.XXXXXXXXXX,.XXXXXXXX..,.XXXXXX....,.XXXX......,.XX........',
    'star': '.....XX.....,.....XX.....,....XXXX....,XXXXXXXXXXXX,.XXXXXXXXXX.,..XXXXXXXX..,...XXXXXX...,..XXXXXXXX..,..XXX..XXX..,.XX......XX.',
    'heart': '..XXX..XXX..,.XXXXXXXXXX.,XXXXXXXXXXXX,XXXXXXXXXXXX,XXXXXXXXXXXX,.XXXXXXXXXX.,..XXXXXXXX..,...XXXXXX...,....XXXX....,.....XX.....',
    'pencil': '........XX..,.......XXXX.,......X.XXXX,.....XXX.XX.,....XXXXX...,...XXXXX....,..XXXXX.....,.X.XXX......,.X..X.......,.XXX........,XX.....XXXXX',
}
def tri(w, h): return [''.join('X' if x < w * (1 - abs(2 * y - h + 1) / h) else '.' for x in range(w)) for y in range(h)]
def beside(*q): return ','.join(''.join(r) for r in zip(*q))
bar, gap_ = ['XX'] * 11, ['.'] * 11; back = lambda q: [r[::-1] for r in q]
SIGNS['pause'] = beside(tri(8, 11), gap_, bar, gap_, bar); SIGNS['next'] = beside(tri(6, 11), tri(6, 11), gap_, bar); SIGNS['prev'] = beside(bar, gap_, back(tri(6, 11)), back(tri(6, 11)))
TOYS_, MUSIC = ('note', 'play', 'star', 'heart'), ('pause', 'prev', 'next', 'pencil')
LETTER = dict(Y='X...X,X...X,.X.X.,..X..,..X..,..X..,..X..', X='X...X,X...X,.X.X.,..X..,.X.X.,X...X,X...X', B='XXXX.,X...X,X...X,XXXX.,X...X,X...X,XXXX.', A='..X..,.X.X.,X...X,X...X,XXXXX,X...X,X...X')

def stamp(d, x, y, rows, c):
    for j, r in enumerate(rows.split(',')):
        for i, ch in enumerate(r):
            if ch == 'X': d.point((x + i, y + j), c)

def two(a, b):                                      # one picture of indices with two palettes: 512 bytes further on lies the other one
    pair = np.concatenate([np.array(q)[:, :, :3] for q in (a, b)], 2).reshape(-1, 6); uq, ix = np.unique(pair, axis=0, return_inverse=True); assert len(uq) < 255
    t = Tex(Image.new('RGB', (8, 8))); t.w, t.h = a.size; t.data = ((ix.reshape(-1) + 1) * (np.array(a)[:, :, 3].reshape(-1) > 0)).astype(np.uint8).tobytes(); t.clear = True
    pal = lambda q: np.array([0] + [c15(c) for c in q] + [0] * (255 - len(q)), '<u2'); t.pal = np.concatenate([pal(uq[:, :3]), pal(uq[:, 3:])]); return t

def faces():                                        # 64 x 64: a cell of 32 x 32 for each cap, 28 x 22 its top, below that the letter on its front
    out = []
    for music in (False, True):
        im = Image.new('RGBA', (64, 64)); d = ImageDraw.Draw(im)
        for i, c in enumerate(CAPS):
            x, y = i % 2 * 32, i // 2 * 32; d.rectangle((x, y, x + 31, y + 31), fill=c)
            d.rectangle((x, y + 20, x + 31, y + 22), fill=tuple(int(v * .955) for v in c))         # the front edge, worn a little darker
            d.rectangle((x, y + 23, x + 31, y + 31), fill=(0, 0, 0, 0))              # only the letter: a painted ground would be darker than the lit wall
            rows = SIGNS[(MUSIC if music else TOYS_)[i]]; w, h = len(rows.split(',')[0]), rows.count(',') + 1
            stamp(d, x + 16 - w // 2, y + 11 - h // 2, rows, INKS[i]); stamp(d, x + 3, y + 24, LETTER['YXBA'[i]], tuple(int(v * .55) for v in c))
        d.rectangle((44, 56, 51, 63), fill=(74, 80, 100)); d.ellipse((44, 56, 50, 62), fill=(168, 174, 186), outline=(40, 44, 58)); d.line((46, 59, 48, 59), fill=(60, 64, 78)); d.line((47, 58, 47, 60), fill=(60, 64, 78))
        out.append(im)
    return out

def cap_mesh(i, tx):
    c = CAPS[i]; k = tagged(Mat(c, .52, .35, gloss=8), 'CAP'); top = tagged(Mat((255, 255, 255), .66, .2, tex=tx, gloss=5), 'TOP'); front = tagged(Mat((255, 255, 255), .52, .35, tex=tx, gloss=8), 'FRONT'); g = Mesh()
    ox, oy = i % 2 * 32, i // 2 * 32; h = .92
    p0, n0 = rrect(1.80, 1.80, .16, 2); p1, n1 = rrect(1.62, 1.68, .22, 2); p1 = p1 + (0, .02); p2, n2 = rrect(1.24, 1.42, .26, 2); p2 = p2 + (0, .05)
    for (a, za, na, ua), (b, zb, nb, ub) in (((p0, 0, n0, .12), (p1, .42, n1, .2)), ((p1, .42, n1, .2), (p2, h - .05, n2, .55))):
        for j in range(len(a)): q = (j + 1) % len(a); g.add([(*a[j], za), (*a[q], za), (*b[q], zb), (*b[j], zb)], [(*na[j], ua), (*na[q], ua), (*nb[q], ub), (*nb[j], ub)], None, k)
    # From below a cap is a cup: walls 1.4 mm thick, a roof, and the post with the cross that holds the stem.
    inside = tagged(Mat([v * .66 for v in c], .5), 'CAP'); rim = Mat([v * .86 for v in c], .5); deep = .66
    i0, _ = rrect(1.52, 1.52, .08, 2); i1, ni = rrect(1.14, 1.26, .12, 2); i1 = i1 + (0, .04)
    for j in range(len(i0)):
        q = (j + 1) % len(i0); g.add([(*i0[q], 0), (*i0[j], 0), (*i1[j], deep), (*i1[q], deep)], [(*-ni[q], -.25), (*-ni[j], -.25), (*-ni[j], -.25), (*-ni[q], -.25)], None, inside)
        g.add([(*p0[q], 0), (*p0[j], 0), (*i0[j], 0), (*i0[q], 0)], (0, 0, -1), None, rim)
    cap(g, i1, deep, -1, inside)
    post = [(.29 * math.cos(math.pi * j / 4), .29 * math.sin(math.pi * j / 4)) for j in range(8)]
    for j in range(8): (ax, ay), (bx, by) = post[j], post[(j + 1) % 8]; g.add([(ax, ay, .04), (bx, by, .04), (bx, by, deep), (ax, ay, deep)], [(ax, ay, 0), (bx, by, 0), (bx, by, 0), (ax, ay, 0)], None, rim)
    cap(g, post, .04, -1, rim)
    # the hollow of the cap: a strip across, lower in the middle
    xs = (-.62, -.32, 0, .32, .62); zt = [h - .05 - (.07 if abs(x) < .1 else .045 if abs(x) < .4 else 0) for x in xs]; uv = lambda x, y: (ox + 16 + x * KX, oy + 11.6 - (y - .05) * KY)
    N = lambda x: norm(np.array((-x * .42, -.10, 1))); y0, y1 = -.66, .76
    for j in range(4):
        a, b = xs[j], xs[j + 1]; q = [(a, y0 + (.1 if j == 0 else 0), zt[j]), (b, y0 + (.1 if j == 3 else 0), zt[j + 1]), (b, y1 - (.1 if j == 3 else 0), zt[j + 1]), (a, y1 - (.1 if j == 0 else 0), zt[j])]
        g.add(q, [N(a), N(b), N(b), N(a)], [uv(v[0], v[1]) for v in q], top)
    lip = Mat([v * .92 for v in c], .55, both=True)     # its two open ends
    for j in range(4):
        for y in (-.655, .755): g.add([(xs[j], y, zt[j]), (xs[j + 1], y, zt[j + 1]), (xs[j + 1], y, h - .05), (xs[j], y, h - .05)], (0, .3 if y < 0 else -.3, .95), None, lip)
    # which button of the console it is: printed small on its front
    f = lambda t: (-.82 + .16 * t - .03, .42 + .45 * t + .008); (ya, za), (yb, zb) = f(.02), f(.96); w = 9 / KX / 2
    g.add([(-w, ya, za), (w, ya, za), (w, yb, zb), (-w, yb, zb)], (0, -.986, .165), [(ox + 1.8, oy + 31.4), (ox + 9.2, oy + 31.4), (ox + 9.2, oy + 23.7), (ox + 1.8, oy + 23.7)], front); return g

def label():                                        # on the underside, a paper sticker
    im = Image.new('RGB', (64, 32), (236, 228, 204)); d = ImageDraw.Draw(im); d.rectangle((0, 0, 63, 31), outline=(196, 186, 160)); txt(d, 32, 2, '글쇠 네 개', (70, 60, 50), mid=True); tiny(d, 3, 17, 'LIN TAC CLK BAR', (120, 60, 50))
    for i, c in enumerate(STEMS): d.rectangle((5 + i * 16, 24, 13 + i * 16, 27), fill=c, outline=(120, 110, 96))
    d.point([(40, 3), (12, 13), (55, 21), (20, 29)], fill=(200, 190, 164)); return Tex(im)

def build():
    s = Set('keys'); tx = two(*faces()); lb = label(); s.texture(lb); s.image('FACE', tx); fr = Mat((74, 80, 100), .5, .5, gloss=9); plate = Mat((40, 44, 58), .6); house = Mat((50, 54, 66), .5, .3); face = Mat((255, 255, 255), .55, .3, tex=tx)
    m = rbox(8.5, 2.7, .9, .4, fr, .12, 3).at(T(0, 0, -.45)); pin = Mat((206, 168, 84), .5, .6); led = tagged(Mat((222, 214, 190), .7), 'LED')
    for i in range(4):
        x = (i - 1.5) * P; m = m + box(1.4, 1.4, .56, house, .1).at(T(x, 0, .28)) + quad(1.62, 1.62, plate).at(T(x, 0, .006)) + cube(.62, .52, .1, plate).at(T(x, 0, .57))
        m = m + quad(.42, .16, led).at(T(x, .5, .565)) + quad(.1, .05, pin).at(T(x - .2, -.55, .565)) + quad(.1, .05, pin).at(T(x + .2, -.55, .565))
    for x, y in ((-4.0, 1.12), (4.0, 1.12), (-4.0, -1.12), (4.0, -1.12)): m = m + quad(.3, .42, face, (44, 56, 51, 63)).at(T(x, y, .004))
    under = Mesh(); foot = Mat((30, 30, 34), .5, .1)
    for x in (-3.7, 3.7):
        for y in (-.9, .9): under = under + disc(0, .26, 8, foot).at(T(x, y, .05)) + lathe([(.26, 0), (.26, .05)], 8, foot).at(R('x', 90)).at(T(x, y, 0))
    under = under + quad(3.4, 1.9, Mat((255, 255, 255), .6, tex=lb), (0, 0, 64, 32)).at(T(-.4, 0, .04)); m = m + under.at(T(0, 0, -.9) @ R('y', 180)); s.part('FRAME', m)
    for i in range(4): s.part(f'CAP{i}', cap_mesh(i, tx))
    for i, c in enumerate(STEMS): st = Mat(c, .55, .2); s.part(f'STEM{i}', cube(.42, .14, .66, st).at(T(0, 0, -.21)) + cube(.14, .42, .66, st).at(T(0, 0, -.21)) + cube(.60, .50, .16, st).at(T(0, 0, -.42)), True)
    lamp = Image.new('RGBA', (32, 32), (255, 255, 255, 0)); q = lamp.load()
    for y in range(32):
        for x in range(32): r = max(abs(x - 15.5), abs(y - 15.5)) * .55 + math.hypot(x - 15.5, y - 15.5) * .45; q[x, y] = (255, 255, 255, int(max(0, min(1, (15.5 - r) / 6)) ** 1.4 * 200))
    tl = Tex(lamp, 'a5i3'); s.texture(tl); s.part('GLOW', quad(2.5, 2.7, tagged(Mat((255, 255, 255), tex=tl, light=False, order=1), 'GLOW'), (0, 0, 32, 32)), True)
    ch = tube([(4.25 + .95 + 1.05 * math.sin(a), 1.05 * math.cos(a), -.4) for a in (2 * math.pi * i / 14 for i in range(15))], .09, 5, steel); s.part('CHAIN', ch + torus(.3, .08, 8, 4, steel).at(T(4.35, 0, -.4) @ R('x', 90)))
    s.part('SHADOW', shadow(14, 6.4), True); s.const('PITCH', P); return s

# ---- every contact is its own sound, so a slow finger hears them one by one
MECH = SRC + '/mech/'
BLUE, BROWN, BLACK = 'cherrymx-blue-pbt', 'cherrymx-brown-pbt', 'cherrymx-black-pbt'         # file names only, never shown
def key(pack, k): d = json.load(open(MECH + pack + '.json')); q = (d.get('definitions') or d['defines'])[k]['timing']; x, r = read(MECH + pack + '.wav'); return x[int(q[0][0] * r / 1000):int(q[1][1] * r / 1000)]
def strokes(pack, names, down, up):                 # windows (s) to search the bottom and the top contact
    lo, hi = [], []
    for n in names: x = key(pack, n); a = peak_after(x, *down); b = peak_after(x, *up); lo.append(part(x, a - .002, min(a + .075, b - .02), .02)); hi.append(part(x, b - .0025, len(x) / RATE, .012))
    return lo, hi
def sounds(b):
    row = ('KeyF', 'KeyG', 'KeyH', 'KeyJ', 'KeyD')      # the snaps need five to choose from, the strokes four
    for nm, pack, down, up, v in (('LIN', BLACK, (.015, .045), (.115, .16), 100), ('TAC', BROWN, (.012, .05), (.14, .19), 104), ('CLK', BLUE, (.030, .055), (.142, .175), 96)):
        lo, hi = strokes(pack, row[:4], down, up); b.group(nm + '_DOWN', v, *lo); b.group(nm + '_UP', int(v * .62), *hi)
    snap, back = [], []
    for n in row: x = key(BLUE, n); a = peak_after(x, 0, .026); snap.append(part(x, a - .0015, a + .0125, .004)); q = peak_after(x, .10, .14); back.append(part(x, q - .001, q + .011, .004))
    b.group('CLK_SNAP', 112, *snap); b.group('CLK_BACK', 34, *back)
    b.group('BAR_SNAP', 127, *[eq(pitch(s, k), (2400, 5, 1)) for s, k in zip(snap[1:5], (.84, .84, .84, .82))]); b.group('BAR_BACK', 112, *[eq(pitch(s, k), (3000, 4, 1)) for s, k in zip(snap[1:5], (.93, .93, .93, .91))])
    b.group('TOUCH', 22, *[part(key(BLACK, n), .002, .016) for n in ('KeyF', 'KeyD', 'KeyG', 'KeyH')])
    b.group('RING', 46, *[decay(hp(cut(F + '248036.wav', a, a + .20, b=.08), 2500), 150) for a in (.97, 1.31, 1.42)])
    b.group('TRAY', 70, cut(F + '248046.wav', .475, .53), cut(F + '248046.wav', .585, .66), cut(F + '248046.wav', .725, .79))
    b.group('PLACE', 78, *[lp(mix((cut(F + '248046.wav', a, a + .06, b=.03), 1, 0), (modes(90, (180, 1, 30), (330, .7, 22), (720, .4, 14)), .9, 0)), 5200) for a in (.475, .525)])

FORM = dict(scale=.40, r=.62, half=1.35, heavy=.7, tall=.75)
def mini():
    im = Image.new('RGB', (32, 8)); d = ImageDraw.Draw(im)
    for i, c in enumerate(CAPS): d.rectangle((i * 8, 0, i * 8 + 7, 7), fill=c); d.rectangle((i * 8 + 3, 2, i * 8 + 4, 4), fill=INKS[i]); d.line((i * 8, 7, i * 8 + 7, 7), fill=tuple(int(v * .85) for v in c))
    t = Tex(im); face = Mat((255, 255, 255), .64, tex=t); m = box(8.5, 2.7, .9, Mat((74, 80, 100), .5, .5), .12).at(T(0, 0, .45))
    for i, c in enumerate(CAPS):
        k = Mat(c, .54, .3); x = (i - 1.5) * P; a, b, z0, z1 = .9, .64, 1.2, 2.25
        for q in ([(-a, -a, z0), (a, -a, z0), (b, -b, z1), (-b, -b, z1)], [(a, -a, z0), (a, a, z0), (b, b, z1), (b, -b, z1)], [(a, a, z0), (-a, a, z0), (-b, b, z1), (b, b, z1)], [(-a, a, z0), (-a, -a, z0), (-b, -b, z1), (-b, b, z1)]): m.flat([(px + x, py, pz) for px, py, pz in q], k)
        m = m + quad(2 * b, 2 * b, face, (i * 8, 0, i * 8 + 8, 8)).at(T(x, 0, z1))
    return m + tube([(4.25 + .95 + 1.05 * math.sin(a), 1.05 * math.cos(a), .45) for a in (2 * math.pi * i / 8 for i in range(9))], .12, 3, steel), [t]
