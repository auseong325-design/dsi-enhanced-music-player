#!/usr/bin/env python3
"""The camera in the pages of the drawer on the emulated DSi while a 24-bit
96 kHz FLAC plays: every page takes a picture of the drawn scene of
platform.cpp, the files are read back and compared with that scene, and the
sound must not notice.
usage: test_camera.py THEMES MODE [pages|draw|film|pace] [sd|slot]"""
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y, L, Card, make_stress
from test_drawer import Tour, home, ring, summary

SECONDS = 84
WARM = 130              # frames from a page's question to a live view


def scene(w, h, inner=False):
    """What the camera sees at w x h, cut to that shape around the middle, and
    where the moving disc cannot be."""
    y, x = np.mgrid[0:480, 0:640]
    rgb = np.stack([80 + x*120//640, 120 + y*100//480, np.full_like(x, 90 if inner else 200)], -1)
    rgb[(y > 360) & ((x >> 2) & 1 == 1)] = 40
    still = (x < 200) | (x > 480) | (abs(y - 240) > 115)
    if inner:               # the driver turns the outer one only, and the emulator does as it says
        rgb, still = rgb[:, ::-1], still[:, ::-1]
    cw, ch = min(640, 480*w/h), min(480, 640*h/w)
    box = tuple(int(round(v)) for v in ((640-cw)/2, (480-ch)/2, (640+cw)/2, (480+ch)/2))
    small = Image.fromarray(rgb.astype(np.uint8)).resize((w, h), Image.BOX, box=box)
    where = Image.fromarray((still*255).astype(np.uint8)).resize((w, h), Image.BOX, box=box)
    return np.asarray(small).astype(float), np.asarray(where) == 255


def blur(a, n=8):
    h, w = a.shape[0]//n*n, a.shape[1]//n*n
    return a[:h, :w].reshape(h//n, n, w//n, n, -1).mean(axis=(1, 3))


def like(picture, inner=False, spare=0, most=9):
    """Mean difference to the scene in blocks of 8 x 8, as the dither has to
    be averaged away. spare: rows above that something else lies over."""
    got = np.asarray(picture.convert("RGB")).astype(float)
    want, still = scene(picture.width, picture.height, inner)
    still[:spare] = False
    good = blur(still[..., None].astype(float))[..., 0] == 1
    assert good.sum() > 8, "nothing to compare"
    d = abs(blur(got) - blur(want))[good]
    # The colours pass through YUV, 5 bits a colour and perhaps a JPEG.
    assert d.mean() < most and np.percentile(d, 95) < 3*most, (d.mean(), np.percentile(d, 95))
    return float(d.mean())


def answered(card, *names):
    """The view below shows the picture that was taken, not the white of the shutter."""
    for name in names:
        view = np.asarray(Image.open(card.out / f"{name}.png").convert("L").crop((4, 192+30, 196, 192+160)))
        assert view.mean() < 200, (name, view.mean())


def start(mode, name):
    card = Card(mode, name, song="drawer.flac")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    return card, home(t)


def finish(card, t, name):
    t.shot("player").key(Y, 30).key(Y, 30)
    log = len(t.frames)
    t.wait(375)
    t.log_playback(log + 40)
    assert len(t.frames) < 59 * SECONDS, len(t.frames)
    card.run(name, t, t.shots)
    files = [p for p in (card.root / "Drawer").rglob("*") if p.is_file()]
    assert not [p for p in files if p.suffix in (".dsnew", ".dsold", ".tmp")], files
    # The shutter sounds over the music, so only holes in it count.
    loud = np.flatnonzero(abs(card.pcm[card.frames[300]:card.frames[-1]].astype(int)).max(axis=1) > 100)
    gap = int(np.diff(loud).max()) - 1
    assert gap < 24, gap
    return files, gap


def opened(files, end, size):
    found = [p for p in files if p.name.endswith(end)]
    out = []
    for p in found:
        with Image.open(p) as im:
            im.load()
            if im.size == size:
                out.append(im.convert("RGBA"))
    return out


def pages(mode):
    """Diary, sticky note and memo; the second one with the inner camera."""
    card, t = start(mode, "camera-pages")
    t.tap(44, 90, 90).key(START, 20).tap(60, 86, 15).tap(60, 45, WARM).shot("diary-live")
    t.key(A, 130).shot("diary-answer").key(A, 60).shot("diary-whole")
    t.key(START, 20).tap(60, 86, 15).tap(60, 86, WARM).key(A, 130).key(A, 60).shot("diary-small")
    t.key(START, 20).key(A, 170)
    t.tap(132, 45, 60).tap(238, 156, WARM).key(X, WARM).key(A, 130).key(A, 60).shot("sticky-held")
    t.key(DOWN, 10).key(A, 20).shot("sticky").tap(230, 10, 150)
    # The memo goes on with the side chosen last. Its original stays too.
    t.tap(44, 45, 60).key(START, 20).tap(190, 86, 15).tap(190, 45, WARM).tap(70, 181, 10).key(A, 130).key(A, 200)
    t.tap(50, 130, 8).tap(160, 130, 8).shot("memo").tap(230, 10, 130).shot("home").key(B, 90)
    files, gap = finish(card, t, "pages")
    answered(card, "diary-answer")
    size = lambda w, h: opened(files, ".png", (w, h))[0]
    page = size(256, 384).crop((12, 41, 12+232, 41+128))
    # The whole picture left of the small one, which lies at the right.
    want, still = scene(232, 128)
    got = np.asarray(page.convert("RGB")).astype(float)
    still[:, 110:] = False
    good = blur(still[..., None].astype(float))[..., 0] == 1
    whole = float(abs(blur(got) - blur(want))[good].mean())
    assert good.sum() > 60 and whole < 9, whole
    x, y = 232-108-6+4, (128-87)//2 + 8
    small = like(page.crop((x, y, x+100, y+75)), spare=6)
    note = size(192, 144)
    x, y = (192-96)//2 + 4, (144-78)//2 + 8 + 4
    stuck = like(note.crop((x, y, x+88, y+66)), inner=True, spare=6)
    beside = opened(files, "-p.jpg", (320, 240))
    originals = opened([p for p in files if not p.name.endswith("-p.jpg")], ".jpg", (640, 480))
    assert len(beside) == 1 and len(originals) == 1, [p.name for p in files]
    memo = like(beside[0], inner=True)
    first = like(originals[0], inner=True)
    texts = [p for p in files if p.suffix == ".txt" and (p.with_name(p.stem + "-p.jpg")).exists()]
    assert len(texts) == 1 and texts[0].read_text(encoding="utf8").strip(), [p.name for p in files]
    lists = "".join(p.read_text(encoding="utf8") for p in files if p.name == "month.ini")
    assert "-p.jpg" not in lists and lists.count("kind=photo") + lists.count("kind=photos") <= 1, lists
    print(f"{mode} camera pages PASS: off the scene by {whole:.1f} whole and {small:.1f} small in the diary, {stuck:.1f} sticky, "
          f"{memo:.1f} memo, {first:.1f} original of 255; {summary(card, t)}, longest low level {gap} samples")


def draw(mode):
    """Paint: a photo to draw after, kept as the lower layer; a photo as the
    cover of the song; a stamp cut out of a photo."""
    card, t = start(mode, "camera-draw")
    t.tap(219, 45, 80).key(START, 20).tap(60, 86, 15).tap(60, 125, WARM).key(A, 130).key(A, 60)
    t.stroke(ring(70, 60, 30)).shot("trace")
    t.key(START, 20).tap(60, 86, 15).tap(190, 125, 40).shot("merged")
    t.key(START, 20).tap(60, 165, 15).tap(60, 165, WARM + 60).key(A, 130).shot("cover-answer").key(A, 60).shot("cover")
    # The stamp page behind the stamp tool.
    t.tap(118, 178, 30).tap(241, 129, 170).key(START, 20).tap(60, 165, WARM).key(A, 130).key(A, 90).shot("cut")
    t.key(L, 10).key(L, 10).key(X, 10).shot("cut-heart").key(A, 90).shot("stamps").key(B, 170)
    t.key(START, 20).key(A, 150).key(B, 90)
    files, gap = finish(card, t, "draw")
    answered(card, "cover-answer")
    picture = opened(files, ".png", (256, 192))[0]
    got = np.asarray(picture.convert("RGB")).astype(int)
    ink = (got.max(axis=-1) < 60)[25:95, 35:105].sum()
    assert ink > 150, ink
    traced = like(picture, spare=96)
    cover = like(opened(files, ".png", (192, 192))[0], most=10)
    stamps = [p for p in files if p.parent.name == "Stickers"]
    assert len(stamps) == 1, [p.name for p in files]
    with Image.open(stamps[0]) as im:
        px = np.asarray(im.convert("RGBA")).astype(int)
    assert max(px.shape[:2]) == 64 and min(px.shape[:2]) > 50, px.shape
    solid = px[..., 3] > 0
    # Clear in the corners, white around, the picture inside.
    assert not solid[0, 0] and not solid[-1, 0] and .4 < solid.mean() < .8, solid.mean()
    white = solid & (px[..., :3].min(axis=-1) > 246)
    assert 150 < white.sum() < 900, white.sum()
    print(f"{mode} camera draw PASS: off the scene by {traced:.1f} traced and {cover:.1f} cover of 255, a stamp of "
          f"{px.shape[1]} x {px.shape[0]}; {summary(card, t)}, longest low level {gap} samples")


def film(mode):
    """Stop motion: twelve pages, four presses a second; the lid shut in between."""
    card, t = start(mode, "camera-film")
    t.tap(133, 90, 90).key(START, 20).tap(60, 86, WARM).shot("live")
    for i in range(6):
        t.key(A, 10)
    t.wait(20).shot("six")
    t.lid(len(t.frames) - 1, 1)
    t.wait(90)
    t.lid(len(t.frames) - 90, 90)
    t.wait(WARM).shot("awake")
    for i in range(6):
        t.key(A, 10)
    t.wait(20).shot("twelve").tap(34, 181, 80).shot("film").key(B, 40).shot("again").key(B, 40).shot("page").key(B, 220).key(B, 90)
    files, gap = finish(card, t, "film")
    gif = next(p for p in files if p.suffix == ".gif")
    want, still = scene(256, 192)
    luma = blur(want @ np.array([.3, .59, .11]))[..., 0]
    good = blur(still[..., None].astype(float))[..., 0] == 1
    with Image.open(gif) as im:
        assert im.size == (256, 192) and im.n_frames == 12, (im.size, im.n_frames)
        shots = []
        for i in range(12):
            im.seek(i)
            shots.append(np.asarray(im.convert("L")).astype(float))
    fits = [float(np.corrcoef(blur(s)[..., 0][good], luma[good])[0, 1]) for s in shots]
    assert min(fits) > .9, fits
    # A transfer that starts when the picture has begun misses up to eight
    # lines at the top; the stripes tell where the lower quarter begins.
    begins = [next((y for y in range(96, 186) if s[y].std() > 40 and (s[y:y+6] == s[y]).mean() > .98), 0) for s in shots]
    assert all(abs(y - 144) < 2 for y in begins), begins
    moved = [int((a != b).sum()) for a, b in zip(shots, shots[1:])]
    assert min(moved) > 20, moved
    print(f"{mode} camera film PASS: 12 pages, 4 a second, like the scene to {min(fits):.3f}, GIF {gif.stat().st_size} bytes; "
          f"{summary(card, t)}, longest low level {gap} samples")


def pace(mode):
    """How fast the views follow each other, and how long a press takes to
    become a picture, on three pages."""
    card, t = start(mode, "camera-pace")
    parts = {}

    def look(name, n):
        parts[name] = (len(t.frames), n)
        t.wait(n)
    t.tap(210, 143, 200)
    look("booth", 60)
    t.key(B, 160)
    t.tap(44, 90, 90).key(START, 20).tap(60, 86, 15).tap(60, 45, WARM + 60)
    look("viewfinder", 60)
    t.key(A, 0)
    look("answer", 240)
    t.key(A, 0)
    look("back", 120)
    t.key(START, 20).key(A, 170).tap(133, 90, 90).key(START, 20).tap(60, 86, WARM + 60)
    look("film", 60)
    t.key(A, 0)
    look("page", 60)
    t.key(B, 40).key(B, 200)
    t.tap(219, 45, 80).key(START, 20).tap(60, 86, 15).tap(60, 125, WARM + 60).key(A, 0)
    look("trace", 240)
    t.key(A, 60).key(START, 20).tap(60, 165, 15).tap(60, 165, WARM + 120).key(A, 0)
    look("cover", 240)
    t.key(A, 60).tap(118, 178, 30).tap(241, 129, 170).key(START, 20).tap(60, 165, WARM + 60).key(A, 0)
    look("cut", 240)
    t.key(B, 60).key(B, 200)
    wanted = {f for at, n in parts.values() for f in range(at, at + n)}
    for name, (at, n) in parts.items():
        t.shots[at + n - 1] = name
    card.run("pace", t, t.shots, capture=wanted)

    def lower(f, x0, y0, x1, y1):
        raw = np.frombuffer((card.path / f"shot-{f}.raw").read_bytes(), np.uint8).reshape(384, 256, 4)
        return raw[192 + y0:192 + y1, x0:x1, :3].astype(int)

    def rate(name):
        at, n = parts[name]
        views = [lower(f, 4, 25, 196, 169) for f in range(at, at + n)]
        return sum((a != b).any() for a, b in zip(views, views[1:])) * 59.83 / (n - 1)

    def until(name, box, change=0):
        """Frames until this part changes for the last time."""
        at, n = parts[name]
        seen = [lower(f, *box) for f in range(at, at + n)]
        last = [i for i, (a, b) in enumerate(zip(seen, seen[1:])) if (a != b).any()]
        return (last[change] + 1) / 59.83 if last else -1
    # The button turns to "use" with the small picture; the print above comes last.
    button, print_ = (202, 139, 250, 167), (12, -152, 244, -12)
    waits = {name: (until(part, button, 0), until(part, print_, -1))
             for name, part in (("diary", "answer"), ("trace", "trace"), ("cover", "cover"), ("stamp", "cut"))}
    rates = {name: rate(name) for name in ("booth", "viewfinder", "film")}
    assert min(rates.values()) > 12, rates
    assert all(0 < answer < 1 and answer < print_ < 3 for answer, print_ in waits.values()), waits
    print(f"{mode} camera pace PASS: views a second: " + ", ".join(f"{k} {v:.1f}" for k, v in rates.items()) +
          "; seconds from the press to the answer and to its print: " + ", ".join(f"{k} {a:.2f} {b:.2f}" for k, (a, b) in waits.items()))


if __name__ == "__main__":
    make_stress("drawer.flac", SECONDS)
    tours = {"pages": pages, "draw": draw, "film": film, "pace": pace}
    names = [n for n in sys.argv[3:] if n in tours] or list(tours)
    cards = [n for n in sys.argv[3:] if n in ("sd", "slot")] or ["sd", "slot"]
    with ThreadPoolExecutor(4) as pool:
        for done in [pool.submit(tours[n], c) for n in names for c in cards]:
            done.result()
