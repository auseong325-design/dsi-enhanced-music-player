from test_rom import A, DOWN, LEFT, RIGHT, START, UP, X

TOY = "floppy"


def moves(t):
    # The drive with the disk in it, turned about: from no side may anything be seen through it.
    t.key(X, 60).stroke([(130, 60 + 2 * i) for i in range(50)], 0).shot("in-below")
    t.wait(30)
    for name, way in (("above", [(130, 170 - 3 * i) for i in range(40)]), ("under", [(130, 180 - 3 * i) for i in range(50)]), ("under-left", [(80 + 2 * i, 120) for i in range(30)]),
                      ("round", [(130, 50 + 2 * i) for i in range(65)]), ("left", [(60 + 3 * i, 120) for i in range(45)]), ("right", [(200 - 3 * i, 120) for i in range(45)]),
                      ("below", [(130, 60 + 3 * i) for i in range(42)]), ("behind", [(130, 60 + 3 * i) for i in range(42)]), ("behind-left", [(80 + 2 * i, 120) for i in range(40)])):
        t.stroke(way, 0).shot(name)
    # Its spring throws the disk out while it still lies on its back.
    t.key(X, 14).shot("out-behind").wait(120).shot("alone")
