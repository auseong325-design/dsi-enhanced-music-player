#!/usr/bin/env python3
"""The flipbook's GIF files in other programs, and theirs in the flipbook.
usage: test_flip.py FILES WORK TEST_FLIP   (FILES: made by test_flip)"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from PIL import Image, ImageSequence

files, work, test = sys.argv[1:4]
os.makedirs(work, exist_ok=True)
SPEED = [5, 10, 20, 40, 60, 80, 120, 150, 200, 240, 300]
W, H = 256, 192


def up(v):
    v = v.astype(np.uint16)
    c = np.stack([v & 31, v >> 5 & 31, v >> 10 & 31], -1).astype(np.uint8)
    return c << 3 | c >> 2


def check(i):
    path = f'{files}/film{i:02}.gif'
    want = up(np.fromfile(path + '.raw', '<u2').reshape(-1, H, W))
    im = Image.open(path)
    assert im.size == (W, H) and getattr(im, 'n_frames', 1) == len(want), (i, im.n_frames, len(want))
    total = 0
    for k, frame in enumerate(ImageSequence.Iterator(im)):
        assert (np.asarray(frame.convert('RGB')) == want[k]).all(), (i, k)
        total += frame.info.get('duration', 0)
    assert abs(total - len(want) * 10000 / SPEED[i]) <= 10, (i, total)
    assert (im.info.get('loop') == 0) == (i != 3), (i, im.info.get('loop'))
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-fps_mode', 'passthrough', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'],
                         check=True, capture_output=True)
    assert not raw.stderr, raw.stderr
    got = np.frombuffer(raw.stdout, np.uint8).reshape(-1, H, W, 3)
    assert len(got) == len(want) and (got == want).all(), (i, len(got), len(want))
    return f'film{i:02}: {len(want)} pages, {total} ms'


with ThreadPoolExecutor(5) as pool:
    print('\n'.join(pool.map(check, range(11))))
print('Pillow and ffmpeg show every page in its colours and time')


def bgr(rgb):
    rgb = rgb.astype(np.uint16) >> 3
    return (rgb[..., 0] | rgb[..., 1] << 5 | rgb[..., 2] << 10 | 0x8000).astype('<u2')


made = []
def foreign(name, want=None):
    made.append(f'{work}/{name}')
    if want is not None:
        want.astype('<u2').tofile(made[-1] + '.raw')
    return made[-1]


# Written again by Pillow: our block is gone, pictures may be cut to what
# changed, with clear pixels in them.
src = f'{files}/film06.gif'
want = np.fromfile(src + '.raw', '<u2').reshape(-1, H, W)
frames = [f.convert('RGB') for f in ImageSequence.Iterator(Image.open(src))]
frames[0].save(foreign('yes-pillow.gif'), save_all=True, append_images=frames[1:], duration=80, loop=0, optimize=True)
# ffmpeg keeps a changed part of each picture and clear pixels as well.
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-filter_complex', 'split[a][b];[a]palettegen=stats_mode=single[p];[b][p]paletteuse=new=1:dither=none',
                '-fps_mode', 'passthrough', foreign('yes-ffmpeg.gif')], check=True)
# A small film in four colours of another program, with all kinds of disposal.
small = []
for i in range(12):
    a = np.full((90, 121, 3), 255, np.uint8)
    a[20 + i:40 + i, 10 + 5 * i:30 + 5 * i] = (0, 0, 0)
    a[60:70, 5:100] = (230, 20, 30)
    a[5:12, 90:110] = (20, 40, 220)
    small.append(Image.fromarray(a))
for d in (1, 2, 3):
    small[0].save(foreign(f'yes-small{d}.gif'), save_all=True, append_images=small[1:], duration=120, loop=0, disposal=d)
# Too many colours, too large, not a GIF.
noise = [Image.fromarray(np.random.default_rng(i).integers(0, 255, (100, 100, 3), np.uint8)) for i in range(3)]
noise[0].save(foreign('no-colours.gif'), save_all=True, append_images=noise[1:])
Image.new('RGB', (400, 300), 'white').save(foreign('no-large.gif'))
open(foreign('no-text.gif'), 'w').write('GIF of nothing at all, just words that go on for a while')
Image.new('RGB', (64, 64), 'white').save(foreign('yes-still.gif'))
print(subprocess.run([test, files] + made, check=True, capture_output=True, text=True).stdout, end='')
