import math
from test_rom import A, DOWN, LEFT, RIGHT, START, X, Y

TOY = "globe"
WHOLE = False                   # the song is paused for the melody


def menu(t, own, after=40):
    """A line of its own in the START menu: 4, 5 or 6."""
    t.key(START, 30)
    for _ in range(own // 2):
        t.key(DOWN, 8)
    if own & 1:
        t.key(RIGHT, 8)
    return t.key(A, after)


def moves(t):
    menu(t, 3, 30)              # the tips away: its own sheet
    t.wait(60).shot("song")
    # Sixty taps on the glass: it nods and stands as before.
    t.shot("tap_first")
    for i in range(60):
        t.tap(110 + i % 5 * 8, 84 + i % 3 * 8, 3)
    t.wait(100).shot("tap_last")
    t.stroke([(128 + 60 * math.sin(i / 3), 110) for i in range(70)], 6).shot("shaken").wait(110).shot("falling")
    # The movement: A turns the key; upside down the stylus does.
    t.key(Y, 90).shot("under").stroke([(128 + 34 * math.cos(i / 7), 110 + 34 * math.sin(i / 7)) for i in range(130)], 10).shot("wound").key(Y, 90)
    menu(t, 5, 40).shot("quiet")
    menu(t, 6, 20).shot("menu_tap").tap(128, 168, 60).shot("foot")
    t.wait(60)
