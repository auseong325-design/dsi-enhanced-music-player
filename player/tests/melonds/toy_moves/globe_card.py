from test_rom import A, RIGHT, X, Y
from toy_moves.globe import menu

TOY = "globe"


def moves(t):
    # A sticker of the box instead of the snowman: with the buttons, with the stylus, and kept.
    menu(t, 3, 30)
    t.key(A, 60).key(X, 40)
    menu(t, 4, 60).shot("pick1").key(RIGHT, 30).shot("pick2").tap(220, 110, 30).tap(30, 110, 30).key(RIGHT, 30).key(RIGHT, 30).shot("pick3").key(A, 40).shot("card")
    t.stroke([(20 + 2.2 * i, 170) for i in range(100)], 60).shot("card_back").key(Y, 60).key(Y, 90)
    menu(t, 4, 60).tap(128, 110, 60).shot("kept")
