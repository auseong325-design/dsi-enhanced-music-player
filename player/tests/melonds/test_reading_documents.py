#!/usr/bin/env python3
"""PDF, Hangul, slide, sheet, table and Markdown files in melonDS while music keeps playing.

Run it like test_rom.py, from a stage folder that holds ``run`` and
``dsi_music.nds``, with PYTHONPATH covering player/tests/melonds,
player/tests and scripts:

    python3 test_reading_documents.py ARTIFACTS_MUSIC spu [sd|slot|both] [FILE...]

The files come from make_docs.py, generated in a temporary folder for every
run. Further files may be named to look at them and to time their pages.

Every file is opened from the list with A, R or Right turns the page and B
goes back. The report gives the VBlanks from the key to the finished page.
The music must keep playing without a gap and the diagnostics must show no
underrun, late refill, I/O error or stack shortage. With both cards all
captured pages match between the system SD and the virtual Slot-1 cartridge.
"""
import shutil
import sys
import tempfile
from pathlib import Path

import numpy as np

from test_reading import differ, frame, generate, ink
from test_rom import A, B, DOWN, OUTPUT, RIGHT, Y, Card, Sequence, log_after_viewer, make_song

SONG = "reading-documents.flac"
TONES = [601, 1103]
# Name and whether there is a second page of text
FILES = [("packed.pdf", True), ("hybrid.pdf", True), ("trip.md", True), ("wide.csv", True), ("ja-shift_jis.txt", False),
         ("hwp-text.hwp", False), ("hwp-tables.hwp", False), ("slides.pptx", True), ("sheets.xlsx", True),
         ("hwp-password.hwp", None)]
FIRST, STEP = 310, 330
OPEN, TURN, NEXT = 140, 150, 240


def settled(card, start, end):
    """VBlanks from a frame until the picture no longer changes"""
    last = (card.path / f"shot-{end}.raw").read_bytes()
    n = end
    while n > start and (card.path / f"shot-{n - 1}.raw").read_bytes() == last:
        n -= 1
    return n - start


def run(mode, folder, files):
    card = Card(mode, "documents", song=SONG)
    seq = Sequence(FIRST + 80 + len(files) * STEP)
    for when, key in ((108, Y), (154, A), (232, B)):
        seq.press(when, key, 6)
    shots = []
    for i, (path, _) in enumerate(files):
        shutil.copyfile(path, card.root / f"B{i:02d}.{path.name.split('.', 1)[1]}")
        base = FIRST + i * STEP
        seq.press(base - 36, DOWN, 6)
        seq.press(base, A, 6)
        seq.press(base + TURN, RIGHT, 6)
        seq.press(base + STEP - 60, B, 6)
        shots += range(base, base + NEXT + 1)
    log_after_viewer(seq)
    card.run("documents", seq, {}, capture=shots)
    pages = {}
    for i, (path, more) in enumerate(files):
        base = FIRST + i * STEP
        first = frame(card, base + OPEN, f"{i:02d}-{path.stem}")
        second = frame(card, base + NEXT, f"{i:02d}-{path.stem}-2")
        pages[path.name] = first, second
        opened, turned = settled(card, base, base + OPEN), settled(card, base + TURN, base + NEXT)
        marks, changed = np.count_nonzero(ink(first[:192])), differ(first[:192], second[:192])
        print(f"{mode} {path.name}: opened after {opened}, page after {turned} VBlanks, {marks} ink pixels, {changed} changed")
        assert (card.root / f"B{i:02d}.{path.name.split('.', 1)[1]}").read_bytes() == path.read_bytes(), path.name
        if more is None:
            assert not changed, (mode, path.name, "refused file has pages")
        else:
            assert marks > 250 and (changed > 150) >= bool(more), (mode, path.name, marks, changed)
    gap = card.signal(250, FIRST + STEP * len(files), TONES)
    rows = card.diagnostic()
    stack = min(r["stack_free_bytes"] for r in rows)
    for item in list(card.path.glob("shot-*.raw")) + [card.path / n for n in ("card.img", "slot.img", "slot.img.idx")]:
        item.unlink(missing_ok=True)
    print(f"{mode} documents PASS: {len(files)} files, originals unchanged, music L601/R1103 longest gap {gap} samples, "
          f"{len(rows)} music intervals, stack {stack} B free", flush=True)
    return pages


if __name__ == "__main__":
    device = sys.argv[3] if len(sys.argv) > 3 else "both"
    devices = {"sd": ("sd",), "slot": ("slot",), "both": ("sd", "slot")}.get(device)
    if devices is None or len(sys.argv) < 3:
        sys.exit(__doc__)
    if not Path(SONG).exists():
        make_song(SONG, 96000, 120, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "여행")
    with tempfile.TemporaryDirectory(prefix="dsimusic-documents.") as tmp:
        generate("make_docs.py", Path(tmp))
        files = [(Path(tmp) / name, more) for name, more in FILES]
        if len(sys.argv) > 4:
            files = [(Path(name), False) for name in sys.argv[4:]]
        results = [run(mode, Path(tmp), files) for mode in devices]
    if len(results) == 2:
        for path, more in files:
            # A refused file leaves the list on the lower screen, with the time of the song.
            rows = 192 if more is None else 384
            for a, b in zip(results[0][path.name], results[1][path.name]):
                assert differ(a[:rows], b[:rows]) == 0, (path.name, "SD and slot differ", differ(a[:rows], b[:rows]))
        print(f"documents sd/slot PASS: {2 * len(results[0])} pages identical")
