#!/usr/bin/env python3
"""Extra picture and e-book formats in melonDS while music keeps playing.

Run it like test_rom.py, from a stage folder that holds ``run`` and
``dsi_music.nds``, with PYTHONPATH covering player/tests/melonds,
player/tests and scripts:

    python3 test_reading_formats.py ARTIFACTS_MUSIC spu [sd|slot|both] [books|pics|all]

The third and fourth arguments default to both cards and both sets.
Inputs come from make_books.py and make_pictures.py, generated in a
temporary folder for every run; nothing from .local is needed.

All files of one set go on one card as B00.ext, B01.ext, ... in the fixed
order below and open one after another with DOWN, A and B at fixed VBlanks.

- pics: 31 pictures. The top screen shows the four-colour test pattern
  upright; 1-bit, grey, banded SGI and two-frame APNG pictures have their
  own expected quadrant colours.
- books: 16 books. The first page is a horizontal (landscape) text page
  and R turns to different text.
- Separate stylus tests exercise photo gestures, both portrait directions
  and timed page turns with and without the menu open.
- Every copy on the emulated card stays byte-identical, the FLAC keeps
  playing L601/R1103 without a gap, and the music diagnostics show no
  underrun, late refill, I/O error or stack shortage.
- With both cards, the top screens of every captured page match pixel for
  pixel between the system SD and the virtual Slot-1 cartridge.

To include the optional seventeenth book, point DSIMUSIC_NATIVE_AZW3
to the generated sample.epub converted to AZW3 by Calibre.
"""
import os
import shutil
import sys
import tempfile
from pathlib import Path

import numpy as np

from test_reading import (TURNED, UPRIGHT, blue, corners, differ, frame, generate, ink,
                          landscape, portrait, screens, stock, unchanged)
from test_rom import A, B, DOWN, R, Y, Card, Sequence, log_after_viewer, make_song

SONG = "reading-formats.flac"
TONES = [601, 1103]
BOOKS = ["sample." + ext for ext in
         "azw3 docx epub fb2 fb2.zip fodt hml html hwpx kepub mobi odt pdb rtf tcr xhtml".split()]
PICS = (["sample." + ext for ext in
         "bmp dds dib ico jpg pbm pcx pgm png ppm psd qoi sgi tga tif wbmp webp xbm xpm".split()]
        + ["camera.dng", "camera.nef", "camera.raf", "camera.cr2", "tiff_lzw-2.tif",
           "tiff_adobe_deflate-2.tif", "sun-rle24.ras", "band-rle.sgi", "gray.bw", "dxt1.dds",
           "progressive.jpg", "sample.apng"])
BLACK_WHITE = ("black", "white", "black", "white")
GREY = ("other", "other", "black", "white")  # red and green turn mid grey
# Pictures whose quadrants are not the colour pattern.
EXPECT = {"sample.pbm": BLACK_WHITE, "sample.wbmp": BLACK_WHITE,
          "sample.xbm": ("white", "black", "white", "black"),
          "sample.pgm": GREY, "gray.bw": GREY,
          "band-rle.sgi": ("red", "red", "blue", "blue"),
          "sample.apng": ("yellow", "blue", "green", "red")}  # second frame, turned 180
FIRST = 310  # VBlank of the first A on B00
STEP = {"books": 224, "pics": 145}
SHOT = 84  # after A: the opened page
TURN, NEXT_PAGE = 115, 159  # books: R, then the next page
INK = 2000  # books: text pixels on the first page and between the two pages


def names(category):
    if category == "pics":
        return [(name, None) for name in PICS]
    listed = [(name, None) for name in BOOKS]
    native = os.environ.get("DSIMUSIC_NATIVE_AZW3")
    if native:
        listed.append(("native.azw3", Path(native).resolve()))
    return listed


def run(mode, category, folder):
    files = names(category)
    step = STEP[category]
    card = Card(mode, f"{category}-formats", song=SONG)
    targets = []
    for i, (name, path) in enumerate(files):
        src = path or folder / name
        dst = card.root / f"B{i:02d}.{name.split('.', 1)[1]}"
        shutil.copyfile(src, dst)
        targets.append((name, src, dst))
    seq = Sequence(FIRST + 80 + len(files) * step)
    # Leave the cover carousel for the file list with A.flac playing.
    for when, key in ((108, Y), (154, A), (232, B)):
        seq.press(when, key, 6)
    shots = []
    for pos in range(len(files)):
        base = FIRST + pos * step
        seq.press(base - 36, DOWN, 6)
        seq.press(base, A, 6)
        shots.append(base + SHOT)
        if category == "books":
            seq.press(base + TURN, R, 6)
            shots.append(base + NEXT_PAGE)
        seq.press(base + step - 52, B, 6)
    log_after_viewer(seq)
    card.run("formats", seq, {}, capture=shots)
    tops = {}
    for i, (name, src, dst) in enumerate(targets):
        assert src.read_bytes() == dst.read_bytes(), (mode, name, "original bytes")
        base = FIRST + i * step
        top = frame(card, base + SHOT, f"{i:02d}-{name}")[:192]
        tops[name] = [top]
        if category == "books":
            page = np.count_nonzero(ink(top))
            after = frame(card, base + NEXT_PAGE, f"{i:02d}-{name}-R")[:192]
            tops[name].append(after)
            changed = differ(top, after)
            assert landscape(top) and page > INK, (mode, name, "landscape", page)
            assert changed > INK and np.count_nonzero(ink(after)) > INK, (mode, name, "R page", changed)
            print(f"{mode} {name}: {page} ink pixels, R changed {changed}")
        else:
            seen = corners(top)
            assert seen == EXPECT.get(name, UPRIGHT), (mode, name, seen)
            print(f"{mode} {name}: {seen}")
    gap = card.signal(250, FIRST + step * len(files), TONES)
    rows = card.diagnostic()
    stack = min(r["stack_free_bytes"] for r in rows)
    for image in ("card.img", "slot.img", "slot.img.idx"):  # kept only after a failure
        (card.path / image).unlink(missing_ok=True)
    print(f"{mode} {category} PASS: {len(files)} files, originals unchanged, music L601/R1103 "
          f"longest gap {gap} samples, {len(rows)} music intervals, stack {stack} B free",
          flush=True)
    return tops


def stylus(mode, category, folder):
    """After opening B, navigate without using buttons except to close the book."""
    books = category == "books"
    files = {"B.epub": "sample.epub"} if books else {"B.jpg": "sample.jpg", "C.sgi": "band-rle.sgi"}
    card = Card(mode, "stylus-" + category, song=SONG)
    stock(card, folder, files)
    seq = Sequence(3190 if books else 1650)
    for f, key in [(108, Y), (154, A), (232, B), (290, DOWN), (336, A)]:
        seq.press(f, key, 6)
    if books:
        # Use the strip, choose Portrait R, tap next and back. Enable the
        # ten-second timer. Keep the menu open longer than the interval,
        # then close it and wait for the page to turn. Switch to Portrait L.
        touches = [(460, 207, 159), (535, 90, 30), (635, 118, 42), (700, 121, 158),
                   (778, 243, 83), (832, 211, 78), (907, 240, 118), (1600, 243, 165),
                   (2320, 241, 96), (2385, 37, 100), (2485, 120, 30), (2605, 111, 158)]
        seq.press(2900, B, 6)
        shots = [423, 493, 599, 679, 750, 884, 952, 1559, 1648, 2145, 2299, 2459, 2587, 2810]
    else:
        # Consecutive seven-frame touches form a single swipe or pan.
        touches = [(460, 207, 56), (467, 34, 56), (560, 34, 56), (567, 207, 56),
                   (655, 58, 67), (757, 138, 132), (764, 10, 9), (881, 198, 94),
                   (994, 212, 120), (1117, 85, 117), (1255, 27, 178)]
        shots = [422, 525, 610, 707, 825, 949, 1057, 1196]
    for f, x, y in touches:
        seq.touch(f, x, y, 7)
    log_after_viewer(seq)
    card.run("touch", seq, {}, capture=shots)
    screen = {n: frame(card, n, str(n)) for n in shots}
    if books:
        first, second = screen[599], screen[679]
        assert landscape(screen[423][:192]) and blue(screen[493][192:]) > 1000, mode
        assert all(portrait(half) for page in (first, second) for half in screens(page)), mode
        assert differ(first, second) > INK, (mode, "tap next")
        for n in (750, 884, 1648, 2145):
            assert not differ(first, screen[n]), (mode, "before timer", n)
        assert blue(screen[952][192:]) > 1000 and not differ(screen[952], screen[1559]), mode
        assert not differ(second, screen[2299]), (mode, "timer")
        # Turning the console the other way exchanges LCDs and rotates
        # the same text through 180 degrees. Skip the two different footers.
        left = screen[2459]
        assert not differ(second[::-1, ::-1][:, 24:], left[:, 24:]), (mode, "portrait L")
        assert differ(left, screen[2587]) > INK and not differ(left, screen[2810]), mode
        detail = "both portrait directions, next/back, menu holds timer, 10 s auto turn"
    else:
        assert corners(screen[422]) == UPRIGHT and corners(screen[525]) == EXPECT["band-rle.sgi"], mode
        assert not differ(screen[422][:192], screen[610][:192]), (mode, "swipe back")
        assert differ(screen[610][:192], screen[707][:192]) > 3000, (mode, "tap zoom")
        assert corners(screen[825]) == ("yellow",) * 4, (mode, "drag")
        assert corners(screen[949]) == TURNED, (mode, "rotate")
        both = screen[1057]
        assert corners(both, 96, 96)[:2] + corners(both, 288, 288)[2:] == TURNED, mode
        assert not differ(screen[949][:192], screen[1196][:192]), (mode, "single screen")
        detail = "swipe both ways, tap zoom, drag, rotate, span, single"
    gap = card.signal(220, 2870 if books else 1289, TONES)
    unchanged(card, folder, files)
    rows = card.diagnostic()
    stack = min(r["stack_free_bytes"] for r in rows)
    print(f"{mode} stylus {category} PASS: {detail}, longest gap {gap} samples, "
          f"{len(rows)} music intervals, stack {stack} B free", flush=True)


def same(category, sd, slot):
    for name, pages in sd.items():
        for n, (a, b) in enumerate(zip(pages, slot[name])):
            assert differ(a, b) == 0, (category, name, n, "SD and slot differ", differ(a, b))
    print(f"{category} sd/slot PASS: {sum(map(len, sd.values()))} top screens identical")


if __name__ == "__main__":
    device = sys.argv[3] if len(sys.argv) > 3 else "both"
    part = sys.argv[4] if len(sys.argv) > 4 else "all"
    devices = {"sd": ("sd",), "slot": ("slot",), "both": ("sd", "slot")}.get(device)
    if devices is None or part not in ("books", "pics", "all") or len(sys.argv) < 3:
        sys.exit(__doc__)
    if not Path(SONG).exists():
        # Longer than the 31-picture run (about 90 s with the diagnostics).
        make_song(SONG, 96000, 120, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "여행")
    categories = ("books", "pics") if part == "all" else (part,)
    with tempfile.TemporaryDirectory(prefix="dsimusic-formats.") as tmp:
        for category in categories:
            folder = Path(tmp) / category
            generate("make_books.py" if category == "books" else "make_pictures.py", folder)
            results = {mode: run(mode, category, folder) for mode in devices}
            if len(results) == 2:
                same(category, results["sd"], results["slot"])
            for mode in devices:
                stylus(mode, category, folder)
