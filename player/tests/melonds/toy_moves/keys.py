from test_rom import A, B, DOWN, LEFT, RIGHT, START, UP, X, Y

TOY = "keys"
WHOLE = False                   # its keys stop and change the song

CAP = ((66, 100), (102, 100), (139, 100), (176, 100))


def choose(t, own, after=40):
    """A line of its own in the START menu: 4, 5 or 6."""
    t.key(START, 30)
    for _ in range(own // 2):
        t.key(DOWN, 8)
    if own & 1:
        t.key(RIGHT, 8)
    return t.key(A, after)


def moves(t):
    # The stylus: every key, a finger that slides over the row, and beside them to turn it.
    for i, (x, y) in enumerate(CAP):
        t.stroke([(x, y)] * 9, 3)
        if i == 2:
            t.shot("up")
        t.wait(12)
    t.stroke([(x, 100) for x in range(62, 184, 3)], 20)
    t.stroke([(CAP[1][0], 100)] * 60, 0).shot("held").wait(20)
    # The four buttons; B only taps.
    for k in (Y, X, A):
        t.key(k, 14)
    t.key(B, 20).shot("pad")
    # Slowly: force by the way of the stylus, then a held button.
    choose(t, 6).shot("choose").key(DOWN, 8).key(DOWN, 8).key(RIGHT, 8).key(A, 60)
    t.stroke([(CAP[1][0], 90 + i * .5) for i in range(120)], 0).shot("slow").wait(30)
    choose(t, 6).key(DOWN, 8).key(A, 50).stroke([(CAP[3][0], 90 + i * .5) for i in range(90)], 0).shot("slow2").wait(20)      # all clicky
    choose(t, 6).key(DOWN, 8).key(DOWN, 8).key(RIGHT, 8).key(A, 40)
    choose(t, 6).key(A, 40)
    choose(t, 5, 60).shot("dark")
    choose(t, 5, 60)
    # Keys of the player.
    choose(t, 4, 70).shot("music").key(Y, 60).shot("paused").key(Y, 60)
    t.stroke([(CAP[2][0], 100)] * 10, 110).shot("next").tap(*CAP[1], 60).key(A, 100).shot("note").key(B, 90).shot("back")
    choose(t, 4, 60)
    # By hand, over and over: the ring swings, the caps are cups from below.
    t.stroke([(20 + 90 * abs((i % 40) / 20 - 1), 170) for i in range(80)], 30).shot("shaken")
    t.stroke([(128, 170 - i) for i in range(130)], 30).stroke([(128, 170 - i) for i in range(130)], 40).shot("below")
    t.key(START, 30).key(DOWN, 8).key(DOWN, 8).key(DOWN, 8).key(RIGHT, 8).key(A, 60).shot("new")
    # Let the page put it down: B held for more than half a second.
    at = len(t.frames)
    t.wait(50)
    t.press(at, B, 36)
    t.wait(30).key(DOWN, 10).key(A, 60)
