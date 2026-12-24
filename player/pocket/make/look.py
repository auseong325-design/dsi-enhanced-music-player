# Every screen of the telephone as a picture: test_pocket look DIR, then python -X utf8 make/look.py DIR Galmuri11.ttf [scale]
import glob, os, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__)); GEN = HERE + '/../gen/'
src, font, k = sys.argv[1], ImageFont.truetype(sys.argv[2], 12), int(sys.argv[3]) if len(sys.argv) > 3 else 2
raw = open(GEN + 'art.bin', 'rb').read(); pal = np.frombuffer(raw[:512], '<u2').astype(int)
rgb = np.stack([(pal >> s & 31) * 255 // 31 for s in (0, 5, 10)], 1).astype(np.uint8); dots = np.frombuffer(raw, np.uint8)
table = [tuple(int(v) for v in l.strip(' {},\n').split(',')) for l in open(GEN + 'art.h', encoding='utf-8') if l.startswith('    {') and l[5].isdigit()]
hexa = lambda s: tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))
wide = lambda t: int(font.getlength(t))
over = []
def clash(boxes, path):
    for i, (a, x, y, n) in enumerate(boxes):
        for b, u, v, m in boxes[:i]:
            if a != b and abs(y - v) < 11 and x < u + m + 3 and u < x + n + 3 and not (x, y) == (u + 0, v): over.append((os.path.basename(path), 'too near:', a, b))
def picture(path):
    lines = open(path, encoding='utf-8').read().split('\n'); _, w, h = lines[0].split(); im = Image.new('RGB', (int(w), int(h)), (255, 0, 255)); d = ImageDraw.Draw(im); d.fontmode = '1'; boxes = []
    for l in lines[1:]:
        if not l: continue
        a = l.split(' ', 6)
        if a[0] == 'F': x, y, ww, hh = map(int, a[1:5]); d.rectangle((x, y, x + ww - 1, y + hh - 1), fill=hexa(a[5]))
        elif a[0] == 'A':
            i, x, y, top, low = map(int, a[1:6]); ww, hh, at = table[i]; s = dots[at:at + ww * hh].reshape(hh, ww); m = s > 0; yy = np.arange(y, y + hh); m = m & ((yy >= top) & (yy < low))[:, None]
            im.paste(Image.fromarray(rgb[s]), (x, y), Image.fromarray((m * 255).astype(np.uint8)))
        elif a[0] == 'T':
            x, y, c, align, room, t = int(a[1]), int(a[2]), hexa(a[3]), int(a[4]), int(a[5]), a[6] if len(a) > 6 else ''
            n = wide(t); left = x if not align else x - n // 2 if align == 1 else x - n
            if n > room or left < 0 or left + n > im.width: over.append((os.path.basename(path), t, n, room, left))
            boxes.append((t, left, y, n)); d.text((left, y), t, font=font, fill=c)
    clash(boxes, path); return im
for lang in ('ko', 'en'):
    ims = [(os.path.basename(p)[:-7], picture(p)) for p in sorted(glob.glob(src + '/*-%s.txt' % lang))]; rows, row, x = [], [], 0
    for n, im in ims:
        if x + im.width * k + 12 > 1500: rows.append(row); row, x = [], 0
        row.append((n, im, x)); x += im.width * k + 12
    rows.append(row); sheet = Image.new('RGB', (1500, len(rows) * (146 * k + 24)), (40, 44, 56)); d = ImageDraw.Draw(sheet); d.fontmode = '1'
    for j, row in enumerate(rows):
        for n, im, x in row: sheet.paste(im.resize((im.width * k, im.height * k), 0), (x + 6, j * (146 * k + 24) + 18)); d.text((x + 6, j * (146 * k + 24) + 3), n, font=font, fill=(220, 224, 236))
    sheet.save(src + '/sheet-%s.png' % lang)
for o in over: print('over the edge:', o)
