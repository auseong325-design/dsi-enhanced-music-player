from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y
from .phone import Thumb

TOY = "phone"


def moves(t):
    """Everything that is written: a memo in Hangul, Latin letters and figures, then a melody."""
    k = Thumb(t)
    k("right", after=50)
    k.low = True
    k(*"812", *"5", "0", *"3")                      # 사 ㅣ..: strokes and consonants
    t.shot("write")
    k("#")
    k("#", hold=66, after=20)
    k(*"223")
    t.shot("abc")
    k("#", hold=66, after=20)
    k(*"70")
    t.shot("figures")
    k("clear")
    k("call", after=60)
    t.shot("sending").wait(90).shot("sent").wait(60)
    k.low = False
    k("ok", after=30)
    k("6", after=60)
    k.low = True
    k(*"1358", *"5", "9", *"3#", *"1*", "0", *"7")
    t.shot("make")
    k("ok", after=20)
    t.shot("mine")
    k.low = False
    k("left", after=100)
    t.shot("plays")
    t.wait(200)
    k("end", after=60)
