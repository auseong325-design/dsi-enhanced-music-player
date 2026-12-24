"""The month is used up: the service rests, what was fetched still flies."""
import struct
from test_rom import A, X

TOY = "phone"
SECOND = True
JANUARY = 2000 * 12             # the clock of the console in the emulator


def saved(won, owned=0, told=0, bought=0):
    return struct.pack("<4sHHiiiiii", b"PCKT", 1, owned << 1 | told << 2 | bought << 3, JANUARY, won * 2, 0, 0, 0, 0)


FILES = {"pocket.dat": saved(29990, owned=1, told=1, bought=1)}


def moves(t):
    t.key(A, 260).shot("home").wait(120).shot("rest").key(A, 40).shot("mine").key(A, 100).shot("ready")
    for _ in range(4):
        t.key(A, 32)
    t.shot("flies").wait(100).key(X, 60).key(A, 60).shot("rest-again").key(X, 40)
