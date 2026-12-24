TOY = "tape"
INSIDE = "player.nds"         # no _dsimusic/toys on the card, only the player in its root under any name


def moves(t):
    t.stroke([(110 + 3 * k, 170) for k in range(20)], 20)
