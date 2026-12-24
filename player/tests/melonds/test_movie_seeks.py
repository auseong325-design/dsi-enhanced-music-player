#!/usr/bin/env python3
"""Verify 10 s jumps with a stereo tone that changes halfway through each movie."""
import shutil
import subprocess
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

from make_movie_extras import AAC, H264_BASE
from test_rom import (A, B, DOWN, LEFT, RIGHT, X, Y, Card, Sequence, log_after_viewer,
                      make_song)

SONG = "jump.flac"
BEFORE, AFTER, MUSIC = [733, 1169], [1303, 1607], [601, 1103]
VP8 = ["-c:v", "libvpx", "-b:v", "180k", "-g", "12", "-auto-alt-ref", "0"]
CASES = {
    "opus.webm": VP8 + ["-c:a", "libopus", "-ar", "48000", "-b:a", "96k"],
    "vorbis.webm": VP8 + ["-c:a", "libvorbis", "-q:a", "3"],
    "transport.ts": H264_BASE + ["-c:a", "aac", "-b:a", "96k"],
    "asp.avi": ["-c:v", "mpeg4", "-bf", "2", "-g", "60", "-q:v", "4", "-vtag", "XVID",
                "-c:a", "libmp3lame", "-b:a", "128k"],
    "timed.mp4": H264_BASE + AAC + ["-vf", r"select=mod(n+1\,5)", "-fps_mode", "passthrough"],
}


def encode(name):
    left, right = [f"0.20*sin(2*PI*if(lt(t\\,11)\\,{a}\\,{b})*t)" for a, b in zip(BEFORE, AFTER)]
    subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error",
                    "-f", "lavfi", "-i", "testsrc2=size=160x120:rate=12:duration=22",
                    "-f", "lavfi", "-i", f"aevalsrc={left}|{right}:s=44100:d=22",
                    "-map", "0:v:0", "-map", "1:a:0", *CASES[name], "-threads:v", "1",
                    "-map_metadata", "-1", "-fflags", "+bitexact", name], check=True)


def check(mode, src, video_only):
    tag = "jump-" + ("silent" if video_only else src.stem)
    card = Card(mode, tag, song=SONG)
    target = card.root / ("B" + src.suffix)
    shutil.copyfile(src, target)
    s = Sequence(1550)
    keys = [(120, A), (182, B), (213, Y), (240, DOWN)]
    if video_only:
        # The two-column X menu puts Video only at the start of row 3.
        keys.extend([(265, X), (292, DOWN), (320, DOWN), (355, A)])
    else:
        keys.append((355, A))
    keys.extend([(565, RIGHT), (785, LEFT), (985, A), (1060, X), (1250, B)])
    for when, key in keys:
        s.press(when, key, 2 if when >= 565 else 8)
    log_after_viewer(s)
    shots = {256: "list", 525: "first", 760: "jump", 967: "backward",
             1034: "pause", 1210: "replay", 1480: "return"}
    card.run("seek", s, shots)
    assert src.read_bytes() == target.read_bytes(), tag
    screen = {k: np.asarray(Image.open(card.out / f"{k}.png")) for k in shots.values()}
    assert np.array_equal(screen["list"][192:], screen["return"][192:]), tag
    assert np.count_nonzero((screen["jump"][:192] != screen["replay"][:192]).any(axis=2)) > 1800
    progress = {k: np.count_nonzero((screen[k][270, 8:248] != screen[k][270, 236]).any(axis=1))
                for k in ("first", "jump", "backward", "replay")}
    # The 240-pixel bar crosses its midpoint at the tone change (11 s).
    # The return jump leaves us well past the first scene but before the midpoint.
    assert 10 < progress["first"] < 50 and 135 < progress["jump"] < 198, progress
    assert 60 < progress["backward"] < 118 and 9 < progress["replay"] < 48, progress
    card.signal(180, 335, MUSIC)
    if video_only:
        card.silence(445, 1240)
    else:
        for first, last, tone in ((463, 550, BEFORE), (684, 771, AFTER), (897, 973, BEFORE),
                                  (1161, 1242, BEFORE)):
            card.signal(first, last, tone)
        card.silence(1010, 1055)
    card.signal(1330, 1530, MUSIC)
    stack = min(row["stack_free_bytes"] for row in card.diagnostic())
    print(f"{mode} {tag} PASS +10, -10, pause, restart, "
          f"{'video only' if video_only else 'stereo verified'}, music restored, stack {stack}", flush=True)


def continuous(mode):
    """Do not let the stereo decoder starve dependent VP8 frames."""
    src = Path("opus.webm")
    card = Card(mode, "continuous-opus", song=SONG)
    movie = card.root / "B.webm"
    shutil.copyfile(src, movie)
    seq = Sequence(2100)
    for when, key in ((120, A), (182, B), (213, Y), (240, DOWN), (265, A), (1775, B)):
        seq.press(when, key, 7)
    burst = range(350, 1580, 3)
    log_after_viewer(seq)
    card.run("movie", seq, {256: "list", 403: "first", 950: "middle", 1370: "late",
                            1730: "end", 1920: "return"}, capture=burst)
    assert movie.read_bytes() == src.read_bytes()
    # Uniformly sample the top screen at ~20 Hz, above the 12 Hz source.
    # Count distinct pictures, not VBlanks or repeated frames.
    seen = set()
    for when in burst:
        raw = card.path / f"shot-{when}.raw"
        seen.add(zlib.crc32(raw.read_bytes()[:256*192*4]))
        raw.unlink()
    seconds = (card.frames[burst[-1]] - card.frames[burst[0]]) / 48000
    assert seconds*12*0.90 <= len(seen) <= seconds*12 + 3, (mode, seconds, len(seen))
    card.signal(405, 895, BEFORE)
    card.signal(1040, 1515, AFTER)
    pcm = card.pcm[card.frames[400]:card.frames[1515]].astype(np.int32)
    loud = np.flatnonzero(abs(pcm).max(axis=1) > 100)
    gap = np.diff(np.r_[-1, loud, len(pcm)]).max() - 1
    assert gap < 24, (mode, gap)
    card.silence(1700, 1755)
    card.signal(1870, 2055, MUSIC)
    stack = min(row["stack_free_bytes"] for row in card.diagnostic())
    print(f"{mode} VP8 + stereo Opus PASS: {len(seen)} distinct pictures in {seconds:.3f}s, "
          f"max gap {gap} samples, music restored, stack {stack}", flush=True)


if __name__ == "__main__":
    make_song(SONG, 96000, 55, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "탐색 시험")
    device = sys.argv[3] if len(sys.argv) > 3 else "both"
    if sys.argv[4:]:
        CASES = {k: v for k, v in CASES.items() if k in sys.argv[4:]}
    for filename in CASES:
        encode(filename)
    for route in (("sd", "slot") if device == "both" else (device,)):
        for filename in CASES:
            check(route, Path(filename), False)
        if "opus.webm" in CASES:
            check(route, Path("opus.webm"), True)
            continuous(route)
