#!/usr/bin/env python3
"""Repeat the WebM and TS samples over MP3 and 24/96 FLAC on both cards."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile

from test_reading import differ, frame
from test_rom import A, B, DOWN, SOURCE, Y, Card, Sequence, log_after_viewer, make_song
from test_samples import MUSIC, RESUME_LIMIT, VERSION, music_frame, resume_delay

FIRST, STEP, BACK = 360, 345, 204
REPEATS = 7


def repeat(mode, song, clips):
    ext = song.suffix[1:]
    card = Card(mode, "cycles-" + ext, song=song)
    if ext == "mp3":
        (card.root / "A.flac").rename(card.root / "A.mp3")
    for name, data in clips.items():
        (card.root / name).write_bytes(data)
    inputs = {p: sha256(p.read_bytes()).digest() for p in card.root.iterdir() if p.is_file()}
    starts = [FIRST + i * STEP for i in range(REPEATS * len(clips))]
    seq = Sequence(starts[-1] + STEP + 400)
    for f, key in [(108, Y), (154, A), (232, B), (290, DOWN), (starts[REPEATS]-50, DOWN)]:
        seq.press(f, key, 6)
    shots = []
    for at in starts:
        seq.press(at, A, 7)
        seq.press(at + BACK, B, 6)
        shots.extend((at + 98, at + 186))
    log_after_viewer(seq)
    card.run("repeat", seq, {}, capture=shots)
    gaps, waits = [], []
    for i, at in enumerate(starts):
        a = frame(card, at + 98, f"{i:02d}-playing")
        b = frame(card, at + 186)
        assert differ(a[:192], b[:192]) > 300, (mode, ext, i, "stationary movie")
        gaps.append(card.signal(at + 90, at + 189, [601, 1103]))
        assert not music_frame(card, at + BACK - 1), (mode, ext, i, "early return")
        wait = resume_delay(card, at + BACK)
        assert wait and wait <= RESUME_LIMIT, (mode, ext, i, wait)
        waits.append(wait)
        gaps.append(card.signal(at + BACK + 25, at + BACK + 126, MUSIC))
    for path, digest in inputs.items():
        assert sha256(path.read_bytes()).digest() == digest, path
    rows = card.diagnostic()
    stack = min(r["stack_free_bytes"] for r in rows)
    print(f"{mode} {ext} {len(starts)} movie returns PASS: {min(waits)}..{max(waits)} VBlanks, "
          f"max low signal {max(gaps)} samples, {len(rows)} music intervals, stack {stack} B free",
          flush=True)


if __name__ == "__main__":
    archive = SOURCE / f"DSi-Music-{VERSION}-Samples.zip"
    expected = archive.with_suffix(".zip.sha256").read_text(encoding="ascii").split()
    assert expected == [sha256(archive.read_bytes()).hexdigest(), archive.name]
    with ZipFile(archive) as z:
        clips = {"B.webm": z.read("DSi Music Samples/13 출항.webm"),
                 "C.ts": z.read("DSi Music Samples/14 항로.ts")}
    for suffix, rate in (("mp3", 44100), ("flac", 96000)):
        song = Path(f"source.{suffix}")
        make_song(song, rate, 90, "0.36*sin(2*PI*911*t)", "0.24*sin(2*PI*1103*t)", "복귀 반복")
        for device in ("sd", "slot"):
            repeat(device, song, clips)
