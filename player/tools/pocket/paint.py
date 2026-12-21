"""Small offline drawing primitives. All coordinates are in DS screen pixels."""

import math
from functools import lru_cache

import numpy as np
from PIL import Image, ImageDraw


def rgb(col):
    return tuple(bytes.fromhex(col)) if isinstance(col, str) else col


def blend(a, b, k):
    return tuple(round(x * (1 - k) + y * k) for x, y in zip(rgb(a), rgb(b)))


def alpha(col, value):
    return (*rgb(col)[:3], value)


@lru_cache(maxsize=96)
def strip(stops, length):
    points = np.linspace(0, 1, length)
    positions = np.linspace(0, 1, len(stops))
    values = np.array([rgb(c) for c in stops])
    rgba = np.column_stack([np.interp(points, positions, v) for v in values.T])
    return Image.fromarray(rgba.round().astype(np.uint8).reshape(length, 1, -1)).convert("RGBA")


class Sheet:
    def __init__(self, w, h, bg=None, *, dot=False):
        self.w, self.h = w, h
        self.s = 1 if dot else 4
        self.im = Image.new("RGBA", (w * self.s, h * self.s), rgb(bg) if bg else (0, 0, 0, 0))

    def point(self, x, y):
        return round(self.s * x), round(self.s * y)

    def _draw(self, kind, shape, color, **kwargs):
        """Blend translucent inlays without punching holes in opaque chrome."""
        color = rgb(color)
        layer = self.im if len(color) < 4 or color[-1] == 255 else Image.new("RGBA", self.im.size)
        getattr(ImageDraw.Draw(layer), kind)(shape, fill=color, **kwargs)
        if layer is not self.im:
            self.im.alpha_composite(layer)

    def box(self, x, y, w, h, color, r=0, *, oval=False):
        left, top = self.point(x, y)
        right, bottom = self.point(x + w, y + h)
        width, height = right - left, bottom - top
        if min(width, height) < 1:
            return
        kind = "ellipse" if oval else "rounded_rectangle" if r else "rectangle"
        params = {"radius": round(r * self.s)} if r and not oval else {}
        if not isinstance(color, list):
            self._draw(kind, (left, top, right - 1, bottom - 1), color, **params)
            return
        grad = strip(tuple(color), height).resize((width, height), Image.Resampling.NEAREST)
        if kind != "rectangle":
            mask = Image.new("L", grad.size)
            getattr(ImageDraw.Draw(mask), kind)((0, 0, width - 1, height - 1), fill=255, **params)
            grad.putalpha(mask)
        self.im.alpha_composite(grad, (left, top))

    def oval(self, x, y, rx, ry, color):
        self.box(x - rx, y - ry, rx * 2, ry * 2, color, oval=True)

    def circle(self, x, y, r, color):
        self.oval(x, y, r, r, color)

    def line(self, coords, col, width=1):
        self._draw("line", [self.point(*p) for p in coords], col, width=max(1, round(self.s * width)), joint="curve")

    def arc(self, x, y, rx, ry, a, b, col, width=1):
        self._draw("arc", (*self.point(x - rx, y - ry), *self.point(x + rx, y + ry)),
                   col, start=a, end=b, width=max(1, round(self.s * width)))

    def poly(self, coords, col):
        self._draw("polygon", [self.point(*p) for p in coords], col)

    def sparkle(self, x, y, r, col="ffffff"):
        self.poly([(x, y - r), (x + r * .22, y - r * .22), (x + r * .78, y),
                   (x + r * .22, y + r * .22), (x, y + r), (x - r * .22, y + r * .22),
                   (x - r * .78, y), (x - r * .22, y - r * .22)], col)

    def dial(self, x, y, radius, count, length, col, *, a=0, total=360, width=1):
        for i in range(count):
            angle = math.radians(a + total * i / count)
            self.line([(x + r * math.cos(angle), y + r * math.sin(angle))
                       for r in (radius - length, radius)], col, width)

    def stamp(self, x, y, rows, palette, scale=1):
        for dy, row in enumerate(rows):
            for dx, ch in enumerate(row):
                if ch in palette:
                    self.box(x + dx * scale, y + dy * scale, scale, scale, palette[ch])

    def finish(self, size=None):
        size = size or (self.w, self.h)
        if self.im.size == size:
            return self.im
        # BOX is also stable on fully opaque edges adjoining transparent pixels.
        return self.im.resize(size, Image.Resampling.BOX)


def pixels(img):
    return np.asarray(img, dtype=np.float32) / 255
