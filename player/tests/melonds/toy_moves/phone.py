import math
from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y

TOY = "phone"
WHOLE = False                   # its keys stop and change the song

KEYS = {c: ((i % 3 - 1) * 1.38, -4.62 - i // 3 * 1.04) for i, c in enumerate("123456789*0#")}
KEYS |= {"call": (-1.38, -3.72), "clear": (0, -3.72), "end": (1.38, -3.72), "left": (-1.62, -1.32), "right": (1.62, -1.32), "note": (-1.62, -2.32), "star": (1.62, -2.32),
         "ok": (0, -2.1), "ring<": (-.7, -2.1), "ring>": (.7, -2.1), "ring^": (0, -1.4), "ringv": (0, -2.8)}
LOW, HIGH = -5.95, -3.55


def spot(name, look):
    """Where a key stands on the lower screen while the telephone lies in the hand."""
    x, y = KEYS[name]
    c, s = math.cos(math.radians(13)), math.sin(math.radians(13))
    up, near = (y - look) * c + .36 * s, .36 * c - (y - look) * s
    k = 415.8 / (13.2 - near)
    return round(128 + x * k), round(107.5 - up * k)


class Thumb:
    """Presses keys with the stylus; the view follows the hand, as the program does it."""
    def __init__(s, t): s.t, s.look, s.low = t, LOW, False
    def __call__(s, *names, hold=5, after=8):
        for n in names:
            x, y = spot(n, s.look)
            if not 26 <= y <= 186:              # slide along the keys first
                s.see(HIGH if s.look == LOW else LOW)
                x, y = spot(n, s.look)
            s.t.stroke([(x, y)] * hold, after)
            want = LOW if n in KEYS and n in "123456789*0#" or s.low else HIGH if n not in ("call", "clear", "end") else s.look
            if want != s.look:
                s.t.wait(48)
                s.look = want
        return s.t
    def see(s, look):
        by = 7 if look > s.look else -7
        s.t.stroke([(12, 100 + by * i) for i in range(-5, 11)], 24)
        s.look = look


def choose(t, own, after=40):
    """A line of its own in the START menu: 4, 5 or 6."""
    t.key(START, 30)
    for _ in range(own // 2):
        t.key(DOWN, 8)
    if own & 1:
        t.key(RIGHT, 8)
    return t.key(A, after)


def moves(t):
    k = Thumb(t)
    # A number, a call that nobody takes, the speaking clock.
    k(*"010").shot("dial")
    k(*"98765432").shot("number")
    k("call", after=70).shot("calling")
    k("end", after=40)
    k(*"116")
    k("call", after=170).shot("clock")
    k("end", after=60).shot("standby")
    # Menu: key tones, silent mode there and back, the ringtone.
    k("ok", after=20).shot("menu")
    k(*"1111", after=14).shot("tone")
    k("2", after=90).shot("ringtone")
    k("2", after=10)
    k("4", after=60).shot("silent")
    k("clear", after=40)
    k("*", hold=66, after=40)
    k("end", after=60)
