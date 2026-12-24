from test_rom import A, DOWN, START

TOY = "tape"


def moves(t):
    for i in range(4):
        t.key(START, 30).key(DOWN, 10).key(A, 50).shot(f"floor-{i}")
