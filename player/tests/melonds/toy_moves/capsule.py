import math
from test_rom import A, DOWN, RIGHT, START, X, Y

TOY = "capsule"
WHOLE = True


def crank(t, turns=1.08, cx=140, cy=155, r=13, n=66):
    return t.stroke([(cx + r * math.cos(i / n * turns * 6.283), cy + r * math.sin(i / n * turns * 6.283)) for i in range(n + 1)], 4)


def twist(t, n=3):
    for _ in range(n):
        t.stroke([(100 + 2 * i, 86) for i in range(30)], 6)
    return t


def one(t, name):
    t.wait(50).shot(name + "-tray").tap(92, 168, 60).shot(name + "-front").tap(39, 175, 60).shot(name + "-hand")
    twist(t).shot(name + "-pop").wait(60).shot(name + "-open").tap(128, 108, 20).shot(name + "-touch").wait(30).tap(128, 108, 60).shot(name + "-again")


def menu(t, after):            # its first line: the next thing to do
    return t.key(START, 30).key(DOWN, 8).key(DOWN, 8).key(A, after)


def moves(t):
    t.stroke([(120 + 40 * math.sin(i / 3), 70 + 14 * math.cos(i / 2)) for i in range(80)], 6).shot("shaken").wait(80).shot("stands").key(X, 60).shot("slapped")
    crank(t, .5).shot("half").wait(10)
    crank(t, 1.1).shot("fallen")
    one(t, "a")
    t.key(A, 70).shot("a-beside")
    for k in "bcd":
        menu(t, 200).key(A, 70).key(A, 60)
        menu(t, 80).shot(k + "-open").key(X, 40).shot(k + "-touch").key(X, 50).shot(k + "-again").key(A, 60).shot(k + "-beside")
    t.key(Y, 60).shot("looked").key(A, 60)
