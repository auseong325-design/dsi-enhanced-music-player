"""Two telephones have one place in the drawer: from the folding one to the other and back, by the menu and by the button for the next toy."""
from test_rom import A, B, RIGHT
from .phone import choose

TOY = "phone"
NEXT = (233, 10)


def moves(t):
    choose(t, 7, 90).shot("lies")
    choose(t, 6, 90).shot("folds")
    t.tap(*NEXT, 90).shot("next").tap(*NEXT, 90).shot("globe")
    # Whichever lay in the hand last lies in the drawer.
    def take():
        return t.key(RIGHT, 8).key(RIGHT, 8).key(A, 90)
    t.key(B, 60)
    take().shot("other")
    choose(t, 6, 90).key(B, 80).shot("drawer")
    take().shot("again")
