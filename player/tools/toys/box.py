# The bottom drawer: every toy small, lying as it would in a drawer, and the knocks between them.
# A toy module gives  mini() -> Mesh, [Tex]  in real size, z = 0 the floor, +z up, long side along x: at most about
# 110 polygons and 8 KB of pictures, no gloss.  FORM: scale to drawer size, r and half of its outline (circles of radius
# r, the outer ones half away from the middle, drawer size), heavy (1 = 50 g), tall (drawer size), soft (True: no clack).
import importlib, os, traceback
from mold import *
from sound import *
from make import ALL, EXTRA

FORMS = {}
def build():
    s = Set('box')
    for name in ALL + EXTRA:
        m, tex, form = Mesh(), [], dict(scale=.45, r=1.2, half=.8, heavy=1., tall=.6, soft=False)
        if os.path.exists(f'{HERE}/{name}.py'):
            try: k = importlib.import_module(name); form.update(k.FORM); m, tex = k.mini()
            except Exception: traceback.print_exc(); print(f'    ** {name}: left out'); m, tex = Mesh(), []
        n, v = len(m.f), sum(len(f[0]) for f in m.f); size = sum(len(t.data) for t in tex)
        if n > 125 or v > 480 or size > 8192: print(f'    ** {name}: {n} polygons, {v} vertices, {size} bytes of pictures is too much for a mini')
        if not m.f: m = quad(.1, .1, black)
        s.texture(*tex); s.part(name.upper(), m.at(np.eye(4), form['scale']), True); FORMS[name] = form
    s.part('SHADOW', shadow(2, 2), True)
    s.table('box_form_t', 'form', [(float(f['r']), float(f['half']), float(f['heavy']), float(f['tall']), int(f['soft'])) for f in FORMS.values()])
    return s
LIMIT = dict(polys=1500, verts=5600, tex=90000)
def sounds(b):
    wood = lambda k: modes(90, (240 * k, 1, 26), (410 * k, .7, 20), (760 * k, .4, 12), (1500 * k, .15, 7)); plastic = lambda k: modes(50, (980 * k, .7, 14), (1720 * k, 1, 12), (2900 * k, .5, 8), (560 * k, .4, 12))
    thud = [cut(F + '272065.wav', a, a + .09, b=.04) for a in (.258, .505, .597)]; tap = [cut(F + '398499.wav', a, a + .035, b=.015) for a in (1.21, 1.28, 2.42, .21)] + [cut(F + '236294.wav', a, a + .03, b=.012) for a in (.10, .87)]
    b.group('BOX_WALL', 100, *[lp(mix((t, .8, 0), (wood(k), 1, .0004)), 4200) for t, k in zip(thud * 2, (1, 1.08, .93, 1.15, .97, 1.04))])
    b.group('BOX_HARD', 80, *[lp(mix((pitch(t, .95), .8, 0), (plastic(k), 1, .0003)), 7000) for t, k in zip(tap, (1, 1.12, .9, 1.2, .95, 1.06))])
    b.group('BOX_SOFT', 70, *[lp(mix((pitch(t, .7), .6, 0), (wood(1.5 * k), 1, .0006)), 2200) for t, k in zip(tap, (1, 1.1, .92, 1.05))])
    rub = bp(noise(110), 700, 3600) * np.hanning(int(.11 * RATE)); b.group('BOX_LIFT', 46, mix((rub, 1, 0), (pitch(tap[1], .8), .5, .05)), mix((rub[::-1], 1, 0), (pitch(tap[2], .85), .5, .06)))
