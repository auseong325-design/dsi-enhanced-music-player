"""What the picture at the start has to look like on a filmed screen, and what it has to sound like, for both editions."""
import sys
from pathlib import Path

import numpy as np

BRAND = Path(__file__).resolve().parents[1] / "tools/brand"
sys.path.insert(0, str(BRAND))
from make_opening import BOX, BOX_AT, KEYS, WORD_Y     # noqa: E402
from wordmark import colours, wordmark     # noqa: E402

FILL, DONE, REST, FADES = 29, 48, 26, 20        # opening.twl.c: colour begins, artwork complete, rest, both fades
VERSION_Y = 160
SECOND = 59.8261                                # frames
GRACE, BELL, SOUND = 42, 47, 106                # make_opening_sound.py: the two bells, the end
BELLS = 1108.7, 1760.                           # Hz


def artwork(edition):
    """The box and the wordmark on black, without the version."""
    out = np.zeros((192, 256, 3), int)
    rows = (BRAND / "box.txt").read_text("utf8").split()
    word = wordmark(edition)
    lacquer = dict(zip(KEYS, BOX[edition].split()))
    for x0, y0, art, table in ((*BOX_AT, rows, lacquer), ((256 - word.shape[1]) // 2, WORD_Y, word, colours(edition))):
        for y, row in enumerate(art):
            for x, c in enumerate(row):
                if c != ".":
                    out[y0 + y, x0 + x] = tuple(bytes.fromhex(table[c]))
    return out


def pixels(a, b=0):
    return abs(a - b).max(axis=-1) > 8      # the emulated screen has six bits a colour


def check(mode, raw, player, want):
    """One whole picture: raw is (frames, 384, 256, 3), player its last frame.
    Returns the frames in which it begins, is complete and the player is there."""
    top, low = raw[:, :192], raw[:, 192:]
    start = next(i for i in range(len(raw)) if not raw[i].any())
    ready = next(i for i in range(start, len(raw)) if pixels(low[i], player[192:]).mean() < .2)
    shown = [i for i in range(start, ready) if top[i].any() and not low[i].any()]
    first, last = shown[0], shown[-1]
    assert first - start <= 3 and shown == list(range(first, last + 1)), (mode, start, shown)
    # White lines on black at first, more of them with every frame and none taken back.
    ink = [pixels(top[i]) for i in shown]
    for a, b in zip(ink[:FILL - 2], ink[1:]):
        assert not (a & ~b).any(), (mode, "a line went away")
    for i in shown[:FILL - 2]:
        assert (top[i].max(axis=-1) - top[i].min(axis=-1)).max() <= 24, (mode, i, "colour before the lines are done")
    # Then the artwork, exactly, with nothing but the version under it.
    whole = [i for i in shown if not pixels(top[i], want)[:VERSION_Y].any()]
    assert whole and whole[0] - first <= DONE, (mode, first, whole)
    version = pixels(top[whole[-1]])[VERSION_Y:]
    assert 20 < version.sum() < 400 and not version[16:].any(), (mode, int(version.sum()))
    readable = [i for i in whole if not pixels(top[i], top[whole[-1]]).any()]
    assert len(readable) >= 18, (mode, readable)
    assert ready - first <= DONE + REST + FADES, (mode, first, ready)
    return first, whole[0], ready


def check_sound(mode, pcm, at, first, whole):
    """The clip that goes with it: pcm is (samples, 2), at the sample in which each frame of the capture ends.
    The clip begins with the first picture, that is where the frame before it ends."""
    pcm = pcm.astype(float)
    rate = (at[-1] - at[0]) / (len(at) - 1) * SECOND
    part = lambda a, b: pcm[at[a]:at[b]]
    level = lambda a, b: float(np.sqrt((part(a, b) ** 2).mean()))
    assert abs(pcm[:, 0] - pcm[:, 1]).max() <= 2, (mode, "not in the middle")
    assert abs(part(0, first - 3)).max() < 16, (mode, "a sound before the picture")
    assert min(level(first + f, first + f + 4) for f in range(1, 34, 3)) > 300, (mode, "no sound while the lines grow")
    # Each bell is struck where the generator says, and the second with the complete artwork.
    n = round(rate * .03)
    edge = {}
    for hz in BELLS:
        turn = np.exp(-2j * np.pi * hz * np.arange(len(pcm)) / rate)
        tone = abs(np.convolve(pcm[:, 0] * turn, np.hanning(n) / n * 2, "same"))[at[first + 35]:at[first + 59]]
        rise = tone[n:] - tone[:-n]
        edge[hz] = 36 + (int(rise.argmax()) + n / 2) / rate * SECOND
    assert abs(edge[BELLS[0]] - GRACE) < 1.5 and abs(edge[BELLS[1]] - BELL) < 1.5, (mode, edge)
    assert abs(first + edge[BELLS[1]] - whole) < 2, (mode, first, whole, edge)
    ring = part(first + BELL + 2, first + BELL + 17)[:, 0]
    tones = abs(np.fft.rfft(ring * np.hanning(len(ring)), 1 << 17))
    peak = tones.argmax() * rate / (1 << 17)
    assert abs(peak / BELLS[1] - 1) < .004, (mode, peak)
    assert abs(pcm).max() < 12000, (mode, abs(pcm).max())
    assert abs(part(first + SOUND + 4, -1)).max() < 16, (mode, "it does not end")
    return edge[BELLS[1]]
