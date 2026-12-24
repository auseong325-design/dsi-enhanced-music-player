import math
from test_rom import A, DOWN, LEFT, RIGHT, START, X, Y

TOY = "cd"
WHOLE = False                   # the disc winds the song


def moves(t):
    t.key(START, 30).key(DOWN, 10).key(RIGHT, 10).key(A, 30)
    # The lid by the pen: its right side lifted to the left.
    t.stroke([(200 - 2 * i, 110 - 60 * math.sin(i / 85 * 3.1)) for i in range(85)], 4).shot("lifted").wait(40)
    t.key(A, 60).shot("lid").key(A, 90).shot("open").wait(90).shot("turns")
    # A hand on the disc winds.
    t.stroke([(178 + 42 * math.cos(i / 9), 107 - 34 * math.sin(i / 9)) for i in range(70)], 0).shot("wind").wait(60)
    # The hub, then out, a flick, tilted, turned, back.
    t.tap(178, 107, 30).shot("freed").key(X, 70).shot("out")
    t.stroke([(200, 150 - 9 * i) for i in range(8)], 6).shot("spin").wait(60).shot("spin2")
    t.stroke([(20 + 2 * i, 40) for i in range(30)], 20).shot("tilted").wait(120).shot("slow")
    t.key(A, 70).shot("label").key(X, 100).shot("back").key(A, 90).shot("shut")
    t.key(START, 30).shot("menu").key(DOWN, 8).key(DOWN, 8).key(DOWN, 8).key(A, 90).shot("over")
