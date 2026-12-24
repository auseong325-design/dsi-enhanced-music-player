#!/usr/bin/env python3
"""The picture while the player starts on the emulated DSi: every frame of it,
the whole artwork at the end, its sound in time with it, no longer than
promised, both gone with a press, and that press does nothing in the player."""
import os
import zlib

import numpy as np
from PIL import Image

from opening_film import FADES, artwork, check, check_sound, pixels
from test_drawer import Tour
from test_rom import A, Card, make_song

FRAMES = 330
os.environ["OPENING"] = "1"                     # the console starts at the first frame


def film(mode, name, press=None, config=None):
    card = Card(mode, f"opening-{name}")
    if config:
        (card.root / "_dsimusic.cfg").write_bytes(b"#DSM1 %08X %08X\n" % (len(config), zlib.crc32(config)) + config)
    t = Tour(FRAMES)
    if press:
        t.press(press, A)
    card.run("opening", t, {}, capture=range(FRAMES))
    raw = np.stack([np.fromfile(card.path / f"shot-{i}.raw", np.uint8).reshape(384, 256, 4)[..., 2::-1] for i in range(FRAMES)])
    return card, raw.astype(int)


def main():
    make_song("A.mp3", 44100, 30, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "One")
    make_song("B.flac", 44100, 30, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "Two")
    want = artwork("dsi")
    for mode in ("sd", "slot"):
        card, raw = film(mode, "whole")
        first, whole, ready = check(mode, raw, raw[-1], want)
        for i in (*range(first + 1, whole + 1, 4), whole + 12, ready):
            Image.fromarray(raw[i].astype(np.uint8)).save(card.out / f"{i - first:03d}.png")
        bell = check_sound(mode, card.pcm, card.frames, first, whole)
        line = f"{mode} opening PASS: artwork after {whole - first} frames, bell at {bell:.1f}, player after {ready - first}"
        # A press ends it. The player is the same as without one, and silent.
        for at in (first + 12, first + 45):
            card, cut = film(mode, f"cut-{at - first}", at)
            early = next(i for i in range(at, FRAMES) if pixels(cut[i, 192:], raw[-1, 192:]).mean() < .2)
            assert early - at <= FADES + 12, (mode, at, early)
            assert not pixels(cut[-1], raw[-1]).any(), (mode, at, "the press reached the player")
            assert abs(card.pcm[card.frames[first]:card.frames[at]].astype(int)).max() > 1000, (mode, at)
            card.silence(at + FADES // 2 + 4, FRAMES - 1)
            line += f", {early - first} with a press at {at - first}"
        # The setting: the same picture without a sound.
        card, quiet = film(mode, "quiet", config=b"volume=0\nstart_sound=0\n")
        begun, done, there = check(mode, quiet, quiet[-1], want)
        assert (done - begun, there - begun) == (whole - first, ready - first), (mode, begun, done, there)
        card.silence(0, FRAMES - 1)
        print(line + ", silent when switched off")
    # Without a card the reason is on the screen at once.
    card, raw = film("bare", "bare")
    text = pixels(raw[-1, :192])
    settled = next(i for i in range(FRAMES) if not pixels(raw[i], raw[-1]).any() and not pixels(raw[FRAMES // 2], raw[-1]).any())
    Image.fromarray(raw[-1].astype(np.uint8)).save(card.out / "bare.png")
    assert 300 < text.sum() < 6000 and not (text & pixels(want)).sum() > text.sum() * .6, int(text.sum())
    print(f"no card PASS: the message stands after {settled} frames, {int(text.sum())} pixels of text")


if __name__ == "__main__":
    main()
