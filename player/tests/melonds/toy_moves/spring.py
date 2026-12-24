from test_rom import A, DOWN, LEFT, RIGHT, START, UP, X, Y

TOY = "spring"


def hold(t, key, n):
    at = len(t.frames)
    t.wait(n + 2)
    t.press(at, key, n)


def moves(t):
    t.wait(90).shot("stands").key(START, 30).key(DOWN, 8).key(RIGHT, 8).key(A, 30)      # the tips away: its own sheet
    # Poured by the keys, to the right and back; pictures on the way.
    t.key(A, 18).shot("over").wait(14).shot("arch").wait(16).shot("arch2").wait(40).shot("poured").key(Y, 34).shot("back").wait(70)
    # The stylus takes the top over by hand and puts it down on the other side.
    t.stroke([(92 + i * 1.6, 78 - 38 * (1 - (i / 25 - 1) ** 2) + (70 if i > 40 else 0) * (i - 40) / 12) for i in range(52)], 10).shot("byhand").wait(60).shot("byhand2")
    # Pulled up and let go.
    t.wait(60).stroke([(150, 100 - i * 1.6) for i in range(44)] + [(150, 30)] * 50, 2).shot("pulled").wait(10).shot("falls").wait(60).shot("shut")
    hold(t, UP, 110)
    t.shot("hangs")
    at = len(t.frames)
    t.wait(90)
    t.press(at, UP, 88)
    t.press(at + 50, LEFT, 12)
    t.press(at + 64, RIGHT, 12)
    t.shot("swings").wait(90).shot("let")
    # The stairs.
    t.key(X, 70).shot("stairs").key(A, 40).shot("walk").wait(24).shot("walk2").wait(24).shot("walk3").wait(190).shot("walk4").key(Y, 90).shot("stops")
    t.stroke([(30 + i * 2, 170) for i in range(50)], 30).shot("turned")
    t.stroke([(130 - i * 2, 170) for i in range(50)], 30)
    # Two hands.
    t.key(X, 60).shot("hands")
    hold(t, A, 60)
    t.shot("righthand")
    hold(t, Y, 60)
    t.shot("lefthand")
    t.stroke([(190, 120 - i) for i in range(70)], 20).shot("palm").key(START, 40).shot("menu").tap(190, 118, 60).shot("cover")
