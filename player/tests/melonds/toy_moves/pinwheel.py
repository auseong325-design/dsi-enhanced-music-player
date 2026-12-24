import math
from test_rom import A, DOWN, LEFT, RIGHT, START, X, Y

TOY = "pinwheel"
HUB = (126, 95)


def ring(r, a, b, n):
    return [(HUB[0] + r * math.cos(a + (b - a) * i / n), HUB[1] + r * math.sin(a + (b - a) * i / n)) for i in range(n + 1)]


def moves(t):
    t.wait(200).shot("calm").key(START, 30).key(DOWN, 8).key(RIGHT, 8).key(A, 30)      # the tips away: its own sheet
    # A finger works it slowly, then flicks it; then it is put in the way of the vanes.
    t.stroke(ring(40, 0, 2.4, 60), 0).shot("led").wait(20)
    t.stroke(ring(42, -.6, 1.6, 9), 6).shot("flick").wait(20).shot("flick2").wait(60).shot("flick3")
    t.stroke([(HUB[0] + 34, HUB[1])] * 30, 20).shot("braked").wait(40)
    t.key(X, 8).shot("fast").wait(12).shot("fast2").key(X, 30).shot("faster").key(X, 6).key(X, 20).shot("fastest").wait(150).shot("slower")
    # Waved about, by the stylus and by the cross.
    t.stroke([(30 + 60 * abs((i % 24) / 12 - 1), 170) for i in range(96)], 10).shot("waved").wait(60)
    t.stroke([(20, 150 + 30 * abs((i % 20) / 10 - 1)) for i in range(80)], 10).shot("nodded").wait(60)
    at = len(t.frames)
    t.wait(50)
    t.press(at, LEFT, 40)
    t.shot("cross")
    t.key(Y, 60).shot("dots").key(Y, 60).shot("lines").key(Y, 60).shot("check").key(Y, 30)
    t.tap(114, 103, 90).shot("home")
    # The microphone has heard a tone of 625 Hz all the time, which is no breath. Its keenness, then off and on.
    t.shot("listens")
    for name in ("keen", "dull", "off", "on"):
        t.key(START, 30).key(DOWN, 10).key(DOWN, 10).key(A, 40).shot(name)
    t.key(START, 40).shot("menu").key(DOWN, 10).key(DOWN, 10).key(DOWN, 10).key(A, 60).shot("straw")
    t.stroke([(20 + 2.4 * i, 170) for i in range(90)], 90).shot("behind").key(X, 20).shot("behind_fast").wait(60)
