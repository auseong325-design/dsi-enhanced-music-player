# From meshes, pictures and sounds to assets/toys/ID.toy and toys.twl/gen/ID.h (see toys.twl/toy.h: pack).
import json, os, struct, zlib
import numpy as np
from art import *

PLAYER = os.path.abspath(HERE + '/../..').replace('\\', '/')
LIMIT = dict(polys=1000, verts=4000, tex=65536, tex_live=65536, open=1 << 20)     # Toys.md, chapter 6

class Paint:                                        # a 16-bit picture the program draws into while running (gx_live)
    def __init__(s, w, h): s.w, s.h, s.fmt, s.clear, s.kind = w, h, 7, False, 'live'; s.data = bytes(w * h * 2); s.pal = np.zeros(0, '<u2'); s.at = s.pat = 0

class Set:
    """One toy. part(): a piece that moves on its own; texture(): every Tex and Paint that a material uses;
    const(): a number for the program; table(): a list of them; image(): NAME_x_TEX and NAME_x_TPAL for gx_image();
    data(): any bytes, found in pack.data at NAME_x_AT."""
    def __init__(s, name): s.name, s.parts, s.tex, s.num, s.tables, s.images, s.blobs, s.pid = name.upper(), [], [ENV, SHADE], [], [], [], [], 1
    def part(s, name, mesh, dull=False): s.parts.append((name, mesh, dull)); return mesh        # dull: without the sheen of its glossy materials
    def texture(s, *t): s.tex += [x for x in t if not any(x is y for y in s.tex)]
    def const(s, k, v): s.num.append((k, v))
    def table(s, ctype, name, rows): s.tables.append((ctype, name, rows))
    def image(s, name, tex): s.texture(tex); s.images.append((name, tex))
    def data(s, name, b): s.blobs.append((name, bytes(b)))

def emit(L, mesh, env, pid, marks):                 # solid faces first, their sheen, then glass by its order
    groups = {}
    for f in mesh.f: groups.setdefault((f[3].order, f[3].id), (f[3], []))[1].append(f)
    for _, (mat, faces) in sorted(groups.items(), key=lambda g: g[0][0]):
        soft = mat.alpha < 31 or (mat.tex and mat.tex.fmt in (1, 6)); pid = 1 + pid % 60 if soft else pid; tag = getattr(mat, 'tag', None)
        L.c(0x29, (3 if mat.light else 0) | (3 if mat.both else 2) << 6 | mat.alpha << 16 | (pid if soft else 0) << 24 | 1 << 13)
        d = c15(mat.rgb); a = c15([v * mat.amb for v in mat.rgb])
        L.c(0x30, d | 0x8000 | a << 16); tag and marks.append((tag + '_LIT', len(L.cmd))); L.c(0x31, c15([255 * mat.spec] * 3) | (0x8000 if mat.spec else 0) | c15([v * mat.emit for v in mat.rgb]) << 16)
        if mat.tex: L.c(0x2A, Shot.texword(mat.tex)); tag and marks.append((tag + '_PAL', len(L.cmd))); L.c(0x2B, mat.tex.pat >> 4)
        else: L.c(0x2A, 0)
        if not mat.light: tag and marks.append((tag + '_INK', len(L.cmd))); L.c(0x20, d)
        Shot.faces(L, faces, bool(mat.tex), mat.light)
        if mat.gloss and env:
            pid = 1 + pid % 60
            L.c(0x29, (3 if mat.both else 2) << 6 | mat.gloss << 16 | pid << 24 | (1 << 14 if mat.alpha == 31 else 0) | 1 << 13)
            L.c(0x2A, Shot.texword(ENV) & 0x3FFFFFFF | 2 << 30); L.c(0x2B, ENV.pat >> 4); L.c(0x30, 0); L.c(0x31, 0x7FFF << 16); Shot.faces(L, faces, 'env', True)
    return pid
def where(L):                                       # word index of the first parameter of every command, as packed
    out = []; w = 0; c = L.cmd + [(0, ())] * (-len(L.cmd) % 4)
    for i in range(0, len(c), 4):
        w += 1
        for _, a in c[i:i + 4]: out.append(w); w += len(a)
    return out

def num(v): return f'{v:.4f}f' if isinstance(v, float) else str(v)
def cell(r): return '{' + ', '.join(num(v) if isinstance(v, (int, float)) else v for v in r) + '}' if isinstance(r, (tuple, list)) else num(r) if isinstance(r, (int, float)) else r

def write(ident, s, bank, limit=None):
    """bank: a Bank of sound.py with its three states baked, or None."""
    lim = {**LIMIT, **(limit or {})}; N = s.name; lists = bytearray()
    def add(b):
        while len(lists) % 32: lists.append(0)
        o = len(lists); lists.extend(b); return o
    live = [t for t in s.tex if t.kind == 'live']; still = sorted((t for t in s.tex if t.kind != 'live'), key=lambda t: -len(t.data)); tex = bytearray(); pal = bytearray()
    for t in still:
        while len(tex) % 8: tex.append(0)
        t.at = len(tex); tex.extend(t.data)
        while len(pal) % 16: pal.append(0)
        t.pat = len(pal); pal.extend(t.pal.tobytes())
    at = 131072
    for t in live: t.at = at; at += len(t.data)
    marks, P, tot, verts = {}, [], 0, 0
    for name, mesh, dull in s.parts:
        L = List(); mk = []; s.pid = emit(L, mesh, not dull, s.pid, mk); w = L.words(); idx = where(L); o = add(struct.pack('<%dI' % (len(w) + 1), len(w), *w)); n = L.quads + L.tris; tot += n; verts += L.verts; P.append((name, o, n, L.verts))
        for k, i in mk: marks.setdefault(k, []).append(o // 4 + 1 + idx[i])
    blob = bytearray(); H = ['// Made by tools/toys/make.py ' + ident + '. Do not edit.', f'#ifndef TOY_GEN_{N}_H', f'#define TOY_GEN_{N}_H', '#include "../gx.h"', f'#define {N}_MAKE @MAKE@']
    H += ['enum { ' + ', '.join(f'{N}_{p[0]}' for p in P) + f', {N}_PARTS }};', f'static const part_t {N.lower()}_part[{N}_PARTS] = {{', *[f'    {{{o}, {n}, {v}}},    // {name}' for name, o, n, v in P], '};']
    H += [f'#define {N}_{k} {num(v)}' for k, v in s.num]
    for k, v in marks.items(): H += [f'enum {{ {N}_{k}_N = {len(v)} }};', f'static const uint32_t {N.lower()}_{k.lower()}[{N}_{k}_N] = {{{", ".join(map(str, v))}}};']
    for name, t in s.images: H += [f'#define {N}_{name}_TEX 0x{Shot.texword(t):08X}u', f'#define {N}_{name}_TPAL {t.pat >> 4}u']
    for t in live: H += [f'#define {N}_{getattr(t, "tag", "LIVE")}_AT {t.at - 131072}u']
    for ct, name, rows in s.tables: H += [f'static const {ct} {N.lower()}_{name}[{len(rows)}] = {{', *['    ' + cell(r) + ',' for r in rows], '};']
    for name, b in s.blobs:
        while len(blob) % 32: blob.append(0)
        H += [f'enum {{ {N}_{name}_AT = {len(blob)}, {N}_{name}_SIZE = {len(b)} }};']; blob.extend(b)
    clips, groups, sounds = bank.packed() if bank else (b'', b'', (b'', b'', b''))
    if bank: H += ['enum { ' + ', '.join(f'S_{g[0]}' for g in bank.groups) + ', S_GROUPS };']
    H += ['#endif']; sect = [bytes(lists), bytes(tex), bytes(pal), clips, groups, bytes(blob), *sounds]
    make = zlib.crc32(b''.join(struct.pack('<I', len(b)) + b for b in sect) + '\n'.join(H).encode()) | 1
    head = bytearray(); body = bytearray(512)
    for b in sect:
        while len(body) % 512: body.append(0)
        head += struct.pack('<4I', len(body), len(b), zlib.crc32(b), 0); body += b
    while len(body) % 512: body.append(0)
    head = struct.pack('<4s3I', b'TOY1', make, len(body), len(sect)) + bytes(head); body[:len(head)] = head
    os.makedirs(PLAYER + '/assets/toys', exist_ok=True); os.makedirs(PLAYER + '/toys.twl/gen', exist_ok=True)
    open(f'{PLAYER}/toys.twl/gen/{ident}.h', 'w', newline='\n', encoding='utf-8').write('\n'.join(H).replace('@MAKE@', f'0x{make:08X}u') + '\n'); open(f'{PLAYER}/assets/toys/{ident}.toy', 'wb').write(body)
    opened = sum(len(b) for b in sect[:6]) + max(map(len, sounds))
    print(f'{ident}: {len(P)} parts, {tot} polygons, {verts} vertices, textures {len(tex)}, live {at - 131072}, palettes {len(pal)}, lists {len(lists)}, sounds {[len(b) for b in sounds]}, open {opened >> 10} KB, file {len(body) >> 10} KB')
    print('   ', ' '.join(f'{n}:{c}' for n, _, c, _ in P))
    for what, v, k in (('polygons', tot, 'polys'), ('vertices', verts, 'verts'), ('textures', len(tex), 'tex'), ('live pictures', at - 131072, 'tex_live'), ('memory', opened, 'open')):
        if v > lim[k]: print(f'    ** over the limit: {what} {v} > {lim[k]}')
    return tot, verts
