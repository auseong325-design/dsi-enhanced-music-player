import math
from test_rom import Y

TOY = "phone"
TIMES = 60
OPEN, SHUT, TIP, PIN = 155, 0, 7.6, (.16, .62)


def turn(axis, degrees):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    return ((1, 0, 0), (0, c, -s), (0, s, c)) if axis == "x" else ((c, 0, s), (0, 1, 0), (-s, 0, c)) if axis == "y" else ((c, -s, 0), (s, c, 0), (0, 0, 1))


def times(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


REST = times(turn("x", -29), turn("y", 15))
REST = times(REST, turn("z", -math.degrees(math.atan2(REST[1][0], REST[1][1]))))


def tip(angle, turned=REST):
    """Where the free end of the lid is on the lower screen, once the view has settled for that angle."""
    t, o = math.radians(180 - angle), angle / OPEN
    p = (0, PIN[0] + TIP * math.cos(t) + .4 * math.sin(t) - (-4.6 + 3.9 * o), PIN[1] + TIP * math.sin(t) - .4 * math.cos(t) - .5)
    x, y, z = (sum(turned[i][k] * p[k] for k in range(3)) for i in range(3))
    k = 415.8 / (25 + 21 * o - z)
    return min(max(128 + x * k, 4), 251), min(max(107.5 - y * k, 26), 186)


def fold(t, n, turned=REST):
    """The stylus takes the free end, pulls it over and lets go there."""
    up, down = tip(OPEN, turned), tip(SHUT, turned)
    for i in range(n):
        for a, b, name in ((up, down, "shut"), (down, up, "open")):
            t.stroke([(a[0] + (b[0] - a[0]) * k / 9, a[1] + (b[1] - a[1]) * k / 9) for k in range(10)] + [b], 20)
            if i in (0, n - 1):
                t.shot(f"{name}-{i + 1}")


def moves(t):
    """Folded and unfolded 60 times with the stylus: it lies at the end as it lay at the start."""
    t.key(Y, 110).shot("start")
    fold(t, TIMES)
    t.wait(80).shot("end")
