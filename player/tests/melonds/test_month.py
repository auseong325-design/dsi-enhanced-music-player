#!/usr/bin/env python3
"""The page of the month on the emulated DSi while a 24-bit 96 kHz FLAC plays.
The month is full, 500 songs heard twice: the song that plays is counted all
the same. A page that was on its way to the trash when the power went is put
together again."""
import re
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor

from test_drawer import Tour, home, summary
from test_rom import A, B, DOWN, Y, Card, make_stress

ME = "1a2b3c4d"
MINUTES = 14189400      # some hours before the clock of this test


def record(path, text):
    data = text.encode()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"#DSM1 %08X %08X\n" % (len(data), zlib.crc32(data)) + data)


def read(path):
    head, data = path.read_bytes().split(b"\n", 1)
    size, crc = (int(x, 16) for x in head.split()[1:])
    assert len(data) == size and zlib.crc32(data) == crc, path
    return data.decode()


def month(mode):
    card = Card(mode, "month", song="month.flac")
    (card.path / "clock.txt").write_text("2026 12 23 21\n")
    record(card.data / "heard.dat", f"heard=1\non=1\nme={ME}\n")
    record(card.data / "heard/2026-12.dat", "#heard 1 2026-12\n" + "".join(
        f"{ME}\t2\t00000003\t{MINUTES - i}\t200\t0\tmusic/{i:03}.mp3\tSong {i}\tSomebody\n" for i in range(500)))
    drawer = card.root / "Drawer"
    for folder in ("2026-12", "Trash"):
        (drawer / folder).mkdir(parents=True)
    (drawer / "Trash/1205-2010.png").write_bytes(b"not a picture")
    (drawer / "2026-12/1205-2010.txt").write_text("its words", encoding="utf8")
    (drawer / "Trash/month.ini").write_text("[1205-2010.png]\nkind=diary\ndate=2026-12-05 20:10\ntitle=Paper Boats\nfrom=2026-12/1205-2010.png\ndeleted=2026-12-23 20:00\n")
    (drawer / "2026-12/1206-0900.txt.dsold").write_text("before", encoding="utf8")
    (drawer / "2026-12/1206-0900.txt.dsnew").write_text("after", encoding="utf8")
    t = Tour(330)
    t.press(100, Y)
    t.press(130, DOWN)      # the folder of the drawer is first in the list
    t.press(160, A)
    home(t).shot("home")
    # More than 30 seconds of the song, then the page: the tools, the month.
    t.wait(1700)
    t.tap(226, 180, 30).shot("tools").tap(190, 126, 200).shot("month")
    t.key(B, 90).key(B, 90).shot("player").key(Y, 30).key(Y, 30)
    at = len(t.frames)
    t.wait(375)
    t.log_playback(at + 40)
    card.run("month", t, t.shots)
    rows = read(card.data / "heard/2026-12.dat").splitlines()[1:]
    own = [r.split("\t") for r in rows if "A.flac" in r]
    assert len(rows) == 500 and len(own) == 1 and own[0][:2] == [ME, "1"], (len(rows), own)
    names = sorted(p.relative_to(drawer).as_posix() for p in drawer.rglob("*") if p.is_file() and "Mixtapes" not in p.parts)
    assert names == ["2026-12/1206-0900.txt", "Trash/1205-2010.png", "Trash/1205-2010.txt", "Trash/month.ini"], names
    assert (drawer / names[0]).read_text() == "after" and (drawer / names[2]).read_text() == "its words"
    assert re.search(r"^title=Paper Boats$", (drawer / names[3]).read_text(), re.M)
    gap = max(card.signal(f, f + 330, [601, 1103]) for f in range(300, len(t.frames) - 340, 300))
    print(f"{mode} month PASS: a full month counts the new song, half a page in the trash is whole again, {summary(card, t)}, longest low level {gap} samples")


if __name__ == "__main__":
    make_stress("month.flac", 64)
    cards = [n for n in sys.argv[3:] if n in ("sd", "slot")] or ["sd", "slot"]
    with ThreadPoolExecutor(2) as pool:
        for done in [pool.submit(month, c) for c in cards]:
            done.result()
