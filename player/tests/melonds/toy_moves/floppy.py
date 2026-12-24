import math
from test_rom import A, DOWN, LEFT, RIGHT, START, X, Y

TOY = "floppy"


def moves(t):
    # The tips away, for its own lines on the upper screen.
    t.key(START, 30).key(DOWN, 10).key(RIGHT, 10).key(A, 30)
    # The shutter: pushed open, let go, flicked a few times; then with the button, the sheet turned under it.
    t.stroke([(130 - min(i, 14), 50) for i in range(30)], 0).shot("open").wait(30).shot("shut")
    for _ in range(3):
        t.stroke([(130 - 3 * i, 50) for i in range(6)], 12)
    at = len(t.frames)
    t.wait(60)
    t.press(at, Y, 50)
    t.press(at + 20, LEFT, 25)
    t.stroke([(20 + 60 * (i // 3 & 1), 180) for i in range(24)], 40).shot("shaken")
    # The back: the slider there and back, and the hub.
    t.key(A, 90).shot("back").tap(200, 160, 30).shot("safe").tap(200, 160, 30)
    t.stroke([(131 + 15 * math.cos(i / 5), 116 + 15 * math.sin(i / 5)) for i in range(50)], 2).shot("hub").wait(20)
    t.key(A, 90)
    # The drive reads it and gives it back.
    t.key(X, 20).shot("comes").wait(30).shot("goes-in").wait(80).shot("reads").wait(200).shot("reads2").key(X, 14).shot("ejects").wait(110).shot("back-out")
    # A tap on the label: a new note, written, stuck on; the next tap opens it.
    t.tap(130, 150, 40).shot("which").key(A, 60)
    for x, y in ((50, 130), (160, 130), (30, 100), (80, 100), (130, 100)):
        t.tap(x, y, 6)
    t.shot("memo").tap(230, 10, 110).shot("noted").tap(110, 180, 70).shot("opened").tap(230, 10, 110).key(START, 30).shot("menu").key(A, 30)
