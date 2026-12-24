from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y
from .phone import Thumb, choose

TOY = "phone"
WHOLE = False                   # its keys stop and change the song


def moves(t):
    """The song on both screens, its keys, and the same telephone with buttons only."""
    k = Thumb(t)
    k("note", after=50)
    t.shot("music")
    k("left", after=50)
    t.shot("paused")
    k("left", after=40)
    k("right", after=90)
    t.shot("next")
    k("ring<", after=60)
    k("end", after=50)
    # Buttons only: the thumb finds a figure, the cross leads through the menu.
    t.key(LEFT, 14).key(X, 30).shot("thumb").key(DOWN, 10).key(DOWN, 10).key(DOWN, 10).key(X, 30).shot("pad")
    t.key(UP, 10).key(UP, 10).key(UP, 10).key(UP, 10).key(UP, 10).key(X, 40).shot("pad2")
    t.key(Y, 80).shot("far").key(X, 60).shot("ringing").key(A, 60).shot("ringing-shut").key(A, 60).key(A, 60).key(X, 90).shot("rings-shut").key(A, 80).shot("talk")
    t.wait(200).key(A, 70).shot("shut").key(Y, 30).shot("lit")
    choose(t, 4, 60).shot("antenna")
    choose(t, 6, 60).shot("heart")
    # In the hand: shaken, from behind, the lid by its end.
    t.stroke([(20 + 90 * abs((i % 40) / 20 - 1), 170) for i in range(60)], 30).shot("shaken")
    t.stroke([(20 + i * 2, 178) for i in range(110)], 40).shot("behind")
