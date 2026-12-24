from test_rom import Y
from toy_moves.phone_fold import TIMES, fold

TOY = "phone"


def moves(t):
    """The same after a hand has turned the telephone: it stays as the hand left it."""
    t.key(Y, 110).stroke([(200 - 2 * i, 178 - i) for i in range(40)], 160).shot("start")
    fold(t, TIMES)
    t.wait(80).shot("end")
