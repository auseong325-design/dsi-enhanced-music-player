from test_rom import A, B, RIGHT

TOY = "phone"
SECOND = True
WHOLE = False       # longer than the song


def moves(t):
    """Fifty times out of the drawer and back, a key or two on the way: the memory is as large as before every time."""
    for i in range(50):
        t.key(A, 12).key(B, 44).key(RIGHT, 6).key(RIGHT, 6).key(A, 44)
    t.wait(30).shot("again")
