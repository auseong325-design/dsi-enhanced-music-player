from test_rom import A, DOWN, LEFT, RIGHT, START, UP, X, Y

TOY = "rings"
# As it was put away: two rings on the left peg, one on each of the others, four on the floor (x, y, z, peg).
DATA = {TOY: bytes(v & 255 for r in ((0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 1), (0, 0, 0, 2), (-70, 4, 0, -1), (-20, 4, 20, -1), (30, 4, -20, -1), (80, 4, 10, -1)) for v in r) + bytes([1, 0, 0, 0])}
WATER, LEFT_B, RIGHT_B = (126, 80), (92, 158), (160, 158)


def moves(t):
    t.wait(120).shot("calm").key(START, 30).key(DOWN, 8).key(RIGHT, 8).key(A, 30)      # the tips away: its own sheet
    # The stylus: a tap, a long press in the middle, one at the rim.
    t.tap(*LEFT_B, 12).shot("tapped").wait(60)
    t.stroke([LEFT_B] * 24, 2).shot("pressed").wait(14).shot("up").wait(30).shot("sinking")
    t.stroke([(RIGHT_B[0] + 11, RIGHT_B[1])] * 24, 2).shot("rim").wait(60)
    # The keys, both together and in turn.
    for i in range(9):
        at = len(t.frames)
        t.wait(26)
        t.press(at, Y if i % 3 else A, 9)
        t.press(at + 8, A if i % 3 else Y, 7)
        if i in (2, 5):
            t.shot(f"both{i}")
    t.wait(150).shot("settled")
    # Held by its rim and leaned over; turned by the glass; the label puts it back.
    t.stroke([(178, 60 + i * 2.2) for i in range(40)], 30).shot("leaned").wait(40)
    t.stroke([(178, 148 - i * 2.2) for i in range(40)], 10)
    t.stroke([(WATER[0] + i * 1.7, WATER[1]) for i in range(60)], 30).shot("side")
    t.stroke([(WATER[0] - 60 + i * 2.2, WATER[1]) for i in range(80)], 40).shot("behind")
    t.stroke([(WATER[0] - 60 + i * 2.3, WATER[1]) for i in range(80)], 40).shot("round")
    t.key(START, 40).shot("menu").key(DOWN, 10).key(DOWN, 10).key(DOWN, 10).key(DOWN, 10).key(A, 24).shot("shaken").wait(60)
    at = len(t.frames)
    t.wait(70)
    t.press(at, LEFT, 60)
    t.shot("cross").wait(60)
    at = len(t.frames)
    t.wait(40)
    t.press(at, UP, 30)
    t.shot("tilted").key(X, 30).shot("x").wait(200).shot("rest")
    t.stroke([(20 + 60 * abs((i % 20) / 10 - 1), 185) for i in range(80)], 6).shot("waved").wait(100)
