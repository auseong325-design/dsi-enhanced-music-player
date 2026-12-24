#!/usr/bin/env python3
"""The sound of the picture at the start, as one ADPCM clip for the sound chip.

A warm chord for all the lines: it seeps in with the first of them, never breaks
off and slowly opens up, softly at first and fullest while the colours come. When
the artwork is complete two bells of the same chord ring, and all of it dies away.

The notes and both instruments were made for this program; nothing is taken from
a console or a recording.

usage: make_opening_sound.py            writes arm9/source/opening_sound.h
       make_opening_sound.py --check    that file still is this sound
       make_opening_sound.py --wav F    the clip as the console plays it
"""
import re
import sys
import wave
from pathlib import Path

import numpy as np

PLAYER = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PLAYER / "tools"))
from chimes import RATE, decode, encode     # noqa: E402

OUT = PLAYER / "arm9/source/opening_sound.h"
SECOND = 59.8261                                # frames
# Frames of opening.twl.c: the last line is drawn in 30, the artwork complete in 47.
GRACE, BELL, END = 42, 47, 106
COUNT = round(END / SECOND * RATE / 8) * 8
T = np.arange(COUNT) / RATE * SECOND            # in frames
PEAK = 25000
TOP = 10600                                     # Hz, the clip ends at 11900


def note(semitones):
    return 110 * 2 ** (semitones / 12)


def smooth(values, seconds):
    window = np.hanning(int(RATE * seconds) | 1)
    return np.convolve(np.pad(values, len(window) // 2, "edge"), window / window.sum(), "valid")


def ramp(*points):
    """Through (frame, value): straight lines in time, equal steps in pitch."""
    at, value = zip(*points)
    return np.exp(np.interp(T, at, np.log(value)))


def voice(hz, k, shape, start=0.):
    """One partial, silent from TOP up."""
    h = k * hz
    return shape * np.clip((TOP - h) / 1600, 0, 1) * np.sin(2 * np.pi * h * (T / SECOND + 1 / RATE) + start)


def strings(hz, mouth, start):
    """Three soft strings, five cents apart, with little above the mouth."""
    return sum(level * voice(hz * 2 ** (cents / 1200), k, 1 / k ** 1.15 / (1 + (k * hz * 2 ** (cents / 1200) / mouth) ** 4),
                             2.4 * k * k + 1.7 * j + start)
               for j, (cents, level) in enumerate(((0, 1.), (5, .6), (-5, .6))) for k in range(1, 15))


def chord():
    """A major from the bottom up."""
    mouth = ramp((0, 700), (12, 1100), (36, 2500), (BELL, 1500), (75, 700), (END, 500))
    out = sum(level * strings(note(n), mouth, .9 * i) for i, (n, level) in enumerate(((12, .8), (19, .7), (24, 1.), (28, .55))))
    # The strings beat against each other. That goes, the only swell is this one, in dB.
    out /= np.sqrt(smooth(out ** 2, .05))
    at, loud = zip((0, -9), (12, -5), (22, -3.5), (35, 0), (44, -4), (52, -10), (75, -20), (END, -40))
    return out * 10 ** (smooth(np.interp(T, at, loud), .1) / 20) * np.sin(np.clip(T / 4, 0, 1) * np.pi / 2) ** 2


def struck(at, attack, fall):
    """The loudness of a bell: a short rise, then it dies away. Both in seconds."""
    x = (T - at) / SECOND
    return np.where(x < 0, 0, np.sin(np.clip(x / attack, 0, 1) * np.pi / 2) ** 2 * np.exp(-np.maximum(x, 0) / fall))


def bell(at, hz, fall):
    """A pulse a quarter wide behind a mouth that closes, a second one a hair sharper, and the plain tone."""
    mouth = ramp((at, 6000), (at + 6, 3600), (at + 30, 2200))
    out = .5 * voice(hz, 1, struck(at, .003, fall), -2 * np.pi * hz / RATE)
    for f, level in ((hz, 1.), (hz * 1.0012, .3)):
        for k in range(1, int(TOP / f) + 1):
            h = k * f
            shape = 1 / (1 + (h / mouth) ** 4) + .9 * np.exp(-(np.log2(h / mouth) / .4) ** 2)
            out += voice(f, k, level * np.sin(np.pi * k / 4) / k * shape * struck(at, .002, fall))
    return out


def synth():
    bells = .62 * bell(GRACE, note(40), .26) + bell(BELL, note(48), .32)        # C#, A; the first rings on below the second
    x = sum(level * part / abs(part).max() for level, part in ((1., bells), (.6, chord())))
    x *= np.cos(np.clip((T - (END - 22)) / 22, 0, 1) * np.pi / 2) ** 2
    x[0] = 0
    return np.round(x * PEAK / abs(x).max()).astype(int)


def stored():
    return bytes(int(v, 16) for v in re.findall(r"0x([0-9a-f]{2})\b", OUT.read_text("ascii")))


def main():
    if "--wav" in sys.argv:
        with wave.open(sys.argv[sys.argv.index("--wav") + 1], "wb") as out:
            out.setparams((1, 2, round(RATE), 0, "NONE", ""))
            out.writeframes(np.array(decode(stored()), "<i2").tobytes())
        return
    want = synth()
    if "--check" not in sys.argv:
        data = encode([int(v) for v in want])
        rows = [", ".join("0x%02x" % b for b in data[i:i + 24]) for i in range(0, len(data), 24)]
        OUT.write_bytes(("// Made by tools/brand/make_opening_sound.py: %d ms of SPU ADPCM.\n"
                         "static const uint8_t opening_sound[%d] __attribute__((aligned(32))) = {\n    %s\n};\n"
                         % (len(want) / RATE * 1000, len(data), ",\n    ".join(rows))).encode("ascii"))
    # Not byte for byte: another machine's sine may differ in the last bit.
    heard = np.array(decode(stored()))
    assert len(heard) == len(want), (len(heard), len(want))
    noise = 10 * np.log10((want.astype(float) ** 2).sum() / ((heard - want).astype(float) ** 2).sum())
    assert noise > 22, noise
    assert abs(heard).max() < 30000 and abs(heard[-1]) < 64, (abs(heard).max(), heard[-1])
    print(f"opening sound PASS: {len(heard) / RATE:.2f} s, {len(stored())} bytes, {noise:.1f} dB above its own noise")


if __name__ == "__main__":
    main()
