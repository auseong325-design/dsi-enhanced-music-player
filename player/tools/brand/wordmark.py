"""The wordmark of the consoles, set by hand on the pixel grid: DSi Fliptune, DS Fliptune.

The u and the n are one line, because an n is a u turned over. Keys: K outline, w and W the
cream letter and its lower edge, b the lacquer under it; the i of the DSi is brass: e d B A.
"""
import numpy as np

LACQUER = {"dsi": {"K": "0d1f24", "b": "14614f"}, "ds": {"K": "1a1230", "b": "7b2a5e"}}
COLOURS = {"w": "fbf0d2", "W": "ecd8aa", "e": "ffe79e", "d": "dfae4a", "B": "a86f2c", "A": "5a3116"}
LETTERS = {}
UP = 4      # rows above the capitals
ROWS = 26   # capitals 20, descender 6
DEPTH = 2   # rows of lacquer under every letter


def letter(name, text):
    lines = text.strip("\n").split("\n")
    wide = max(map(len, lines))
    LETTERS[name] = np.array([[c == "#" for c in line.ljust(wide)] for line in lines])


letter("D", """
##########..
############
#############
####....#####
####......####
####......####
####......####
####......####
####......####
####......####
####......####
####......####
####......####
####......####
####......####
####......####
####....#####
#############
############
##########
""")
letter("S", """
   ##########
  ###########
 ############
#####
####
####
####
####
#####
 ##########
  ##########
   ##########
        #####
         ####
         ####
         ####
        #####
############
###########
##########
""")
letter("F", """
############
############
############
####
####
####
####
####
###########
###########
###########
####
####
####
####
####
####
####
####
####
""")
letter("l", "\n".join(["####"] * 20))
letter("i", "\n".join(["."] * 6 + ["####"] * 14))     # its dot is set apart, above the capitals
DOT = np.array([[0, 1, 1, 0], [1, 1, 1, 1], [1, 1, 1, 1], [0, 1, 1, 0]], bool)
letter("p", """
.
.
.
.
.
.
   #######
  #########
 ###########
#####   #####
####     ####
####     ####
####     ####
####     ####
####     ####
####     ####
#####   #####
############
###########
##########
####
####
####
####
####
####
""")
letter("t", """
.
.
  ####
  ####
  ####
  ####
#########
#########
#########
  ####
  ####
  ####
  ####
  ####
  ####
  ####
  #####
  #######
   ######
    #####
""")
letter("~", """
.
.
.
.
.
.
####        ######
####       ########
####      ##########
####     #####  #####
####     ####    ####
####     ####    ####
####     ####    ####
####     ####    ####
####     ####    ####
####     ####    ####
#####  #####     ####
 ##########      ####
  ########       ####
   ######        ####
""")
letter("e", """
.
.
.
.
.
.
   #######
  #########
 ###########
#####   #####
####     ####
####     ####
#############
#############
#############
####
#####
 ###########
  ##########
   #########
""")

BRASS_DOT = """
...eeee..
.eeeeeedd
eeeeedddd
eeeddddBB
.dddddBB.
"""
BRASS_STEM = """
....eeeee....
..eeeeeed....
eeeeeeedd....
ddeeeeedd....
...eeeedd....
....eeedd....
....eeedd....
....eeedd....
....eeedd..ed
....eeedddddd
....eeddddddB
.....dddddBB.
"""


def blank(wide):
    return np.full((UP + ROWS, wide), ".")


def ink(text, gaps):
    """Where the letters have ink, set with the gaps after each of them."""
    parts = []
    for name, gap in zip(text, gaps):
        form = LETTERS[name]
        part = np.zeros((UP + ROWS, form.shape[1] + gap), bool)
        part[UP:UP + len(form), :form.shape[1]] = form
        if name == "i":
            part[UP - 2:UP + 2, :4] |= DOT
        parts.append(part)
    return np.hstack(parts)


def cream(mask):
    below = np.pad(mask, 1)[2:, 1:-1]
    out = np.where(mask, "w", ".")
    out[mask & ~below] = "W"
    return out


def brass():
    """The letter of the icon at this size: the dot is a note head, clear of the stem."""
    out = blank(13)
    for text, x, y in ((BRASS_STEM, 0, UP + 8), (BRASS_DOT, 4, UP - 4)):
        for j, line in enumerate(text.strip("\n").split("\n")):
            for i, c in enumerate(line):
                if c != ".":
                    out[y + j, x + i] = c
    return out


def wordmark(edition):
    """The keys of the whole word, outline included."""
    name, rest = cream(ink("DS", (3, 0))), cream(ink("Flipt~e", (3, 3, 3, 3, 3, 3, 0)))
    word = np.hstack([name, blank(3), brass(), blank(5), rest] if edition == "dsi" else [name, blank(8), rest])
    out = np.pad(word, ((0, DEPTH), (0, 0)), constant_values=".")
    for d in range(DEPTH, 0, -1):
        for (y, x), c in np.ndenumerate(word):
            if c != "." and out[y + d, x] == ".":
                out[y + d, x] = "A" if c in "edB" else "b"
    out = np.pad(out, 1, constant_values=".")
    full = np.pad(out != ".", 1)
    near = full[:-2, 1:-1] | full[2:, 1:-1] | full[1:-1, :-2] | full[1:-1, 2:]
    out[near & (out == ".")] = "K"
    return out


def colours(edition):
    return {**LACQUER[edition], **COLOURS}
