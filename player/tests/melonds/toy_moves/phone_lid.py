from test_rom import X, Y
from .phone import Thumb, choose

TOY = "phone"


def shut(t, n):
    """The console is shut for n pictures, then open again."""
    at = len(t.frames)
    t.wait(n)
    t.lid(at, n)
    return t


def moves(t):
    """The console folds too: shutting it ends a call, opening it takes the one that rings. The song goes on."""
    k = Thumb(t)
    k(*"116")
    k("call", after=200).shot("talk")
    shut(t, 30)                                                     # half a second is enough
    t.wait(100).shot("hung-up")
    t.key(Y, 60).key(X, 60).shot("ringing")
    shut(t, 150)
    t.wait(60).shot("answered").wait(60)
    choose(t, 5, 40).shot("rings-again")                           # the menu may stay open for as long as one likes
    t.key(X, 60).shot("rejected")
