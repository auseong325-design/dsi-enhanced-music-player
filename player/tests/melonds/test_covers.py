#!/usr/bin/env python3
"""Covers on the emulated DSi while a song plays: whatever is pressed while a
picture is being read shows on the screen at once, short touches included,
the picture arrives all the same, the songs of an album keep one copy of it
between them, and the sound must not notice."""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image

from test_drawer import Tour, summary
from test_rom import A, B, START, X, Y, Card, make_song

SECONDS = 90
HURRY = 21                  # frames from one button to the next
RECORD = 1024 + 96 * 96 * 2


def picture(name, n, **how):
    """Something like a photograph: soft shapes, edges and grain, so that the file is as large as a real cover."""
    rng = np.random.default_rng(n)
    y, x = np.mgrid[0:n, 0:n] / n
    a = np.stack([.5 + .5*np.sin(9*x + 4*y), .5 + .4*np.sin(7*y - 3*x + 1), .4 + .4*np.cos(12*x*y + 2)], -1)
    for _ in range(40):
        cx, cy, r = rng.random(3)
        a[(x-cx)**2 + (y-cy)**2 < (r*.12)**2] = rng.random(3)
    grain = Image.fromarray(rng.integers(0, 255, (n//2, n//2, 3), dtype=np.uint8)).resize((n, n), Image.BICUBIC)
    Image.fromarray((a*255 + (np.asarray(grain, float) - 128)*.22).clip(0, 255).astype(np.uint8)).save(name, **how)


def make():
    make_song("bare.mp3", 44100, SECONDS, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "Cover")
    picture("large.jpg", 1400, quality=88, subsampling=2)
    picture("huge.jpg", 3000, quality=88, subsampling=2)
    picture("flat.png", 600)
    for art in ("large.jpg", "huge.jpg", "flat.png"):
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-nostdin", "-i", "bare.mp3", "-i", art, "-map", "0:a",
                        "-map", "1:v", "-c", "copy", "-id3v2_version", "3", "-disposition:v", "attached_pic",
                        Path(art).stem + ".mp3"], check=True)


def album(mode, name, song, count):
    card = Card(mode, name, song=song)
    (card.root / "A.flac").rename(card.root / "01.mp3")
    for i in range(2, count + 1):
        # The same picture behind another title: songs of an album differ in what stands in front of it.
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-nostdin", "-i", song, "-map", "0", "-c", "copy", "-id3v2_version", "3",
                        "-metadata", f"title={'Another song ' * i}", str(card.root / f"{i:02d}.mp3")], check=True)
    return card


def kept(card):
    """How many pictures the player has kept."""
    file = card.data / "covers.bin"
    return (file.stat().st_size - 2048) / RECORD if file.is_file() else 0


def end(t):
    t.key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)


def seen(card, before, after):
    """How much of the lower screen has changed."""
    a, b = (np.asarray(Image.open(card.out / f"{n}.png").convert("RGB").crop((0, 192, 256, 384))).astype(int) for n in (before, after))
    return int((abs(a - b).sum(axis=-1) > 24).sum())


def hurry(mode, song):
    """Every button in a hurry while pictures are read, again and again."""
    card = album(mode, "covers-" + Path(song).stem, song, 6)
    t = Tour(240)
    checks = []

    def press(k, name):
        n = len(checks)
        t.shot(f"{n:02d}-before").key(k, HURRY - 9).shot(f"{n:02d}-{name}")
        checks.append((f"{n:02d}-before", f"{n:02d}-{name}"))

    press(A, "plays")
    for _ in range(3):
        for k, name in ((B, "list"), (START, "settings"), (START, "back"), (X, "menu"), (X, "shut"), (Y, "rows"), (Y, "covers")):
            press(k, name)
        # A short push at the covers, then the next song.
        n = len(checks)
        t.shot(f"{n:02d}-before").stroke([(160 - 9*i, 100) for i in range(8)], 14).shot(f"{n:02d}-pushed")
        checks.append((f"{n:02d}-before", f"{n:02d}-pushed"))
        press(A, "plays")
    rest = len(t.frames)
    t.wait(400).shot("rest")
    end(t)
    card.run("covers", t, t.shots)
    changes = [seen(card, *c) for c in checks]
    lost = [c[1] for c, n in zip(checks, changes) if n < 1500]
    assert not lost, (mode, song, "no answer to", lost, changes)
    assert kept(card) == 1, (mode, song, kept(card))
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(rest + 60, len(t.frames) - 340, 300))
    print(f"{mode} covers {song} PASS: {len(checks)} buttons and pushes answered within {HURRY} frames, least change {min(changes)} pixels, "
          f"one copy for 6 songs, {summary(card, t)}, longest low level {gap} samples")


def patience(mode):
    """A picture of 3000 by 3000 is finished in spite of a menu now and then."""
    card = album(mode, "covers-huge", "huge.mp3", 2)
    t = Tour(240)
    t.key(A, 60).shot("empty")
    for _ in range(4):
        t.key(X, 40).key(X, 260)
    t.shot("filled")
    end(t)
    card.run("covers", t, t.shots)
    empty, filled = (np.asarray(Image.open(card.out / f"{n}.png").convert("RGB").crop((0, 0, 256, 192))) for n in ("empty", "filled"))
    changed = int((empty != filled).any(axis=-1).sum())
    assert changed > 4000 and kept(card) == 1, (mode, changed, kept(card))
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(330, len(t.frames) - 340, 300))
    print(f"{mode} covers huge PASS: 3000 by 3000, {changed} pixels filled, {summary(card, t)}, longest low level {gap} samples")


if __name__ == "__main__":
    make()
    cards = [n for n in sys.argv[3:] if n in ("sd", "slot")] or ["sd", "slot"]
    with ThreadPoolExecutor(6) as pool:
        jobs = [pool.submit(hurry, c, s) for c in cards for s in ("large.mp3", "flat.mp3")] + [pool.submit(patience, c) for c in cards]
        for job in jobs:
            job.result()
