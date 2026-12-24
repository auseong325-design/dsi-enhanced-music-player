TOY = "tape"
L = 0x200


def moves(t):
    """From one toy to the next, again and again, with a touch on each: memory and music stay as they are."""
    for i in range(36):
        t.key(L, 26).stroke([(110 + 3 * k, 110) for k in range(12)], 4)
