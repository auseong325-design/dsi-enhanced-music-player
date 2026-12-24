#!/usr/bin/env python3
"""Direct movie playback of the extra container and codec formats in melonDS.

Run it like test_rom.py, from a stage folder that holds ``run`` and
``dsi_music.nds``, with PYTHONPATH covering player/tests/melonds,
player/tests and scripts:

    python3 test_movie_formats.py ARTIFACTS_MUSIC spu [sd|slot|both] [clip ...]

The third argument defaults to both cards, and without names all clips
run. Every clip comes from make_movie_extras.py (two seconds of testsrc2,
a 601 Hz mono tone when the clip has sound) and is generated in a temporary
folder for every run;
nothing from .local is needed.

For every clip, with a 911 / 1103 Hz FLAC playing beforehand:

- the generated clip matches its codec, size and 2 s frame count, and the
  copy on the emulated card is byte-identical after the run;
- the top screen shows at least 80 % of the source pictures in order
  for about two seconds and holds the last one. Each displayed picture
  is checked against a separate FFmpeg decode. Variable rate clips must
  keep their presentation gaps.
- a sounding clip plays 601 Hz on both channels, identical, without a gap
  over 0.5 ms; a silent clip, or unsupported audio, is digital silence;
- B returns to the same file list and the paused music resumes on both
  channels for 30 s without a gap, and the exported music diagnostics show
  no underrun, late refill, I/O error or stack shortage.

avc_ac3.mp4 (AC-3 sound), wide_aac.mp4 and mp4v_mp3.avi (480x272) do not
open with A. The music must keep playing after that refusal; X, Force play
then plays them, the first one without sound. Scaling 480x272 to 256x146 on
ARM9 can drop pictures in melonDS, so these clips keep time and sound but
only need half of their pictures.
"""
import hashlib
import shutil
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

import make_movie_extras as extras
from test_rom import A, B, DOWN, OUTPUT, RIGHT, X, Y, Card, Sequence, log_after_viewer, make_song

SONG = "movie-formats.flac"
MUSIC = [911, 1103]
TONE = [601, 601]
# clip, needs Force play, has sound the player decodes
CLIPS = [
    ("vp8.webm", False, False),
    ("vp8opus.webm", False, True),
    ("vp8vorb.webm", False, True),
    ("avc_vorb.mkv", False, True),
    ("vfr.mp4", False, True),
    ("vfr.mkv", False, True),
    ("vfr.flv", False, True),
    ("m2mb.mpg", False, True),
    ("noaud.h264", False, False),
    ("avc_aac.ts", False, True),
    ("avc_mp3.mts", False, True),
    ("raw420.y4m", False, False),
    ("m1v_mp2.ts", False, True),
    ("avc_aac.m2ts", False, True),
    ("asp_mp3.avi", False, True),
    ("mp4v_aac.mp4", False, True),
    ("div3_mp3.avi", False, True),
    ("h263_aac.3gp", False, True),
    ("avc_ac3.mp4", True, False),   # AC-3 is not decoded: silent fallback
    ("wide_aac.mp4", True, True),   # 480x272 is above the normal limit
    ("mp4v_mp3.avi", True, True),   # the same size with MPEG-4 Part 2
]
SCREEN = 256 * 192 * 4
LISTEN = 1800  # 30 s of music after returning to the list
SHARE = {"wide_aac.mp4": 0.5, "mp4v_mp3.avi": 0.5}  # distinct pictures required, default 0.8


def generate(folder):
    global CLIPS
    CLIPS = [c for c in CLIPS if not sys.argv[4:] or c[0] in sys.argv[4:]]
    wanted = {name for name, _, _ in CLIPS}
    specs = {c[0]: c for c in extras.CLIPS if c[0] in wanted}
    assert specs.keys() == wanted, wanted - specs.keys()
    assert extras.SECONDS == 2
    with (OUTPUT / "make_movie_extras.log").open("w") as log:
        stdout, sys.stdout = sys.stdout, log
        try:
            for name, _, _ in CLIPS:
                extras.make(str(folder), specs[name])
            ok = all([extras.check(str(folder), specs[name]) for name, _, _ in CLIPS])
        finally:
            sys.stdout = stdout
    assert ok, "fixture mismatch, see make_movie_extras.log"
    return {name: specs[name][2] for name, _, _ in CLIPS}  # frame rate


def sequence(forced):
    s = Sequence(1)
    # Play the first track (A.flac), back to the list, cursor to B.
    keys = [(120, A), (182, B), (213, Y), (240, DOWN), (265, A)]
    if forced:
        # Plain A refuses the clip and keeps the music. The X menu is a
        # two-column grid: Now playing, Open queue / Open file, Force play.
        keys += [(300, X), (330, DOWN), (360, RIGHT), (390, A)]
    opened = keys[-1][0]
    back = opened + 300
    keys.append((back, B))
    s.frames = [[0, 0, -1, -1, 0] for _ in range(back + 40 + LISTEN)]
    for frame, key in keys:
        s.press(frame, key, 9)
    log_after_viewer(s)
    return s, opened, back


def picture(card, frame):
    raw = (card.path / f"shot-{frame}.raw").read_bytes()
    return Image.frombytes("RGB", (256, 384), raw, "raw", "BGRX")


def source_frames(source, width, height):
    """Decode the input separately, then sample the visible region at LCD resolution."""
    # WebM contains whole packets. A second elementary stream parser in
    # FFmpeg 8.0.1 reports an empty Opus header when flushing after EOF.
    flags = ["-fflags", "+noparse+nofillin"] if source.suffix == ".webm" else []
    out = subprocess.check_output([
        "ffmpeg", "-loglevel", "error", "-xerror", "-nostdin", "-threads", "1", *flags, "-i", str(source),
        "-map", "0:v:0", "-an", "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"])
    frames = np.frombuffer(out, np.uint8).reshape(-1, height, width, 3)
    # The suite includes native sizes and forced widescreen 480x272.
    w, h = (256, 146) if width > 256 else (width, height)
    ys = (2 * np.arange(h) + 1) * height // (2 * h)
    xs = (2 * np.arange(w) + 1) * width // (2 * w)
    return frames[:, ys[:, None], xs, :].astype(np.int16)


def displayed(card, burst, source, fps):
    # Loading spinners and blank scanout changes aren't decoded pictures.
    # Match every distinct displayed frame to an independent reference.
    width, height = next(c[1] for c in extras.CLIPS if c[0] == source.name)
    ref = source_frames(source, width, height)
    count, h, w, _ = ref.shape
    top, left = (192 - h) // 2, (256 - w) // 2
    times = [f for f in range(2 * fps) if not extras.is_vfr(source.name) or f not in extras.VFR_DROP]
    assert count == len(times), (source.name, count)
    previous = None
    shown, ids, error = [], [], 0
    for frame in burst:
        raw = (card.path / f"shot-{frame}.raw").read_bytes()[:SCREEN]
        key = zlib.crc32(raw)
        if key == previous:
            continue
        previous = key
        lcd = np.frombuffer(raw, np.uint8).reshape(192, 256, 4)[:, :, 2::-1]
        if lcd[0].any() or not lcd.any():
            assert not shown, (source.name, frame, "lost video")
            continue
        crop = lcd[top:top+h, left:left+w]
        mae = np.mean(np.abs(ref - crop), axis=(1, 2, 3))
        index = int(mae.argmin())
        error = max(error, mae[index])
        assert error < 12, (source.name, frame, index, error)
        if ids and ids[-1] == index:
            continue
        assert not ids or ids[-1] < index, (source.name, frame, ids, index)
        shown.append(frame)
        ids.append(index)
    assert shown, (source.name, "no picture")
    if extras.is_vfr(source.name):
        # Check that skipped source frames leave a full extra interval on
        # screen. A fixed-rate schedule with the same duration fails this.
        tick = np.asarray([times[k] for k in ids]) * (60 / fps)
        drift = (np.asarray(shown) - shown[0]) - (tick - tick[0])
        assert max(abs(drift)) <= 2.1, (source.name, drift)
    return shown[0], shown[-1], len(shown), count, error


def play(mode, folder, name, forced, sound, fps):
    tag = "mf-" + name.replace(".", "-").replace("_", "")
    card = Card(mode, tag, song=SONG)
    source = folder / name
    digest = hashlib.sha256(source.read_bytes()).hexdigest()
    dest = card.root / ("B" + source.suffix)
    shutil.copyfile(source, dest)
    s, opened, back = sequence(forced)
    burst = range(opened - 5, back)
    shots = {257: "files", back + 30: "back"}
    card.run("movie", s, shots, capture=burst)
    assert hashlib.sha256(dest.read_bytes()).hexdigest() == digest, (name, "card copy changed")

    first, last, unique, count, error = displayed(card, burst, source, fps)
    # The first new picture follows A within a third of a second, and the
    # pictures keep changing for the clip's two seconds at its own rate.
    assert opened < first <= opened + 20, (name, "start", first - opened)
    span = last - first
    assert 100 <= span <= 125, (name, "duration in VBlanks", span)
    assert unique >= max(10, int(SHARE.get(name, 0.8) * count)), (name, "unique pictures", unique, fps)
    middle = picture(card, (first + last) // 2)
    ending = picture(card, back - 2)
    middle.save(card.out / "middle.png")
    ending.save(card.out / "ending.png")
    colours = len(middle.crop((0, 0, 256, 192)).getcolors(256 * 192))
    assert colours > 100, (name, "flat picture", colours)
    for frame in burst:
        if frame not in shots:
            (card.path / f"shot-{frame}.raw").unlink()

    # The end screen holds still until B; B restores the same list.
    files = np.asarray(Image.open(card.out / "files.png"))
    after = np.asarray(Image.open(card.out / "back.png"))
    assert np.array_equal(files[192:], after[192:]), (name, "list after B")
    assert not np.array_equal(np.asarray(ending)[:192], files[:192]), (name, "end screen")

    gaps = [card.signal(140, 296 if forced else opened - 3, MUSIC)]
    if forced:
        gaps.append(card.signal(275, opened - 3, MUSIC))  # refused, music on
    if sound:
        gaps.append(card.signal(first + 15, last - 3, TONE))
        pcm = card.pcm[card.frames[first + 15]:card.frames[last - 3]]
        assert np.array_equal(pcm[:, 0], pcm[:, 1]), (name, "mono tone differs per channel")
        card.silence(last + 15, back)
    else:
        card.silence(first + 3, back)
    gaps.append(card.signal(back + 20, back + 20 + LISTEN, MUSIC))
    rows = card.diagnostic()
    stack = min(r["stack_free_bytes"] for r in rows)
    for image in ("card.img", "slot.img", "slot.img.idx"):  # kept only after a failure
        (card.path / image).unlink(missing_ok=True)
    sound_text = "601 Hz L=R" if sound else "silent"
    print(f"{mode} {name} PASS: {'Force play, ' if forced else ''}{unique}/{count} pictures over "
          f"{span} VBlanks, max RGB MAE {error:.2f}, {sound_text}, list restored, music 30 s, max gap {max(gaps)} samples, "
          f"{len(rows)} music intervals, stack {stack} B free", flush=True)


if __name__ == "__main__":
    device = sys.argv[3] if len(sys.argv) > 3 else "both"
    devices = {"sd": ("sd",), "slot": ("slot",), "both": ("sd", "slot")}.get(device)
    if devices is None or len(sys.argv) < 3:
        sys.exit(__doc__)
    if not Path(SONG).exists():
        make_song(SONG, 48000, 90, "0.36*sin(2*PI*911*t)", "0.24*sin(2*PI*1103*t)", "영상 형식")
    with tempfile.TemporaryDirectory(prefix="dsimusic-movies.") as tmp:
        folder = Path(tmp)
        rates = generate(folder)
        for mode in devices:
            for name, forced, sound in CLIPS:
                play(mode, folder, name, forced, sound, rates[name])
    print(f"movie formats PASS: {len(CLIPS)} clips x {len(devices)} card(s)")
