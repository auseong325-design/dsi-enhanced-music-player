"""A month that is dear already: the only note at 20,000 won, the rest at 30,000, and a game that stays without the service."""
import struct
from test_rom import A, X
from .phone import choose

TOY = "phone"
SECOND = True
JANUARY = 2000 * 12             # the clock of the console in the emulator


def saved(won, owned=0, told=0, bought=0):
    return struct.pack("<4sHHiiiiii", b"PCKT", 1, owned << 1 | told << 2 | bought << 3, JANUARY, won * 2, 0, 0, 0, 0)


FILES = {"pocket.dat": saved(19990)}


def moves(t):
    t.key(A, 225).shot("home").key(X, 100).shot("note").key(A, 30)
    # Two thousand for the game, then on the line until the month is over for the service.
    t.key(A, 225).key(A, 30).key(A, 280).shot("got").key(X, 100)
    choose(t, 5, 40).shot("off").key(A, 40).shot("mine").key(X, 40)
    choose(t, 5, 40)
