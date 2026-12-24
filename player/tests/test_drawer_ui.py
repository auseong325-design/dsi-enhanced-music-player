#!/usr/bin/env python3
"""Whole visits to the drawer on the host build (test_ui drawer), with the
card looked at afterwards: what a power cut leaves behind, a folder that
cannot be written, pictures in the dark, a sheet of the booth left half way,
undo after a photo, a camera without enough memory, the prints of the cards.
usage: test_drawer_ui.py [case ...]"""
import io
import os
import shutil
import subprocess
import sys
import tempfile
import traceback
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

HERE = Path(__file__).resolve().parent
UI = HERE / "build/test_ui"
HOME, MEMO, STICKY, PAINT, DIARY, FLIP, PHOTO, DESK, STAMP, TOYS = 0, 1, 2, 3, 4, 5, 9, 11, 12, 15
MONTH = "Drawer/2026-12"
# Two ways to answer: with the keys, and with the stylus on the second button.
YES, NO, CLOSE = "press A\nwait 20\n", "tap 190 46\nwait 20\n", "press B\nwait 20\n"


class Visit:
    def __init__(self, name):
        self.path = Path(tempfile.mkdtemp(prefix=f"drawer-{name}-"))
        self.card = self.path / "fat:"
        (self.card / "_dsimusic").mkdir(parents=True)
        self.minute = 60
        self.log = ""

    def run(self, script, **env):
        """One time the console is on. A script that ends in "cut" loses the power."""
        self.minute += 5
        script = f"date 2026 12 23 {self.minute // 60} {self.minute % 60}\nwait 10\n{script}\n"
        r = subprocess.run([UI, "drawer"], input=script, text=True, capture_output=True, cwd=self.path, timeout=100,
                           env=os.environ | {"ASAN_OPTIONS": "detect_leaks=0"} | env)
        assert r.returncode == 0, r.stderr[-3000:]
        self.log = r.stdout
        return r.stdout

    def drafts(self):
        return sorted(p.name for p in (self.card / "_dsimusic/drawer").glob("draft*") if not p.name.endswith(".bak"))

    def files(self, end):
        return sorted(p for p in (self.card / "Drawer").rglob("*" + end)) if (self.card / "Drawer").exists() else []

    def texts(self):
        return [p.read_text(encoding="utf8").strip() for p in self.files(".txt")]

    def shot(self, name, both=False):
        """The lower screen, or both without the clock."""
        px = (self.path / f"{name}.ppm").read_bytes()[-256 * 384 * 3:]
        return px[256 * (16 if both else 192) * 3:]


def write(*keys):
    """Letters of the keyboard, by their places in its second and third row."""
    return "".join(f"tap {14 + 25 * (k % 10)} {89 + 27 * (k // 10)}\n" for k in keys)


OLD, NEW = write(0, 1, 2, 3), write(4, 5)
LONG = "wait 1500\n"            # 25 s: a draft is written meanwhile


def asks(v, page):
    """Opens a page and tells whether something lies over it that B takes away."""
    v.run(f"open {page}\nwait 30\npress B\nwait 30\nmode\n")
    return not v.log.startswith("mode 0 ")


def cut_off(v, letters=OLD):
    v.run(f"open {MEMO}\nwait 30\n{letters}{LONG}cut")
    assert v.drafts(), "no draft"


def words(letters):
    """What these keys write."""
    v = Visit("words")
    v.run(f"open {MEMO}\nwait 30\n{letters}{CLOSE}")
    (text,) = v.texts()
    shutil.rmtree(v.path)
    return text


def rescued(v):
    """After a power cut: "close" is no answer, on any page. It is asked again
    until the text is saved or thrown away."""
    old, new = words(OLD), words(NEW)
    assert old and new and old != new
    cut_off(v)
    for page in (HOME, MEMO, STICKY, PAINT, DESK, HOME):
        assert asks(v, page), page
        assert v.drafts() == ["draft.dat"] and not v.texts(), (page, v.drafts(), v.texts())
    # Another note first: the old one is not touched by its draft, nor by its end.
    v.run(f"open {MEMO}\nwait 30\n{CLOSE}{NEW}{LONG}{CLOSE}")
    assert v.texts() == [new] and v.drafts() == ["draft.dat"], (v.texts(), v.drafts())
    v.run(f"open {MEMO}\nwait 30\n{YES}{CLOSE}")
    assert sorted(v.texts()) == sorted([new, old]) and not v.drafts(), (v.texts(), v.drafts())
    assert not asks(v, HOME)
    cut_off(v)
    v.run(f"open {HOME}\nwait 30\n{NO}{CLOSE}")
    assert len(v.texts()) == 2 and not v.drafts(), (v.texts(), v.drafts())
    return "asked on 6 pages, kept until it was saved or thrown away"


def several(v):
    """More power cuts than one: each of the texts comes back."""
    keys = [write(k, k + 1) for k in (0, 2, 4, 6, 10, 12)]
    all_ = [words(k) for k in keys]
    for i, k in enumerate(keys):
        v.run(f"open {MEMO}\nwait 30\n{CLOSE if i else ''}{k}{LONG}cut")
        assert len(v.drafts()) == i + 1, v.drafts()
    # All places taken: the old ones win.
    v.run(f"open {MEMO}\nwait 30\n{CLOSE}{write(5, 6, 7)}{LONG}cut")
    assert len(v.drafts()) == 6, v.drafts()
    # The first is thrown away and the question is for the second at once.
    v.run(f"open {HOME}\nwait 30\n{NO}{YES}{CLOSE}{CLOSE}")
    assert v.texts() == all_[1:2] and len(v.drafts()) == 4, (v.texts(), v.drafts())
    for _ in range(4):
        v.run(f"open {HOME}\nwait 30\n{YES}{CLOSE}{CLOSE}")
    assert sorted(v.texts()) == sorted(all_[1:]) and not v.drafts(), (v.texts(), v.drafts())
    return f"{len(keys)} drafts side by side"


def refused(v):
    """A folder that cannot be written: the page can be left all the same, and
    what is on it is still there the next time."""
    if not os.geteuid():
        return "left out: nothing is refused to root"
    month = v.card / MONTH
    month.mkdir(parents=True)
    text = words(OLD)
    for where, times, seconds in ((MEMO, 1, LONG), (HOME, 2, ""), (HOME, 2, "")):
        # The second time it goes through Home, and before the first draft was due.
        first = f"open {HOME}\nwait 30\ntap 44 45\nwait 30\n" if where == HOME else f"open {MEMO}\nwait 30\n"
        month.chmod(0o555)
        v.run(f"{first}{OLD}{seconds}{CLOSE}shot asked\n{CLOSE}shot page\n{CLOSE}{YES}shot again\n{NO}"
              f"{CLOSE * (times - 1)}mode\nwait 20\n")
        month.chmod(0o755)
        assert v.log.startswith("mode 0 "), v.log       # out of the drawer
        assert v.shot("asked") == v.shot("again") != v.shot("page")
        assert v.drafts() == ["draft.dat"] and not v.texts(), (v.drafts(), v.texts())
        v.run(f"open {HOME}\nwait 30\n{YES}{CLOSE}{CLOSE}")
        assert v.texts() == [text] and not v.drafts(), (v.texts(), v.drafts())
        v.files(".txt")[0].unlink()
        (month / "month.ini").unlink()
    return "left three times, nothing lost"


def dark(v):
    """A picture full of noise is kept, coarser."""
    sizes = {}
    for noise in (0, 40, 255):
        before = set(v.files(".jpg"))
        v.run(f"open {PHOTO}\nwait 60\ntap 226 101\nwait 5\npress A\nwait 60\npress B\nwait 60\n", CAMERA_NOISE=str(noise))
        (new,) = set(v.files(".jpg")) - before or [None]
        assert new, f"noise {noise}: not kept"
        sizes[noise] = new.stat().st_size
        v.run(f"open {PHOTO}\nwait 60\ntap 226 101\nwait 5\npress B\nwait 20\n")      # "original" off again
    assert max(sizes.values()) <= 320 * 1024 and sizes[40] > 2 * sizes[0], sizes
    return "originals of " + ", ".join(f"{n >> 10} KB" for n in sizes.values())


def halves(v):
    """The booth is left after two of four pictures: they are on a sheet."""
    v.run(f"open {PHOTO}\nwait 60\npress A\nwait 90\npress A\nwait 90\nshot two\npress B\nwait 60\n")
    sheets = v.files(".png")
    assert len(sheets) == 1 and not v.files(".jpg"), v.files("")
    v.run(f"open {PHOTO}\nwait 60\npress B\nwait 60\n")
    assert v.files(".png") == sheets, v.files("")
    return "a sheet of two pictures; none without one"


def visit(v):
    """The drawer closes, or the power goes, while Paint is open for a picture
    of the diary: the whole page is saved, or in one draft."""
    line = "drag 40 60 120 110 20\nwait 30\n"
    way = f"open {DIARY}\nwait 60\n{line}shot page\ntap 107 180\nwait 60\nshot paint\n{line}"

    def same(v, a, b, both=False):
        """Without the bar and the buttons, which know how the page was opened."""
        top = 256 * 176 * 3 if both else 0
        cut = slice(top + 256 * 24 * 3, top + 256 * 170 * 3)
        a, b = v.shot(a, both), v.shot(b, both)
        return a[:top] == b[:top] and a[cut] == b[cut]
    v.run(f"{way}leave\nwait 20\nmode\n")
    assert v.log.startswith("mode 0 ") and not same(v, "page", "paint"), v.log
    assert len(v.files(".png")) == 1 and not v.drafts(), (v.files(""), v.drafts())
    v.run(f"open {DIARY}\nwait 60\nshot saved\n")
    assert same(v, "saved", "page") and not same(v, "saved", "page", True), "not the page that was left"

    def rescued(w):
        assert w.drafts() == ["draft.dat"] and not w.files(".png"), (w.log, w.drafts(), w.files(""))
        w.run(f"open {HOME}\nwait 30\n{YES}wait 60\nshot saved\n{CLOSE}{CLOSE}")
        (w.path / "good.ppm").write_bytes((v.path / "saved.ppm").read_bytes())
        assert same(w, "saved", "good", True), "not the page with its picture"
        assert len(w.files(".png")) == 1 and not w.drafts(), (w.files(""), w.drafts())
        shutil.rmtree(w.path)
    w = Visit("visit-cut")
    w.run(f"{way}{LONG}cut")
    rescued(w)
    # A picture that is thrown away is not on the page, whatever the draft had.
    w = Visit("visit-away")
    w.run(f"{way}{LONG}press START\nwait 9\ntap 190 165\nwait 20\npress A\nwait 60\nshot after\n")
    assert same(w, "after", "page", True), "a trace of the picture"
    shutil.rmtree(w.path)
    if not os.geteuid():
        return "saved or in a draft; one part left out: nothing is refused to root"
    w = Visit("visit-refused")
    month = w.card / MONTH
    month.mkdir(parents=True)
    month.chmod(0o555)
    w.run(f"{way}leave\nwait 20\nmode\nleave\nwait 20\nmode\n")          # it asks first, and closes the second time
    month.chmod(0o755)
    assert w.log.split()[1::6] == ["7", "0"], w.log
    rescued(w)
    return "saved, or in a draft"


def undone(v):
    """A photo on a page is one step: undo takes it away and leaves what was
    drawn before it, redo brings it back."""
    snap = "wait 90\npress A\nwait 90\npress A\nwait 200\n"
    pages = {        # the way to the photo, the undo button, a line on the page
        PAINT: (f"press START\nwait 9\ntap 60 86\nwait 9\ntap 190 125\n{snap}", "tap 195 178\n", "drag 40 60 120 110 20\n"),
        DIARY: (f"press START\nwait 9\ntap 60 86\nwait 9\ntap 60 45\n{snap}", "tap 63 180\n", "drag 40 60 120 110 20\n"),
        STICKY: (f"tap 238 156\n{snap}press DOWN\nwait 9\npress A\nwait 200\n", "tap 238 77\n", "drag 40 60 120 110 20\n")}
    for page, (photo, undo, line) in pages.items():
        v.run(f"open {page}\nwait 60\nshot empty\n{line}wait 60\nshot line\n{photo}shot photo\n{undo}wait 60\nshot undone\n"
              f"press RIGHT\nwait 60\nshot redone\n{undo}wait 9\n{undo}wait 60\nshot nothing\n")
        empty, line, photo, undone, redone, nothing = (v.shot(n, True) for n in ("empty", "line", "photo", "undone", "redone", "nothing"))
        assert empty != line and sum(a != b for a, b in zip(line, photo)) > 9000, page
        assert undone == line and redone == photo, (page, undone == line, redone == photo)
        # The empty diary says what to do, once.
        assert nothing != line and (nothing == empty or page == DIARY), page
    return "and redone, on 3 pages"


MENU = "press START\nwait 9\ntap 60 86\nwait 9\n"
WAYS = {                        # a page, the way to its camera, and the tap that starts it
    "memo": (MEMO, "press START\nwait 9\ntap 190 86\nwait 9\n", "tap 190 45\n"),
    "sticky": (STICKY, "", "tap 238 156\n"),
    "diary": (DIARY, MENU, "tap 60 45\n"),
    "diary, small": (DIARY, MENU, "tap 60 86\n"),
    "paint": (PAINT, MENU, "tap 190 125\n"),
    "trace": (PAINT, MENU, "tap 60 125\n"),
    "stamp": (STAMP, "press START\nwait 9\n", "tap 60 165\n"),
    "flipbook": (FLIP, "press START\nwait 9\n", "tap 60 86\n"),
    "booth": (HOME, "", "tap 210 143\n"),
    "scan": (DESK, "press START\nwait 9\npress DOWN\nwait 9\npress DOWN\nwait 9\n", "press A\n")}


def lean(v):
    """The camera without enough memory: each request in turn is refused, alone
    or with all that follow. The page says so, goes on, and the camera opens
    again once there is room."""
    def right(w, name):
        """The buttons beside the view."""
        px = w.shot(name)
        return b"".join(px[(y * 256 + 198) * 3:(y + 1) * 256 * 3] for y in range(192))

    def sweep(way):
        page, to, start = WAYS[way]
        w = Visit("lean")
        count, wrong = 0, []
        w.run(f"open {page}\nwait 200\n{to}{start}wait 90\nshot live\nleave\n")
        w.run(f"open {page}\nwait 200\n{to}{start}wait 90\nshot failed\nleave\n", CAMERA_ERROR="8")
        for kind in ("short", "lean"):
            for n in range(1, 40):
                w.run(f"open {page}\nwait 200\n{to}{kind} {n}\n{start}wait 9\nshot at-once\nwait 200\nshot later\n"
                      f"press A\nwait 90\npress A\nwait 90\nshot {kind}{n}\nenough\nleave\nwait 20\n"
                      f"open {page}\nwait 200\n{to}{start}wait 90\nshot again\n")
                if "refused 0" in w.log:
                    break
                count += 1
                # The camera, or its page with the reason, or a line that goes away again.
                if right(w, "at-once") != right(w, "live") and w.shot("at-once", True) == w.shot("later", True) and \
                        (way == "booth" or right(w, "at-once") != right(w, "failed")):
                    wrong.append(f"{way}: nothing is said with {kind} {n}")
                if right(w, "again") != right(w, "live"):
                    wrong.append(f"{way}: no camera after {kind} {n}")
        if not wrong:
            shutil.rmtree(w.path)
        return count, wrong
    with ThreadPoolExecutor(4) as pool:
        found = list(pool.map(sweep, WAYS))
    wrong = [e for _, one in found for e in one]
    assert not wrong, "\n".join(wrong)
    return f"{sum(n for n, _ in found)} times on {len(WAYS)} pages, said so and went on"


def scene(w, h, turn=0):
    """Something with smooth and with fine parts, no two corners alike."""
    y, x = np.mgrid[0:h, 0:w] / np.array([h, w]).reshape(2, 1, 1)
    px = np.stack([255 * x, 255 * y, 128 + 90 * np.sin(9 * x + 5 * y)], -1)
    px[(x - .3) ** 2 + (y - .35) ** 2 < .03] = (250, 240, 60)
    px[(np.abs(x - .7) < .12) & (np.abs(y - .7) < .15)] = (20, 40, 120)
    px[(y > .9) & ((x * 40).astype(int) % 2 == 0)] = (240, 240, 240)
    return Image.fromarray(np.rot90(px, turn).clip(0, 255).astype("uint8"))


def album(v, files):
    """Pictures in the drawer, the last one the newest."""
    month = v.card / MONTH
    month.mkdir(parents=True, exist_ok=True)
    ini = ""
    for i, (name, data) in enumerate(files.items()):
        (month / name).write_bytes(data)
        kind = "photo" if name.endswith("jpg") else "paint"
        ini += f"[{name}]\nkind={kind}\ndate=2026-12-01 {i // 60:02}:{i % 60:02}\ntitle=Song {i}\nsong=a.mp3\n\n"
    (month / "month.ini").write_text(ini, encoding="utf8")
    return month


def jpeg(picture, **how):
    out = io.BytesIO()
    picture.save(out, "JPEG", **({"quality": 88} | how))
    return out.getvalue()


def ffmpeg(picture, form):
    png = io.BytesIO()
    picture.save(png, "PNG")
    return subprocess.run(["ffmpeg", "-v", "error", "-i", "-", "-pix_fmt", form, "-q:v", "3", "-f", "mjpeg", "-"],
                          input=png.getvalue(), capture_output=True, check=True).stdout


def print_of(v, name):
    """The picture on the print of the upper screen, 94 x 72."""
    px = np.frombuffer((v.path / f"{name}.ppm").read_bytes()[-256 * 384 * 3:], "uint8").reshape(384, 256, 3)
    return px[52:52 + 72, 21:21 + 94].astype(int)


def soft(a):
    """Without the pattern of the dither."""
    a = np.asarray(a, float)
    return sum(np.roll(a, (j, i), (0, 1)) for j in range(4) for i in range(4))[3:, 3:] / 16


def prints(v):
    """Today's card: the page comes first and the picture after it; the next
    time the picture is there at once, and never an old one."""
    kept = v.card / "_dsimusic/drawer/prints"
    photo = jpeg(scene(640, 480), quality=97)
    month = album(v, {"1.jpg": photo})
    look = f"open {HOME}\nnow first\nwait 9\nshot full\npress B\nwait 9\n"

    def seen(at_once, **env):
        v.run(look, **env)
        first, full = print_of(v, "first"), print_of(v, "full")
        blank = np.ptp(first.reshape(-1, 3), 0).max() == 0
        assert blank != at_once and np.ptp(full.reshape(-1, 3), 0).min() > 100, (at_once, blank)
        assert at_once == np.array_equal(first, full)
        a, b = v.shot("first", True), v.shot("full", True)
        assert a[256 * 176 * 3:] == b[256 * 176 * 3:] and a[256 * 130 * 3:256 * 176 * 3] == b[256 * 130 * 3:256 * 176 * 3], "the rest was not there at once"
        return full
    one = seen(False)
    (copy,) = kept.iterdir()
    assert np.array_equal(seen(True), one)
    # Another picture under the same name: of the same size and time, too.
    f = month / "1.jpg"
    when, size = f.stat().st_mtime_ns, f.stat().st_size

    def swap(data, same=True):
        assert len(data) <= size
        (month / "new").write_bytes(data + bytes(size - len(data)) if same else data)
        if same:
            os.utime(month / "new", ns=(when, when))
        os.replace(month / "new", f)
    swap(jpeg(scene(640, 480).rotate(180)))
    two = seen(False)
    assert np.abs(two - one).mean() > 20 and [copy] == list(kept.iterdir()) and np.array_equal(seen(True), two)
    swap(photo, same=False)
    assert np.array_equal(seen(False), one)
    # A copy that is torn, or that says something else.
    good = copy.read_bytes()
    for bad in (good[:-1], good[:5000], b"", good[:9000] + b"\0" + good[9001:], good[:24] + b"\2" + good[25:], b"x" * 40000):
        copy.write_bytes(bad)
        assert np.array_equal(seen(False), one) and copy.read_bytes() == good and np.array_equal(seen(True), one)
    # No copy can be kept: it is made each time.
    if os.geteuid():
        copy.unlink()
        kept.chmod(0o555)
        assert np.array_equal(seen(False), one) and np.array_equal(seen(False), one)
        kept.chmod(0o755)
        assert np.array_equal(seen(False), one) and np.array_equal(seen(True), one)
    # In the bin and back, then gone; the old copy does not bring it back.
    pick = f"open {HOME}\nwait 9\ntap 26 180\nwait 60\n"
    v.run(f"{pick}shot there\npress Y\nwait 60\nshot binned\npress B\nwait 60\nshot empty\n")
    there, binned = print_of(v, "there"), print_of(v, "binned")
    assert np.array_equal(there, one) and np.ptp(binned.reshape(-1, 3), 0).max() == 0
    v.run(f"{pick}tap 236 33\nwait 60\nshot bin\npress A\nwait 60\ntap 18 33\nwait 60\nshot back\n")
    assert np.array_equal(print_of(v, "bin"), one) and np.array_equal(print_of(v, "back"), one)
    for p in month.iterdir():
        p.unlink()
    v.run(look)
    assert not np.array_equal(print_of(v, "full"), one)
    return "at once from the second time on, made again whenever its file was"


def album_browse(v):
    """Browse: a picture is only made once the cursor rests, each is the right
    one, and the drawing that can be replayed says so from its copy, too."""
    colours = [(int(127 + 120 * np.sin(i * 1.7)), int(127 + 120 * np.sin(i * 2.9 + 1)), int(127 + 120 * np.sin(i * .9 + 2))) for i in range(300)]
    album(v, {f"{i:03}.jpg": jpeg(Image.new("RGB", (640, 480), c)) for i, c in enumerate(colours)})
    kept = v.card / "_dsimusic/drawer/prints"

    def colour(name):
        p = print_of(v, name).reshape(-1, 3)
        assert np.ptp(p, 0).max() <= 9, "not of one colour"
        return p.mean(0)
    some = 40
    go = f"open {HOME}\nwait 9\ntap 26 180\nwait 60\n"
    for again in range(2):
        v.run(go + "".join(f"wait 14\nshot s{i}\npress DOWN\n" for i in range(some)))
        for i in range(some):
            off = np.abs(colour(f"s{i}") - np.array(colours[299 - i])).max()
            assert off < 12, (again, i, off)
        assert some - 1 <= len(list(kept.iterdir())) <= some + 2, len(list(kept.iterdir()))
    # Quickly over the others: none of them is made on the way.
    before = len(list(kept.iterdir()))
    v.run(go + f"press DOWN\n" * 100 + "wait 20\n")
    assert len(list(kept.iterdir())) <= before + 1
    # All of them: the copies stay within their number.
    v.run(go + "wait 14\npress DOWN\n" * 300)
    n = len(list(kept.iterdir()))
    assert 150 < n <= 256 and {len(p.name) for p in kept.iterdir()} == {2}, n
    w = Visit("replay")
    w.run(f"open {PAINT}\nwait 60\ndrag 40 60 120 110 20\nwait 60\npress B\nwait 60\n")
    for name in "ab":
        w.run(f"{go}shot {name}\n")
    assert w.shot("a", True) == w.shot("b", True) and len(list((w.card / "_dsimusic/drawer/prints").iterdir())) == 1
    (f,) = w.files(".png")
    f.write_bytes(png_without(f.read_bytes()))
    w.run(f"{go}shot plain\n")
    assert w.shot("plain") != w.shot("b") and np.array_equal(print_of(w, "plain"), print_of(w, "b")), "the replay button"
    shutil.rmtree(w.path)
    return f"{some} pictures twice, {n} copies of 300"


def png_without(data):
    """A drawing without how it was made: only the chunks that every PNG has."""
    out, at = data[:8], 8
    while at < len(data):
        n = int.from_bytes(data[at:at + 4], "big") + 12
        if data[at + 4:at + 8] in (b"IHDR", b"IDAT", b"PLTE", b"tRNS", b"IEND"):
            out += data[at:at + n]
        at += n
    return out


def sizes(v):
    """Photos of every make: the print shows what the whole picture would."""
    def one(job):
        name, picture, how, limit = job
        w = Visit("size")
        album(w, {"1.jpg": jpeg(picture, **how) if "pix_fmt" not in how else ffmpeg(picture, how["pix_fmt"])})
        w.run(f"open {HOME}\nwait 9\nshot full\n")
        whole = ImageOps.exif_transpose(Image.open(w.card / MONTH / "1.jpg")).convert("RGB")
        iw, ih = whole.size
        cw, ch = (ih * 94 / 72, ih) if iw * 72 > ih * 94 else (iw, iw * 72 / 94)
        box = ((iw - cw) / 2, (ih - ch) / 2, (iw + cw) / 2, (ih + ch) / 2)
        want = whole.resize((94, 72), Image.BOX, box=box)
        off = np.abs(soft(print_of(w, "full")) - soft(want))
        shutil.rmtree(w.path)
        return name, off.mean(), off.max(), limit
    jobs = [(f"{w} x {h}", scene(w, h), {}, 6) for w, h in ((640, 480), (641, 479), (647, 487), (480, 640), (752, 576), (1280, 960), (2048, 1536), (4000, 3000), (376, 288), (375, 288))]
    jobs += [(f"4:{n}", scene(640, 480), {"subsampling": k}, 6) for k, n in enumerate(("4:4", "2:2", "2:0"))]
    jobs += [("grey", scene(640, 480).convert("L"), {}, 6), ("restarts", scene(640, 480), {"restart_marker_blocks": 7}, 6),
             ("coarse", scene(640, 480), {"quality": 30}, 8), ("fine", scene(640, 480), {"quality": 99}, 6)]
    # Its blocks of 4:4:4 and 4:2:2 have two rows of colour each.
    jobs += [(f"ffmpeg {f}", scene(640, 480), {"pix_fmt": f}, 6) for f in ("yuvj444p", "yuvj422p", "yuvj420p")]
    # Those that go the long way: too small, or in passes.
    jobs += [("progressive", scene(640, 480), {"progressive": True}, 7), ("small", scene(200, 150), {}, 7), ("tiny", scene(40, 30), {}, 14)]
    for turn in range(1, 9):
        exif = Image.Exif()
        exif[0x112] = turn
        jobs.append((f"turn {turn}", scene(640, 480), {"exif": exif}, 6))
    with ThreadPoolExecutor(4) as pool:
        found = list(pool.map(one, jobs))
    for f in found:
        if os.environ.get("SIZES"):
            print("%-12s mean %.1f most %.1f" % f[:3])
    bad = [f for f in found if f[1] > f[3]]
    assert not bad, bad
    return f"{len(found)} kinds, at most {max(f[1] for f in found if f[3] == 6):.1f} of 255 off on average"


if __name__ == "__main__":
    cases = {f.__name__: f for f in (rescued, several, refused, dark, halves, visit, undone, lean, prints, album_browse, sizes)}
    names = [n for n in sys.argv[1:] if n in cases] or list(cases)

    def one(name):
        v = Visit(name)
        try:
            return name, v, cases[name](v), None
        except Exception as e:
            return name, v, None, "".join(traceback.format_exception(e)[-2:])
    bad = 0
    with ThreadPoolExecutor(4) as pool:
        for name, v, said, e in pool.map(one, names):
            print(f"drawer {name}: " + (f"FAIL, card {v.path}\n{e[-2500:]}" if e else f"PASS, {said}"))
            bad += e is not None
            if not e:
                shutil.rmtree(v.path)
    sys.exit(bad > 0)
