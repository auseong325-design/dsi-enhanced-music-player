#!/usr/bin/env python3
"""The drawer on the emulated DS, while music plays.

usage: test_drawer.py WORKDIR [GROUP...]
WORKDIR holds ./run (melonds_ntr.cpp) and ds_music.nds, as for test_ntr.py.
drawer_cards.c is built there: it writes a card as the DSi edition does and
reads with the DSi's code what the DS has written.
  pages   every page twice in a row: no gap, nothing lost, no memory kept
  heavy   the same with the decoders that need the most memory and time
  other   a card of the DSi edition: seen, edited, still complete
  power   the power goes in the middle of a save, at many moments
  desk    timer and alarm with the drawer closed
  tape    a side of a tape ends, the other one plays
  lyrics  the lines of a text file get their times while the song plays
  keys    a memo and lyrics written with keys alone
  draft   the power goes while a memo is written: it is kept until it is saved
  photo   a photo on the first page: the page first, the photo from its copy later
"""
import math
import os
import sys

import test_codecs
from test_ntr import *

HERE = Path(__file__).resolve().parent
PLAYER = HERE.parents[1]
DATE = "2026-10/1009-0629"               # 6:29:10 in the morning, a Friday
ALBUM = "Music/Album/"


def build_cards(work):
    lib = "../rust/queue/target/release/libmusic_queue.a"
    subprocess.run(["make", "-s", "-C", str(PLAYER / "tests"), lib], check=True)
    core = [PLAYER / "studio.twl" / f"{n}.c" for n in ("canvas", "notes", "pack", "trail")]
    subprocess.run(["gcc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Wall", "-Wextra",
                    "-Wno-unused-parameter", "-Wno-sign-compare", "-ffunction-sections", "-Wl,--gc-sections",
                    "-I", str(PLAYER / "arm9/source"), str(HERE / "drawer_cards.c"), *map(str, core),
                    str(PLAYER / "arm9/source/storage.c"), str(PLAYER / "tests" / lib), "-o", str(work / "cards")], check=True)


def cards(work, what, sd):
    """{file: (kind, where, pin, at, song, detail, ok)} as the DSi's code sees the card."""
    r = subprocess.run([str(work / "cards"), what, str(sd)], capture_output=True, text=True)
    out = {}
    for line in r.stdout.splitlines():
        f = line.split("\t")
        out[f[0]] = dict(zip(("kind", "where", "pin", "at", "song", "detail", "ok"), f[1:]))
    out["exit"] = r.returncode if r.returncode in (0, 1) else r.stderr[-600:]
    return out


def ring(cx, cy, r, n=40):
    return [(cx + r * math.cos(i / n * 7), cy + r * math.sin(i / n * 7)) for i in range(n)]


class Pen(Seq):
    def stroke(self, points):
        for x, y in points:
            self.wait(1, touch=(round(x), round(y)))
        self.wait(8)

    def play(self, wait=60):
        """The first file of the first folder; back at the root, on row 0."""
        self.wait(150)
        self.files()
        self.press(A)
        self.wait(20)
        self.press(A)
        self.wait(wait)
        self.combo(B)
        self.wait(20)

    def drawer(self):
        self.press(DOWN)
        self.press(DOWN)
        self.press(A)
        self.wait(90)

    def words(self):
        for x, y in ((50, 130), (155, 130), (30, 100), (80, 100), (205, 130), (130, 100)):
            self.tap(x, y, gap=4)

    def done(self):
        """The button in the upper right corner: saves and goes back."""
        self.tap(230, 10)
        self.wait(150)

    def home_tap(self, x, y, wait=90):
        self.tap(x, y)
        self.wait(wait)


MEMO, STICKY, PAINT, DIARY, TAPE, LYRICS = (44, 45), (132, 45), (219, 45), (44, 90), (219, 90), (44, 135)
BROWSE, DESK = (30, 179), (154, 179)


def used(sd):
    return sorted(str(p.relative_to(sd / "Drawer")) for p in (sd / "Drawer").rglob("*") if p.is_file())


def sound(b, since):
    """No gap while anything was done: every window has the tone, the buffer never ran low."""
    first, last = b.seq.marks[since], b.rows[-1]
    rows = [r for r in b.between(first, last["frame"]) if r["state"] == 2]
    quiet = [round(x[0], 2) for x in b.windows(first, last["frame"]) if x[2] < TONE_RMS]
    low = min(r["level"] for r in rows)
    ok = not quiet and not last["underruns"] and not last["decode_errors"] and not last["save_failures"]
    return ok, low, f'lowest level {low}, silent {quiet[:4]}, underruns {last["underruns"]}, errors {last["decode_errors"]}, failed saves {last["save_failures"]}'


def every_page(s):
    s.home_tap(*MEMO, 60)
    s.words()
    s.done()
    s.home_tap(*STICKY)
    s.stroke(ring(70, 80, 30))
    s.done()
    s.home_tap(*PAINT)
    s.stroke(ring(100, 80, 40))
    s.wait(20)
    s.press(START)
    s.wait(30)
    s.press(A)
    s.wait(300)
    s.home_tap(*DIARY, 150)
    s.stroke(ring(100, 80, 40))
    s.wait(20)
    s.press(B)
    s.wait(300)
    s.home_tap(*DESK, 60)
    s.press(B)
    s.wait(40)
    s.home_tap(*BROWSE, 100)
    s.press(A)
    s.wait(120)
    s.press(B)
    s.wait(200)
    s.press(B)
    s.wait(40)


def group_pages(work, check):
    sd = work / "pages" / "sd"
    tone(sd / "M/1.mp3", 440, 44100, 120, "libmp3lame", extra=["-b:a", "320k"])
    s = Pen()
    s.play()
    s.mark("closed")
    s.wait(20)
    s.mark("on")
    for turn in "ab":
        s.drawer()
        every_page(s)
        s.press(B)
        s.wait(60)
        s.mark(turn)
        s.wait(10)
        s.press(SELECT | B)
        s.wait(20)
    b = Boot(work, "pages", "run", s)
    ok, low, detail = sound(b, "on")
    check("music plays on under every page", ok and low >= 32768, detail)
    found = cards(work, "check", sd)
    kinds = sorted(v["kind"] for k, v in found.items() if k != "exit")
    check("the DSi's code reads everything the DS wrote", found["exit"] == 0 and
          kinds == ["diary", "memo", "memo", "paint", "paint", "sticky", "sticky"], (found["exit"], kinds))
    pinned = [v for k, v in found.items() if k != "exit" and v["kind"] == "sticky"]
    check("a note belongs to the song that played", all(v["song"] == "M/1.mp3" and v["pin"] == "1" for v in pinned), pinned[:1])
    a, e = b.mark("a"), b.mark("b")
    # What stays: the list of notes on songs, some 40 bytes each.
    check("a closed drawer gives its memory back", a["heap_used"] < b.mark("closed")["heap_used"] + 1000 and
          e["heap_used"] < a["heap_used"] + 64 and not e["drawer"],
          (b.mark("closed")["heap_used"], a["heap_used"], e["heap_used"], e["drawer"]))


HEAVY = {   # by the start of its name in test_codecs.py: pages that may say that the memory is short
    "c vorbis": {"diary"}, "k2": set(), "k4": {"sticky", "paint", "diary"}, "l seq": set(), "m game": set(), "n Dusk": set(),
    "n Dawn": set(), "n Pixel": set(), "n Pocket": set(), "n Coast": set(), "j media": set(), "i pack": set()}


def group_heavy(work, check):
    test_codecs.SECONDS = 25
    made = test_codecs.generated(work / "songs")

    def one(key):
        name = next(n for n in made if n.startswith(key))
        card = "heavy-" + "".join(c if c.isalnum() else "_" for c in name)
        sd = work / card / "sd"
        (sd / "M").mkdir(parents=True)
        for i in range(9):
            shutil.copy(made[name][0], sd / "M" / f"{i} {name}")
        s = Pen()
        s.play(150)
        s.mark("on")
        s.drawer()
        every_page(s)
        s.press(B)
        s.wait(60)
        s.shot("end")
        b = Boot(work, card, "run", s)
        rows, last = b.between(s.marks["on"], s.frame), b.rows[-1]
        found = cards(work, "check", sd)
        kinds = {v["kind"] for k, v in found.items() if k != "exit"}
        missing = {"memo", "sticky", "paint", "diary"} - kinds
        ok = (found["exit"] == 0 and missing <= HEAVY[key] and not last["underruns"] and not last["decode_errors"] and
              not last["open_failures"] and not last["save_failures"] and all(r["state"] == 2 for r in rows) and not last["drawer"])
        check(f"drawer over {name}", ok, f'lowest level {min(r["level"] for r in rows)}, underruns {last["underruns"]}, not opened: {sorted(missing) or "-"}')
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(one, HEAVY))


def group_other(work, check):
    sd = work / "other" / "sd"
    make_album(sd / ALBUM)
    before = cards(work, "write", sd)
    names = {v["kind"] + v["where"]: k for k, v in before.items() if k != "exit"}
    picture = names["paintlisted"]
    s = Pen()
    s.wait(150)
    s.files()                            # Music, Album, 01: its note comes up on the play page
    s.press(A)
    s.wait(20)
    s.press(A)
    s.wait(20)
    s.press(A)
    s.wait(60)
    s.mark("on")
    s.wait(140)
    s.shot("note")
    s.combo(B)
    s.wait(20)
    s.drawer()
    s.home_tap(*BROWSE, 100)             # the picture is the newest
    s.shot("browse")
    s.press(A)
    s.wait(150)
    s.stroke(ring(128, 80, 50))
    s.wait(20)
    s.shot("picture")
    s.press(START)
    s.wait(30)
    s.press(A)
    s.wait(300)
    for _ in range(3):                   # drawn note, typed note, memo
        s.press(DOWN)
        s.wait(20)
    s.press(A)
    s.wait(100)
    s.words()
    s.shot("memo")
    s.done()
    s.shot("end")
    b = Boot(work, "other", "run", s)
    after = cards(work, "check", sd)
    old, new = before[picture]["detail"], after.get(picture, {"detail": "gone"})["detail"]
    check("the DSi's note shows on the play page", b.shot("note")["note"] > 0, b.shot("note")["note"])
    ok, low, detail = sound(b, "on")
    check("no gap while a card of the DSi is used", not b.rows[-1]["underruns"] and low >= 32768, detail)
    step = lambda t: int(t.split("steps ")[1].split()[0]) if "steps " in t else -1
    check("a picture of the DSi keeps its layers and its history", after["exit"] == 0 and "layers 2" in new and
          step(new) == step(old) + 1 and new != old, (after["exit"], old, new))
    memo = names["memolisted"]
    check("a memo of the DSi goes on on the DS", after[memo]["detail"].endswith(before[memo]["detail"]) and after[memo] != before[memo], after[memo]["detail"])
    rest = [k for k in before if k not in (picture, memo, "exit")]
    check("everything else is as it was", all(before[k] == after.get(k) for k in rest) and len(after) == len(before), rest)


def group_power(work, check):
    """Cut at a moment of the save, start again: each file is the old one or the new one."""
    def sequence(what):
        s = Pen()
        s.wait(150)
        s.drawer()
        if what == "picture":
            s.home_tap(*BROWSE, 120)
            s.press(A)
            s.wait(150)
            s.stroke(ring(128, 80, 50))
            s.wait(20)
            s.press(START)
            s.wait(30)
            s.mark("save")
            s.press(A)
        else:
            s.home_tap(*MEMO, 60)
            s.words()
            s.mark("save")
            s.tap(230, 10)
        s.wait(300)
        return s

    def run(what, cut):
        name = f"power-{what}-{cut if cut is not None else 'whole'}"
        sd = work / name / "sd"
        sd.mkdir(parents=True)
        before = cards(work, "write", sd)
        s = sequence(what)
        if isinstance(cut, int):
            s.lines = s.lines[:s.marks["save"] + cut]
        file = sd / "Drawer" / next(k for k, v in before.items() if k != "exit" and v["kind"] == "paint")
        data = file.read_bytes()
        if cut == "between":             # the old one has given up its name, the new one has none yet
            file.with_name(file.name + ".dsnew").write_bytes(data)
            file.rename(file.with_name(file.name + ".dsold"))
        elif cut == "back":              # and the new one is lost
            file.rename(file.with_name(file.name + ".dsold"))
        else:
            Boot(work, name, "cut", s)
        half = [f for f in used(sd) if f.endswith((".dsnew", ".dsold"))]
        s = Pen()
        s.wait(150)
        s.drawer()
        s.home_tap(*BROWSE, 120)
        s.press(A)
        s.wait(150)
        s.press(B)
        s.wait(60)
        b = Boot(work, name, "again", s)
        again = cards(work, "check", sd)
        return name, before, half, again, used(sd), b.rows[-1]

    whole = {w: run(w, None)[3] for w in ("picture", "memo")}
    jobs = [("picture", c) for c in (3, 5, 7, 9, 12, 15, 18, 22, 26, 30, 35, 40, 50, 60, 80, "between", "back")] + \
           [("memo", c) for c in (3, 5, 7, 8, 9, 10, 11, 12, 13, 14, 16, 18, 22, 30)]
    with ThreadPoolExecutor(6) as pool:
        done = list(pool.map(lambda j: (j[0], *run(*j)), jobs))
    for what in ("picture", "memo"):
        bad, states, midway = [], [], 0
        for w, name, before, half, again, files, row in done:
            if w != what:
                continue
            target = next((k for k, v in before.items() if k != "exit" and v["kind"] == "paint"), None) if w == "picture" else None
            kept = all(again.get(k) == before[k] for k in before if k != target)
            # A short name alone: the power went inside a write of the directory. The DS does not show it.
            torn = [f for f in files if "~" in f]
            extra = {k: v for k, v in again.items() if k not in before and k not in torn}
            if w == "picture":
                state = "old" if again.get(target) == before[target] else "new" if again.get(target) == whole[w][target] else "BAD"
                good = not extra
            else:
                state = "new" if extra else "old"
                good = len(extra) <= 1 and all(v["ok"] == "ok" and v["kind"] == "memo" for v in extra.values())
            listed = {k for k in again if k != "exit"} | {str(Path(k).parent / "month.ini") for k in again if k != "exit"}
            stray = [f for f in files if f not in listed and f not in torn]
            midway += bool(half or torn)
            states.append(state)
            if not (kept and good and state != "BAD" and again["exit"] == 0 and not stray and not row["save_failures"]):
                bad.append((name, state, kept, stray, again["exit"], extra))
        check(f"power off while a {what} is saved, {len(states)} moments", not bad and {"old", "new"} == set(states),
              bad[:3] or f'{states.count("old")} old, {states.count("new")} new, {midway} in between and put right at the next start')


def group_desk(work, check):
    for name in ("timer", "alarm"):
        tone(work / name / "sd/M/1.mp3", 440, 44100, 120, "libmp3lame", extra=["-b:a", "128k"])

    def timer():
        s = Pen()
        s.play()
        s.drawer()
        s.home_tap(*DESK, 60)
        s.press(L)
        s.wait(30)
        s.tap(38, 34)                    # 3 minutes, two less
        s.tap(56, 69)
        s.tap(56, 69)
        s.wait(20)
        s.tap(80, 112)
        s.wait(60)
        s.press(B)
        s.wait(30)
        s.press(B)
        s.wait(60)
        s.mark("before")
        s.wait(3700)
        s.shot("rings")
        s.press(A)
        s.wait(60)
        s.press(B)
        s.wait(60)
        s.press(B)
        s.wait(60)
        return Boot(work, "timer", "run", s)

    def alarm():
        s = Pen()
        s.play()
        s.drawer()
        s.home_tap(*DESK, 60)
        for _ in range(4):
            s.press(L)
            s.wait(30)
        s.press(UP)
        s.wait(10)
        s.press(A)                       # on: 6:30 on weekdays
        s.wait(20)
        s.press(B)
        s.wait(40)
        s.press(B)
        s.wait(60)
        s.mark("before")
        s.wait(2500)
        s.shot("rings")
        s.press(A)
        s.wait(60)
        s.press(B)
        s.wait(60)
        s.press(B)
        s.wait(60)
        return Boot(work, "alarm", "run", s)
    with ThreadPoolExecutor(2) as pool:
        for name, b in zip(("timer", "alarm"), pool.map(lambda f: f(), (timer, alarm))):
            before, now, end = b.mark("before"), b.shot("rings"), b.rows[-1]
            check(f"{name} rings with the drawer closed", not before["drawer"] and now["drawer"] and not end["drawer"] and
                  not end["underruns"], (before["drawer"], now["drawer"], end["drawer"], end["underruns"]))


def group_tape(work, check):
    sd = work / "tape" / "sd"
    make_album(sd / ALBUM)
    (sd / "Drawer/Mixtapes").mkdir(parents=True)
    text = "#EXTM3U\n#PLAYLIST:여름\n#DSI-TAPE:kind=C60,side=A,color=0,date=\n"
    for i, (seconds, file) in enumerate(((10, "01 Tone A.mp3"), (6, "02 Tone B.mp3"), (6, "03 Tone C.flac"), (6, "05 Mono.mp3"))):
        text += ("#DSI-SIDE:B\n" if i == 2 else "") + f"#EXTINF:{seconds},{i}\n../../{ALBUM}{file}\n"
    (sd / "Drawer/Mixtapes/여름.m3u8").write_text(text, encoding="utf8")
    s = Pen()
    s.wait(150)
    s.drawer()
    s.home_tap(*TAPE)
    s.press(A)
    s.wait(90)
    s.mark("A")
    s.press(A)
    s.wait(1100)
    s.mark("A end")
    s.press(Y)
    s.mark("B")
    s.wait(1000)
    s.mark("B end")
    b = Boot(work, "tape", "run", s)
    a, e = b.tones(s.marks["A"], s.marks["A end"], ALBUM_HZ), b.tones(s.marks["B"], s.marks["B end"], ALBUM_HZ)
    check("a tape stops after side A and plays side B when it is turned", a == [440, 1000] and e == [660, 300] and
          b.mark("A end")["state"] != 2 and b.rows[-1]["state"] != 2, (a, e, b.mark("A end")["state"], b.rows[-1]["state"]))


def group_lyrics(work, check):
    sd = work / "lyrics" / "sd"
    tone(sd / "M/1.mp3", 440, 44100, 60, "libmp3lame", extra=["-b:a", "128k"])
    (sd / "M/1.txt").write_text("첫 줄\n둘째 줄\n셋째 줄\n", encoding="utf8")
    s = Pen()
    s.play()
    s.drawer()
    s.home_tap(*LYRICS, 150)             # the text beside the song is there at once
    start = s.frame
    s.press(A)
    for _ in range(2):
        s.wait(111)                      # 120 frames from one to the next
        s.press(A)
    s.wait(30)
    s.shot("timed")
    s.tap(230, 10)
    s.wait(120)
    s.shot("saved")
    b = Boot(work, "lyrics", "run", s)
    file = sd / "M/1.lrc"
    text = file.read_text(encoding="utf8") if file.exists() else ""
    lines = [l for l in text.splitlines() if l.startswith("[0")]
    at_ms = [int(l[1:3]) * 60000 + round(float(l[4:9]) * 1000) for l in lines]
    steps = [y - x for x, y in zip(at_ms, at_ms[1:])]
    first = b.at(start)["elapsed_ms"]
    check("lyrics get the times at which A was pressed", [l.split("]")[1].strip() for l in lines] == ["첫 줄", "둘째 줄", "셋째 줄"] and
          all(abs(d - 2006) < 60 for d in steps) and abs(at_ms[0] - first) < 300 and not b.rows[-1]["underruns"], (lines, first))


def group_keys(work, check):
    sd = work / "keys" / "sd"
    tone(sd / "M/1.mp3", 440, 44100, 60, "libmp3lame", extra=["-b:a", "128k"])

    def write():
        """Two letters, a line, one letter: the shoulder turns the arrows to the text and back."""
        for k in (A, RIGHT, RIGHT, A):
            s.press(k)
        s.press(L)
        s.press(A)
        s.press(L)
        s.press(DOWN)
        s.press(A)
        s.wait(10)
    s = Pen()
    s.play()
    s.drawer()
    s.press(RIGHT)
    s.press(A)
    s.wait(60)
    write()
    s.shot("memo")
    s.press(B)
    s.wait(150)
    for k in (DOWN, DOWN, DOWN, A):      # the first one goes to the memo pad, then down to the lyrics
        s.press(k)
        s.wait(8)
    s.wait(120)
    s.shot("lyrics")
    s.press(START)
    s.wait(30)
    s.press(A)
    s.wait(30)
    write()
    s.shot("words")
    s.press(START)
    s.wait(60)
    s.press(A)
    s.wait(60)
    s.press(A)
    s.wait(60)
    s.shot("timed")
    s.press(B)
    s.wait(60)
    s.shot("asked")
    s.press(A)
    s.wait(150)
    s.shot("end")
    b = Boot(work, "keys", "run", s)
    memo = [(sd / "Drawer" / f).read_text(encoding="utf8") for f in used(sd) if f.endswith(".txt")]
    check("a memo is written with keys alone", memo == ["ㅂㄷ\nㅇ"], memo)
    file = sd / "M/1.lrc"
    lines = [l.split("]")[1].strip() for l in file.read_text(encoding="utf8").splitlines() if l.startswith("[0")] if file.exists() else None
    check("lyrics are written and timed with keys alone", lines == ["ㅂㄷ", "ㅇ"] and not b.rows[-1]["underruns"], lines)


def group_draft(work, check):
    """The DS has drafts of its own. Those of the DSi on the same card stay as they are."""
    sd = work / "draft" / "sd"
    inner = sd / "_dsimusic/drawer"
    inner.mkdir(parents=True)
    dsi = {n: b"DRF1" + bytes((page, 0, 0, 0, 4, 0, 0, 0)) + bytes(64) + b"DSi " for n, page in (("draft.dat", 1), ("draft2.dat", 5), ("draft3.dat", 1))}
    for n, data in dsi.items():
        (inner / n).write_bytes(data)

    def drafts():
        return {f.name: f.read_bytes() for f in inner.glob("draft*") if not f.name.endswith(".bak")}

    def texts():
        return [(sd / "Drawer" / f).read_text(encoding="utf8") for f in used(sd) if f.endswith(".txt")] if (sd / "Drawer").exists() else []

    def visit(name, *after):
        s = Pen()
        s.wait(150)
        s.drawer()
        for step in after:
            step(s)
        return Boot(work, "draft", name, s)

    def write(s):
        s.home_tap(*MEMO, 60)
        s.words()
        s.wait(1500)                     # 25 s: the draft is written, then the power goes

    def leave(s):
        s.press(B)
        s.wait(30)
        s.press(B)
        s.wait(150)

    def go_on(s):
        s.press(A)
        s.wait(90)
        s.done()
    visit("write", write)
    left = drafts()
    own = left.get("draft-ds.dat")
    check("the DS writes a draft beside those of the DSi", own and set(left) == {*dsi, "draft-ds.dat"} and not texts(), sorted(left))
    visit("close", leave)
    check("a draft that got no answer is kept", drafts() == left and not texts(), sorted(drafts()))
    b = visit("continue", go_on)
    written = texts()
    check("a draft goes on and is saved", len(written) == 1 and own and written[0].strip().encode() in own and written[0].strip() and "draft-ds.dat" not in drafts(), (written, sorted(drafts())))
    check("the drafts of the DSi are as they were", drafts() == dsi and not b.rows[-1]["save_failures"], sorted(drafts()))


def group_photo(work, check):
    """The card of the day is a photo: the page comes first, the photo after it,
    and the next time it is there with the page."""
    sd = work / "photo" / "sd"
    tone(sd / "M/1.mp3", 440, 44100, 60, "libmp3lame", extra=["-b:a", "320k"])
    y, x = np.mgrid[0:480, 0:640]
    px = np.stack([x * 255 // 639, y * 255 // 479, 128 + 90 * np.sin(x / 70 + y / 90)], -1).astype("uint8")
    (sd / "Drawer/2026-10").mkdir(parents=True)
    Image.fromarray(px).save(sd / "Drawer/2026-10/0901-1200.jpg", quality=88)
    s = Pen()
    s.play()
    s.mark("on")
    s.wait(10)
    s.press(DOWN)
    s.press(DOWN)
    for turn in "ab":
        s.press(A)
        for i in range(40):
            s.wait(5)
            s.shot(f"{turn}{i}")
        s.press(B)
        s.wait(90)
    b = Boot(work, "photo", "run", s)
    ok, low, detail = sound(b, "on")
    check("no gap while a photo is made small", ok, detail)
    for n, frame in s.shots.items():
        save_png((b.out / f"shot-{frame}.raw").read_bytes(), b.out / f"{n}.png")
    shots = {n: np.asarray(Image.open(b.out / f"{n}.png").convert("RGB")).astype(int) for n in s.shots}
    page = {n: abs(p[212:] - shots["a39"][212:]).max() == 0 for n, p in shots.items()}      # the nine tools
    prints = {n: p[52:52 + 72, 21:21 + 94] for n, p in shots.items()}
    photo = {n: np.array_equal(p, prints["a39"]) for n, p in prints.items()}
    first = lambda what, turn: next(i for i in range(40) if what[f"{turn}{i}"])
    seen = [first(what, turn) * 6 / 60 for turn in "ab" for what in (page, photo)]
    want = np.asarray(Image.fromarray(px).resize((94, 72), Image.BOX)).astype(int)
    off = abs(prints["a39"] - want).mean()
    copies = [p.stat().st_size for p in (sd / "_dsimusic/drawer/prints").iterdir()]
    check("the photo is the right one, and one copy of it is kept", off < 12 and copies == [24 + 24 + 104 * 94 * 2], (round(off, 1), copies))
    check("the page first, then the photo; both at once from its copy", seen[0] < seen[1] and seen[2] == seen[3] and seen[1] < 3,
          "page %.1f s, photo %.1f s; again %.1f s, %.1f s" % tuple(seen))


GROUPS = {"pages": group_pages, "heavy": group_heavy, "other": group_other, "power": group_power, "desk": group_desk, "tape": group_tape, "lyrics": group_lyrics,
          "keys": group_keys, "draft": group_draft, "photo": group_photo}


def main():
    work = Path(sys.argv[1])
    os.environ["CLOCK"] = "2026 10 9 6 29 10"
    build_cards(work)
    failed = []

    def check(name, ok, detail=""):
        print(("PASS " if ok else "FAIL ") + f"{name}: {detail}", flush=True)
        if not ok:
            failed.append(name)
    names = sys.argv[2:] or list(GROUPS)
    light = [n for n in names if n not in ("heavy", "power")]
    with ThreadPoolExecutor(4) as pool:
        jobs = [(n, pool.submit(GROUPS[n], work, check)) for n in light]
        for n, j in jobs:
            try:
                j.result()
            except Exception as e:
                check(n, False, repr(e)[:1500])
    for n in names:
        if n not in light:
            GROUPS[n](work, check)
    if failed:
        sys.exit("FAILED: " + ", ".join(failed))
    print("DS drawer PASS")


if __name__ == "__main__":
    main()
