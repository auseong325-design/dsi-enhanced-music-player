# The music box: its cylinder unrolled, pins, tunes and files.
from test_rom import A, DOWN, RIGHT, START, UP, X, Y

TOY = "musicbox"


def moves(t):
    t.key(X, 50).shot("board").key(Y, 90).shot("playing").tap(100, 100, 30).shot("pin").key(Y, 20)
    t.stroke([(200 - i * 3, 90) for i in range(40)], 20).shot("scrolled")
    t.key(RIGHT, 6).key(UP, 6).key(A, 20).shot("cursor").tap(180, 180, 40).shot("saved")
    t.tap(78, 180, 40).shot("tunes").key(A, 60).shot("next").tap(230, 180, 60).shot("rolled")
