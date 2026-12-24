#!/usr/bin/env python3
"""The speed of the card on the emulated DSi, from the settings, while a song
plays: the page, its numbers, the music next to it, and nothing written."""
import sys
from concurrent.futures import ThreadPoolExecutor

from test_drawer import Tour
from test_rom import A, B, DOWN, RIGHT, START, X, Card, make_stress

SECONDS = 44


def speed(mode):
    card = Card(mode, "card", song="card.flac")
    # theme.txt comes with the first start, the .nds from the emulator. "usb-": a page of few colours, for the check of the pictures.
    t = Tour(330)
    t.press(140, A)
    t.key(START, 40)
    for _ in range(3):
        t.key(X, 20)
    for _ in range(4):
        t.key(DOWN, 12)
    t.shot("usb-setting").key(RIGHT, 70).shot("usb-reading").wait(560).shot("usb-result")
    t.key(A, 60).shot("usb-again").key(B, 60).shot("usb-stopped").key(B, 40).shot("usb-back")
    before = sorted((str(p.relative_to(card.root)), p.stat().st_size) for p in card.root.rglob("*") if p.is_file())
    card.run("card", t, t.shots)
    after = sorted((str(p.relative_to(card.root)), p.stat().st_size) for p in card.root.rglob("*") if p.is_file())
    new = [p for p in after if p not in before and not p[0].endswith((".cfg", ".dat", ".bin", ".nds", "theme.txt"))]
    assert not new, new
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, len(t.frames) - 340, 300))
    print(f"{mode} card PASS: {len(t.frames)} frames, longest low level {gap} samples")


if __name__ == "__main__":
    make_stress("card.flac", SECONDS)
    with ThreadPoolExecutor(2) as pool:
        list(pool.map(speed, sys.argv[3:] or ("sd", "slot")))
