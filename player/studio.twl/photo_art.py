#!/usr/bin/env python3
"""Patterns and small pieces of the sticker photo frames, as text rows for
photo.c. Usage: photo_art.py [preview.png]. Needs Pillow.
In a pattern "." is the paper, a b c are the frame's own colours. Pieces use
the letters of sprites.c and may use a b c too."""
import math, os, sys
from PIL import Image, ImageDraw

CLEAR = (255, 0, 255)
pal = {'K': (30, 30, 40), 'W': (255, 255, 255), 'R': (220, 52, 60), 'O': (248, 140, 48), 'Y': (252, 214, 70),
       'G': (76, 170, 90), 'B': (50, 110, 210), 'S': (150, 214, 246), 'P': (255, 184, 206), 'V': (130, 86, 180),
       'N': (132, 84, 48), 'T': (236, 204, 150), 'A': (196, 200, 208), 'D': (110, 116, 130), 'L': (120, 200, 150),
       'a': (1, 0, 0), 'b': (2, 0, 0), 'c': (3, 0, 0)}
rev = {v: k for k, v in pal.items()}
rev[CLEAR] = '.'

HEART = [".aa.aa.", "aaaaaaa", "aaaaaaa", ".aaaaa.", "..aaa..", "...a..."]
HEART2 = [".bb...bb.", "bbbb.bbbb", "bbbbbbbbb", "bbbbbbbbb", ".bbbbbbb.", "..bbbbb..", "...bbb...", "....b...."]
STAR = ["....a....", "....a....", "...aaa...", "aaaaaaaaa", ".aaaaaaa.", "..aaaaa..", "..aaaaa..", ".aaa.aaa.", ".a.....a."]
STAR2 = ["..b..", "..b..", "bbbbb", ".bbb.", ".b.b."]
SPARK = ["..c..", "..c..", "ccccc", "..c..", "..c.."]
CHERRY = ["......c....", ".....cc....", "....c.c....", "...c...c...", "..aa...c...", ".aaaa..aa..", ".abaa.aaaa.",
          ".aaaa.abaa.", "..aa..aaaa.", ".......aa.."]
DAISY = ["...aa...", ".a.aa.a.", ".aaaaaa.", "..abba..", "aaabbaaa", "aa.aa.aa", "..aaaa..", "..a..a.."]
LEAF = ["cc..", ".ccc", "..cc"]
CLOUD = [".....aaaa......", "...aaaaaaa.....", "..aaaaaaaaaaa..", ".aaaaaaaaaaaaa.", "aaaaaaaaaaaaaaa", ".bbbbbbbbbbbbb."]
CLOUD2 = ["...aaa...", ".aaaaaaa.", "aaaaaaaaa", ".bbbbbbb."]
NOTE = ["...aa", "...a.a", "...a.a", "...a", ".aaa", "aaaa", "aaa.", ".a.."]
NOTES = ["..bbbbbb", "..bbbbbb", "..b....b", "..b....b", "..b....b", ".bb...bb", "bbb..bbb", ".b....b."]
PAW = ["..b.b..", "b.b.b.b", "b.....b", "..bbb..", ".bbbbb.", ".bbbbb.", "..b.b.."]

tiles = {}


def tile(name, w, h, things):
    im = Image.new('RGB', (w, h), CLEAR)
    for rows, x, y in things:
        for j, r in enumerate(rows):
            for i, c in enumerate(r):
                if c != '.':
                    im.putpixel(((x + i) % w, (y + j) % h), pal[c])
    tiles[name] = im


tile('HEARTS', 26, 24, [(HEART, 2, 3), (HEART2, 14, 14)])
tile('STARS', 30, 28, [(STAR, 2, 2), (STAR2, 19, 5), (STAR, 17, 16), (SPARK, 4, 19)])
im = Image.new('RGB', (12, 12), CLEAR)
for y in range(12):
    for x in range(12):
        a, b = x < 6, y < 6
        if a and b:
            im.putpixel((x, y), pal['a'])
        elif a or b:
            im.putpixel((x, y), pal['a' if (x + y) & 1 else 'b'])
tiles['CHECK'] = im
tile('LINES', 8, 11, [(["aaaaaaaa"], 0, 10)])
tile('CHERRIES', 28, 28, [(CHERRY, 2, 2), (CHERRY, 16, 16)])
tile('NIGHT', 48, 44, [(["a"], 5, 7), (["a"], 20, 3), (["b"], 31, 12), (["a"], 43, 8), (SPARK, 10, 18), (["b"], 26, 25),
                       (["a"], 38, 28), (["a"], 3, 34), (["b"], 17, 38), (["a"], 30, 40), (STAR2, 36, 34), (["b"], 44, 20)])
tile('CLOUDS', 44, 32, [(CLOUD, 3, 5), (CLOUD2, 27, 20)])
tile('DAISIES', 30, 28, [(DAISY, 3, 3), (DAISY, 18, 17), (LEAF, 11, 11), (LEAF, 25, 3)])
tile('NOTES', 30, 28, [(NOTE, 3, 2), (NOTES, 18, 15), (["c.", ".c"], 20, 5), (["cc", "cc"], 5, 19)])
tile('KRAFT', 40, 36, [(["aa"], 3, 4), (["b"], 14, 9), (["a"], 25, 2), (["aaa"], 30, 15), (["b"], 7, 20), (["a", "a"], 18, 25),
                       (["bb"], 34, 29), (["a"], 10, 31), (["b"], 22, 17), (["a"], 37, 8)])
tile('PLAIN', 1, 1, [])
tile('PAWS', 24, 24, [(PAW, 2, 2), (PAW, 14, 14)])

pieces = {}


def piece(name, w, h):
    def deco(f):
        im = Image.new('RGB', (w, h), CLEAR)
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        f(d)
        pieces[name] = im
        return f
    return deco


def rows(d, x, y, r):
    for j, line in enumerate(r):
        for i, c in enumerate(line):
            if c != '.':
                d.point((x + i, y + j), fill=pal[c])


@piece('HOLE', 8, 10)       # of a film's edge
def _(d):
    d.rounded_rectangle((0, 0, 7, 9), 2, fill=pal['a'])


@piece('RING', 7, 13)       # of a spiral notebook, over the paper's edge
def _(d):
    d.ellipse((1, 6, 6, 11), fill=pal['D'])
    d.rounded_rectangle((2, 0, 4, 9), 1, fill=pal['A'], outline=pal['D'])
    d.point((3, 2), fill=pal['W'])


def tape(d, c, e):
    # A strip of paper tape with torn ends.
    for j in range(9):
        cut = (0, 1, 0, 1, 2, 1, 0, 1, 0)[j]
        d.line((cut, j, 33 - (cut + 1) % 3, j), fill=pal[c])
    for i in range(4, 32, 6):
        rows(d, i, 3, [e, e + e, e])


@piece('TAPE1', 34, 9)
def _(d):
    tape(d, 'P', 'W')


@piece('TAPE2', 34, 9)
def _(d):
    tape(d, 'S', 'W')


@piece('POSTMARK', 62, 34)
def _(d):
    c = pal['V']
    d.ellipse((0, 0, 33, 33), outline=c)
    d.ellipse((1, 1, 32, 32), outline=c)
    d.ellipse((7, 7, 26, 26), outline=c)
    rows(d, 12, 13, [r.replace('a', 'V') for r in STAR])
    for k in range(4):
        for x in range(34, 62):
            y = 7 + k * 6 + round(1.6 * math.sin(x * 2 * math.pi / 14))
            d.point((x, y), fill=c)


LETTERS = {
    '1': [".#.", "##.", ".#.", ".#.", "###"], '2': ["##.", "..#", ".#.", "#..", "###"], '3': ["##.", "..#", ".#.", "..#", "##."],
    '4': ["#.#", "#.#", "###", "..#", "..#"], '0': ["###", "#.#", "#.#", "#.#", "###"], 'A': [".#.", "#.#", "###", "#.#", "#.#"],
    'S': [".##", "#..", ".#.", "..#", "##."], 'F': ["###", "#..", "##.", "#..", "#.."], 'E': ["###", "#..", "##.", "#..", "###"],
    'T': ["###", ".#.", ".#.", ".#.", ".#."], 'Y': ["#.#", "#.#", ".#.", ".#.", ".#."], 'I': ["###", ".#.", ".#.", ".#.", "###"],
    'L': ["#..", "#..", "#..", "#..", "###"], 'M': ["#.#", "###", "###", "#.#", "#.#"], 'O': [".#.", "#.#", "#.#", "#.#", ".#."],
    '>': ["#..", "##.", "###", "##.", "#.."], ' ': ["..."] * 5}


@piece('EDGE', 92, 5)       # what is written on a film's edge
def _(d):
    x = 0
    for ch in "SAFETY FILM 400  >12A":
        for j, r in enumerate(LETTERS[ch]):
            for i, c in enumerate(r):
                if c == '#':
                    d.point((x + i, j), fill=pal['O'])
        x += 4 if ch != 'M' else 5


def emit(table, prefix):
    out = []
    for n, im in table.items():
        out.append('[%s%s] = {%d, %d,\n' % (prefix, n, im.width, im.height))
        for y in range(im.height):
            out.append('    "%s"\n' % ''.join(rev[im.getpixel((x, y))] for x in range(im.width)))
        out[-1] = out[-1][:-1] + '},\n'
    return ''.join(out)


here = os.path.dirname(os.path.abspath(__file__))
head = '// Written by studio.twl/photo_art.py: one letter a pixel, "." is clear.\n'
open(here + '/photo_tiles.inc', 'w', newline='\n').write(head + emit(tiles, 'TILE_'))
open(here + '/photo_pieces.inc', 'w', newline='\n').write(head + emit(pieces, 'PIECE_'))
print('tiles:', ', '.join('TILE_' + n for n in tiles))
print('pieces:', ', '.join('PIECE_' + n for n in pieces))
