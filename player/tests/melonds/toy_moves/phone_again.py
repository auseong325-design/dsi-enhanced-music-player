from test_rom import A, B, RIGHT, X, Y

TOY = "phone"


def moves(t):
    """Phone and keys taken out and put back, over and over: every time the memory is as large as before."""
    def take(n):                                # the box starts from its first toy again
        for _ in range(n):
            t.key(RIGHT, 8)
        t.key(A, 80)
    for i in range(6):
        t.key(X, 8).key(Y, 50).key(B, 40)
        take(4)
        t.key(Y, 10).key(A, 10)
        if i == 5:
            t.shot("keys")
        at = len(t.frames)
        t.wait(50)
        t.press(at, B, 36)
        t.wait(30)
        take(2)
    t.shot("again")
