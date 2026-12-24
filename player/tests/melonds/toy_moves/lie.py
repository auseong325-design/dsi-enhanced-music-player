"""The telephone whose screen lies down: into the service by mistake and out again, then a game is fetched and flown."""
import math
from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y

TOY = "phone"
SECOND = True                   # the other telephone in the same place
WHOLE = True
FILES = None

KEYS = {c: ((i % 3 - 1) * 1.5, -3.98 - i // 3 * .96) for i, c in enumerate("123456789*0#")}
KEYS |= {"call": (-1.78, -2.56), "clear": (0, -3.18), "end": (1.78, -2.56), "left": (-1.78, -1.06), "right": (1.78, -1.06), "ok": (0, -1.78), "ring^": (0, -1.02), "ringv": (0, -2.54), "ring<": (-.78, -1.78), "ring>": (.78, -1.78)}


def spot(name):
    """Where a key stands on the lower screen while the telephone lies in the hand."""
    x, y = KEYS[name]
    c, s = math.cos(math.radians(13)), math.sin(math.radians(13))
    up, near = (y + 4.02) * c + .39 * s, .39 * c - (y + 4.02) * s
    k = 415.8 / (16.3 - near)
    return round(128 + x * k), round(107.5 - up * k)


def press(t, *names, hold=5, after=8):
    for n in names:
        t.stroke([spot(n)] * hold, after)
    return t


# Eight roofs on the way that the song of these tests makes: pocket_plan "FLAC 24/96 EQ" "DSi Music" 8
WAY = [44, 40, 40, 40, 36, 40, 36, 40, 32, 12, 40, 44, 12, 36, 48, 36, 40, 20, 40, 40, 36, 44, 32, 48]


def fly(t, shots=()):
    """From the first key to the last of WAY."""
    t.key(A, WAY[0] - 5)
    for i, gap in enumerate(WAY[1:] + [60]):
        if i in shots:
            t.key(A, gap - 7).shot(f"fly-{i}")
        else:
            t.key(A, gap - 5)
    return t


def swipe(t, a, b, n=14, after=40):
    return t.stroke([(round(a[0] + (b[0] - a[0]) * i / n), round(a[1] + (b[1] - a[1]) * i / n)) for i in range(n + 1)], after)


def moves(t):
    # By mistake, and out as fast as a thumb can.
    t.key(A, 40).shot("link")
    for _ in range(6):
        t.key(X, 5)
    t.shot("cut").wait(20).shot("away").wait(200)
    # The screen lies down by the button and gets up by the stylus.
    t.key(X, 5).shot("turning").wait(40).shot("lying")
    swipe(t, (150, 60), (100, 60)).shot("up")
    swipe(t, (110, 58), (160, 62)).shot("lying-again")
    t.key(X, 40)
    # All the way in: a page, the game, its price.
    t.key(A, 225).shot("home").key(DOWN, 20).shot("home-2").key(A, 30).shot("bill").key(X, 40)
    t.key(A, 225).key(A, 30).shot("offer").key(A, 90).shot("getting").wait(160).shot("got")
    t.key(A, 24).shot("laying").wait(60).shot("ready")
    fly(t, (7, 12, 18, 23)).wait(90).shot("over").key(A, 40).key(A, 12).key(B, 20).key(B, 20).shot("wing-b").key(X, 60).shot("after")
    # Close at hand: a number, the call that nobody takes.
    t.key(Y, 60).shot("hand")
    press(t, *"010").shot("dial")
    press(t, "call", after=80).shot("calling")
    press(t, "end", after=30)
    press(t, *"119", "call", after=20).shot("help").wait(60)
    press(t, "left", after=30).shot("mine")
    press(t, "end", after=20)
    # Shut and opened by its far end.
    t.key(Y, 60)
    swipe(t, (128, 44), (128, 150), 20, 60).shot("shut")
    t.key(A, 60).shot("open")
    t.key(START, 30).shot("menu").key(B, 20)
