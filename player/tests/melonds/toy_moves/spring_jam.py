from test_rom import A, DOWN, RIGHT, START

TOY = "spring"


def moves(t):
    """What used to jam it: the top pushed down through the others, or carried over and drawn back through its front. Then a bow that is laid down and stays."""
    t.wait(90).key(START, 30).key(DOWN, 8).key(RIGHT, 8).key(A, 30)
    t.stroke([(100, 90 + i * 3) for i in range(22)] + [(100, 156)] * 20, 4).shot("pushed").wait(50).shot("pushed2")
    t.stroke([(100 + i * 2.4, 90 - 30 * (1 - (i / 12 - 1) ** 2) + max(0, i - 14) * 6) for i in range(26)] + [(162 - i * 4, 150) for i in range(30)], 4).shot("front").wait(80).shot("front2")
    t.stroke([(50 + i * 1.7, 88 - 44 * (1 - (i / 25 - 1) ** 2) + max(0, i - 38) * 5) for i in range(52)] + [(138, 158)] * 60, 4).shot("bow").wait(120).shot("bow2")
