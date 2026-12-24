from test_rom import A, Y

TOY = "phone"
TIMES = 60


def fold(t, n):
    for i in range(n):
        t.key(A, 13)
        if i in (0, n - 1):
            t.shot(f"shut-{i + 1}")
        t.key(A, 17)


def moves(t):
    """Folded and unfolded 60 times with the button: it lies at the end as it lay at the start."""
    t.key(Y, 110).shot("start")
    fold(t, TIMES)
    t.wait(80).shot("end")
