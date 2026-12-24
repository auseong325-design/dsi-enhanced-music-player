#!/usr/bin/env python3
"""The drawer on the emulated DSi while a 24-bit 96 kHz FLAC plays: every page
is opened and used, the files are read back, and the sound must not notice."""
import math
import re
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import make_memo
from PIL import Image

from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y, Card, Sequence, make_stress

SECONDS = 84


class Tour(Sequence):
    """A sequence written in order, each step after the one before."""
    def __init__(self, first):
        super().__init__(first)
        self.shots = {}

    def wait(self, n):
        self.frames.extend([[0, 0, -1, -1, 0] for _ in range(n)])
        return self

    def key(self, k, after=26):
        at = len(self.frames)
        self.wait(5 + after)
        self.press(at, k)
        return self

    def tap(self, x, y, after=20):
        at = len(self.frames)
        self.wait(6 + after)
        self.touch(at, x, y, 6)
        return self

    def stroke(self, points, after=8):
        for x, y in points:
            self.frames.append([0, 0, round(x), round(y), 0])
        return self.wait(after)

    def shot(self, name):
        self.wait(2)
        self.shots[len(self.frames) - 1] = name
        return self


def ring(cx, cy, r, n=60):
    return [(cx + r*math.cos(i/n*7), cy + r*math.sin(i/n*7)) for i in range(n)]


def home(t):
    # The menu of the play page, its second page, the first entry.
    return t.key(X).key(RIGHT, 12).key(RIGHT, 12).key(A, 70)


def pages(mode):
    card = Card(mode, "drawer", song="drawer.flac")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    home(t).shot("home")
    t.tap(44, 45, 60)
    for x, y in ((50, 130), (160, 130), (30, 100), (80, 100), (130, 100), (150, 183)):
        t.tap(x, y, 6)
    t.wait(20).shot("memo").tap(230, 10, 110)
    t.tap(132, 45, 60).stroke(ring(70, 80, 30)).stroke([(30+2*i, 120) for i in range(50)]).shot("sticky")
    t.tap(230, 10, 120).shot("noted")
    t.tap(219, 45, 80)
    for i in range(3):
        t.stroke(ring(60+60*i, 80, 40))
    t.tap(140, 172, 10)
    t.tap(56, 178, 10).stroke([(20+3*i, 40+30*math.sin(i/9)) for i in range(70)])
    t.key(X, 30).stroke(ring(128, 80, 60)).key(X, 10).key(X, 10).key(X, 20).shot("paint")
    t.key(LEFT, 10).key(LEFT, 10).key(RIGHT, 10).key(START, 20).key(A, 150)
    t.shot("home2").tap(44, 90, 90)
    t.stroke([(20+i, 40+i/3) for i in range(60)]).stroke([(20+2*i, 100) for i in range(60)])
    t.tap(135, 180, 10).tap(87, 180, 40).tap(50, 130, 6).tap(160, 130, 6).tap(230, 10, 40)
    t.shot("diary").key(B, 150).key(B, 80)
    t.shot("player").key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("drawer", t, t.shots)
    rows = card.diagnostic()
    drawer = card.root / "Drawer"
    files = sorted(p for p in drawer.rglob("*") if p.is_file())
    names = [p.name for p in files]
    assert not [n for n in names if n.endswith((".dsnew", ".dsold", ".tmp"))], names
    texts = [p for p in files if p.suffix == ".txt"]
    pictures = [Image.open(p).convert("RGBA") for p in files if p.suffix == ".png"]
    assert sum(n == "month.ini" for n in names) == 1, names
    assert len(texts) == 2 and all(p.read_text(encoding="utf8").strip() for p in texts), names
    sizes = sorted(p.size for p in pictures)
    assert (256, 384) in sizes and len(sizes) == 3, sizes
    for p in pictures:
        p.load()
        a = np.asarray(p)
        assert len(np.unique(a.reshape(-1, 4), axis=0)) >= 2, p.size
    live = [r for r in rows if r["state"] == 1]
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, len(t.frames) - 340, 300))
    print(f"{mode} drawer PASS: memo, sticky note, paint and diary while playing FLAC 24/96, {len(t.frames)} frames, "
          f"{len(files)} files, FIFO min {min(r['interval_min_frames'] for r in live if r['interval_min_frames'] is not None)}, "
          f"stack free {min(r['stack_free_bytes'] for r in rows)} B, longest low level {gap} samples")


def summary(card, t):
    rows = card.diagnostic()
    live = [r for r in rows if r["state"] == 1 and r["interval_min_frames"] is not None]
    return (f"FIFO min {min(r['interval_min_frames'] for r in live)}, "
            f"stack free {min(r['stack_free_bytes'] for r in rows)} B, {len(t.frames)} frames")


def paper(card, name, box):
    """Pixels of the first note paper in a part of a picture."""
    p = np.asarray(Image.open(card.out / f"{name}.png").convert("RGB").crop(box)).astype(int)
    return int(((p[..., 0] > 240) & (abs(p[..., 1] - 236) < 12) & (abs(p[..., 2] - 128) < 14)).sum())


def book(mode):
    """A note on a page of a book: over it, in the corner, with the console
    held upright on either side, in the file list, and the way back to it."""
    card = Card(mode, "book", song="drawer.flac")
    text = "\n\n".join(f"{i}. 항구에는 지금도 종이로 된 배표를 파는 창구가 있다. 비가 오는 날이면 "
                       "유리창 아래로 잔물이 줄지어 흐른다." for i in range(1, 60))
    (card.root / "B.txt").write_text(text, encoding="utf8")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    t.key(B, 60).key(DOWN, 30).key(A, 90).key(A, 60).shot("reader-page")
    t.tap(93, 160, 70).stroke(ring(70, 80, 30)).stroke([(30+2*i, 120) for i in range(50)]).shot("reader-write")
    t.tap(230, 10, 100).shot("reader-open").wait(330).shot("reader-corner")
    t.key(START, 20).key(A, 70).shot("reader-upright-right").wait(330).shot("reader-upright-right-corner")
    t.key(START, 20).key(A, 70).shot("reader-upright-left")
    t.key(START, 20).key(A, 70).key(A, 50).shot("reader-next")
    t.key(B, 90).shot("list")
    t.key(X).key(RIGHT, 12).key(RIGHT, 12).key(A, 80).tap(30, 180, 80).shot("browse")
    t.tap(128, 180, 130).shot("reader-again")
    t.key(B, 40).tap(32, 8, 40).shot("player").key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("book", t, t.shots)
    for name, box, least in (("reader-open", (152, 108, 248, 180), 4000), ("reader-corner", (226, 0, 254, 17), 150),
                             ("reader-upright-right", (158, 6, 230, 102), 4000), ("reader-upright-right-corner", (239, 6, 256, 34), 150),
                             ("reader-upright-left", (26, 90, 98, 186), 4000), ("list", (222, 98, 250, 119), 200)):
        assert paper(card, name, box) > least, (name, paper(card, name, box))
    assert not paper(card, "reader-page", (0, 0, 256, 192)) and not paper(card, "reader-next", (0, 0, 256, 192))
    def words(name):
        return np.asarray(Image.open(card.out / f"{name}.png").convert("RGB").crop((0, 20, 150, 192)))
    assert np.array_equal(words("reader-page"), words("reader-again")) and not np.array_equal(words("reader-page"), words("reader-next"))
    month = next((card.root / "Drawer").glob("*/month.ini")).read_text(encoding="utf8")
    assert re.search(r"^pin=page$", month, re.M) and re.search(r"^song=B.txt$", month, re.M), month
    assert int(re.search(r"^at=(\d+)$", month, re.M).group(1)) > 100, month
    assert (card.root / "B.txt").read_text(encoding="utf8") == text
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, len(t.frames) - 340, 300))
    print(f"{mode} book PASS: note on a page, corner, both upright sides, list, back to the page, "
          f"{summary(card, t)}, longest low level {gap} samples")


def booth(mode):
    """The microphone hears 625 Hz and the camera sees a drawn scene."""
    card = Card(mode, "booth", song="drawer.flac")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    home(t).tap(127, 143, 60).shot("empty")
    t.tap(127, 122, 300).shot("recording").tap(127, 132, 80).shot("recorded")
    t.key(B, 90)
    at = len(t.frames)
    # Keep the originals, count down from three: one press takes all four
    t.tap(210, 143, 140).shot("live").tap(226, 104, 20).tap(226, 60, 20)
    t.tap(226, 153, 90).shot("countdown").wait(1300).shot("deco")
    t.tap(100, 100, 20).tap(232, 10, 200).shot("saved").key(B, 100).key(B, 80).tap(32, 8, 40).shot("player")
    end = len(t.frames)
    t.key(Y, 30).key(Y, 30)
    log = len(t.frames)
    t.wait(375)
    t.log_playback(log + 40)
    card.run("booth", t, t.shots)
    files = [p for p in (card.root / "Drawer").rglob("*") if p.is_file()]
    waves = [p for p in files if p.suffix == ".wav"]
    prints = [p for p in files if p.suffix == ".png"]
    originals = [p for p in files if p.suffix == ".jpg"]
    assert len(waves) == 1 and len(prints) == 1 and len(originals) == 4, [p.name for p in files]
    for p in prints + originals:
        with Image.open(p) as im:
            im.load()
            assert im.size == ((256, 192) if p.suffix == ".png" else (640, 480)), (p.name, im.size)
            assert np.asarray(im.convert("RGB")).std() > 20, p.name
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", waves[0], "-ac", "1", "-ar", "16000", "-f", "s16le", "-"],
                         check=True, stdout=subprocess.PIPE).stdout
    x = np.frombuffer(raw, "<i2").astype(float)
    assert 3.5 < len(x) / 16000 < 7, len(x)
    spectrum = abs(np.fft.rfft(x * np.hanning(len(x))))
    hz = spectrum.argmax() * 16000 / len(x)
    assert abs(hz - 625) < 4 and (spectrum[spectrum > spectrum.max() / 4]).size < 20, hz
    # The countdown and the shutter sound over the music, so only look for holes in it.
    loud = np.flatnonzero(abs(card.pcm[card.frames[at + 30]:card.frames[end]].astype(int)).max(axis=1) > 100)
    gap = int(np.diff(loud).max()) - 1
    assert gap < 24, gap
    print(f"{mode} booth PASS: {len(x)/16000:.1f} s of {hz:.0f} Hz recorded, four pictures and their sheet, "
          f"{summary(card, t)}, longest low level of the music {gap} samples")


def memo(mode):
    """An animated memo runs on the clock of its sound, around its end, and is turned by hand."""
    data = make_memo.memo(2, 24, 6, 6, music=9000)
    _, pages, _ = make_memo.decode(data)
    want = []
    for paper, front, back, layers in pages:
        colour = lambda pen: ((8,) * 3 if paper else (251,) * 3) if pen < 2 else (251, 40, 40) if pen == 2 else (8, 56, 251)
        picture = np.full((192, 256, 3), 251 if paper else 8, np.int16)
        picture[layers[1] > 0] = colour(back)
        picture[layers[0] > 0] = colour(front)
        want.append(picture)
    want = np.stack(want)
    card = Card(mode, "memo", song="drawer.flac")
    (card.root / "B.ppm").write_bytes(data)
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    t.key(B, 60).key(DOWN, 60).shot("reader-memo-list").key(A, 40)
    start = len(t.frames)
    t.wait(300).key(RIGHT, 40)
    steps = len(t.frames)
    for _ in range(5):
        t.key(RIGHT, 20)
    end = len(t.frames)
    t.key(B, 60).shot("reader-memo-back").tap(32, 8, 40).key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("memo", t, t.shots, capture=range(start, end))

    def shown(frame):
        raw = (card.path / f"shot-{frame}.raw").read_bytes()
        top = np.frombuffer(raw, np.uint8).reshape(-1, 256, 4)[:192, :, 2::-1].astype(np.int16)
        error = abs(want - top).mean(axis=(1, 2, 3))
        return int(error.argmin()), float(error.min())
    seen = [shown(f) for f in range(start, start + 290)]
    assert max(e for _, e in seen) < .5, max(e for _, e in seen)
    order = [seen[0][0]] + [b for (a, _), (b, _) in zip(seen, seen[1:]) if a != b]
    assert all((b - a) % 24 == 1 for a, b in zip(order, order[1:])), order
    assert 54 <= len(order) <= 60, len(order)       # 12 a second for 290 frames
    turned = [shown(f)[0] for f in range(steps - 2, end, 20)]
    assert all((b - a) % 24 in (0, 1) for a, b in zip(turned, turned[1:])) and (turned[-1] - turned[0]) % 24 == 5, turned
    print(f"{mode} memo PASS: {len(order)} pages in order over {290 / 59.83:.1f} s, five turned by hand, music back, {summary(card, t)}")


def making(mode):
    """A drawing is watched again from its first stroke, becomes an animated
    GIF, and hangs behind the player."""
    card = Card(mode, "making", song="drawer.flac")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    home(t).tap(219, 45, 80)
    for i in range(3):
        t.stroke(ring(60 + 60*i, 80, 40))
    t.tap(33, 178, 10).stroke([(20 + 3*i, 40 + 30*math.sin(i/9)) for i in range(70)])
    t.shot("making-drawn").key(START, 20).tap(191, 125, 100).shot("making-half").wait(500).shot("making-end")
    t.key(Y, 90).key(A, 160).shot("reader-gif").key(B, 90).tap(32, 8, 60).shot("player-plain")
    t.key(X).key(RIGHT, 12).key(RIGHT, 12).key(A, 80).tap(30, 180, 90).shot("making-browse")
    t.tap(163, 180, 60).shot("making-hung").key(B, 90).key(B, 90).tap(32, 8, 60).shot("player-wall").key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("making", t, t.shots)
    drawer = card.root / "Drawer"
    drawing = next(p for p in drawer.rglob("*.png"))
    with Image.open(drawing) as im:
        done = np.asarray(im.convert("RGB")).astype(int)
    with Image.open(next((drawer / "GIF").glob("*.gif"))) as im:
        count = im.n_frames
        assert im.size[0] == 256 and 8 < count < 400, (im.size, count)
        inked = []
        for i in range(count):
            im.seek(i)
            inked.append(int((np.asarray(im.convert("RGB")).astype(int).sum(axis=2) < 600).sum()))
        last = np.asarray(im.convert("RGB")).astype(int)
    assert inked[0] < 40 and inked[-1] > 600 and all(b >= a for a, b in zip(inked, inked[1:])), inked
    low = done[-192:] if done.shape[0] == 384 else done
    high = last[-192:] if last.shape[0] == 384 else last
    assert abs(low - high).max() <= 8, (done.shape, last.shape, abs(low - high).max())
    def top(name):
        return np.asarray(Image.open(card.out / f"{name}.png").convert("RGB").crop((0, 20, 256, 192))).astype(int)
    assert (abs(top("player-wall") - top("player-plain")).max(axis=2) > 24).mean() > .1
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, len(t.frames) - 340, 300))
    print(f"{mode} making PASS: {count} pictures in the GIF, the last one is the drawing, hung behind the player, "
          f"{summary(card, t)}, longest low level {gap} samples")


def prints(mode):
    """The card of the day: its small picture is made once and kept, seen again
    from its copy, and made anew when the drawing was changed."""
    card = Card(mode, "prints", song="drawer.flac")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    home(t).tap(219, 45, 80).stroke(ring(60, 80, 40)).key(B, 120).shot("print-one").key(X, 100)
    t.stroke(ring(170, 90, 50)).key(B, 120).shot("print-two").key(B, 90)
    home(t).shot("print-kept").key(B, 90).key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("prints", t, t.shots)
    def shown(name):
        return np.asarray(Image.open(card.out / f"{name}.png").convert("RGB").crop((21, 52, 21 + 94, 52 + 72))).astype(int)
    one, two, kept = (shown(f"print-{n}") for n in ("one", "two", "kept"))
    ink = [int((p.sum(axis=2) < 600).sum()) for p in (one, two)]
    assert 60 < ink[0] < ink[1] and np.array_equal(two, kept), ink
    (copy,) = (card.data / "drawer/prints").iterdir()       # the changed drawing took the place of the old one
    data = copy.read_bytes()
    assert data[:6] == b"#DSM1 " and zlib.crc32(data[24:]) == int(data[15:23], 16), data[:24]
    px = np.frombuffer(data[48:], "<u2").reshape(94, 104)[5:77, 5:99].astype(int)
    px = np.stack([(px >> k & 31) * 255 // 31 for k in (0, 5, 10)], axis=2)
    assert abs(px - kept).max() <= 8, abs(px - kept).max()
    print(f"{mode} prints PASS: {ink[0]} and {ink[1]} dark points, one copy, {summary(card, t)}")


def shelf(mode):
    """A flipbook, a mixtape, timed lyrics and the desk clock."""
    card = Card(mode, "shelf", song="drawer.flac")
    (card.root / "A.txt").write_text("창문을 열면\n바람이 먼저 탄다\n막차는 아직\n오지 않았다\n", encoding="utf8")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    home(t).tap(133, 90, 90).shot("flip-new")
    for i in range(4):
        t.stroke(ring(60 + 30*i, 90, 30, 40), 12).key(RIGHT, 14)
    t.shot("flip-drawn").key(A, 90).shot("flip-film").key(A, 30).key(B, 200).shot("flip-left")
    drawn = len(t.frames)
    t.tap(219, 90, 90).shot("tape-shelf").key(X, 60)
    for x, y in ((50, 285-192), (228, 128), (12, 93)):
        t.tap(x, y, 6)
    t.shot("tape-name").tap(233, 10, 90).tap(162, 177, 60).shot("tape-pick").key(A, 40).shot("tape-picked")
    t.key(B, 60).shot("tape-side").tap(230, 10, 60).shot("tape-saved").key(A, 120).shot("tape-plays")
    t.key(B, 60).key(B, 60).shot("tape-left")
    t.tap(44, 138, 60).shot("sync-open").key(A, 40).shot("sync-words").key(A, 60).shot("sync-a")
    for i in range(3):
        t.key(A, 60)
    t.shot("sync-stamped").key(B, 60).key(A, 90).shot("sync-left")
    t.tap(156, 180, 90).shot("desk").tap(80, 168, 20).tap(60, 113, 90).shot("desk-timer").key(B, 90).key(B, 90).shot("player").key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("shelf", t, t.shots)
    with Image.open(next((card.root / "Drawer").glob("undated/*.gif"))) as im:
        assert im.size == (256, 192) and im.n_frames == 4, (im.size, im.n_frames)
        left = []
        for i in range(4):
            im.seek(i)
            left.append(int(np.flatnonzero((np.asarray(im.convert("L")) < 80).any(axis=0))[0]))
    assert all(25 < b - a < 35 for a, b in zip(left, left[1:])), left
    tape = next((card.root / "Drawer" / "Mixtapes").glob("*.m3u8")).read_text(encoding="utf8")
    assert tape.startswith("#EXTM3U") and [x for x in tape.splitlines() if x and x[0] != "#"][0].endswith("A.flac"), tape
    lines = re.findall(r"^\[(\d+):(\d+\.\d+)\](.*)$", (card.root / "A.lrc").read_text(encoding="utf-8-sig"), re.M)
    times = [int(m) * 60 + float(s) for m, s, _ in lines]
    assert [w for _, _, w in lines] == ["창문을 열면", "바람이 먼저 탄다", "막차는 아직", "오지 않았다"], lines
    assert all(.5 < b - a < 1.6 for a, b in zip(times, times[1:])), times
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, drawn - 340, 300))
    print(f"{mode} shelf PASS: flipbook, mixtape, lyrics {times}, desk, {summary(card, t)}, longest low level {gap} samples")


if __name__ == "__main__":
    make_stress("drawer.flac", SECONDS)
    tours = {"drawer": pages, "book": book, "booth": booth, "memo": memo, "making": making, "shelf": shelf, "prints": prints}
    names = [n for n in sys.argv[3:] if n in tours] or list(tours)
    cards = [n for n in sys.argv[3:] if n in ("sd", "slot")] or ["sd", "slot"]
    with ThreadPoolExecutor(6) as pool:
        for done in [pool.submit(tours[n], c) for n in names for c in cards]:
            done.result()
