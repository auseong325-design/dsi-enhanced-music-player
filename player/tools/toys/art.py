# What the toys share: fonts, handwriting, the sheen of plastic, soft shadows, a few materials.
import math, os, random, sys
from PIL import Image, ImageDraw, ImageFont
from kit3d import *

HERE = os.path.dirname(os.path.abspath(__file__))
def project():                                      # the folder whose .local holds the fonts, recordings and work files
    p = HERE
    while not os.path.isdir(p + '/.local/toys-070'):
        q = os.path.dirname(p)
        if q == p: raise SystemExit('set TOY_FONTS, TOY_SOURCES and TOY_WORK: the project folder was not found')
        p = q
    return p.replace('\\', '/')
FONTS = os.environ.get('TOY_FONTS')                 # Galmuri11.ttf, Galmuri11-Bold.ttf and NanumPen.ttf (all OFL 1.1)
def font_file(name):
    if FONTS: return FONTS + '/' + name
    return project() + ('/.local/studio-066/fonts/' if name.startswith('Nanum') else '/.local/film/fonts/') + name
def gal(n=12, bold=False): return ImageFont.truetype(font_file('Galmuri11-Bold.ttf' if bold else 'Galmuri11.ttf'), n)
def txt(d, x, y, t, c, n=12, bold=False, mid=False):
    # Printed letters: pixels, only sizes 12, 24, 36 ... stay sharp. A Korean letter is 12 wide
    d.fontmode = '1'; f = gal(n, bold)
    if mid: x -= d.textlength(t, font=f) / 2
    d.text((round(x), y), t, font=f, fill=c)
def pen(d, x, y, t, c, n=22, mid=False):
    # Handwriting with a felt pen
    d.fontmode = 'L'; f = ImageFont.truetype(font_file('NanumPen.ttf'), n)
    if mid: x -= d.textlength(t, font=f) / 2
    d.text((x, y), t, font=f, fill=c, stroke_width=.35, stroke_fill=c)
def tilt(im, deg): return im.rotate(deg, resample=Image.BICUBIC, expand=False)
MINI = dict(zip('ABCDEFGHIJKLMNOPQRSTUVWXYZ', ('757f5 65656 74447 65556 74647 74644 74557 55755 72227 11157 55655 44447 57755 65555 75557 75744 75571 65655 74717 72222 55557 55552 55775 55255 55222 71247').split()))
def tiny(d, x, y, t, c):                            # letters of 3 x 5 pixels
    for ch in t:
        for r, h in enumerate(MINI.get(ch, '00000')):
            for b in range(3):
                if int(h, 16) >> (2 - b) & 1: d.point((x + b, y + r), c)
        x += 4

NARROW = dict(zip('ABCDEFGHIJKLMNOPQRSTUVWXYZ', ('0e11111f111111 1e11111e11111e 0e11101010110e 1e11111111111e 1f10101e10101f 1f10101e101010 0e11101711110f 1111111f111111 0e04040404040e 0702020202120c 11121418141211 1010101010101f 111b1515111111 '
    '11191513111111 0e11111111110e 1e11111e101010 0e11111115120d 1e11111e141211 0f10100e01011e 1f040404040404 1111111111110e 11111111110a04 11111115151b11 11110a040a1111 11110a04040404 1f01020408101f').split()))
SLIM = {'P': '0e09090e080808', 'Q': '0609090b0b0601', 'R': '0e09090e0a0909', 'S': '0708080601010e', 'W': '11111115151b11', 'X': '09090906090909', 'Y': '05050502020202', 'Z': '0f01020204080f'}      # of 4, for four on a key
def narrow(d, x, y, t, c):                          # letters of 5 x 7 pixels, 6 apart
    if len(t) > 3 and all(ch in SLIM for ch in t):
        for ch in t: w = {'W': 5, 'Y': 3}.get(ch, 4); d.point([(x + b, y + r) for r in range(7) for b in range(w) if int(SLIM[ch][r * 2:r * 2 + 2], 16) >> w - 1 - b & 1], fill=c); x += w + 1
        return
    for ch in t: d.point([(x + b, y + r) for r in range(7) for b in range(5) if int(NARROW[ch][r * 2:r * 2 + 2], 16) >> 4 - b & 1], fill=c); x += 6

def window_sheen(s=64):
    # A window seen in glossy plastic: two panes above, a soft floor light below.
    im = Image.new('RGBA', (s, s), (255, 255, 255, 0)); p = im.load()
    for y in range(s):
        for x in range(s):
            u, v = (x + .5) / s * 2 - 1, (y + .5) / s * 2 - 1; r = u * u + v * v; a = 0
            wx, wy = u * 1.0 + v * .16, v - u * .10
            if -.62 < wx < .02 and -.74 < wy < -.18 and not -.33 < wx < -.27: a = 235
            elif -.7 < wx < .1 and -.82 < wy < -.1: a = 90
            a = max(a, int(max(0, r - .62) * 210)); a = max(a, int(max(0, .16 - abs(v - .62)) * 420) if abs(u) < .55 else 0)
            p[x, y] = (255, 255, 255, min(255, a))
    return im
def blob(s=64):
    im = Image.new('RGBA', (s, s), (10, 14, 20, 0)); p = im.load()
    for y in range(s):
        for x in range(s):
            r = math.hypot((x + .5) / s * 2 - 1, (y + .5) / s * 2 - 1); p[x, y] = (10, 14, 20, int(max(0, min(1, (1 - r) * 1.5)) ** 1.3 * 150))
    return im
ENV, SHADE = Tex(window_sheen(), 'a5i3'), Tex(blob(), 'a5i3')
shade_mat = Mat((255, 255, 255), tex=SHADE, order=1, light=False)
def shadow(w, h): return quad(w, h, shade_mat, (0, 0, 64, 64))      # w x h, on the plane z = 0

WHITE, INK = (250, 248, 240), (34, 40, 58)
steel = Mat((190, 194, 200), .4, .7, gloss=14); brass = Mat((222, 176, 84), .42, .7, gloss=12); black = Mat((38, 38, 44), .5, .3)
glass = Mat((206, 232, 244), .9, .4, alpha=6, gloss=13, order=2)
def tagged(m, t): m.tag = t; return m               # NAME_t_LIT, _PAL, _INK: where the program finds this material's words

def pencil(L_=9.5):                                 # six sides, along +y, its point at y = -1.25; radius .40
    y = Mat((246, 190, 44), .5, .4, gloss=7); wood = Mat((236, 200, 150), .55); lead = Mat((50, 50, 58), .5, .5); red = Mat((228, 104, 110), .55)
    pr = lambda r, a, b, m, r2=None: lathe([(r, a), (r2 if r2 is not None else r, b)], 6, m)
    return pr(.40, 0, L_, y) + pr(.10, -.95, 0, wood, .40) + pr(0, -1.25, -.95, lead, .10) + pr(.42, L_, L_ + .6, steel) + pr(.38, L_ + .6, L_ + 1.2, red) + lathe([(.38, L_ + 1.2), (0, L_ + 1.25)], 6, red)
