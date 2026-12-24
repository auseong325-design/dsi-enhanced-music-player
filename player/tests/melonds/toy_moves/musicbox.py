# The music box: crank, comb, lid, close look, shaking, the key at the back and the spring.
import math
from test_rom import A, DOWN, RIGHT, START, X, Y

TOY = "musicbox"
SHAFT = (160, 138)                      # of the crank, on the screen


def ring(turns, start=1.57, way=1):
    n = int(abs(turns) * 44)
    return [(SHAFT[0] + 21 * math.cos(start + way * i / 7), SHAFT[1] + 18 * math.sin(start + way * i / 7)) for i in range(n)]


def moves(t):
    t.shot("rest").stroke(ring(4), 10).shot("cranked").wait(60)
    t.stroke([(84 + i * 1.6, 122) for i in range(46)], 6).shot("glissando").wait(50).tap(100, 122, 8).shot("tooth").wait(30)
    t.key(A, 30).key(A, 30).key(A, 30).shot("tapped")
    t.key(Y, 60).shot("shut").key(A, 30).stroke([(128, 110 - i * 2) for i in range(30)], 50).shot("lifted")
    t.tap(120, 112, 60).shot("close").tap(120, 112, 50)
    t.stroke([(60 + 40 * math.sin(i / 3), 180) for i in range(60)], 50).shot("shaken")
    t.key(START, 40).shot("menu").key(DOWN, 8).key(DOWN, 8).key(RIGHT, 8).key(A, 90).shot("winding").wait(330).shot("wound").wait(120).shot("runs").wait(200)
