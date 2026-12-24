# The small pictures of the pocket telephone, dot by dot: python -X utf8 make/art.py
# Everything is drawn here from numbers; nothing is traced or taken from a product, a font or a library.
# Output: gen/art.bin (256 colours, then the dots as one byte each, 0 = nothing) and gen/art.h (size and place of each).
import math, os, random, struct, sys
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__)); GEN = HERE + '/../gen/'
WHITE, DARK, CORAL, YELLOW, NIGHT = (250, 250, 250), (28, 40, 84), (232, 92, 58), (255, 206, 92), (30, 40, 84)
KEY = (1, 2, 3)                                     # nothing
ART = []
def new(w, h, c=KEY): im = Image.new('RGB', (w, h), c); d = ImageDraw.Draw(im); d.fontmode = '1'; return im, d
def art(name, w, h, f, c=KEY): im, d = new(w, h, c); f(im, d); ART.append((name, im)); return im
def dim(c, k): return tuple(max(0, min(255, int(v * k))) for v in c)
def lift(c, n): return tuple(max(0, min(255, v + n)) for v in c)

# ---- the evening behind the clock: 195 wide, the upright screen shows its middle (110)
def evening(im, d):
    r = random.Random(4); w, h = im.size
    bands = ((38, 52, 114), (44, 58, 120), (54, 66, 126), (68, 78, 132), (88, 90, 138), (112, 104, 142), (140, 118, 144), (168, 134, 146), (196, 150, 146), (220, 164, 144), (238, 180, 144), (250, 196, 150))
    B = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5)); px = im.load(); g = h - 15
    for y in range(h):
        k = min(1, y / (g - 6)) * (len(bands) - 1)
        for x in range(w): i = int(k + (B[y % 4][x % 4] + .5) / 16); px[x, y] = bands[min(len(bands) - 1, i)]
    for _ in range(38): d.point((r.randrange(w), r.randrange(1, 46)), fill=r.choice(((220, 226, 250), (180, 190, 232), (150, 160, 210))))
    for x, y in ((21, 12), (150, 30), (96, 8)): d.point([(x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)], fill=(150, 160, 210)); d.point((x, y), fill=WHITE)
    for x, t, k in ((0, 17, 0), (22, 25, 0), (49, 14, 0), (70, 21, 0), (104, 27, 0), (133, 16, 0), (158, 23, 0), (181, 18, 0)):      # further away: only their outline against the light
        d.rectangle((x, g - t, x + 20, g), fill=(112, 96, 132)); d.line((x, g - t, x + 20, g - t), fill=(134, 112, 142))
    for x, t, w_ in ((3, 24, 17), (24, 36, 18), (46, 19, 15), (65, 15, 14), (99, 17, 15), (119, 33, 17), (140, 43, 16), (160, 23, 18), (182, 31, 13)):
        d.rectangle((x, g - t, x + w_ - 1, g), fill=(66, 66, 104)); d.line((x, g - t, x + w_ - 1, g - t), fill=(94, 90, 132)); d.line((x + w_ - 1, g - t, x + w_ - 1, g), fill=(54, 54, 90))
        for wy in range(g + 4 - t, g - 3, 6): [d.rectangle((wx, wy, wx + 2, wy + 2), fill=(250, 214, 120) if r.random() < .46 else (86, 88, 128)) for wx in range(x + 3, x + w_ - 4, 5)]
    for x, y in ((32, g - 36), (148, g - 43)):       # an aerial, a water tank
        d.line((x, y - 8, x, y), fill=(54, 54, 90)); [d.line((x - 4 + i, y - 8 + i * 2, x + 4 - i, y - 8 + i * 2), fill=(54, 54, 90)) for i in range(3)]
    d.rectangle((122, g - 38, 130, g - 33), fill=(196, 150, 70)); d.line((122, g - 39, 130, g - 39), fill=(226, 184, 96)); d.line((122, g - 36, 130, g - 36), fill=(160, 118, 56))
    d.rectangle((0, g, w, h), fill=(58, 64, 90)); d.line((0, g, w, g), fill=(96, 100, 124)); d.rectangle((0, g + 1, w, g + 2), fill=(74, 80, 106)); [d.line((x, g + 9, x + 7, g + 9), fill=(246, 222, 150)) for x in range(2, w, 16)]
    for x in (40, 122): d.line((x, g - 26, x, g + 1), fill=(40, 42, 66)); d.line((x, g - 26, x + 7, g - 26), fill=(40, 42, 66)); d.rectangle((x + 4, g - 26, x + 9, g - 25), fill=(255, 238, 170))      # street lamps
def bus(im, d, x=0, y=0):
    ink, red = (62, 24, 32), (212, 58, 54); d.rounded_rectangle((x, y, x + 45, y + 20), 3, fill=red, outline=ink); d.line((x + 3, y + 1, x + 42, y + 1), fill=(240, 110, 96)); d.rectangle((x + 1, y + 13, x + 44, y + 14), fill=(250, 236, 214)); d.rectangle((x + 2, y + 3, x + 43, y + 10), fill=ink)
    for i in range(5): a = x + 3 + i * 7; d.rectangle((a, y + 4, a + 5, y + 9), fill=(255, 232, 156)); d.line((a, y + 4, a + 5, y + 4), fill=(255, 246, 206))
    d.rectangle((x + 38, y + 4, x + 42, y + 16), fill=(150, 196, 220)); d.line((x + 40, y + 4, x + 40, y + 16), fill=ink); d.point([(x + 12, y + 8), (x + 13, y + 8), (x + 12, y + 7), (x + 26, y + 8), (x + 27, y + 8), (x + 27, y + 7)], fill=(120, 84, 70)); d.rectangle((x + 44, y + 15, x + 45, y + 16), fill=(255, 246, 190))
    for wx in (x + 10, x + 34): d.ellipse((wx - 4, y + 16, wx + 4, y + 24), fill=(28, 28, 36)); d.ellipse((wx - 1, y + 19, wx + 1, y + 21), fill=(190, 194, 204))
def moon(im, d): d.ellipse((0, 0, 14, 14), fill=(255, 240, 196)); d.ellipse((-5, -2, 9, 12), fill=KEY); d.point([(11, 9), (9, 12)], fill=(236, 214, 160))

# ---- the sign of the service: T E N and an aerial, two dots a square
GLYPH = {'T': '11111 00100 00100 00100 00100 00100 00100', 'E': '11111 10000 10000 11110 10000 10000 11111', 'N': '10001 11001 10101 10011 10001 10001 10001', 'A': '0001000 0001000 0011100 0010100 0111110 0100010 1100011'}
def sign(c):
    def f(im, d):
        for n, ch in enumerate('TENA'):
            for j, r in enumerate(GLYPH[ch].split()):
                for i, b in enumerate(r): x = (n * 6 + i if ch != 'A' else 19 + i) * 2 - (0 if ch != 'A' else 2); b == '1' and d.rectangle((x, j * 2, x + 1, j * 2 + 1), fill=c)
    return f
def arc(rows):
    def f(im, d): [d.rectangle((i * 2, j * 2, i * 2 + 1, j * 2 + 1), fill=YELLOW) for j, r in enumerate(rows) for i, b in enumerate(r) if b == '1']
    return f
def mast(im, d):
    d.rectangle((3, 28, 9, 42), fill=(112, 120, 142)); d.line((3, 28, 3, 42), fill=(146, 154, 174)); d.rectangle((4, 15, 8, 27), fill=(146, 154, 176)); d.line((4, 15, 4, 27), fill=(178, 186, 204)); d.rectangle((5, 5, 7, 14), fill=(178, 186, 204)); d.line((5, 5, 5, 14), fill=(214, 220, 232)); d.ellipse((3, 0, 9, 6), fill=CORAL); d.point([(5, 1), (5, 2), (4, 2)], fill=(255, 190, 160))
def ring(r, c):
    def f(im, d): m = im.size[0] // 2; [d.arc((m - r, m - r, m + r, m + r), a, b, fill=c, width=2) for a, b in ((-38, 38), (142, 218))]
    return f

# ---- the flight
def cloud(im, d):
    for cx, cy, s in ((8, 18, 10), (66, 30, 7), (118, 8, 9), (150, 26, 6)):
        for a, b in ((0, 0), (.8, 3), (1.7, 0)): d.ellipse((cx + a * s, cy - b, cx + a * s + s * 1.6, cy + s - b), fill=(236, 240, 246))
        for a, b in ((0, 0), (.8, 3), (1.7, 0)): d.ellipse((cx + a * s, cy - b, cx + a * s + s * 1.5, cy + s * .7 - b), fill=(255, 251, 247))
def far(im, d):
    for x, t in ((0, 12), (24, 20), (48, 9), (72, 16), (97, 23), (122, 12), (146, 19), (169, 14)):
        d.rectangle((x, 24 - t, x + 21, 24), fill=(226, 206, 208)); d.line((x, 24 - t, x + 21, 24 - t), fill=(242, 226, 220)); d.line((x + 21, 24 - t, x + 21, 24), fill=(210, 190, 198)); [d.rectangle((a, b, a + 1, b + 1), fill=(206, 186, 198)) for a in range(x + 4, x + 18, 5) for b in range(28 - t, 24, 5)]
def roof(kind):                                     # a house up to its gap: green paint on the roof, as in every street of small flats
    def f(im, d):
        w, h, top = 26, 96, 14; wall = ((200, 172, 150), (190, 118, 96), (176, 164, 158), (206, 186, 150))[kind]; dk, x0 = dim(wall, .84), 2
        d.rectangle((x0, top + 4, x0 + 21, h), fill=wall); d.rectangle((x0 + 18, top + 4, x0 + 21, h), fill=dk)
        if kind == 1: [(d.line((x0, y, x0 + 21, y), fill=dk), [d.line((x0 + 3 + b * 7 + (y // 4 % 2) * 3, y + 1, x0 + 3 + b * 7 + (y // 4 % 2) * 3, y + 3), fill=dk) for b in range(3)]) for y in range(top + 8, h, 4)]
        d.rectangle((0, top, 25, top + 4), fill=(66, 148, 108)); d.line((0, top, 25, top), fill=(134, 206, 154)); d.line((0, top + 4, 25, top + 4), fill=(42, 100, 76)); d.line((x0, top + 5, x0 + 21, top + 5), fill=dim(wall, .66))
        for y in range(top + 10, h - 4, 13):
            for x in (x0 + 3, x0 + 12):
                lit = (x * 3 + y * 5 + kind * 7) % 4 > 0; d.rectangle((x, y, x + 6, y + 6), fill=(94, 78, 78)); d.rectangle((x + 1, y + 1, x + 5, y + 5), fill=(255, 226, 140) if lit else (104, 116, 152)); d.line((x + 3, y + 1, x + 3, y + 5), fill=(94, 78, 78)); d.line((x - 1, y + 7, x + 7, y + 7), fill=lift(wall, 26))
        if kind in (0, 1):                          # the tank: yellow or blue
            c = ((244, 194, 58), (82, 146, 212))[kind]; d.rectangle((6, 3, 19, top - 1), fill=c); d.rectangle((16, 3, 19, top - 1), fill=dim(c, .78)); d.line((7, 3, 7, top - 1), fill=lift(c, 40)); d.ellipse((6, 0, 19, 5), fill=lift(c, 28)); d.line((10, 0, 15, 0), fill=dim(c, .86)); [d.line((6, y, 19, y), fill=dim(c, .82)) for y in (6, 10)]
        elif kind == 2:                             # an aerial and a cat
            ink = (74, 70, 92); d.line((8, 0, 8, top - 1), fill=ink); [d.line((2 + i, 1 + i * 3, 14 - i, 1 + i * 3), fill=ink) for i in range(3)]; cat = (228, 150, 72); d.ellipse((16, 7, 22, 13), fill=cat); d.rectangle((19, 4, 23, 7), fill=cat); d.point([(19, 3), (23, 3)], fill=cat); d.line((15, 8, 14, 11), fill=cat); d.point([(20, 5), (22, 5)], fill=(50, 34, 34)); d.line((17, 9, 17, 11), fill=(188, 108, 46))
        else:                                       # jars of soy sauce and pepper paste
            for a, s in ((2, 9), (10, 11), (19, 6)): d.ellipse((a, top - s, a + s - 2, top), fill=(110, 58, 46)); d.rectangle((a + 1, top - s - 1, a + s - 3, top - s + 1), fill=(76, 40, 34)); d.line((a + 2, top - s + 3, a + 2, top - 4), fill=(180, 112, 90))
    return f
def wash(kind, sway):                               # two poles from above and what hangs between them
    def f(im, d):
        [d.line((a, 0, a, 3), fill=(116, 104, 112)) for a in (3, 24)]; d.line((0, 3, 27, 3), fill=(132, 116, 120)); d.line((0, 4, 27, 4), fill=(88, 76, 82))
        for i, c in enumerate(((236, 120, 130), (250, 250, 250), (110, 170, 226)) if not kind else ((250, 214, 110), (240, 240, 246), (150, 204, 150))):
            a = 2 + i * 8; h = (15, 17, 14)[(i + kind) % 3]; s = (0, 1, 1)[(i + sway) % 3] if sway else 0; dk = dim(c, .82)
            if (i + kind) % 3 == 0:                 # a shirt
                d.polygon([(a, 5), (a + 7, 5), (a + 7, 9), (a + 6, 8), (a + 6 + s, h), (a + 1 + s, h), (a + 1, 8), (a, 9)], fill=c); d.point([(a + 3, 5), (a + 4, 5)], fill=dk); d.line((a + 1 + s, h, a + 6 + s, h), fill=dk)
            elif (i + kind) % 3 == 1: d.polygon([(a, 5), (a + 7, 5), (a + 7 + s, h), (a + s, h)], fill=c); d.line((a + s, h, a + 7 + s, h), fill=dk); d.line((a + 5 + s // 2, 7, a + 5 + s, h - 2), fill=dk)      # a towel
            else: d.polygon([(a + 1, 5), (a + 6, 5), (a + 6 + s, h), (a + 4 + s, h), (a + 4, 9), (a + 3, 9), (a + 3 + s, h), (a + 1 + s, h)], fill=c); d.line((a + 1, 6, a + 6, 6), fill=dk)       # trousers
            d.point([(a + 1, 4), (a + 6, 4)], fill=(255, 224, 120)); d.point([(a + 1, 5), (a + 6, 5)], fill=(236, 190, 80))
    return f
def plane(u):                                       # u: its nose, up positive
    def f(im, d, x=11, y=10):
        a, b, c, e = (x - 10, y - 3 + u), (x + 11, y - u), (x - 6, y + 3 + u // 2), (x - 3, y + 7 + u // 2); ink = (58, 70, 108)
        d.polygon([a, b, c], fill=WHITE); d.polygon([c, b, e], fill=(168, 188, 220)); d.polygon([c, (x - 4, y + 1 + u // 3), b], fill=(214, 224, 242)); [d.line(q, fill=ink) for q in ((a, b), (a, c), (c, b), (c, e), (e, b))]
    return f
def icon(im, d):
    im.paste((150, 200, 236), (0, 0, 36, 36)); [d.ellipse((a, b, a + s, b + s // 2), fill=(255, 251, 247)) for a, b, s in ((3, 5, 10), (9, 3, 10), (22, 9, 9))]; d.rectangle((0, 29, 35, 35), fill=(66, 148, 108)); d.line((0, 29, 35, 29), fill=(134, 206, 154))
    q, e = new(26, 24); plane(2)(q, e); m = Image.fromarray(((np.array(q) != KEY).any(2) * 255).astype(np.uint8)); im.paste(q, (6, 8), m); d.rectangle((0, 0, 35, 35), outline=DARK)
def poster(im, d):                                  # on the first page of the service: 195 wide, the middle for the upright screen
    w, h = im.size
    for y in range(h): k = y // 6 / 6; d.line((0, y, w, y), fill=(int(126 + 126 * k), int(186 + 28 * k), int(236 - 44 * k)))
    for x0 in (0, 178): c, _ = new(178, 44); cloud(c, _); m = Image.fromarray(((np.array(c) != KEY).any(2) * 255).astype(np.uint8)); im.paste(c, (x0 - 20, -4), m)
    for i, x in enumerate((8, 40, 66, 112, 136, 168)):
        c, _ = new(26, 96); roof((1, 3, 0, 2, 1, 0)[i])(c, _); m = Image.fromarray(((np.array(c) != KEY).any(2) * 255).astype(np.uint8)); im.paste(c, (x, (17, 21, 19, 22, 16, 20)[i]), m)
    c, _ = new(26, 24); plane(3)(c, _); m = Image.fromarray(((np.array(c) != KEY).any(2) * 255).astype(np.uint8)); im.paste(c, (89, 6), m); [d.rectangle((83 - i * 6, 17 + i * i // 2, 84 - i * 6, 18 + i * i // 2), fill=WHITE) for i in range(3)]

def main():
    art('EVENING', 195, 118, evening); art('BUS', 46, 25, bus); art('MOON', 15, 15, moon)
    art('SIGN', 52, 14, sign(CORAL)); art('SIGN_WHITE', 52, 14, sign(WHITE)); art('ARC1', 14, 4, arc(('0011100', '0100010'))); art('ARC2', 14, 4, arc(('0111110', '1000001')))
    art('MAST', 13, 43, mast); [art(f'RING{i}', 2 * r + 1, 2 * r + 1, ring(r, c)) for i, (r, c) in enumerate(((9, CORAL), (17, (240, 150, 90)), (25, YELLOW)))]
    art('CLOUD', 178, 44, cloud); art('FAR', 192, 25, far); [art(f'ROOF{k}', 26, 96, roof(k)) for k in range(4)]; [art(f'WASH{k * 2 + s}', 28, 18, wash(k, s)) for k in (0, 1) for s in (0, 1)]
    [art(f'PLANE{i}', 26, 24, plane(4 - i)) for i in range(10)]; art('ICON', 36, 36, icon); art('POSTER', 195, 38, poster)
    five = lambda a: (a[..., 0] >> 3) | (a[..., 1] >> 3) << 5 | (a[..., 2] >> 3) << 10
    flat = [np.array(im).astype(int) for _, im in ART]; words = [np.where((a == KEY).all(2), -1, five(a)) for a in flat]; colours = sorted({int(v) for w in words for v in np.unique(w) if v >= 0}); assert len(colours) < 256, len(colours)
    place = {c: i + 1 for i, c in enumerate(colours)}; place[-1] = 0; dots, table = bytearray(), []
    for (name, im), w in zip(ART, words): table.append((name, im.size[0], im.size[1], 512 + len(dots))); dots += np.vectorize(place.get)(w).astype(np.uint8).tobytes()
    os.makedirs(GEN, exist_ok=True); open(GEN + 'art.bin', 'wb').write(struct.pack('<256H', *([0] + [c | 0x8000 for c in colours] + [0] * (255 - len(colours)))) + bytes(dots))
    out = ['// Made by make/art.py. Do not edit.', '#ifndef POCKET_ART_H', '#define POCKET_ART_H', '#include <stdint.h>', 'enum {', *[f'    ART_{n},' for n, *_ in table], '    ART_ALL', '};', f'enum {{ ART_SIZE = {512 + len(dots)} }};      // gen/art.bin: 256 colours of 15 bits, then the dots',
           'typedef struct { uint16_t w, h; uint32_t at; } art_t;', 'static const art_t pocket_art[ART_ALL] = {', *[f'    {{{w}, {h}, {at}}},' for _, w, h, at in table], '};', '#endif']
    open(GEN + 'art.h', 'w', encoding='utf8', newline='\n').write('\n'.join(out) + '\n'); print(len(table), 'pictures,', len(colours), 'colours,', 512 + len(dots), 'bytes')
    if len(sys.argv) > 1:                           # a sheet to look at
        s, x, y, tall = Image.new('RGB', (420, 460), (120, 124, 132)), 4, 4, 0
        for _, im in ART:
            if x + im.size[0] > 416: x, y, tall = 4, y + tall + 4, 0
            s.paste(im, (x, y), Image.fromarray(((np.array(im) != KEY).any(2) * 255).astype(np.uint8))); x += im.size[0] + 4; tall = max(tall, im.size[1])
        s.resize((840, 920), Image.NEAREST).save(sys.argv[1])
if __name__ == '__main__': main()
