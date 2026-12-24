TOY = "tape"
INSIDE = "roms/dsi_music.nds"         # where the guides put it


def moves(t):
    t.stroke([(110 + 3 * k, 170) for k in range(20)], 20)
