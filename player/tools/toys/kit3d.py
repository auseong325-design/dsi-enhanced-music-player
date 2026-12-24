# Small modelling kit for the toys. Every shape is made here from numbers; nothing is
# taken from a product or a model library. Output: packed command lists for the 3D
# engine. 1 unit = 1 cm, +x right, +y up, +z towards the eye.
import math, struct
import numpy as np
from PIL import Image

# ---------------------------------------------------------------- matrices
def T(x=0, y=0, z=0):
    m = np.eye(4); m[:3, 3] = (x, y, z); return m
def R(axis, deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a); m = np.eye(4)
    i, j = {'x': (1, 2), 'y': (2, 0), 'z': (0, 1)}[axis]
    m[i, i] = m[j, j] = c; m[i, j] = -s; m[j, i] = s; return m
def norm(v):
    n = np.linalg.norm(v); return v / n if n > 1e-9 else v

# ---------------------------------------------------------------- meshes
class Mesh:
    def __init__(s): s.f = []                       # points, normals, uv (texels) or None, material
    def add(s, p, n, uv, mat):
        p = np.array(p, float); n = np.array(n, float)
        if n.ndim == 1: n = np.repeat(n[None], len(p), 0)
        s.f.append((p, n, None if uv is None else np.array(uv, float), mat)); return s
    def flat(s, p, mat, uv=None):
        p = np.array(p, float); n = norm(np.cross(p[1] - p[0], p[2] - p[0])); return s.add(p, n, uv, mat)
    def at(s, m, k=1.0):
        o = Mesh()
        for p, n, uv, mat in s.f: o.f.append(((p * k) @ m[:3, :3].T + m[:3, 3], n @ m[:3, :3].T, uv, mat))
        return o
    def __add__(s, o): r = Mesh(); r.f = s.f + o.f; return r
    def count(s): return len(s.f)

def rrect(w, h, r, k=3):
    pts, nrm = [], []
    for cx, cy, a0 in ((w/2-r, h/2-r, 0), (-w/2+r, h/2-r, 90), (-w/2+r, -h/2+r, 180), (w/2-r, -h/2+r, 270)):
        for i in range(k + 1):
            a = math.radians(a0 + 90 * i / k); c, s = math.cos(a), math.sin(a)
            pts.append((cx + r * c, cy + r * s)); nrm.append((c, s))
    return np.array(pts), np.array(nrm)
def poly(points):
    p = np.array(points, float); q = []; n = []; c = []
    m = len(p)
    for i in range(m):                              # hard corners: each point twice, one mitre for both
        e0 = p[i] - p[i - 1]; e1 = p[(i + 1) % m] - p[i]; a, b = (norm(np.array((e[1], -e[0]))) for e in (e0, e1))
        for e in (a, b): q.append(p[i]); n.append(e); c.append((a + b) / (1 + a @ b))
    return np.array(q), np.array(n), np.array(c)

def cap(mesh, pts, z, up, mat, uvmap=None, puff=0.0):
    # A convex outline as quads across it. puff bends the corner normals outward: the sheen moves over the face.
    pts = np.array([p for i, p in enumerate(pts) if not np.allclose(p, pts[i - 1])]); n = len(pts); c = pts.mean(0); ext = np.abs(pts - c).max(0) + 1e-6
    def v(i):
        x, y = pts[i]; d = (pts[i] - c) / ext * puff
        return (x, y, z), norm(np.array((d[0], d[1], up)))
    i, j = 0, n - 1
    while j - i >= 2:
        q = [i, i + 1, j - 1, j] if j - i >= 3 else [i, i + 1, j]
        if up < 0: q = q[::-1]
        P = [v(a)[0] for a in q]; N = [v(a)[1] for a in q]
        mesh.add(P, N, None if uvmap is None else [uvmap(p[0], p[1]) for p in P], mat)
        i += 1; j -= 1

def extrude(outline, d, mat, bevel=.1, front=None, back=None, uvf=None, uvb=None, puff=.12, caps=True):
    pts, nrm = outline[:2]; m = Mesh(); z = d / 2; n = len(pts)
    inner = pts - outline[-1] * bevel
    rings = [(inner, -z, 0), (pts, -z + bevel, 1), (pts, z - bevel, 1), (inner, z, 0)]
    for k in range(3):
        (a, za, na), (b, zb, nb) = rings[k], rings[k + 1]
        for i in range(n):
            j = (i + 1) % n
            if np.allclose(pts[i], pts[j]) : continue
            def nn(i, flag, s): return np.array((*nrm[i], 0.)) if flag else np.array((0, 0, s))
            s = -1 if k == 0 else 1
            m.add([(*a[i], za), (*a[j], za), (*b[j], zb), (*b[i], zb)], [nn(i, na, -1), nn(j, na, -1), nn(j, nb, 1), nn(i, nb, 1)], None, mat)
    if caps:
        cap(m, inner, z, 1, front or mat, uvf, puff); cap(m, inner, -z, -1, back or mat, uvb, puff)
    return m
def box(w, h, d, mat, bevel=.08, **k): return extrude(poly([(-w/2, -h/2), (w/2, -h/2), (w/2, h/2), (-w/2, h/2)]), d, mat, bevel, **k)
def rbox(w, h, d, r, mat, bevel=.1, seg=3, **k): return extrude(rrect(w, h, r, seg), d, mat, bevel, **k)

def lathe(profile, n, mat, a0=0, a1=360, mats=None):
    # profile: (radius, y) from the bottom up; a repeated point makes a hard edge.
    m = Mesh(); P = [np.array(p, float) for p in profile]; seg = len(P) - 1
    fn = []
    for i in range(seg):
        dr, dy = P[i + 1] - P[i]; fn.append(norm(np.array((dy, -dr))))
    for i in range(seg):
        if np.allclose(P[i], P[i + 1]): continue
        lo = fn[i] if i == 0 or np.allclose(P[i - 1], P[i]) else norm(fn[i] + fn[i - 1])
        hi = fn[i] if i == seg - 1 or np.allclose(P[i + 1], P[i + 2]) else norm(fn[i] + fn[i + 1])
        mt = mats[i] if mats else mat
        for k in range(n):
            a, b = (math.radians(a0 + (a1 - a0) * q / n) for q in (k, k + 1))
            def v(p, nr, t): return (p[0] * math.sin(t), p[1], p[0] * math.cos(t)), (nr[0] * math.sin(t), nr[1], nr[0] * math.cos(t))
            q = [v(P[i], lo, a), v(P[i], lo, b), v(P[i + 1], hi, b), v(P[i + 1], hi, a)]
            if P[i][0] < 1e-6: q = [q[0], q[2], q[3]]
            elif P[i + 1][0] < 1e-6: q = q[:3]
            m.add([x[0] for x in q], [x[1] for x in q], None, mt)
    return m
def ball(r, n, rows, mat, squash=1.0, lo=-90, hi=90, mats=None):
    pr = [(r * math.cos(math.radians(lo + (hi - lo) * i / rows)), r * squash * math.sin(math.radians(lo + (hi - lo) * i / rows))) for i in range(rows + 1)]
    pr = [(max(0, a) if a > 1e-4 else 0, b) for a, b in pr]
    return lathe(pr, n, mat, mats=mats)
def disc(r0, r1, n, mat, uv=None, twist=0.0):
    # Flat ring facing +z. uv: texels per unit and centre. twist leans the normals around, for a sheen that turns.
    m = Mesh()
    for k in range(n):
        a, b = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n
        P = [(r0 * math.cos(a), r0 * math.sin(a), 0), (r1 * math.cos(a), r1 * math.sin(a), 0), (r1 * math.cos(b), r1 * math.sin(b), 0), (r0 * math.cos(b), r0 * math.sin(b), 0)]
        N = [norm(np.array((-math.sin(t) * twist, math.cos(t) * twist, 1))) for t in (a, a, b, b)]
        U = None if uv is None else [(uv[1] + p[0] * uv[0], uv[2] - p[1] * uv[0]) for p in P]
        if r0 < 1e-6: P, N, U = P[1:], N[1:], U and U[1:]; P[2] = (0, 0, 0); U and U.__setitem__(2, (uv[1], uv[2]))
        m.add(P, N, U, mat)
    return m
def torus(R_, r, n, k, mat):
    m = Mesh()
    def v(a, b): return ((R_ + r * math.cos(b)) * math.cos(a), (R_ + r * math.cos(b)) * math.sin(a), r * math.sin(b)), (math.cos(b) * math.cos(a), math.cos(b) * math.sin(a), math.sin(b))
    for i in range(n):
        for j in range(k):
            a, b, c, d = 2 * math.pi * i / n, 2 * math.pi * (i + 1) / n, 2 * math.pi * j / k, 2 * math.pi * (j + 1) / k
            q = [v(a, c), v(b, c), v(b, d), v(a, d)]; m.add([x[0] for x in q], [x[1] for x in q], None, mat)
    return m
def tube(path, r, k, mat, mats=None, ends=True):
    P = np.array(path, float); m = Mesh(); up = np.array((0.123, .97, .211)); rings = []
    for i in range(len(P)):
        t = norm(P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)]); s = norm(np.cross(t, up)); u = np.cross(s, t); up = u
        rings.append([(P[i] + r * (s * math.cos(a) + u * math.sin(a)), s * math.cos(a) + u * math.sin(a)) for a in (2 * math.pi * j / k for j in range(k))])
    for i in range(len(P) - 1):
        for j in range(k):
            q = [rings[i][j], rings[i + 1][j], rings[i + 1][(j + 1) % k], rings[i][(j + 1) % k]]
            m.add([x[0] for x in q], [x[1] for x in q], None, mats[i] if mats else mat)
    return m
def cube(w, h, d, mat):                             # five plain faces, for small parts
    m = Mesh(); x, y, z = w/2, h/2, d/2
    for f in ([(-x,-y,z),(x,-y,z),(x,y,z),(-x,y,z)], [(x,-y,z),(x,-y,-z),(x,y,-z),(x,y,z)], [(-x,-y,-z),(-x,-y,z),(-x,y,z),(-x,y,-z)], [(-x,y,z),(x,y,z),(x,y,-z),(-x,y,-z)], [(-x,-y,-z),(x,-y,-z),(x,-y,z),(-x,-y,z)]): m.flat(f, mat)
    return m
def quad(w, h, mat, uv=None, z=0, puff=0.0):
    p = [(-w/2, -h/2, z), (w/2, -h/2, z), (w/2, h/2, z), (-w/2, h/2, z)]
    n = [norm(np.array((puff * sx, puff * sy, 1))) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    return Mesh().add(p, n, uv and [(uv[0], uv[3]), (uv[2], uv[3]), (uv[2], uv[1]), (uv[0], uv[1])], mat)

# ---------------------------------------------------------------- materials
class Mat:
    n = 0
    def __init__(s, rgb, amb=.42, spec=.0, emit=.0, tex=None, alpha=31, gloss=0, both=False, order=0, light=True):
        s.rgb, s.amb, s.spec, s.emit, s.tex, s.alpha, s.gloss, s.both, s.order, s.light = rgb, amb, spec, emit, tex, alpha, gloss, both, order, light
        Mat.n += 1; s.id = Mat.n
def c15(c): return sum(min(31, max(0, int(round(v / 255 * 31)))) << (5 * i) for i, v in enumerate(c))

# ---------------------------------------------------------------- textures
class Tex:
    def __init__(s, im, kind='c256'):
        s.w, s.h = im.size; s.kind = kind
        assert s.w in (8, 16, 32, 64, 128, 256) and s.h in (8, 16, 32, 64, 128, 256)
        if kind == 'c256':
            im = im.convert('RGBA'); a = np.array(im)[:, :, 3] > 127; s.clear = not a.all()
            q = im.convert('RGB').quantize(255, dither=0); idx = np.array(q).astype(np.uint8) + 1; idx[~a] = 0
            pal = (q.getpalette() + [0] * 768)[:765]
            s.pal = np.array([0] + [c15(pal[i:i + 3]) for i in range(0, 765, 3)], '<u2'); s.data = idx.tobytes(); s.fmt = 4
        elif kind == 'a5i3':                        # alpha 0..31, 8 colours
            a = np.array(im.convert('RGBA')).astype(int); al = a[:, :, 3] >> 3; q = im.convert('RGB').quantize(8, dither=0)
            pal = (q.getpalette() + [0] * 24)[:24]; s.pal = np.array([c15(pal[i:i + 3]) for i in range(0, 24, 3)], '<u2')
            s.data = (np.array(q).astype(int) & 7 | al << 3).astype(np.uint8).tobytes(); s.fmt = 6; s.clear = False
        elif kind == 'a3i5':                        # alpha 0..7, 32 colours
            a = np.array(im.convert('RGBA')).astype(int); al = a[:, :, 3] >> 5; q = im.convert('RGB').quantize(32, dither=0)
            pal = (q.getpalette() + [0] * 96)[:96]; s.pal = np.array([c15(pal[i:i + 3]) for i in range(0, 96, 3)], '<u2')
            s.data = (np.array(q).astype(int) & 31 | al << 5).astype(np.uint8).tobytes(); s.fmt = 1; s.clear = False
        s.at = s.pat = None

# ---------------------------------------------------------------- command lists
def fx(v, b=12): return int(round(v * (1 << b))) & 0xFFFFFFFF
class List:
    def __init__(s): s.cmd = []; s.tris = s.quads = s.verts = 0
    def c(s, op, *a): s.cmd.append((op, a))
    def words(s):
        out = []; c = s.cmd + [(0, ())] * (-len(s.cmd) % 4)
        for i in range(0, len(c), 4):
            g = c[i:i + 4]; out.append(sum(o << (8 * k) for k, (o, _) in enumerate(g)))
            for _, a in g: out.extend(a)
        return out
def mtx43(m): return [fx(m[r, c]) for c in range(4) for r in range(3)]
def mtx44(m): return [fx(m[r, c]) for c in range(4) for r in range(4)]

class Shot:
    @staticmethod
    def texword(t): return t.at >> 3 | int(math.log2(t.w) - 3) << 20 | int(math.log2(t.h) - 3) << 23 | t.fmt << 26 | (1 << 29 if t.clear else 0)
    @staticmethod
    def faces(L, faces, tex, normals):
        for n in (4, 3):
            fs = [f for f in faces if len(f[0]) == n]
            if not fs: continue
            L.c(0x40, 1 if n == 4 else 0); last = None
            if tex == 'env': L.c(0x22, (32 * 16) | (32 * 16) << 16)
            for p, nr, uv, _ in fs:
                for i in range(n):
                    if tex and tex != 'env':
                        u, v = (0, 0) if uv is None else uv[i]; L.c(0x22, int(round(u * 16)) & 0xFFFF | (int(round(v * 16)) & 0xFFFF) << 16)
                    if normals:
                        w = sum((max(-512, min(511, int(round(x * 511)))) & 0x3FF) << (10 * k) for k, x in enumerate(norm(nr[i])))
                        if w != last or tex == 'env': L.c(0x21, w); last = w
                    x, y, z = (int(round(c * 2048)) for c in p[i])
                    assert max(abs(x), abs(y), abs(z)) < 32768, p[i]
                    L.c(0x23, x & 0xFFFF | (y & 0xFFFF) << 16, z & 0xFFFF)
                L.verts += n
                if n == 4: L.quads += 1
                else: L.tris += 1
            L.c(0x41)
