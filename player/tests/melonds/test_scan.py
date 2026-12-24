#!/usr/bin/env python3
"""Codes read with the camera on the emulated DSi while a 24-bit 96 kHz FLAC
plays: the cameras see photos of codes drawn by make_codes.py, the page finds
them by itself, the notes are read back, and the sound must not notice.
usage: test_scan.py THEMES MODE [note|far|none|picture] [sd|slot]"""
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import make_codes
from PIL import Image

from test_rom import A, B, DOWN, START, X, Y, Card, make_stress
from test_drawer import Tour, home, summary

SECONDS = 84
SONG = "창문을 열면 바람이 먼저 탄다.\n막차는 열한 시에 떠난다."
NET = "WIFI:T:WPA;S:Attic Window;P:paper-boats-1224;;"
CARD = ("BEGIN:VCARD\r\nVERSION:3.0\r\nN:김;하늘;;;\r\nFN:김하늘\r\nORG:종이배 책방\r\nTEL;TYPE=CELL:010-555-0123\r\nEMAIL:sky@example.com\r\n"
        "ADR:;;바닷가길 12;;;;\r\nNOTE:" + "화요일은 쉬어요. " * 12 + "\r\nEND:VCARD\r\n")


def photo(card, which, text, seed, module, least=1):
    """640 x 480 grey: a tilted code on a desk full of things, a little blurred and noisy."""
    rng = np.random.default_rng(seed)
    if text is None:
        a = np.clip(make_codes.smooth(make_codes.surroundings(rng, 640, 480), 1.5) + rng.normal(0, 3, (480, 640)), 0, 255).astype(np.uint8)
    else:
        m = make_codes.encode([(4, text.encode())], 1, 2, least)
        a = make_codes.shoot(rng, m, 640, 480, module, angle=-7, tilt=16, turn=25, blur=.15, noise=3, light=.3, scene=True, contrast=(40, 220))
    (card.path / f"camera{which}.pgm").write_bytes(b"P5\n640 480\n255\n" + a.tobytes())


def way_in(t):
    """Drawer, desk, its menu, the third entry."""
    return home(t).tap(177, 180, 80).key(START, 20).key(DOWN, 10).key(DOWN, 10).key(A, 0)


def finish(card, name, t, start):
    t.key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run(name, t, t.shots)
    clock = card.data / "scan-times.txt"            # from a build with a clock in the page
    if clock.exists():
        (card.out / clock.name).write_bytes(clock.read_bytes())
        kinds = {}
        for line in clock.read_text().splitlines():
            what, *rest = line.split()
            kinds.setdefault(what, []).append(list(map(int, rest)))
        for what, rows in kinds.items():
            r = np.array(rows)
            print(f"  {card.mode} {name} {what}: {len(r)} times, results {sorted(set(r[:, 0].tolist()))}, {r[:, 2].mean():.0f} ms of work (most {r[:, 2].max()}), "
                  f"over after {r[:, 1].mean():.0f} ms (most {r[:, 1].max()}), longest piece {r[:, 3].max()/1000:.1f} ms of {r[:, 4].max()}, stack {r[:, 5].max()} B")
    for name in ("pick-times.txt", "turns.txt", "saves.txt"):   # the same for other clocks
        if (card.data / name).exists(): (card.out / name).write_bytes((card.data / name).read_bytes())
    # The page is silent, so every piece of the tour must hold both tones.
    loud = np.flatnonzero(abs(card.pcm[card.frames[start]:card.frames[-10]].astype(int)).max(axis=1) > 100) + card.frames[start]
    holes = [(int(np.searchsorted(card.frames, loud[k])), int(loud[k + 1] - loud[k])) for k in np.flatnonzero(np.diff(loud) > 24)]
    assert not holes, f"holes in the sound at these frames, samples long: {holes[:12]}"
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(start, len(t.frames) - 340, 150))
    return gap


def notes(card):
    files = [p for p in (card.root / "Drawer").rglob("*") if p.is_file()]
    assert not [p.name for p in files if p.name.endswith((".dsnew", ".dsold", ".tmp"))], files
    return [p.read_text(encoding="utf8") for p in sorted(files) if p.suffix == ".txt"]


def note(mode):
    """A text through the outer camera becomes a note, a network through the inner one keeps its password to itself."""
    card = Card(mode, "scan-note", song="drawer.flac")
    photo(card, 0, SONG, 5, 8)
    photo(card, 1, NET, 9, 8)
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    way_in(t).wait(300).shot("text")
    t.tap(60, 70, 60).shot("text-saved")
    # Back at the camera the same code is not read again by itself, only with the button.
    t.key(B, 240).shot("same").key(A, 200).shot("text-again")
    t.key(B, 40).key(X, 300).shot("network").tap(60, 50, 60).shot("network-saved")
    t.tap(128, 148, 30).shot("network-password").key(B, 40).key(B, 60).key(B, 60).key(B, 80).shot("player")
    gap = finish(card, "note", t, 300)
    def upper(name):
        return np.asarray(Image.open(card.out / f"{name}.png").convert("RGB").crop((0, 40, 256, 192))).astype(int)
    assert abs(upper("text") - upper("text-again")).max() == 0 and abs(upper("text") - upper("same")).mean() > 10
    got = notes(card)
    assert len(got) == 2 and sum(x.strip() == SONG for x in got) == 1, got
    net = next(x for x in got if x.strip() != SONG)
    assert "Attic Window" in net and "WPA" in net and "paper-boats" not in net, net
    print(f"{mode} scan note PASS: text and network read, two notes, password only on the screen after a tap, {summary(card, t)}, longest low level {gap} samples")


def far(mode):
    """A dense code that the small view cannot resolve: the page takes a large picture of its own accord."""
    card = Card(mode, "scan-far", song="drawer.flac")
    photo(card, 0, CARD, 5, 4.2, 18)
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    way_in(t).wait(700).shot("contact").tap(60, 50, 60).shot("contact-saved")
    t.key(B, 700).shot("contact-same").key(B, 60).key(B, 60).key(B, 80).shot("player")
    gap = finish(card, "far", t, 300)
    got = notes(card)
    assert len(got) == 1 and all(w in got[0] for w in ("김하늘", "010-555-0123", "sky@example.com", "바닷가길 12", "종이배 책방")), got
    assert "BEGIN" not in got[0], got
    top = np.asarray(Image.open(card.out / "contact-same.png").convert("RGB").crop((0, 40, 256, 192))).astype(int)
    assert abs(top - np.asarray(Image.open(card.out / "contact.png").convert("RGB").crop((0, 40, 256, 192))).astype(int)).mean() > 10
    print(f"{mode} scan far PASS: contact from a code of 89 modules, {summary(card, t)}, longest low level {gap} samples")


def none(mode):
    """No code, only searches, small and large; and a short press is never lost in one of them."""
    card = Card(mode, "scan-none", song="drawer.flac")
    photo(card, 0, None, 3, 0)
    photo(card, 1, None, 4, 0)
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    way_in(t).wait(700).shot("nothing").key(A, 120).shot("asked")
    # The first large picture comes three seconds after the camera's start: X changes the camera around then.
    presses = 10
    for i in range(presses):
        t.wait(140 + 5*i).key(X, 24).shot(f"side{i}")
    t.key(B, 60).key(B, 60).key(B, 80).shot("player")
    gap = finish(card, "none", t, 300)
    button = [np.asarray(Image.open(card.out / f"{n}.png").convert("RGB").crop((132, 192 + 98, 246, 192 + 140))).astype(int)
              for n in ["asked"] + [f"side{i}" for i in range(presses)]]
    for i in range(presses):
        assert abs(button[i] - button[i + 1]).max() > 60, f"press {i} was lost"
        assert i == 0 or abs(button[i - 1] - button[i + 1]).max() == 0, i
    assert not (card.root / "Drawer").exists() or not notes(card)
    print(f"{mode} scan none PASS: nothing found, {presses} of {presses} short presses seen during the searches, {summary(card, t)}, longest low level {gap} samples")


def picture(mode):
    """Codes in saved pictures: a large JPEG, a small PNG, and one without a code that B gives up."""
    card = Card(mode, "scan-picture", song="drawer.flac")
    photo(card, 0, None, 3, 0)
    folder = card.root / "0Codes"
    folder.mkdir()
    rng = np.random.default_rng(12)
    m = make_codes.encode([(4, CARD.encode())], 1, 2, 18)
    a = make_codes.shoot(rng, m, 1600, 1200, 10, angle=6, tilt=14, turn=40, blur=.2, noise=4, light=.3, scene=True, contrast=(40, 220))
    Image.fromarray(a).convert("RGB").save(folder / "a.jpg", quality=85)
    m = make_codes.encode([(4, SONG.encode())], 1, 2, 1)
    Image.fromarray(make_codes.shoot(rng, m, 400, 300, 5, angle=-4, tilt=5, turn=0, noise=2)).convert("RGB").save(folder / "b.png")
    Image.fromarray(np.clip(make_codes.surroundings(rng, 1600, 1200), 0, 255).astype(np.uint8)).convert("RGB").save(folder / "c.jpg", quality=85)
    t = Tour(330)
    t.press(100, Y)
    t.press(120, DOWN)          # past the folder, to the song
    t.press(140, A)
    way_in(t).wait(120).tap(128, 165, 60).shot("picks").key(A, 60).shot("folder")
    # B leads from a result to the camera; the list opens again in the same folder.
    t.key(A, 60).shot("reading").wait(840).shot("jpeg").tap(60, 50, 60).shot("jpeg-saved").key(B, 90).tap(128, 165, 60).shot("picks-again")
    t.key(DOWN, 10).key(A, 300).shot("png").tap(60, 70, 60).shot("png-saved").key(B, 90).tap(128, 165, 60)
    t.key(DOWN, 10).key(DOWN, 10).shot("before").key(A, 20).key(B, 60).shot("given-up").key(A, 1000).shot("nothing")
    t.key(B, 60).key(B, 60).key(B, 60).key(B, 60).key(B, 80).shot("player")
    gap = finish(card, "picture", t, 300)
    got = notes(card)
    def lower(name):
        return np.asarray(Image.open(card.out / f"{name}.png").convert("RGB").crop((0, 192, 256, 384))).astype(int)
    assert abs(lower("before") - lower("given-up")).max() == 0          # B stops, and does nothing else
    assert len(got) == 2 and sum(x.strip() == SONG for x in got) == 1 and sum("김하늘" in x and "BEGIN" not in x for x in got) == 1, got
    print(f"{mode} scan picture PASS: a contact from a JPEG of 1600 x 1200, a text from a PNG, one given up, {summary(card, t)}, longest low level {gap} samples")


if __name__ == "__main__":
    make_stress("drawer.flac", SECONDS)
    tours = {"note": note, "far": far, "none": none, "picture": picture}
    names = [n for n in sys.argv[3:] if n in tours] or list(tours)
    cards = [n for n in sys.argv[3:] if n in ("sd", "slot")] or ["sd", "slot"]
    with ThreadPoolExecutor(4) as pool:
        for done in [pool.submit(tours[n], c) for n in names for c in cards]:
            done.result()
