import math
from test_rom import Y
from toy_moves.phone_fold_pen import REST, TIMES, fold, times, turn

TOY = "phone"
OVER, UP = 40, -16                      # dots the hand goes to the right and down; .0105 radians each


def moves(t):
    """The same with the stylus after a hand has turned the telephone and held it still."""
    way = [(180 + OVER * i / 20, 170 + UP * i / 20) for i in range(21)]
    t.key(Y, 110).stroke(way + [way[-1]] * 14, 120).shot("start")
    a = math.degrees(.0105)
    fold(t, TIMES, times(times(turn("y", OVER * a), turn("x", UP * a)), REST))
    t.wait(80).shot("end")
