#!/usr/bin/env python3
"""Builds the player's UI themes: theme.ini + theme.pak per theme.

A theme is drawn here, on the PC, with supersampling (4x) and ordered
dithering to 15-bit colour, so the console only copies pixels:

- "chrome" images: full 256x192 backgrounds per screen/view with the static
  skeuomorphic parts (panels, grooves, bezels, transport buttons).
- "patches": state pieces drawn over the chrome at run time (active tab,
  pressed buttons, segments, fills, knobs, icons, row highlight), with an
  8-bit alpha plane where they need soft edges.

The layout (coordinates) must match arm9/source/ui_gui.c.

theme.pak layout (little endian):
  char magic[4] = "DPAK"; u32 count;
  count x { char name[24]; u16 x, y, w, h; u8 alpha; u8 pad[3]; u32 offset; }
  data: BGR555 pixels (bit 15 set) w*h*2, then w*h alpha bytes if alpha.

Usage (WSL, needs numpy + Pillow): python3 tools/make_theme.py <out_dir>
Writes <out_dir>/<theme id>/theme.ini, theme.pak and preview_*.png.
"""
import math
import os
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

import pocket

S = 4                       # Supersampling factor
W, H = 256, 192

BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32)


# ---------------------------------------------------------------------------
# Canvas helpers (float RGBA in 0..1, straight alpha, supersampled)

def hexrgb(h):
    h = h.lstrip('#')
    return np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)], np.float32)


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = np.zeros((h * S, w * S, 4), np.float32)

    def over(self, rgb, a):
        """Composites colour rgb (HxWx3 or 3) with coverage/alpha a (HxW)."""
        a = np.clip(a, 0, 1)[..., None]
        rgb = np.broadcast_to(rgb, self.px[..., :3].shape)
        da = self.px[..., 3:4]
        oa = a + da * (1 - a)
        safe = np.where(oa > 0, oa, 1)
        self.px[..., :3] = (rgb * a + self.px[..., :3] * da * (1 - a)) / safe
        self.px[..., 3:4] = oa

    def down(self):
        """Box-filtered 1x image (premultiplied average)."""
        p = self.px
        pre = p[..., :3] * p[..., 3:4]
        pre = pre.reshape(self.h, S, self.w, S, 3).mean(axis=(1, 3))
        a = p[..., 3].reshape(self.h, S, self.w, S).mean(axis=(1, 3))
        rgb = np.where(a[..., None] > 1e-6, pre / np.maximum(a[..., None], 1e-6), 0)
        return np.concatenate([rgb, a[..., None]], axis=2)


def grid(c):
    ys, xs = np.mgrid[0:c.h * S, 0:c.w * S].astype(np.float32)
    return (xs + 0.5) / S, (ys + 0.5) / S


def rrect(c, x, y, w, h, r):
    """Coverage of a rounded rectangle (1x units), anti-aliased."""
    X, Y = grid(c)
    cx, cy = x + w / 2, y + h / 2
    qx = np.abs(X - cx) - (w / 2 - r)
    qy = np.abs(Y - cy) - (h / 2 - r)
    d = np.sqrt(np.maximum(qx, 0) ** 2 + np.maximum(qy, 0) ** 2) + np.minimum(np.maximum(qx, qy), 0) - r
    return np.clip(0.5 - d * S, 0, 1)


def ellipse(c, cx, cy, rx, ry):
    X, Y = grid(c)
    d = (np.sqrt(((X - cx) / rx) ** 2 + ((Y - cy) / ry) ** 2) - 1) * min(rx, ry)
    return np.clip(0.5 - d * S, 0, 1)


def ring(c, cx, cy, r0, r1):
    return np.clip(ellipse(c, cx, cy, r1, r1) - ellipse(c, cx, cy, r0, r0), 0, 1)


def vgrad(c, y0, y1, stops):
    """Vertical gradient between 1x rows y0..y1 through colour stops."""
    _, Y = grid(c)
    t = np.clip((Y - y0) / max(y1 - y0, 1e-3), 0, 1)
    pos = np.linspace(0, 1, len(stops))
    cols = np.array([hexrgb(s) for s in stops])
    out = np.zeros(Y.shape + (3,), np.float32)
    for k in range(3):
        out[..., k] = np.interp(t, pos, cols[:, k])
    return out


def radial(c, cx, cy, r, stops):
    X, Y = grid(c)
    t = np.clip(np.sqrt((X - cx) ** 2 + (Y - cy) ** 2) / r, 0, 1)
    pos = np.linspace(0, 1, len(stops))
    cols = np.array([hexrgb(s) for s in stops])
    out = np.zeros(X.shape + (3,), np.float32)
    for k in range(3):
        out[..., k] = np.interp(t, pos, cols[:, k])
    return out


def blur(a, radius):
    """Approximate Gaussian blur of a 2D array (radius in 1x pixels)."""
    r = max(1, int(radius * S))
    for _ in range(3):
        for axis in (0, 1):
            cs = np.cumsum(np.pad(a, [(r + 1, r) if i == axis else (0, 0) for i in range(2)], mode='edge'), axis=axis)
            if axis == 0:
                a = (cs[2 * r + 1:] - cs[:-2 * r - 1]) / (2 * r + 1)
            else:
                a = (cs[:, 2 * r + 1:] - cs[:, :-2 * r - 1]) / (2 * r + 1)
    return a


def shift(a, dx, dy):
    return np.roll(np.roll(a, int(dy * S), axis=0), int(dx * S), axis=1)


def shadow(c, mask, dx, dy, radius, col, alpha):
    c.over(hexrgb(col), blur(shift(mask, dx, dy), radius) * alpha)


def inner_shadow(c, mask, dx, dy, radius, col, alpha):
    inv = blur(shift(1 - mask, dx, dy), radius)
    c.over(hexrgb(col), mask * inv * alpha)


def noise(c, amount, seed=1):
    rng = np.random.default_rng(seed)
    n = rng.normal(0, amount, (c.h * S // S, c.w * S // S)).astype(np.float32)
    n = np.repeat(np.repeat(n, S, 0), S, 1)
    c.px[..., :3] = np.clip(c.px[..., :3] + n[..., None], 0, 1)


def poly(c, pts):
    """Coverage of a convex polygon given in 1x coordinates."""
    X, Y = grid(c)
    inside = np.ones(X.shape, np.float32)
    n = len(pts)
    area = sum(pts[i][0] * pts[(i + 1) % n][1] - pts[(i + 1) % n][0] * pts[i][1] for i in range(n))
    sgn = 1 if area > 0 else -1
    for i in range(n):
        x0, y0 = pts[i]
        x1, y1 = pts[(i + 1) % n]
        ex, ey = x1 - x0, y1 - y0
        ln = math.hypot(ex, ey)
        d = sgn * ((X - x0) * ey - (Y - y0) * ex) / ln
        inside = np.minimum(inside, np.clip(0.5 + d * S * -1, 0, 1) if False else np.clip(0.5 - d * S, 0, 1))
    return inside


# ---------------------------------------------------------------------------
# Output

def to_bgr555(img):
    """img: HxWx4 float -> (u16 pixels, u8 alpha) with 4x4 ordered dither."""
    h, w = img.shape[:2]
    b = BAYER[np.arange(h)[:, None] % 4, np.arange(w)[None, :] % 4]
    v = np.clip(np.floor(img[..., :3] * 31 + (b[..., None] + 0.5) / 16), 0, 31).astype(np.uint16)
    px = 0x8000 | (v[..., 2] << 10) | (v[..., 1] << 5) | v[..., 0]
    a = np.clip(np.round(img[..., 3] * 255), 0, 255).astype(np.uint8)
    return px, a


class Pak:
    def __init__(self):
        self.items = []

    def add(self, name, x, y, img, keep_alpha=True):
        px, a = to_bgr555(img)
        alpha = keep_alpha and int(a.min()) < 255
        self.items.append((name, x, y, img.shape[1], img.shape[0], alpha, px, a))

    def write(self, path):
        hdr = 8 + 40 * len(self.items)
        data = bytearray()
        entries = bytearray()
        for name, x, y, w, h, alpha, px, a in self.items:
            off = hdr + len(data)
            assert len(name) < 24, name
            entries += struct.pack('<24sHHHHB3xI', name.encode(), x, y, w, h, 1 if alpha else 0, off)
            data += px.astype('<u2').tobytes()
            if alpha:
                data += a.tobytes()
            while len(data) % 4:
                data += b'\0'
        with open(path, 'wb') as f:
            f.write(b'DPAK' + struct.pack('<I', len(self.items)) + entries + data)
        return hdr + len(data)


def flatten(img, bg):
    """Composite img over opaque bg (both HxWx4) -> opaque."""
    a = img[..., 3:4]
    out = bg.copy()
    out[..., :3] = img[..., :3] * a + bg[..., :3] * (1 - a)
    out[..., 3] = 1
    return out


# ---------------------------------------------------------------------------
# Theme styles

CRYSTAL = dict(
    id='crystal', name='Crystal', short='Crystal',
    bg=['#f3faff', '#dcefff', '#c4e3f8'],
    bar=['#9fdcfb', '#43b4ee', '#1b95da', '#1580c4'],
    bar_line='#ffffff',
    tabbar=['#ffffff', '#eef6fc', '#d8e8f4'],
    tab_on=['#8fd8fb', '#3aaeea', '#1690d6'],
    panel='#ffffff', panel_alpha=0.62, panel_edge='#ffffff', gloss=0.55,
    shadow='#1b5a86', shadow_alpha=0.28,
    groove='#cfe3f1', groove_shadow='#46708f',
    fill=['#9be2ff', '#3cb2ee', '#168dd4'],
    knob=['#ffffff', '#e7f1f8', '#c3d7e6'],
    btn=['#ffffff', '#f2f8fc', '#d6e8f4'], btn_edge='#a7c8de',
    btn_on=['#8ad6fb', '#35abe9', '#1488d0'], btn_on_edge='#1177b8',
    icon='#2f4252', icon_on='#ffffff',
    lens_outer=['#ffffff', '#dfeaf2', '#b7cbd9'], lens_ring='#9eb6c8',
    lens_core=['#b9ecff', '#39b0ee', '#0d74bb'],
    sel=['#e4f5ff', '#bfe5fa'], sel_edge='#56b6ea',
    list_panel='#ffffff', list_alpha=0.78,
    stage_spot='#ffffff', floor=['#d2e9f8', '#b6d8ee'],
    bubbles=True, grille=False, grain=0.0,
    colors=dict(text='24303c', sub='6b7d8e', hilite='0d6fb0', bar_text='ffffff', btn_text='2b3a47',
                btn_on_text='ffffff', tab_text='3a4a58', tab_on_text='ffffff', sel_text='0b4a78',
                line='dfeaf3', scroll='38a8e6', shadow='ffffff', lock_text='ffffff',
                cover_frame='ffffff', cover_shade='22', cover_gloss='4'),
)

MATTE = dict(
    id='matte', name='Matte Black', short='Matte',
    bg=['#232427', '#1c1d20', '#161719'],
    bar=['#45484d', '#2b2d31', '#1f2023', '#151618'],
    bar_line='#5a5e64',
    tabbar=['#34363a', '#26282b', '#1b1c1f'],
    tab_on=['#3a3c41', '#2c2e32', '#222326'],
    panel='#26282c', panel_alpha=1.0, panel_edge='#3b3e43', gloss=0.0,
    shadow='#000000', shadow_alpha=0.55,
    groove='#111214', groove_shadow='#000000',
    fill=['#ff9a45', '#ff7a1a', '#e2600a'],
    knob=['#5a5e64', '#3b3e43', '#2a2c30'],
    btn=['#34373b', '#2b2d31', '#232528'], btn_edge='#101113',
    btn_on=['#ff9243', '#ff7a1a', '#e5650e'], btn_on_edge='#a8480a',
    icon='#c9cdd2', icon_on='#1b1c1e',
    lens_outer=['#4a4d52', '#2a2c30', '#151618'], lens_ring='#0b0b0c',
    lens_core=['#3b3e44', '#1c1d20', '#0b0b0c'],
    sel=['#303338', '#2a2d31'], sel_edge='#ff7a1a',
    list_panel='#1f2124', list_alpha=1.0,
    stage_spot='#3a3d42', floor=['#1d1e21', '#141517'],
    bubbles=False, grille=True, grain=0.012,
    colors=dict(text='e6e8eb', sub='8d939a', hilite='ff7a1a', bar_text='c9cdd2', btn_text='c9cdd2',
                btn_on_text='1b1c1e', tab_text='9aa0a6', tab_on_text='ff7a1a', sel_text='ffffff',
                line='2a2d31', scroll='ff7a1a', shadow='', lock_text='1b1c1e',
                cover_frame='3a3d42', cover_shade='15', cover_gloss='2'),
)


# ---------------------------------------------------------------------------
# Building blocks

PULSE = dict(MATTE,
    id='pulse', name='Pulse', short='Pulse',
    bg=['#1d2043', '#12132c', '#0b0f24'],
    bar=['#26305a', '#212749', '#1a203a', '#141731'], bar_line='#7377ae',
    tabbar=['#24284c', '#1c203d', '#171a37'], tab_on=['#383667', '#2c2b56', '#212245'],
    panel='#1f2443', panel_edge='#474e76', shadow_alpha=.46,
    groove='#0b1022', fill=['#9ffff0','#4af4d4','#1bc7ba'],
    knob=['#8081bc','#4c5083','#37375f'],
    btn=['#343861','#282c50','#212542'], btn_edge='#101434',
    btn_on=['#81fff0','#4be7cc','#26bcae'], btn_on_edge='#149e99',
    icon='#dedffc', icon_on='#101733', lens_ring='#776ce2',
    lens_outer=['#6355ae','#3a325f','#201d4f'], lens_core=['#39396b','#202549','#151831'],
    sel=['#393870','#2b2e57'], sel_edge='#54e6cf', list_panel='#151831',
    stage_spot='#6557ac', floor=['#1e214b','#10112d'], grille=False, grain=.006,
    colors=dict(text='f1f3ff',sub='afbadc',hilite='52e4c8',bar_text='e0e2ff',btn_text='dde2ff',
                btn_on_text='0e2136',tab_text='b7bfeb',tab_on_text='66f9d5',sel_text='ffffff',
                line='303660',scroll='51decb',shadow='',lock_text='0e2136',
                cover_frame='575190',cover_shade='18',cover_gloss='5'))

TAPE = dict(CRYSTAL,
    id='tape', name='Tape Deck', short='Tape',
    bg=['#f4eddb','#e6ddc9','#d9cfb9'],
    bar=['#405762','#334955','#293e49','#23333d'],bar_line='#bcb8a5',
    tabbar=['#ece3d0','#ded4bd','#cfc6ad'],tab_on=['#3e5560','#334954','#233e48'],
    panel='#faf5e8',panel_alpha=.97,panel_edge='#fffdf4',gloss=0.,
    shadow='#44382b',shadow_alpha=.35,groove='#c5b9a0',groove_shadow='#69543f',
    fill=['#ff9957','#f36a35','#c53e1f'],knob=['#fff7e6','#eadfc9','#bdb298'],
    btn=['#fffbed','#f4ebd6','#d7cdb6'],btn_edge='#8d8776',
    btn_on=['#db6036','#c74924','#a9341a'],btn_on_edge='#8c3317',
    icon='#223943',icon_on='#fff9e8',
    lens_outer=['#fcf5e0','#dfd4ba','#afa58b'],lens_ring='#555342',
    lens_core=['#fe985e','#e45830','#a82d19'],
    sel=['#fdd8ab','#f6bf8c'],sel_edge='#c14223',list_panel='#f7f1e2',list_alpha=1.,
    stage_spot='#fff2bd',floor=['#e8dcc2','#bda988'],bubbles=False,grain=.012,
    colors=dict(text='1e3138',sub='5c615b',hilite='b5371a',bar_text='ffffff',btn_text='1e3138',
                btn_on_text='fffbee',tab_text='20353f',tab_on_text='fff5de',sel_text='49271a',
                line='cfc7b7',scroll='bc4924',shadow='',lock_text='fffbee',
                cover_frame='ffecbf',cover_shade='20',cover_gloss='1'))


def highlight(t):
    return '#' + t['colors']['hilite']


def background(t):
    c = Canvas(W, H)
    c.over(vgrad(c, 0, H, t['bg']), np.ones((H * S, W * S)))
    if t['id'] == 'pulse':
        X, Y = grid(c)
        for y, col in [(92, '#9670ff'), (104, '#3ddac2')]:
            center = y + 20*np.sin(X*.026) + 9*np.cos(X*.061)
            d = np.abs(Y-center)
            c.over(hexrgb(col), .13*np.exp(-d/16) + .25*np.exp(-d/1.1))
    if t['id'] == 'tape':
        X, Y = grid(c)
        c.over(hexrgb('#fffdf0'), ((Y%3)<1)*.08)
    if t['bubbles']:
        # Soft bokeh bubbles and a light streak (Crystal).
        for (bx, by, br, a) in [(30, 150, 40, .20), (220, 40, 55, .16), (180, 170, 26, .22),
                                (90, 60, 18, .18), (245, 130, 14, .2), (10, 30, 22, .14)]:
            m = ellipse(c, bx, by, br, br)
            c.over(hexrgb('#ffffff'), m * a * 0.6)
            c.over(hexrgb('#ffffff'), ring(c, bx, by, br - 1.2, br) * a * 1.6)
            c.over(hexrgb('#ffffff'), ellipse(c, bx - br * .35, by - br * .45, br * .35, br * .2) * a * 1.4)
        streak = poly(c, [(0, 20), (256, 120), (256, 150), (0, 60)])
        c.over(hexrgb('#ffffff'), blur(streak, 8) * 0.18)
    if t['grille']:
        # Braun-style speaker grille dots over the whole surface, very faint.
        X, Y = grid(c)
        d = np.sqrt(((X % 6) - 3) ** 2 + ((Y % 6) - 3) ** 2)
        c.over(hexrgb('#000000'), np.clip(1.1 - d, 0, 1) * 0.35)
        # Vignette
        c.over(hexrgb('#000000'), np.clip((np.hypot(X - 128, Y - 96) - 90) / 120, 0, 1) * 0.5)
    if t['grain']:
        noise(c, t['grain'])
    return c


def cylinder_bar(c, t, x, y, w, h, stops, line):
    m = rrect(c, x, y, w, h, 0.01)
    c.over(vgrad(c, y, y + h, stops), m)
    c.over(hexrgb(line), rrect(c, x, y, w, 1, 0.01) * 0.6)
    c.over(hexrgb('#000000'), rrect(c, x, y + h - 1, w, 1, 0.01) * 0.35)


def panel(c, t, x, y, w, h, r, fill=None, alpha=None):
    m = rrect(c, x, y, w, h, r)
    shadow(c, m, 0, 1.5, 2.5, t['shadow'], t['shadow_alpha'])
    c.over(hexrgb(fill or t['panel']), m * (alpha if alpha is not None else t['panel_alpha']))
    if t['gloss']:
        top = rrect(c, x + 1, y + 1, w - 2, h * 0.45, max(r - 1, 1))
        c.over(vgrad(c, y, y + h * .45, ['#ffffff', '#ffffff']), top * m * 0.0 + top * t['gloss'] *
               np.clip(1 - (grid(c)[1] - y) / (h * .45), 0, 1))
    # Rim: light top edge, darker bottom edge.
    edge = np.clip(m - rrect(c, x + 1, y + 1, w - 2, h - 2, max(r - 1, 1)), 0, 1)
    _, Y = grid(c)
    top_half = np.clip(1 - (Y - y) / h * 2, 0, 1)
    c.over(hexrgb(t['panel_edge']), edge * (0.5 + 0.5 * top_half))
    if not t['gloss']:
        c.over(hexrgb('#000000'), edge * np.clip((Y - y) / h * 2 - 1, 0, 1) * 0.6)


def groove(c, t, x, y, w, h):
    r = min(w, h) / 2
    m = rrect(c, x, y, w, h, r)
    c.over(hexrgb(t['groove']), m)
    inner_shadow(c, m, 0, 1.2, 1.2, t['groove_shadow'], 0.8)
    # Lower lip highlight
    lip = np.clip(rrect(c, x, y + 1, w, h, r) - m, 0, 1)
    c.over(hexrgb('#ffffff' if t['gloss'] else '#3a3d42'), lip * 0.8)


def glossy_body(c, t, x, y, w, h, r, stops, edge, gloss=None):
    m = rrect(c, x, y, w, h, r)
    shadow(c, m, 0, 1, 1.4, t['shadow'], t['shadow_alpha'] * 0.9)
    c.over(vgrad(c, y, y + h, stops), m)
    g = t['gloss'] if gloss is None else gloss
    if g:
        hl = rrect(c, x + 1.5, y + 1, w - 3, h * 0.48, max(r - 1.5, 1))
        _, Y = grid(c)
        c.over(hexrgb('#ffffff'), hl * g * np.clip(1.15 - (Y - y) / (h * .48), 0, 1))
    else:
        # Matte bevel: light top line
        top = np.clip(m - shift(m, 0, 1), 0, 1)
        c.over(hexrgb('#5a5e64'), top * 0.8)
    rim = np.clip(m - rrect(c, x + .8, y + .8, w - 1.6, h - 1.6, max(r - .8, .5)), 0, 1)
    c.over(hexrgb(edge), rim * 0.9)
    return m


def tri(c, cx, cy, size, direction, col, alpha=1.0):
    s = size
    if direction > 0:
        pts = [(cx - s * .45, cy - s * .55), (cx + s * .55, cy), (cx - s * .45, cy + s * .55)]
    else:
        pts = [(cx + s * .45, cy - s * .55), (cx + s * .45, cy + s * .55), (cx - s * .55, cy)]
    c.over(hexrgb(col), poly(c, pts) * alpha)


def skip_icon(c, t, cx, cy, direction, col, emboss=True):
    def draw(col, dy, a):
        tri(c, cx - 5 * direction, cy + dy, 13, direction, col, a)
        tri(c, cx + 5 * direction, cy + dy, 13, direction, col, a)
        bar_x = cx + 12 * direction - (1.5 if direction > 0 else 1.5)
        c.over(hexrgb(col), rrect(c, bar_x - 1.5, cy - 7 + dy, 3, 14, 0.8) * a)
    if emboss:
        draw('#ffffff' if t['gloss'] else '#000000', 1 if t['gloss'] else -1, 0.7)
    draw(col, 0, 1)


def lens(c, t, cx, cy, r, pressed=False):
    """The play button: DSi camera lens motif (concentric rings, glass core)."""
    outer = ellipse(c, cx, cy, r, r)
    shadow(c, outer, 0, 1.5, 2.5, t['shadow'], t['shadow_alpha'] * (0.6 if pressed else 1.2))
    c.over(vgrad(c, cy - r, cy + r, t['lens_outer'] if not pressed else t['lens_outer'][::-1]), outer)
    for rr in (r - 3.5, r - 6):
        c.over(hexrgb(t['lens_ring']), ring(c, cx, cy, rr - .7, rr) * 0.9)
    core_r = r - 8
    core = ellipse(c, cx, cy + (1 if pressed else 0), core_r, core_r)
    stops = t['lens_core'] if not pressed else [t['lens_core'][1], t['lens_core'][2], t['lens_core'][2]]
    c.over(radial(c, cx - core_r * .3, cy - core_r * .35, core_r * 1.5, stops), core)
    # Specular arcs (glass)
    spec = (0.55 if not pressed else 0.3) * (1.0 if t['gloss'] else 0.3)
    c.over(hexrgb('#ffffff'), ellipse(c, cx - core_r * .35, cy - core_r * .45, core_r * .45, core_r * .25) * core * spec)
    c.over(hexrgb('#ffffff'), np.clip(ring(c, cx, cy, core_r - 1.2, core_r) * (grid(c)[1] > cy + core_r * .2), 0, 1) * 0.25)
    if t['id'] in ('matte','pulse'):
        c.over(hexrgb(highlight(t)), ring(c, cx, cy, r - 1.4, r - .4) * 0.9)


# ---------------------------------------------------------------------------
# Chrome images

def top_now(t):
    c = background(t)
    cylinder_bar(c, t, 0, 0, W, 16, t['bar'], t['bar_line'])
    # Battery shell (runtime draws the bars inside 224..245 x 6..11)
    shell = rrect(c, 222, 4, 24, 9, 1.5)
    c.over(hexrgb('#ffffff' if t['gloss'] else '#c9cdd2'), np.clip(shell - rrect(c, 223, 5, 22, 7, 1), 0, 1))
    c.over(hexrgb('#ffffff' if t['gloss'] else '#c9cdd2'), rrect(c, 246, 7, 2, 3, 0.5))
    # Art bezel (the art itself is drawn at 8,24 96x96)
    frame = rrect(c, 5, 21, 102, 102, 5)
    shadow(c, frame, 0, 2, 3, t['shadow'], t['shadow_alpha'] * 1.2)
    c.over(vgrad(c, 21, 123, t['btn']), frame)
    c.over(hexrgb('#000000'), rrect(c, 7.5, 23.5, 97, 97, 1) * 0.35)
    panel(c, t, 110, 21, 142, 99, 8)
    groove(c, t, 8, 128, 240, 6)
    panel(c, t, 6, 156, 244, 32, 7)
    return c


def top_lyrics(t):
    c = background(t)
    cylinder_bar(c, t, 0, 0, W, 16, t['bar'], t['bar_line'])
    shell = rrect(c, 222, 4, 24, 9, 1.5)
    c.over(hexrgb('#ffffff' if t['gloss'] else '#c9cdd2'), np.clip(shell - rrect(c, 223, 5, 22, 7, 1), 0, 1))
    c.over(hexrgb('#ffffff' if t['gloss'] else '#c9cdd2'), rrect(c, 246, 7, 2, 3, 0.5))
    panel(c, t, 6, 40, 244, 148, 10)
    c.over(hexrgb(t['groove']), rrect(c, 8, 35, 240, 1, 0.1) * 0.8)
    return c


def tab_base(c, t):
    cylinder_bar(c, t, 0, 0, W, 22, t['tabbar'], '#ffffff' if t['gloss'] else '#4a4d52')
    for x in (63, 127, 191):
        c.over(hexrgb('#000000'), rrect(c, x, 3, 1, 16, 0.1) * 0.25)
        c.over(hexrgb('#ffffff' if t['gloss'] else '#3a3d42'), rrect(c, x + 1, 3, 1, 16, 0.1) * 0.6)


def bot_play(t, controls=True):
    c = background(t)
    tab_base(c, t)
    if t['id']=='tape':
        for i, col in enumerate(('#d64a27','#e89727','#597671')):
            for x in (0,154):
                c.over(hexrgb(col),rrect(c,x,98+i*5,102,4,0.1))
    groove(c, t, 12, 44, 232, 8)
    if not controls:
        return c
    glossy_body(c, t, 12, 78, 64, 56, 12, t['btn'], t['btn_edge'])
    skip_icon(c, t, 44, 106, -1, t['icon'])
    glossy_body(c, t, 180, 78, 64, 56, 12, t['btn'], t['btn_edge'])
    skip_icon(c, t, 212, 106, 1, t['icon'])
    lens(c, t, 128, 106, 29)
    return c


def header_band(c, t):
    c.over(hexrgb('#ffffff' if t['gloss'] else '#000000'), rrect(c, 0, 22, W, 18, 0.1) * (0.35 if t['gloss'] else 0.25))
    c.over(hexrgb('#000000'), rrect(c, 0, 39, W, 1, 0.1) * 0.12)


def bot_list(t):
    c = background(t)
    tab_base(c, t)
    header_band(c, t)
    m = rrect(c, 0, 40, 246, 152, 0.1)
    c.over(hexrgb(t['list_panel']), m * t['list_alpha'])
    inner_shadow(c, m, 0, 1.5, 2, t['shadow'], 0.5)
    groove(c, t, 247, 42, 8, 148)
    return c


FLOW_HORIZON = 78       # Screen line of the cover centres (flow.c)
FLOW_FLOOR = 114        # Bottom edge of the centre cover


def bot_flow(t):
    c = background(t)
    tab_base(c, t)
    header_band(c, t)
    X, Y = grid(c)
    # Spotlight behind the centre cover, and a reflective floor.
    c.over(hexrgb(t['stage_spot']),
           np.clip(1 - np.hypot((X - 128) / 120, (Y - FLOW_HORIZON) / 55), 0, 1) ** 1.6 * 0.8)
    floor = np.clip((Y - FLOW_FLOOR) * 4, 0, 1)
    c.over(vgrad(c, FLOW_FLOOR, 192, t['floor']), floor * 0.55)
    edge = np.clip(1 - np.abs(X - 128) / 118, 0, 1)
    c.over(hexrgb('#ffffff' if t['gloss'] else '#3a3d42'), rrect(c, 10, FLOW_FLOOR, 236, 1, 0.1) * edge * 0.7)
    # Label plate for the name of the centre entry.
    panel(c, t, 14, 145, 228, 43, 9, fill=t['panel'], alpha=t['panel_alpha'] * 0.8)
    return c


SET_Y0, SET_DY, SET_ROWS = 49, 28, 5   # ui_prefs.inc


def bot_settings(t):
    c = background(t)
    tab_base(c, t)
    panel(c, t, 2, 22, 252, 169, 9)
    for r in range(1, SET_ROWS):
        y = SET_Y0 + r * SET_DY - 1
        c.over(hexrgb(t['groove']), rrect(c, 8, y, 240, 1, 0.1) * 0.6)
    return c


EQ_COL_X, EQ_COL_W, EQ_TOP, EQ_MID, EQ_BOT = 8, 24, 74, 118, 162    # ui_gui.c


def bot_eq(t):
    """Equalizer page: ten slider grooves, the 0 dB line and +-6/12 dB ticks."""
    c = background(t)
    tab_base(c, t)
    panel(c, t, 2, 22, 252, 169, 9)
    c.over(hexrgb(t['groove']), rrect(c, 8, 67, 240, 1, 0.1) * 0.6)
    line = '#ffffff' if t['gloss'] else '#4a4d52'
    for db in (12, 6, -6, -12):
        y = EQ_MID - db * (EQ_MID - EQ_TOP) / 12
        c.over(hexrgb(t['groove']), rrect(c, 10, y, 236, 1, 0.1) * 0.35)
    c.over(hexrgb(t['groove_shadow']), rrect(c, 8, EQ_MID, 240, 1, 0.1) * 0.45)
    c.over(hexrgb(line), rrect(c, 8, EQ_MID + 1, 240, 1, 0.1) * 0.3)
    for b in range(10):
        cx = EQ_COL_X + b * EQ_COL_W + EQ_COL_W / 2
        groove(c, t, cx - 3, EQ_TOP - 3, 6, EQ_BOT - EQ_TOP + 6)
    return c


# ---------------------------------------------------------------------------
# Patches

def patch_canvas(w, h):
    return Canvas(w, h)


def button_canvas(t, w, h, on, r=7):
    c = patch_canvas(w, h)
    glossy_body(c, t, 1, 1, w - 2, h - 3, r, t['btn_on'] if on else t['btn'],
                t['btn_on_edge'] if on else t['btn_edge'])
    return c


def btn_patch(t, w, h, on, r=7):
    return button_canvas(t, w, h, on, r).down()


BUTTONS = [(58, 32, 'btn4'), (32, 20, 'seg32'), (40, 20, 'seg40'), (54, 20, 'seg54'),
           (82, 20, 'seg82'), (46, 14, 'pill46'), (48, 14, 'pill48'), (76, 14, 'pill76')]


def cover_canvas(t, size, kind):
    c = patch_canvas(size, size)
    c.over(vgrad(c, 0, size, t['btn'] if kind == 'folder' else t['btn_on']), rrect(c, 0, 0, size, size, 0.1))
    k = size / 64
    col = '#ffffff' if (kind == 'note' and t['gloss']) else (t['icon'] if kind == 'folder' else t['icon_on'])
    if kind == 'note' and t['id']=='pulse':
        x,y=grid(c)
        radius=np.hypot(x/k-32,y/k-32)
        c.over(vgrad(c,0,size,['#4d3d94','#231745','#151530']),np.ones_like(x))
        c.over(hexrgb('#070b19'),ellipse(c,32*k,32*k,27*k,27*k))
        grooves=((radius%2.4)<.5)*((radius<26)&(radius>11))
        c.over(hexrgb('#8184d3'),grooves*.5)
        c.over(hexrgb('#a196ff'),ring(c,32*k,32*k,26.5*k,27.3*k))
        c.over(hexrgb('#54e9c9'),ellipse(c,32*k,32*k,10*k,10*k))
        c.over(hexrgb('#111633'),ellipse(c,32*k,32*k,2*k,2*k))
        arc=(np.abs(x-y)<4*k)*(radius>11)*(radius<26)
        c.over(hexrgb('#c2adff'),arc*.15)
    elif kind == 'note' and t['id']=='tape':
        c.over(vgrad(c,0,size,['#fcdda4','#eb8352']),np.ones_like(grid(c)[0]))
        for i,tint in enumerate(('#cf4523','#eda530','#406364')):
            c.over(hexrgb(tint),rrect(c,0,(7+i*4)*k,size,3*k,.1))
        c.over(hexrgb('#233842'),rrect(c,5*k,16*k,54*k,35*k,3*k))
        c.over(hexrgb('#fff1d6'),rrect(c,8*k,19*k,48*k,22*k,2*k))
        c.over(hexrgb('#d5432a'),rrect(c,8*k,24*k,48*k,3*k,.1))
        c.over(hexrgb('#253641'),rrect(c,13*k,28*k,38*k,11*k,5*k))
        c.over(hexrgb('#b08c61'),rrect(c,25*k,31*k,14*k,5*k,.5*k))
        for x in (19,45):
            c.over(hexrgb('#f2e4ba'),ellipse(c,x*k,33*k,4*k,4*k))
            c.over(hexrgb('#26333c'),ellipse(c,x*k,33*k,2*k,2*k))
        c.over(hexrgb('#101c20'),poly(c,[(14*k,50*k),(17*k,43*k),(47*k,43*k),(50*k,50*k)]))
    elif kind == 'note':
        c.over(hexrgb(col), ellipse(c, 26 * k, 44 * k, 7 * k, 5.5 * k))
        c.over(hexrgb(col), rrect(c, 31 * k, 16 * k, 3 * k, 29 * k, 1))
        c.over(hexrgb(col), poly(c, [(31 * k, 16 * k), (44 * k, 22 * k), (44 * k, 28 * k), (31 * k, 22 * k)]))
    else:
        fc = '#f2c14e' if t['gloss'] else highlight(t)
        c.over(hexrgb(fc), rrect(c, 14 * k, 20 * k, 16 * k, 8 * k, 2 * k))
        c.over(hexrgb(fc), rrect(c, 14 * k, 24 * k, 36 * k, 24 * k, 2.5 * k))
        c.over(hexrgb('#ffffff'), rrect(c, 15 * k, 25 * k, 34 * k, 6 * k, 2 * k) * 0.3)
    return c


def glyph_canvas(t, name):
    c = patch_canvas(24, 24)
    col = t['icon_on'] if t['gloss'] or t['id']=='tape' else highlight(t)
    if name == 'icon_play':
        tri(c, 13, 12, 18, 1, '#000000', 0.25)
        tri(c, 13, 11, 18, 1, col)
    else:
        for x in (6, 14):
            c.over(hexrgb('#000000'), rrect(c, x, 4, 5, 17, 1.2) * 0.25)
            c.over(hexrgb(col), rrect(c, x, 3, 5, 17, 1.2))
    return c


def tab_canvas(t):
    c = patch_canvas(63, 22)
    c.over(vgrad(c, 0, 22, t['tab_on']), rrect(c, 0, 0, 63, 22, 0.1))
    if t['gloss']:
        c.over(hexrgb('#ffffff'), rrect(c, 1, 1, 61, 9, 3) * 0.35)
    else:
        c.over(hexrgb(highlight(t)), rrect(c, 6, 19, 51, 2, 1))
    c.over(hexrgb('#000000'), rrect(c, 0, 0, 63, 22, 0.1) * 0.0)
    return c


def build(t, out):
    d = os.path.join(out, t['id'])
    os.makedirs(d, exist_ok=True)
    pak = Pak()
    chromes = {
        'top_now': top_now(t), 'top_lyrics': top_lyrics(t),
        'bot_play': bot_play(t), 'bot_list': bot_list(t), 'bot_flow': bot_flow(t),
        'bot_settings': bot_settings(t), 'bot_eq': bot_eq(t),
    }
    bg1 = {}
    for name, c in chromes.items():
        img = c.down()
        img[..., 3] = 1
        bg1[name] = img
        pak.add(name, 0, 0, img, keep_alpha=False)
        Image.fromarray((np.clip(img[..., :3], 0, 1) * 255).astype(np.uint8)).save(os.path.join(d, 'preview_%s.png' % name))

    # Tabs
    c = tab_canvas(t)
    pak.add('tab_on', 0, 0, c.down(), keep_alpha=False)

    # Buttons and segments (generic bodies; labels are drawn at run time)
    for w, h, base in BUTTONS:
        r = 6 if h >= 20 else 5
        pak.add(base + '_off', 0, 0, btn_patch(t, w, h, False, r))
        pak.add(base + '_on', 0, 0, btn_patch(t, w, h, True, r))

    # Pressed transport buttons (over the chrome)
    for name, x, direction in [('prev_dn', 12, -1), ('next_dn', 180, 1)]:
        c = patch_canvas(64, 56)
        glossy_body(c, t, 0.5, 1.5, 63, 54, 12, t['btn'][::-1], t['btn_edge'], gloss=t['gloss'] * 0.3)
        skip_icon(c, t, 32, 29, direction, t['icon'], emboss=False)
        img = flatten(c.down(), bg1['bot_play'][78:134, x:x + 64])
        pak.add(name, x, 78, img, keep_alpha=False)
    c = patch_canvas(62, 62)
    lens(c, t, 31, 31, 29, pressed=True)
    img = flatten(c.down(), bg1['bot_play'][75:137, 97:159])
    pak.add('play_dn', 97, 75, img, keep_alpha=False)

    # Play / pause glyphs, drawn centred on the lens core
    for name in ('icon_play', 'icon_pause'):
        c = glyph_canvas(t, name)
        pak.add(name, 116, 94, c.down())

    # Progress fills and the seek knob
    for name, w, h in [('seek_fill', 232, 8), ('prog_fill', 240, 6)]:
        c = patch_canvas(w, h)
        m = rrect(c, 0, 0, w, h, h / 2)
        c.over(vgrad(c, 0, h, t['fill']), m)
        if t['gloss']:
            c.over(hexrgb('#ffffff'), rrect(c, 1, 0.5, w - 2, h * .45, h / 4) * 0.5)
        pak.add(name, 0, 0, c.down())
    c = patch_canvas(13, 18)
    m = rrect(c, 1, 1, 11, 15, 5)
    shadow(c, m, 0, 1, 1, t['shadow'], 0.6)
    c.over(vgrad(c, 1, 16, t['knob']), m)
    c.over(hexrgb('#ffffff' if t['gloss'] else '#6a6e74'), rrect(c, 2.5, 2, 8, 5, 2.5) * 0.6)
    if not t['gloss']:
        c.over(hexrgb(highlight(t)), rrect(c, 5.5, 7, 2, 4, 1))
    pak.add('seek_knob', 0, 0, c.down())

    # Equalizer slider knobs (the selected band in the 'on' colours)
    for name, stops, edge in [('eq_knob', t['knob'], t['btn_edge']), ('eq_knob_on', t['btn_on'], t['btn_on_edge'])]:
        c = patch_canvas(16, 9)
        glossy_body(c, t, 0.5, 0.5, 15, 7.5, 3.5, stops, edge)
        c.over(hexrgb('#000000' if t['gloss'] else highlight(t)), rrect(c, 4, 4, 8, 1, 0.3) * 0.35)
        pak.add(name, 0, 0, c.down())

    # Glass sheen over the album art
    c = patch_canvas(96, 96)
    X, Y = grid(c)
    sheen = np.clip(1 - (X + Y * 1.4) / 90, 0, 1) * (X + Y * 1.4 < 95)
    c.over(hexrgb('#ffffff'), sheen * (0.35 if t['gloss'] else 0.12))
    c.over(hexrgb('#000000'), np.clip((Y - 80) / 16, 0, 1) * 0.15)
    pak.add('art_gloss', 8, 24, c.down())

    # Placeholders (art box and 3D cover textures)
    for size, suffix in [(96, 'art'), (64, 'cover')]:
        for kind in ('note', 'folder'):
            c = cover_canvas(t, size, kind)
            img = c.down()
            img[..., 3] = 1
            pak.add('%s_%s' % (suffix, kind), 0, 0, img, keep_alpha=False)

    # Row highlight
    for h in (14, 20):
        c = patch_canvas(246, h)
        m = rrect(c, 0, 0, 246, h, 0.1)
        c.over(vgrad(c, 0, h, t['sel']), m)
        c.over(hexrgb(t['sel_edge']), rrect(c, 0, 0, 3, h, 0.1))
        if t['gloss']:
            c.over(hexrgb('#ffffff'), rrect(c, 3, 0, 243, h * .45, 0.1) * 0.4)
        pak.add('row_sel%d' % h, 0, 0, c.down())

    # Lock banner (replaces the tabs while keys are locked)
    c = patch_canvas(256, 22)
    c.over(vgrad(c, 0, 22, t['btn_on']), rrect(c, 0, 0, 256, 22, 0.1))
    X, Y = grid(c)
    stripes = ((X + Y) % 12 < 6).astype(np.float32)
    c.over(hexrgb('#000000'), stripes * 0.08)
    pak.add('lock_banner', 0, 0, c.down(), keep_alpha=False)

    palette = dict(bg=t['bg'][1][1:], panel=t['panel'][1:], button=t['btn'][1][1:], **t['colors'])
    finish(d, pak, t['id'], t['name'], t['short'], palette)


def finish(d, pak, theme_id, name, short, palette):
    size = pak.write(os.path.join(d, 'theme.pak'))
    with open(os.path.join(d, 'theme.ini'), 'w', encoding='utf8', newline='\n') as f:
        f.write('layout=dsi\nname=%s\nshort=%s\n' % (name, short))
        for k, v in palette.items():
            f.write('%s=%s\n' % (k, v))
    print('%s: %d items, %d KB' % (theme_id, len(pak.items), size // 1024))


def build_pocket(t, out):
    d = Path(out) / t.id
    d.mkdir(parents=True, exist_ok=True)
    pak = Pak()
    pocket.pack(t, pak, BUTTONS, lambda name, img: img.save(d / f'preview_{name}.png'))
    finish(d, pak, t.id, t.name, t.short, t.palette())


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'themes'
    original = {t['id']: t for t in (CRYSTAL, MATTE, PULSE, TAPE)}
    ids = Path(__file__).with_name('themes.txt').read_text('ascii').splitlines()
    if set(ids) != original.keys() | pocket.STYLES.keys() or len(ids) != len(set(ids)):
        raise ValueError('themes.txt must list each built-in theme exactly once')
    for name in sys.argv[2:] or ids:
        if name in original:
            build(original[name], out)
        else:
            build_pocket(pocket.STYLES[name], out)


if __name__ == '__main__':
    main()
