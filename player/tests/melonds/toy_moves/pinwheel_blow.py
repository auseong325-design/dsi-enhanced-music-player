"""Somebody blows at the microphone, so hard that the numbers are full: the wheel turns every time, and the ear stays open.
Loud sound can look like the ring's mark for "not here yet" (voice_ipc.h), which once stopped the reader for good."""
import struct

import numpy as np

TOY = "pinwheel"
RATE = 47605


def mic():
    """Two seconds of quiet, four of blowing."""
    rng = np.random.default_rng(3)
    n = 6 * RATE
    f = np.fft.rfftfreq(n, 1 / RATE)
    air = np.fft.irfft(np.fft.rfft(rng.normal(size=n)) * (f / (f + 120)) / (1 + (f / 260) ** 2) ** .5)      # a small microphone: no real bass
    gust = np.fft.irfft(np.fft.rfft(rng.normal(size=n)) * np.exp(-(f / 5) ** 2))
    air *= 15000 / air.std() * (1 + .35 * gust / gust.std()).clip(.2)
    on = np.arange(n) >= 2 * RATE
    x = np.where(on, air, 0) + rng.normal(0, 25, n)
    x = x.round().clip(-32768, 32767).astype(np.int16)
    # Surely the mark, at the end of eight words.
    for i in range(2 * RATE // 16 * 16 + 14, n - 16, 16 * 257):
        x[i:i + 2] = 32767, -32768
    return x


def moves(t):
    for i in range(12):
        t.wait(100).shot(f"blow{i}")


def check(card):
    data = (card.data / "drawer/toys.dat").read_bytes().split(b"\n", 1)[1]
    own = data[8 + 10 * 72 + 8:]                            # test_toys.kept(): the eleventh toy
    best, turns = struct.unpack("<fI", own[:8])
    print(f"blown at for two thirds of 20 s: {turns} turns, at most {best:.1f} a second")
    assert best > 5 and turns > 60, (best, turns)
