import math
from test_rom import A, DOWN, LEFT, RIGHT, START, X, Y

TOY = "camera"
WHEEL, KEY, FINDER = (60, 49), (185, 119), (122, 76)


def wind(t, strokes=4):          # the thumb behind it pushes to the left
    for _ in range(strokes):
        t.stroke([(WHEEL[0] + 12 - i * 1.7, WHEEL[1]) for i in range(22)], 4)
    return t


def moves(t):
    wind(t, 2).shot("half")
    wind(t, 3).shot("wound").wait(30)
    t.tap(*KEY, 50).shot("charging").wait(150).shot("ready")
    t.tap(*FINDER, 20).shot("to-eye").wait(150).shot("eye")
    t.stroke([(226, 62)] * 10, 0).shot("click").wait(150).shot("taken")
    t.stroke([(200 + i * 2, 146) for i in range(26)], 6).shot("eye-wind").key(X, 60).key(X, 60).key(X, 60).shot("eye-wound")
    t.stroke([(100, 60 + i * 4) for i in range(20)], 90).shot("print")
    t.key(START, 30).key(DOWN, 8).key(DOWN, 8).key(RIGHT, 8).key(A, 120).shot("back")
    t.stroke([(120 + 44 * math.sin(i / 3), 150 + 12 * math.cos(i / 2)) for i in range(80)], 8).shot("shaken").wait(90)
