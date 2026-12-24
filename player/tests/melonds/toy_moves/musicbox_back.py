# The music box: turned round by hand, its spring wound with the stylus, and what it remembers.
import math
import struct

TOY = "musicbox"
DATA = {"musicbox": struct.pack("<4Bf56s", 1, 1, 4, 30, 12.0, b"")}     # used, lid, tune, spring, place, file


def moves(t):
    t.shot("kept")
    for _ in range(2):
        t.stroke([(230 - i * 5, 176) for i in range(29)], 4)
    t.wait(90).shot("behind")
    t.stroke([(153 + 13 * math.cos(i / 6), 145 + 12 * math.sin(i / 6)) for i in range(230)], 40).shot("wound").wait(120).shot("runs")
