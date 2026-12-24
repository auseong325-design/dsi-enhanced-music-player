import math
from test_rom import A, DOWN, RIGHT, START, X

TOY = "tape"
WHOLE = False                   # winds and stops the song


def moves(t):
    t.stroke([(158 + 17 * math.cos(i / 6), 101 + 15 * math.sin(i / 6)) for i in range(150)], 4).shot("wind").wait(80).shot("wound")
    t.stroke([(120 + 40 * math.sin(i / 3), 170) for i in range(90)], 40).shot("shaken").key(A, 90).shot("flipped").key(X, 60).shot("stopped").key(X, 90).shot("plays")
    t.key(START, 40).shot("menu").key(DOWN, 10).key(RIGHT, 10).key(A, 40).shot("sheet")
