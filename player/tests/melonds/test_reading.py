#!/usr/bin/env python3
"""Photo and e-book reading in melonDS while music keeps playing.

Run it like test_rom.py, from a stage folder that holds ``run`` and
``dsi_music.nds``, with PYTHONPATH covering player/tests/melonds,
player/tests and scripts:

    python3 test_reading.py ARTIFACTS_MUSIC [TEST_MODE] [sd|slot|both] [photos|books|power|all]

The third and fourth arguments default to both cards and both scenarios.
Pictures and books come from make_pictures.py and make_books.py, generated
in a temporary folder for every run; nothing from .local is needed.

Landscape screens use Card.run's usual screenshot checks. The vertical
(portrait) book layout has two-colour pages without the bottom control
strip those checks expect, so those frames are captured as raw VBlanks and
checked here for layout, page changes, resume and the menu overlays.
"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from test_rom import (A, B, DOWN, LEFT, OUTPUT, R, RIGHT, START, X, Y, Card, Sequence,
                      make_song, receipt)

TESTS = Path(__file__).resolve().parents[1]
SONG = "reading.flac"
TONES = [601, 1103]
PHOTOS = {"B.jpg": "sample.jpg", "C.gif": "sample.gif", "D.jpg": "exif.jpg",
          "E.webp": "sample.webp", "F.jpg": "large.jpg"}
BOOKS = {"B.epub": "sample.epub", "C.cbz": "sample.cbz", "D.mobi": "sample.mobi"}
COLORS = {"red": (255, 0, 0), "green": (0, 255, 0), "blue": (0, 0, 255),
          "yellow": (255, 255, 0), "white": (255, 255, 255), "black": (0, 0, 0)}
# The synthetic pattern: red, green / blue, yellow quadrants. Orientation 6
# EXIF and the 3200x2400 JPEG must show it upright too.
UPRIGHT = ("red", "green", "blue", "yellow")
TURNED = ("blue", "red", "yellow", "green")  # after one Y (90 degrees clockwise)
SAME = 64  # pixels allowed to differ between frames that should match


def generate(script, folder):
    # Each generator re-reads its files and exits non-zero on a bad fixture.
    with (OUTPUT / f"{Path(script).stem}.log").open("wb") as log:
        subprocess.run([sys.executable, str(TESTS / script), str(folder)],
                       check=True, stdout=log, stderr=subprocess.STDOUT)


def stock(card, folder, files):
    for dst, src in files.items():
        shutil.copyfile(folder / src, card.root / dst)


def unchanged(card, folder, files):
    for dst, src in files.items():
        assert (card.root / dst).read_bytes() == (folder / src).read_bytes(), dst
    config = card.config()
    assert config["path"] == f"{card.label}:/A.flac", config["path"]


def frame(card, n, name=None):
    raw = (card.path / f"shot-{n}.raw").read_bytes()
    img = Image.frombytes("RGB", (256, 384), raw, "raw", "BGRX")
    if name:
        img.save(card.out / f"{name}.png")
    return np.asarray(img).astype(np.int16)


def color(px):
    name, ref = min(COLORS.items(), key=lambda c: np.abs(px - c[1]).sum())
    return name if np.abs(px - ref).sum() < 150 else "other"


def corners(img, top=30, bottom=162):
    """Quadrant colours of the picture on the top screen, away from the centre mark."""
    return tuple(color(img[y, x]) for y in (top, bottom) for x in (40, 216))


def differ(a, b):
    return int(np.count_nonzero((a != b).any(axis=-1)))


def screens(img):
    return img[:192], img[192:]


def ink(screen):
    values, counts = np.unique(screen.reshape(-1, 3), axis=0, return_counts=True)
    return (screen != values[counts.argmax()]).any(axis=-1)[8:184, 4:252]


def portrait(screen):
    # Vertical text fills every row and leaves gaps between columns;
    # horizontal text does the opposite.
    m = ink(screen)
    return m.any(axis=1).mean() > .95 and m.any(axis=0).mean() < .9


def landscape(screen):
    m = ink(screen)
    return m.any(axis=0).mean() > .95 and m.any(axis=1).mean() < .9


def columns(screen):
    m = ink(screen).any(axis=0).astype(int)
    return int(np.count_nonzero(np.diff(m) == 1) + m[0])


def blue(img):
    # Chapter headings and the selected menu row are the only blue ink.
    return int(np.count_nonzero((img[..., 2] > 150) & (img[..., 0] < 120)))


def photos(mode, folder):
    card = Card(mode, "photo", song=SONG)
    stock(card, folder, PHOTOS)
    s = Sequence(1950)
    # Open B.jpg, X zoom, Y turn, START both screens and back, R through
    # GIF (A pauses), EXIF JPEG, WebP and the large JPEG, then B to the list.
    for f, k in [(108, Y), (154, A), (232, B), (290, DOWN), (336, A), (447, X), (517, Y),
                 (591, START), (662, START), (702, R), (848, A), (940, R), (1061, R),
                 (1204, R), (1780, B)]:
        s.press(f, k, 8)
    shots = {310: "selected", 390: "reader-open", 503: "reader-zoom", 570: "reader-turn",
             790: "reader-anim", 902: "reader-pause", 1025: "reader-exif",
             1166: "reader-webp", 1670: "reader-big", 1890: "list"}
    playing, paused = range(750, 846, 3), range(866, 936, 6)
    card.run("open", s, shots, capture=[640, 1750, *playing, *paused])
    shot = {name: np.asarray(Image.open(card.out / f"{name}.png")).astype(np.int16)
            for name in shots.values()}
    for name in ("reader-open", "reader-zoom", "reader-exif", "reader-webp", "reader-big"):
        assert corners(shot[name]) == UPRIGHT, (mode, name, corners(shot[name]))
    assert corners(shot["reader-turn"]) == TURNED, (mode, "turn", corners(shot["reader-turn"]))
    assert differ(shot["reader-open"][:192], shot["reader-zoom"][:192]) > 3000, (mode, "zoom")
    # START spreads the turned picture over both screens.
    both = frame(card, 640, "reader-both")
    spread = corners(both, 96, 96)[:2] + corners(both, 288, 288)[2:]
    assert spread == TURNED, (mode, "both screens", spread)
    # The GIF alternates upright and 180-degree frames until A pauses it.
    flips = [corners(frame(card, n))[0] for n in playing]
    assert {"red", "yellow"} <= set(flips), (mode, "GIF frames", flips)
    assert sum(a != b for a, b in zip(flips, flips[1:])) >= 2, (mode, "GIF timing", flips)
    still = [frame(card, n)[:192] for n in paused]
    assert all(differ(still[0], f) <= SAME for f in still), (mode, "GIF pause")
    assert corners(shot["reader-anim"]) in (UPRIGHT, UPRIGHT[::-1]), (mode, "GIF")
    # The 3200x2400 JPEG stays upright and steady once decoded.
    late = frame(card, 1750, "reader-big-late")
    assert corners(late) == UPRIGHT and differ(late[:192], shot["reader-big"][:192]) <= SAME, mode
    unchanged(card, folder, PHOTOS)
    gaps = [card.signal(190, 1180, TONES), card.signal(1200, 1850, TONES)]
    print(f"{mode} photos PASS: JPEG zoom/turn/both screens, GIF {len(set(flips))} frames and "
          f"pause, EXIF 6, WebP, 3200x2400 JPEG, music L601/R1103 longest gap {max(gaps)} samples")


def books(mode, folder):
    card = Card(mode, "books", song=SONG)
    stock(card, folder, BOOKS)
    s = Sequence(2550)
    # EPUB: open, START menu, A vertical layout, R page, bookmark, X larger
    # text, B to the list and reopen (resume), table of contents, chapter 2.
    # CBZ: three pages with R, START menu, then back to the list.
    for f, k in [(108, Y), (154, A), (233, B), (291, DOWN), (336, A), (550, START), (610, A),
                 (700, R), (804, START), (857, RIGHT), (887, RIGHT), (917, RIGHT), (947, RIGHT),
                 (997, A), (1060, B), (1104, X), (1190, B), (1290, A), (1500, START),
                 (1553, RIGHT), (1584, RIGHT), (1614, RIGHT), (1644, A), (1714, RIGHT), (1744, A),
                 (1880, B), (1954, DOWN), (1998, A), (2140, R), (2228, R), (2346, START),
                 (2410, B), (2460, B)]:
        s.press(f, k, 8)
    shots = {310: "selected", 514: "reader-open", 591: "reader-menu", 1240: "list",
             2091: "reader-p1", 2199: "reader-p2", 2301: "reader-p3", 2380: "reader-comic",
             2522: "list-end"}
    vertical = {681: "portrait", 760: "next", 1040: "marks", 1157: "zoom",
                1450: "resume", 1698: "index", 1854: "chapter2"}
    card.run("open", s, shots, capture=list(vertical))
    page = {name: frame(card, n, f"reader-{name}") for n, name in vertical.items()}
    opened = np.asarray(Image.open(card.out / "reader-open.png")).astype(np.int16)
    assert landscape(opened[:192]), (mode, "horizontal layout")
    for name in ("portrait", "next", "zoom", "resume", "chapter2"):
        for half in screens(page[name]):
            assert portrait(half) and np.count_nonzero(ink(half)) > 2000, (mode, name)
    for name in ("marks", "index"):
        assert portrait(page[name][:192]), (mode, name)
    # Page turn: new text on both screens. Only chapter starts carry a heading.
    for half in range(2):
        assert differ(screens(page["portrait"])[half], screens(page["next"])[half]) > 2000
    assert blue(page["portrait"]) > 100 and blue(page["next"]) < 20, (mode, "headings")
    # Menus cover only the bottom screen and highlight one row.
    for menu, under in (("marks", "next"), ("index", "resume")):
        top, bottom = screens(page[menu])
        assert differ(top, page[under][:192]) <= SAME, (mode, menu, "top")
        assert differ(bottom, page[under][192:]) > 2000 and blue(bottom) > 1000, (mode, menu)
    # X: larger glyphs leave fewer vertical lines per screen.
    for half in range(2):
        before, after = screens(page["next"])[half], screens(page["zoom"])[half]
        assert columns(after) < columns(before), (mode, "zoom", columns(before), columns(after))
    # Back to the list and A again resumes the same page and text size.
    assert differ(page["zoom"], page["resume"]) <= SAME, (mode, "resume")
    assert differ(page["resume"], page["chapter2"]) > 2000 and blue(page["chapter2"]) > 100, \
        (mode, "chapter 2")
    comic = [np.asarray(Image.open(card.out / f"reader-p{i}.png"))[96, 128] for i in (1, 2, 3)]
    assert [color(px.astype(np.int16)) for px in comic] == ["red", "green", "blue"], (mode, comic)
    assert receipt(card.data / "reading.dat"), (mode, "reading position")
    unchanged(card, folder, BOOKS)
    gap = card.signal(191, 2470, TONES)
    print(f"{mode} books PASS: EPUB horizontal to vertical, page turn, bookmark menu, "
          f"{columns(page['next'][:192])}->{columns(page['zoom'][:192])} lines, resume, "
          f"contents to chapter 2, CBZ 3 pages, music L601/R1103 longest gap {gap} samples")


def power_cycle(mode, folder):
    """Both screen pixels and the saved position must survive a full boot."""
    card = Card(mode, "reading-power", song=SONG)
    stock(card, folder, BOOKS)
    seq = Sequence(1160)
    # The first boot opens the cover carousel. Enter the list, turn the
    # device both ways, advance, enlarge the text and set one bookmark.
    for when, key in [(108, Y), (161, DOWN), (205, A), (307, START), (348, A),
                      (442, START), (490, A), (589, R), (654, X), (725, START),
                      (771, LEFT), (803, LEFT), (845, LEFT), (877, LEFT),
                      (922, A), (985, B), (1085, B)]:
        seq.press(when, key, 7)
    card.run("save", seq, {}, capture=[405, 531, 1030])
    right = frame(card, 405, "right")
    left = frame(card, 531, "left")
    saved = frame(card, 1030, "saved")
    for image in (right, left, saved):
        assert all(portrait(half) for half in screens(image)), mode
    assert differ(left, right) > 2000 and differ(left, saved) > 2000, mode
    history = card.data / "reading.dat"
    record = receipt(history)
    # DSM1 history version, first record last/first mark, mark count,
    # direction, paper and font size. Verify a non-zero text offset.
    assert len(record) == 4420 and int.from_bytes(record[:4], "little") == 1
    assert record[16:24] == record[24:32] and any(record[20:24])
    assert record[88:92] == bytes([1, 2, 0, 1])
    valid = history.read_bytes()

    for kind in ("restart", "backup"):
        if kind == "backup":
            # Simulate an interrupted save on the disposable virtual card.
            (card.data / "reading.dat.bak").write_bytes(valid)
            history.write_bytes(valid[:-1])
            (card.data / "reading.dat.tmp").write_bytes(valid[:40])
        reboot = Sequence(565)
        # Files resumes in the list view on the same volume.
        for when, key in [(161, DOWN), (205, A), (402, R), (507, B)]:
            reboot.press(when, key, 7)
        card.run(kind, reboot, {}, capture=[355, 457])
        loaded = frame(card, 355, kind)
        assert differ(saved, loaded) == 0, (mode, kind, "reading position")
        assert differ(loaded, frame(card, 457)) > 2000, (mode, kind, "page turn")
        assert receipt(history)[88:92] == bytes([1, 2, 0, 1])
    for dst, src in BOOKS.items():
        assert (card.root / dst).read_bytes() == (folder / src).read_bytes(), dst
    print(f"{mode} reading power PASS: left portrait, text size, page and bookmark survive "
          "reboot and interrupted save, exact screen match, originals unchanged", flush=True)


if __name__ == "__main__":
    device = sys.argv[3] if len(sys.argv) > 3 else "both"
    part = sys.argv[4] if len(sys.argv) > 4 else "all"
    devices = {"sd": ("sd",), "slot": ("slot",), "both": ("sd", "slot")}.get(device)
    if devices is None or part not in ("photos", "books", "power", "all"):
        sys.exit(__doc__)
    if not Path(SONG).exists():
        make_song(SONG, 96000, 75, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "음악")
    with tempfile.TemporaryDirectory(prefix="dsimusic-reading.") as tmp:
        pictures, library = Path(tmp) / "pictures", Path(tmp) / "books"
        if part in ("photos", "all"):
            generate("make_pictures.py", pictures)
        if part != "photos":
            generate("make_books.py", library)
        for mode in devices:
            if part in ("photos", "all"):
                photos(mode, pictures)
            if part in ("books", "all"):
                books(mode, library)
            if part in ("power", "all"):
                power_cycle(mode, library)
