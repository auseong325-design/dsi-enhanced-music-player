TOY = "tape"
INSIDE = "roms/My music.nds"         # there under another name


def moves(t):
    t.stroke([(110 + 3 * k, 170) for k in range(20)], 20)
