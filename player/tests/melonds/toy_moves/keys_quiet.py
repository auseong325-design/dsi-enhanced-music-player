from test_rom import A, B, DOWN, X, Y
from .keys import CAP

TOY = "keys"


def moves(t):
    """Fast typing on all four keys, by stylus and by button, with the song left alone: the sound must not notice."""
    for _ in range(6):
        for x, y in CAP:
            t.stroke([(x, y)] * 3, 3)
        for k in (Y, X, B, A):
            t.key(k, 3)
    t.shot("typed")
    for _ in range(4):
        t.stroke([(x, 100) for x in range(62, 184, 6)], 6)
    t.stroke([(20 + 3 * i, 170 - i) for i in range(40)], 90).shot("turned")
    # B belongs to the keys: held for more than half a second it puts them down. The tape is in the hand at the end.
    at = len(t.frames)
    t.wait(50)
    t.press(at, B, 36)
    t.wait(30).key(DOWN, 10).key(A, 60)
