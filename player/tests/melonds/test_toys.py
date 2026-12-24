#!/usr/bin/env python3
"""The bottom drawer on the emulated DSi while music plays: every toy is taken
out, touched, shaken and put back, and the sound must not notice."""
import importlib
import shutil
import struct
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from types import SimpleNamespace

import numpy as np
from PIL import Image

from test_drawer import Tour, home, summary
from test_rom import A, B, DOWN, RIGHT, ROM, X, Y, Card, make_stress

L, R = 0x200, 0x100
SECONDS = 84
TOYS = ("tape", "phone", "globe", "keys", "floppy", "cd", "capsule", "camera", "rings", "spring", "pinwheel", "musicbox")
FILES = Path(__file__).resolve().parents[2] / "assets/toys"      # copied to the card; missing: only the files inside the ROM
DOOR = (128, 178)                                                       # the drawer's button "Toys"


def kept(last=0, data=None, second=False):
    """toys.dat as the page writes it: the toy used last, and what a toy remembers. second: the other telephone lies in its place."""
    body = b"TOYS" + bytes([1, last, int(second), 0])
    for i in range(len(TOYS)):
        own = (data or {}).get(TOYS[i], b"")
        body += struct.pack("<3h2B64s", 0, 0, 0, 0, len(own), own)
    return b"#DSM1 %08X %08X\n" % (len(body), zlib.crc32(body)) + body


def bench(mode, toy, moves, *, data=None, song="drawer.flac", label=None, whole=True, inside=False, second=False, files=None, english=False, mic=None, check=None):
    """Opens the drawer with one toy in the hand, then makes the moves."""
    card = Card(mode, label or f"toy-{toy}", song=song)
    if inside:                  # only the player itself on the card, in this place: the toys are read from within the .nds
        rom = card.root / inside
        rom.parent.mkdir(exist_ok=True)
        for i, junk in enumerate((b"", bytes(40000), ROM.read_bytes()[:200000])):   # what else lies there
            (rom.parent / f"another {i}.nds").write_bytes(junk)
        shutil.copyfile(ROM, rom)
    elif FILES.is_dir():
        shutil.copytree(FILES, card.data / "toys")
    (card.data / "drawer").mkdir(exist_ok=True)
    (card.data / "drawer/toys.dat").write_bytes(kept(TOYS.index(toy) + 1 if toy else 0, data, second))
    if english:
        cfg = b"english=1\n"
        (card.root / "_dsimusic.cfg").write_bytes(b"#DSM1 %08X %08X\n" % (len(cfg), zlib.crc32(cfg)) + cfg)
    for name, what in (files or {}).items():     # what a toy keeps in a file of its own
        (card.data / "drawer" / name).write_bytes(b"#DSM1 %08X %08X\n" % (len(what), zlib.crc32(what)) + what)
    if mic is not None:         # what the microphone hears, over and over: 47605 Hz
        mic().astype("<i2").tofile(card.path / "mic.raw")
    t = Tour(330)
    if "/" in (inside or ""):   # the folder stands before the song
        t.press(70, DOWN)
    t.press(100, Y)
    t.press(140, A)
    home(t).tap(*DOOR, 90)
    if toy:
        t.key(L, 90).shot("first")
    moves(t)
    t.shot("last")
    if toy:
        t.key(B, 60).shot("box")
    t.key(B, 190).key(B, 60).shot("player").key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("toys", t, t.shots)
    times = card.data / "toy-times.txt"
    if times.is_file():
        print(times.read_text(encoding="utf8").strip())
    if check:
        check(card)
    # A toy that stops or moves the song is measured with its own numbers only.
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, at - 340, 300)) if whole else -1
    print(f"{mode} {label or toy or "box"} PASS: {summary(card, t)}, longest low level {gap} samples")
    return card


def box(t):
    t.shot("box-first").stroke([(60 + 3 * i, 130) for i in range(45)], 30).shot("box-pushed").key(X, 60).shot("box-knocked").key(Y, 30).shot("box-tidy")
    t.key(RIGHT, 20).key(DOWN, 20).shot("box-marked")


CASES = {"box": SimpleNamespace(TOY=None, moves=box, WHOLE=True, DATA=None)}
for file in sorted((Path(__file__).parent / "toy_moves").glob("[a-z]*.py")):
    # A case is a file: TOY, moves(t), WHOLE = False when it stops or moves the song, DATA = what the toy remembers (its save), SECOND = the other telephone, FILES = its own files, ENGLISH,
    # mic() = the sound at the microphone, check(card) after it all.
    CASES[file.stem] = importlib.import_module("toy_moves." + file.stem)

if __name__ == "__main__":
    make_stress("drawer.flac", SECONDS)
    names = [n for n in sys.argv[3:] if n in CASES] or list(CASES)
    cards = [n for n in sys.argv[3:] if n in ("sd", "slot")] or ["sd"]
    with ThreadPoolExecutor(6) as pool:
        for done in [pool.submit(bench, c, CASES[n].TOY, CASES[n].moves, label=n, whole=getattr(CASES[n], "WHOLE", True), data=getattr(CASES[n], "DATA", None),
                                 inside=getattr(CASES[n], "INSIDE", False), second=getattr(CASES[n], "SECOND", False), files=getattr(CASES[n], "FILES", None), english=getattr(CASES[n], "ENGLISH", False),
                                 mic=getattr(CASES[n], "mic", None), check=getattr(CASES[n], "check", None))
                     for n in names for c in cards]:
            done.result()
