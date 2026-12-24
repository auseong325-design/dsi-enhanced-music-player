#!/usr/bin/env python3
"""Exercise the built homebrew in melonDS, with disposable synthetic media."""
from concurrent.futures import ProcessPoolExecutor
from contextlib import redirect_stdout
import fcntl
import hashlib
from io import StringIO
import math
import os
import shutil
import struct
import subprocess
import sys
import wave
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

from analyze_log import display_windows, parse

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L, X, Y = (1 << n for n in range(12))
LOUDER, SOFTER = 1 << 12, 1 << 13      # the volume buttons on the side
HERE = Path.cwd()
SOURCE = Path(sys.argv[1]).resolve()
TEST_MODE = sys.argv[2] if len(sys.argv) > 2 else None
OUTPUT = HERE / "results"
OUTPUT.mkdir(exist_ok=True)
ROM = HERE / "dsi_music.nds"
THEMES = sorted((Path(__file__).resolve().parents[2] / "tools/themes.txt").read_text().splitlines())
STRESS_SECONDS = 112


def once(path, make):
    """Shared input of cases that run together: the first one makes it."""
    with open(HERE / "inputs.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if not Path(path).exists():
            make()


def make_song(name, hz, duration, left, right, title):
    dst = Path(name)
    codec = (["libmp3lame", "-b:a", "320k"] if dst.suffix == ".mp3" else
             ["flac", "-sample_fmt", "s32", "-compression_level", "8"])
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-nostdin", "-f", "lavfi", "-i",
                    f"aevalsrc={left}|{right}:s={hz}:d={duration}", "-c:a", *codec,
                    "-metadata", "artist=DSi Music", "-metadata", f"title={title}", str(dst)],
                   check=True)


def make_stress(name, duration):
    make_song(name, 96000, duration,
              "0.36*sin(2*PI*601*t)+0.07*sin(2*PI*6971*t)+0.04*sin(2*PI*14767*t)",
              "0.24*sin(2*PI*1103*t)+0.13*sin(2*PI*3397*t)+0.05*sin(2*PI*11291*t)",
              "FLAC 24/96 EQ")


def fixtures():
    make_song("A.mp3", 44100, 14, "0.45*sin(2*PI*997*t)", "0.32*sin(2*PI*1499*t)", "첫 곡 MP3")
    make_song("B.flac", 96000, 14, "0.36*sin(2*PI*601*t)", "0.24*sin(2*PI*1103*t)", "두 번째 FLAC")
    make_stress("stress.flac", STRESS_SECONDS)


class Sequence:
    def __init__(self, n):
        self.frames = [[0, 0, -1, -1, 0] for _ in range(n)]

    def press(self, frame, buttons, count=5):
        for i in range(frame, frame + count):
            self.frames[i][0] = buttons

    def touch(self, frame, x, y, count=5):
        for i in range(frame, frame + count):
            self.frames[i][2:4] = [x, y]

    def lid(self, frame, count):
        for i in range(frame, frame + count):
            self.frames[i][1] = 1

    def log_playback(self, frame):
        for n, key in enumerate((X, DOWN, RIGHT, A)):
            self.press(frame + 30*n, key)


def receipt(file):
    raw = file.read_bytes()
    first, body = raw.split(b"\n", 1)
    magic, length, crc = first.split()
    assert magic == b"#DSM1" and int(length, 16) == len(body), file
    assert int(crc, 16) == zlib.crc32(body), file
    return body


class Card:
    def __init__(self, mode, test, *, song=None):
        self.mode = mode
        self.label = "fat" if mode == "slot" else "sd"
        self.path = HERE / f"{test}-{mode}"
        self.out = OUTPUT / self.path.name
        self.root = self.path / "sd"
        self.data = self.root / "_dsimusic"
        self.out.mkdir()
        self.data.mkdir(parents=True)
        shutil.copyfile(ROM, self.path / "dsi_music.nds")
        for name in THEMES:
            target = self.data / "themes" / name
            target.mkdir(parents=True)
            for file in ("theme.ini", "theme.pak"):
                shutil.copyfile(SOURCE / "themes" / name / file, target / file)
        if song:
            shutil.copyfile(song, self.root / "A.flac")
        else:
            for song in ("A.mp3", "B.flac"):
                shutil.copyfile(song, self.root / song)
            self.crc = f"{zlib.crc32(Path('A.mp3').read_bytes()):08X}"
            (self.root / "CRC32.txt").write_text(f"{self.crc}  A.mp3\n")
            (self.root / "A.lrc").write_text(
                "[00:00.00]첫 번째 줄\n[00:01.00]DSi Music\n[00:02.20]가사와 재생 시각\n"
                "[00:04.00]좌우 채널 확인\n[00:06.00]마지막 줄\n", encoding="utf8")

    def run(self, label, sequence, shots, *, capture=(), limit=300):
        with (self.path / "sequence.txt").open("w") as f:
            for i, row in enumerate(sequence.frames):
                row[4] = int(i in shots or i in capture)
                print(*row, file=f)
        # Interpreting the Teak core during the 98 s stress clip takes
        # about 275 s on the reference host, before any host contention.
        timeout = 900 if TEST_MODE == "teak-dma" and label == "stress" else limit
        with (self.out / f"{label}.log").open("wb") as log:
            subprocess.run([HERE / "run", self.mode], cwd=self.path, timeout=timeout, check=True,
                           stdout=log, stderr=log)
        # Only the temporary copy in the emulated cartridge is DLDI-patched.
        assert (self.path / "dsi_music.nds").read_bytes() == ROM.read_bytes()
        self.frames = np.loadtxt(self.path / "frames.txt", dtype=np.int64)
        self.pcm = np.fromfile(self.path / "out.s16", "<i2").reshape(-1, 2)
        assert len(self.frames) == len(sequence.frames) and len(self.pcm) == self.frames[-1]
        assert np.all((np.diff(self.frames) >= 798) & (np.diff(self.frames) <= 806))
        for frame, name in shots.items():
            raw = (self.path / f"shot-{frame}.raw").read_bytes()
            img = Image.frombytes("RGB", (256, 384), raw, "raw", "BGRX")
            img.save(self.out / f"{name}.png")
            if name.startswith("usb-"):
                for y in (0,192):
                    colors=img.crop((0,y,256,y+192)).getcolors(65536)
                    assert len(colors)>=4 and sum(n for n, _ in colors)-max(n for n,_ in colors)>900,name
            elif name.startswith("reader-"):
                # Page backgrounds and bitmap glyphs may use only two colours.
                # Check real ink coverage on the top display and bottom controls.
                pixels = np.asarray(img)
                assert np.count_nonzero((pixels[18:192] != pixels[18, 0]).any(axis=-1)) > 350, name
                if "upright" not in name:
                    assert len(img.crop((0, 342, 256, 384)).getcolors(65536)) > 12, name
            elif name.startswith("saver-"):
                assert len(img.crop((0,0,256,192)).getcolors(65536)) >= 4, name
                assert img.getpixel((128, 300)) == (0, 0, 0), name
            elif name in ("closed", "closed-idle"):
                assert img.getpixel((128, 100)) == (255, 255, 255)
                assert img.getpixel((128, 300)) == (0, 0, 0)
            else:
                for y in (0, 192):
                    colors = len(img.crop((0, y, 256, y+192)).getcolors(65536))
                    assert colors >= (5 if name in ('read', 'menu') and y else 13), name

    def signal(self, start, end, freq):
        a = self.pcm[self.frames[start]:self.frames[end]].astype(np.int32)
        assert len(a) >= 48000
        # The two intentionally different frequencies detect swapped, duplicated,
        # muted or wrong-track channels even when the diagnostic text looks OK.
        n = len(a)
        spectrum = np.fft.rfft(a * np.hanning(n)[:, None], axis=0)
        measured = abs(spectrum).argmax(axis=0) * (48000 / n)
        assert np.max(abs(measured - freq)) < 1, (measured, freq)
        assert 1000 < abs(a).max() < 30000
        # Test vectors have continuous non-silent sinusoids. Reject a gap
        # exceeding half a millisecond, including either boundary.
        loud = np.flatnonzero(abs(a).max(axis=1) > 100)
        gap = np.diff(np.r_[-1, loud, n]).max() - 1
        assert gap < 24, gap
        return gap

    def silence(self, first, last):
        a = self.pcm[self.frames[first]:self.frames[last]].astype(np.int32)
        assert abs(a).max() < 16, abs(a).max()

    def config(self):
        return dict(x.split("=", 1) for x in receipt(self.root / "_dsimusic.cfg").decode().splitlines())

    def diagnostic(self):
        report = self.data / "Play-0001.csv"
        rows = parse(report.read_bytes())
        shutil.copyfile(report, self.out / report.name)
        assert all(r["source"] == self.label for r in rows)
        if TEST_MODE is not None:
            expected = "unified" if TEST_MODE == "spu" else TEST_MODE.split("-")[0]
            assert all(r["build"] == expected for r in rows)
        for key in ("underruns", "late", "io_errors", "bad_frames", "clipped"):
            assert not any(r[key] for r in rows), key
        assert min(r["stack_free_bytes"] for r in rows) >= 1024
        return rows


def log_after_viewer(s):
    # Return to Now Playing and export the music diagnostics. The DTCM
    # watermark covers the preceding decoder, page loads and seek handlers.
    base = len(s.frames)
    s.frames.extend([[0, 0, -1, -1, 0] for _ in range(375)])
    s.touch(base, 32, 12)
    s.press(base+50, Y)
    s.press(base+90, Y)
    s.log_playback(base+160)


def report_viewer(card):
    rows = card.diagnostic()
    free = min(r["stack_free_bytes"] for r in rows)
    print(f"{card.path.name} watermark PASS: {free} bytes free, {len(rows)} music intervals")


def media_viewer(mode):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from view_fixtures import fixtures as view_fixtures
    folder = HERE / "viewer-inputs"

    def make():
        folder.mkdir()
        view_fixtures(folder)
    once(folder, make)
    card = Card(mode, "viewer", song="stress.flac")
    clip = "compact.avi" if mode == "slot" else "clip.avi"
    copied = {"B.md": "notes.md", "C.avi": clip, "D.dspg": "book.dspg"}
    for dest, src in copied.items():
        shutil.copyfile(folder / src, card.root / dest)
    s = Sequence(1250)
    for f, key in [(120,A), (182,B), (213,Y), (240,DOWN), (265,A), (312,X),
                   (365,B), (398,DOWN), (421,A), (570,A), (630,A), (730,B),
                   (780,DOWN), (810,A), (900,X), (980,DOWN), (1025,R), (1125,B)]:
        s.press(f, key, 9)
    shots = {225: "files", 295: "reader-md", 342: "reader-large", 463: "video",
             517: "video2", 612: "paused", 715: "ended", 775: "return",
             887: "reader-page", 967: "reader-zoom", 1018: "reader-pan",
             1112: "reader-next", 1180: "after"}
    log_after_viewer(s)
    burst = range(470, 551)
    card.run("viewer", s, shots, capture=burst)
    # Stepping through consecutive VBlanks catches a partial clear that
    # isolated screenshots can miss. The control strip must remain stable
    # while the clock and seek bar above it change.
    strip = previous = None
    changes = 0
    for frame in burst:
        raw = (card.path / f"shot-{frame}.raw").read_bytes()
        current = raw[(192+95)*256*4:(192+182)*256*4]
        if strip is None:
            strip = current
        assert current == strip, (mode, clip, "control flicker", frame)
        top = raw[:192*256*4]
        changes += int(previous is not None and top != previous)
        previous = top
    assert 15 <= changes <= 22, (mode, clip, "motion", changes)
    print(f"{mode} video controls PASS: {len(burst)} stable captures, {changes} picture changes")
    report_viewer(card)
    for dest, src in copied.items():
        assert (folder / src).read_bytes() == (card.root / dest).read_bytes()
    card.signal(180, 405, [601, 1103])
    card.signal(470, 545, [330, 330])
    card.silence(587, 625)
    card.signal(770, 1120, [601, 1103])
    def image(name):
        return np.asarray(Image.open(card.out / f"{name}.png"))[:192]
    for before, after in [("reader-md","reader-large"), ("video","video2"),
                          ("reader-page","reader-zoom"), ("reader-zoom","reader-pan"),
                          ("reader-pan","reader-next")]:
        assert np.count_nonzero((image(before) != image(after)).any(axis=-1)) > 500, after
    assert len(np.unique(image("video").reshape(-1,3),axis=0)) > 100
    print(f"{mode} viewer PASS: read-only Markdown, zoom, {clip}, PCM clock, pause, return, DSPG pan and next")


def native_media(mode):
    # Same DSi binary and sound path with a real MP4 index, AAC, a small
    # font map, and an image-only PDF sheet. No PC sidecar files on card.
    source = HERE / "viewer-inputs"
    card = Card(mode, "native", song="stress.flac")
    files = {"B.mp4": "native.mp4", "C.pdf": "native.pdf"}
    for dst, src in files.items():
        shutil.copyfile(source / src, card.root / dst)
    s = Sequence(2150)
    for f, key in [(120,A), (182,B), (213,Y), (240,DOWN), (265,A),
                   (433,RIGHT), (565,A), (630,X), (730,B), (835,DOWN),
                   (870,A), (1030,X), (1100,Y), (1170,R), (1660,X),
                   (1730,DOWN), (1810,L), (1980,B)]:
        s.press(f, key, 9)
    shots = {360: "h264", 535: "jump", 610: "pause", 710: "replay", 810: "return",
             1000: "reader-text", 1075: "reader-large", 1140: "reader-dark",
             1290: "reader-loading", 1620: "reader-scan", 1710: "reader-zoom",
             1790: "reader-pan", 1950: "reader-back", 2070: "after"}
    log_after_viewer(s)
    card.run("native", s, shots)
    report_viewer(card)
    for dst, src in files.items():
        assert (card.root / dst).read_bytes() == (source / src).read_bytes()
    card.signal(310, 420, [733, 1169])
    card.signal(478, 552, [733, 1169])
    card.silence(588, 625)
    card.signal(810, 1950, [601, 1103])
    def pixels(name):
        return np.asarray(Image.open(card.out / f"{name}.png"))
    for a, b in [("h264","jump"), ("pause","replay"), ("reader-text","reader-large"),
                 ("reader-large","reader-dark"), ("reader-dark","reader-scan"),
                 ("reader-scan","reader-zoom"), ("reader-zoom","reader-pan")]:
        assert np.count_nonzero((pixels(a)[:192]!=pixels(b)[:192]).any(axis=2))>300, b
    loading = (pixels("reader-loading") != pixels("reader-dark")).any(axis=2)
    assert np.count_nonzero(loading[76:116, 50:206]) > 3000
    loading[76:116, 50:206] = False
    assert not loading.any()  # Keep the old page while reading the next one.
    # Above 2/3 of the 240 px bar at +10 seconds, below 1/3 after X.
    bar=pixels("jump")[270,8:248]
    assert np.count_nonzero((bar[12:160]!=bar[228]).any(axis=1))>120
    assert np.count_nonzero((pixels("replay")[270,8:248]!=bar[228]).any(axis=1))<80
    print(f"{mode} native PASS: H.264 Baseline and stereo AAC-LC, +10 s, restart, read-only PDF text and scan")


def movie_transport(mode, ext):
    source = HERE / "viewer-inputs" / f"native.{ext}"
    card = Card(mode, ext, song="stress.flac")
    dst = card.root / f"B.{ext}"
    shutil.copyfile(source, dst)
    s = Sequence(945)
    for f, key in [(120,A), (182,B), (213,Y), (240,DOWN), (265,A), (433,RIGHT),
                   (565,A), (630,X), (756,B)]:
        s.press(f, key, 9)
    log_after_viewer(s)
    card.run(ext, s, {256: "files", 360: "video", 535: "jump", 610: "pause", 710: "replay", 905: "back"})
    report_viewer(card)
    assert dst.read_bytes() == source.read_bytes()
    card.signal(330, 420, [733, 1169])
    card.signal(495, 555, [733, 1169])
    card.silence(588, 625)
    card.signal(690, 755, [733, 1169])
    card.signal(840, 936, [601, 1103])
    jump, replay = [np.asarray(Image.open(card.out / f"{n}.png")) for n in ("jump", "replay")]
    assert np.count_nonzero((jump[:192] != replay[:192]).any(axis=2)) > 2000
    assert np.count_nonzero((jump[270,20:168] != jump[270,236]).any(axis=1)) > 120
    assert np.count_nonzero((replay[270,8:248] != jump[270,236]).any(axis=1)) < 80
    print(f"{mode} {ext} PASS: stereo sound, +10 s, pause, restart and return to 24/96 FLAC")


def cancel_document(mode):
    card = Card(mode, "cancel", song="stress.flac")
    source = HERE / "viewer-inputs"
    # Reverse the pages without altering xref offsets so the first page
    # is a slow full-size JPEG. Cancel during decode, then open Markdown.
    pdf = (source / "native.pdf").read_bytes().replace(b"[3 0 R 7 0 R]", b"[7 0 R 3 0 R]")
    dst = card.root / "B.pdf"
    dst.write_bytes(pdf)
    shutil.copyfile(source / "notes.md", card.root / "C.md")
    s = Sequence(880)
    for f, key in [(120,A), (182,B), (213,Y), (240,DOWN), (265,A), (424,B),
                   (575,DOWN), (620,A), (756,B)]:
        s.press(f, key, 9)
    log_after_viewer(s)
    card.run("cancel", s, {400: "loading", 518: "cancel", 705: "reader-text", 855: "back"})
    assert dst.read_bytes() == pdf
    report_viewer(card)
    card.signal(186, 850, [601, 1103])
    images = [np.asarray(Image.open(card.out / (name+".png"))) for name in ("loading", "cancel", "reader-text")]
    a, b, c = images
    assert np.count_nonzero((a[76:116,50:206] != b[76:116,50:206]).any(axis=2)) > 3000
    assert np.array_equal(a[220:], b[220:])
    assert np.count_nonzero((b[:192] != c[:192]).any(axis=2)) > 10000
    print(f"{mode} cancel PASS: interrupted a full-page JPEG, music continuous, next document readable")


def transport(mode):
    card = Card(mode, "transport")
    s = Sequence(1740)
    # Listen, favorite, lyrics, diagnostics, spectrum, next, lock, press A
    # while locked, unlock, lid, settings, EQ preset and CSV export.
    s.touch(204, 12, 29)
    s.lid(920, 130)
    # This test also opens the log menu after end-of-track and checks digital
    # silence. Disable UI sounds explicitly. preferences() exercises Idle.
    s.touch(1140, 104, 106)
    s.touch(1160, 116, 152)
    for f, key in [(120, A), (260, Y), (336, Y), (440, Y), (545, R), (775, A),
                   (1120, START), (1190, X), (1250, B), (1280, B), (1390, Y),
                   (1430, Y), (1470, Y)]:
        s.press(f, key)
    for f in (690, 815):
        s.press(f, SELECT, 70)
    s.log_playback(1530)
    card.run("play", s, {100: "folder", 222: "favorite", 302: "lyrics", 388: "diagnostics",
                         500: "mp3-spectrum", 656: "flac-spectrum", 795: "locked", 1020: "closed",
                         1100: "open", 1213: "eq", 1670: "saved"})
    card.signal(180, 524, [997, 1499])
    card.signal(625, 1350, [601, 1103])
    card.silence(1510, 1700)
    assert card.config()["effects"] == "0"
    assert receipt(card.data / "favorites.dat") and receipt(card.data / "recent.dat")
    rows = card.diagnostic()
    assert len(rows) >= 20
    assert {r["top_view"] for r in rows} == {0, 1, 2, 3}
    assert any(r["codec"] == "mp3" and r["rate_hz"] == 44100 for r in rows)
    assert any(r["codec"] == "flac" and r["rate_hz"] == 96000 and r["bits"] == 24 and r["eq"]
               for r in rows)
    assert any(not r["visible"] and r["state"] == 1 for r in rows)
    print(f"{mode} transport PASS: MP3 L997/R1499, FLAC L601/R1103, lid, lock, EQ, "
          f"{len(rows)} windows, min stack {min(r['stack_free_bytes'] for r in rows)} B")


def restart(mode):
    card = Card(mode, "restart")
    s = Sequence(980)
    # Use the X menu's read check, export, play and pause to save a resume point.
    for f, key in [(100, X), (128, DOWN), (154, DOWN), (180, RIGHT), (206, A),
                   (480, X), (560, A), (805, A)]:
        s.press(f, key)
    card.run("first", s, {390: "read", 740: "player", 930: "paused"})
    card.signal(605, 790, [997, 1499])
    card.silence(860, 965)
    report = card.data / "Read-0001.txt"
    text = report.read_text()
    assert text.count(f"{card.crc}  OK") == 4 and "All reads match PC" in text
    shutil.copyfile(report, card.out / report.name)
    config = card.config()
    assert config["path"] == f"{card.label}:/A.mp3" and 3200 < int(config["pos_ms"]) < 4500
    # Start another emulator process on the same saved card. Search with the
    # touchscreen initial ㄷ (keycap 12, pressed on release), then choose the
    # single result using A.
    s = Sequence(1070)
    for f, key in [(150, A), (316, B), (370, X), (400, DOWN), (426, DOWN),
                   (453, DOWN), (480, A), (633, Y), (758, START), (822, A)]:
        s.press(f, key)
    s.touch(550, 100, 176)
    s.touch(699, 65, 89)
    card.run("second", s, {123: "resume", 600: "library", 743: "search",
                            796: "result", 970: "selected"})
    card.silence(60, 149)
    card.signal(175, 790, [997, 1499])
    card.signal(895, 1050, [601, 1103])
    assert receipt(card.data / "library.dat") and receipt(card.data / "queue.dat")
    config2 = card.config()
    assert config2["path"] == f"{card.label}:/B.flac" and int(config2["queue_crc"])
    print(f"{mode} restart PASS: 4 CRC matches {card.crc}, saved at {config['pos_ms']} ms, "
          "paused, scan, Hangul search, one FLAC result")


def m4a_music(mode):
    # AAC in an audio-only MP4 can place moov before or after mdat.
    card = Card(mode, "m4a")
    for name in ("A.mp3", "B.flac", "A.lrc", "CRC32.txt"):
        (card.root / name).unlink()
    folder = card.root / "music" / "D"
    folder.mkdir(parents=True)
    for name, rate, left, right, flags in [
        ("A.m4a", 48000, 601, 1103, []),
        ("B.M4A", 44100, 997, 1499, ["-movflags", "+faststart"]),
    ]:
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                        f"aevalsrc=0.25*sin(2*PI*{left}*t)|0.2*sin(2*PI*{right}*t):s={rate}:d=14",
                        "-c:a", "aac", "-b:a", "128k", *flags, str(folder / name)], check=True)
        (folder / ("._" + name)).write_bytes(bytes(4096))
    s = Sequence(1460)
    for frame in (125, 190, 270):
        s.press(frame, A)
    s.press(610, R)
    s.touch(970, 92, 10)
    s.touch(1030, 92, 10)
    card.run("m4a", s, {230: "folder", 525: "first", 890: "second", 1390: "library"})
    card.signal(365, 590, [601, 1103])
    card.signal(715, 940, [997, 1499])
    catalog = receipt(card.data / "library.dat").lower()
    assert catalog.count(b".m4a") == 2 and b"/._" not in catalog
    print(f"{mode} M4A PASS: AAC-LC 48/44.1 kHz, track change, catalog, AppleDouble ignored")


def codec_songs(mode):
    """The songs that the DS player is tested with, one after the other."""
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "ntr/tests"))
    from test_codecs import generated
    card = Card(mode, "codecs")
    for name in ("A.mp3", "B.flac", "A.lrc", "CRC32.txt"):
        (card.root / name).unlink()
    songs = generated(card.path / "made")
    (card.root / "M").mkdir()
    for file, _ in songs.values():
        shutil.copy(file, card.root / "M" / file.name)
    each = 190
    s = Sequence(200 + each * (len(songs) + 1))
    s.press(125, A)
    s.press(190, A)
    for i in range(1, len(songs)):
        s.press(190 + each * i, R)
    order = sorted(songs, key=str.lower)
    card.run("queue", s, {}, capture=[190 + each * i + 180 for i in range(len(order))])
    for i, name in enumerate(order):
        end = 190 + each * (i + 1)
        image = Image.frombytes("RGB", (256, 384), (card.path / f"shot-{end - 10}.raw").read_bytes(), "raw", "BGRX")
        image.save(card.out / f"{i:02} {name}.png")
        hz = songs[name][1]
        try:
            if hz:
                card.signal(end - 75, end - 5, [hz, hz])
            else:
                a = card.pcm[card.frames[end - 75]:card.frames[end - 5]].astype(np.int32)
                assert np.sqrt(np.mean(a ** 2.0)) > 20, "silence"
        except AssertionError as e:
            raise AssertionError(f"{name}: {e}") from e
    print(f"{mode} codecs PASS: {len(order)} songs")


def long_seek(mode):
    """A song that is played into the void up to the target: a notice, then the song goes on."""
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "formats"))
    import test_gsf as gba
    card = Card(mode, "seek")
    for name in ("A.mp3", "B.flac", "A.lrc", "CRC32.txt"):
        (card.root / name).unlink()
    gba.WORK = card.path
    # Work without an end, so that no time can be skipped
    busy = gba.assemble(gba.START + gba.PSG_ON + """
    mov r0, #0
    strh r0, [r12, #0x60]
    ldr r0, =0xf080
    strh r0, [r12, #0x62]
    ldr r0, =0x86d6
    strh r0, [r12, #0x64]
1:  add r1, r1, r2, lsl #3
    eor r2, r2, r1
    b 1b
""")
    (card.root / "A busy.gsf").write_bytes(gba.psf(
        0x22, struct.pack("<III", 0x08000000, 0x08000000, len(busy)) + busy, "length=1000\nfade=0"))
    s = Sequence(1100)
    s.press(125, A)
    s.touch(400, 128, 47)
    card.run("long", s, {395: "before", 460: "wait", 1090: "after"})
    card.silence(460, 480)
    print(f"{mode} long seek PASS")


def empty_songs(mode):
    """KSS and HES do not say how many songs they hold: numbers without one are over soon."""
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "formats"))
    import test_gme as gme
    card = Card(mode, "holes")
    for name in ("A.mp3", "B.flac", "A.lrc", "CRC32.txt"):
        (card.root / name).unlink()
    none = gme.song(9)
    (card.root / "A.kss").write_bytes(gme.kss([none, none, gme.song(9, (1, gme.psg(440))), none]))
    (card.root / "B.hes").write_bytes(gme.hes([none, gme.song(9, (1, gme.huc(660)))]))
    s = Sequence(900)
    s.press(125, A)
    s.press(500, B)
    s.press(540, DOWN)
    s.press(580, A)
    card.run("numbers", s, {380: "kss", 880: "hes"})
    card.signal(330, 480, [440, 440])
    card.signal(780, 890, [662, 662])       # The nearest that the chip can
    print(f"{mode} empty songs PASS")


def first_library(mode):
    # A card that was never scanned. Opening the search is enough to find the
    # music. The next run finds a song copied to the card in the meantime.
    card = Card(mode, "library")
    (card.root / "Album").mkdir()
    shutil.move(card.root / "B.flac", card.root / "Album" / "B.flac")
    s = Sequence(760)
    s.touch(90, 92, 10)         # the library tab
    s.press(240, Y)
    s.touch(300, 65, 89)        # the initial of "두 번째 FLAC"
    s.press(370, START)
    s.press(430, A)
    card.run("empty", s, {94: "opened", 225: "filled", 345: "search", 410: "result", 700: "playing"})
    card.signal(520, 740, [601, 1103])
    first = receipt(card.data / "library.dat")
    assert first.count(b"/Album/B.flac") == 1 and first.count(b"/A.mp3") == 1
    once("later.flac", lambda: make_song("later.flac", 48000, 14, "0.30*sin(2*PI*433*t)", "0.20*sin(2*PI*877*t)",
                                         "나중에 넣은 곡"))
    shutil.copyfile("later.flac", card.root / "Album" / "later.flac")
    s = Sequence(760)
    s.touch(90, 92, 10)         # from the player to the files, then the library
    s.touch(130, 92, 10)
    s.press(240, Y)
    s.touch(300, 40, 116)       # the initial of "나중에 넣은 곡"
    s.press(370, START)
    s.press(430, A)
    card.run("later", s, {225: "updated", 345: "search-later", 410: "result-later", 700: "playing-later"})
    card.signal(520, 740, [433, 877])
    second = receipt(card.data / "library.dat")
    assert second.count(b"/Album/later.flac") == 1 and second.count(b"/Album/B.flac") == 1
    print(f"{mode} first library PASS: search finds a song without a manual scan, a new file appears in the next run")


def playlist_names(mode):
    # A typed playlist name that FAT resolves to an existing file is refused.
    # The PC-made file stays byte-identical and the corrected name is a new
    # file. Slot: English keys, "sum 1" against "SUM 1.m3u8" (FAT ignores
    # letter case). SD: Hangul, the identical name.
    english = mode == "slot"
    once("names.flac", lambda: make_song("names.flac", 44100, 31, "0.15*sin(2*PI*997*t)", "0.10*sin(2*PI*1499*t)",
                                         "Summer"))
    card = Card(mode, "names", song="names.flac")
    titles = ["Summer Wave", "Summer Train", "Sounds of Summer"] if english else ["여름 소풍", "여름밤 라디오", "너의 여름"]
    for letter, title in zip("ABC", titles):
        subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-y", "-i", "names.flac", "-c:a", "copy",
                        "-metadata", "title=" + title, str(card.root / f"{letter}.flac")], check=True)
    songs = {p: hashlib.sha256(p.read_bytes()).hexdigest() for p in card.root.glob("*.flac")}
    cfg = (f"theme_id={'soda' if english else 'folder'}\nenglish={int(english)}\n"
           "volume=-6\nheadroom=1\nidle=0\neffects=0\n").encode()
    (card.root / "_dsimusic.cfg").write_bytes(f"#DSM1 {len(cfg):08X} {zlib.crc32(cfg):08X}\n".encode() + cfg)
    theirs = b"#EXTM3U\n#Original user playlist\nkeep.mp3\n"
    original = card.data / ("SUM 1.m3u8" if english else "여름 1.m3u8")
    original.write_bytes(theirs)
    created = "sum 2.m3u8" if english else "여름 2.m3u8"
    # Library, scan, search by stylus, queue the matches, then Save M3U8.
    s = Sequence(1560)
    for f, key in [(90, X), (123, UP), (157, A), (400, Y), (591, START), (675, A),
                   (923, X), (962, DOWN), (994, DOWN), (1035, RIGHT), (1070, A)]:
        s.press(f, key)
    s.touch(245, 97, 176)
    word = [(40, 116), (165, 89), (202, 144)] if english else [(65, 116), (165, 89), (90, 116), (202, 144), (15, 116)]
    for n, key in enumerate(word):
        s.touch(470 + 17*n, *key)
    s.touch(848, 160, 10)
    for n, key in enumerate(word):
        s.touch(1140 + 15*n, *key)
    s.touch(1222, 113, 173)     # space
    s.touch(1234, 15, 64)       # 1
    s.touch(1266, 226, 173)     # save: the name is taken and stays on the keyboard
    s.press(1340, Y)            # erase the 1
    s.touch(1370, 40, 64)       # 2
    s.touch(1410, 226, 173)     # save
    card.run("names", s, {452: "all-songs", 578: "matches", 632: "details", 1310: "taken", 1500: "renamed"})
    lists = sorted(p.name for p in card.data.rglob("*.m3u8"))
    assert original.read_bytes() == theirs, (lists, original.read_bytes()[:60])
    assert lists == sorted([original.name, created]), lists
    text = (card.data / created).read_text("utf-8-sig")
    paths = sorted(line for line in text.splitlines() if line and not line.startswith("#"))
    assert paths == [f"{card.label}:/{letter}.flac" for letter in "ABC"] and text.count("#EXTINF:") == 3, text
    assert not list(card.data.rglob("*.tmp")) and not list(card.data.rglob("*.part"))
    for file, digest in songs.items():
        assert hashlib.sha256(file.read_bytes()).hexdigest() == digest, file
    gap = card.signal(758, 1500, [997, 1499])
    print(f"{mode} playlist names PASS: existing {original.name} kept byte-identical, typed duplicate refused, "
          f"{created} saved with 3 tracks, audio gap {gap} samples")


def pack_image(name, entry, with_alpha=False):
    pack = (SOURCE / "themes" / name / "theme.pak").read_bytes()
    assert pack[:4] == b"DPAK"
    for i in range(int.from_bytes(pack[4:8], "little")):
        base = 8 + 40 * i
        if pack[base:base+24].split(b"\0", 1)[0].decode() != entry:
            continue
        width, height = np.frombuffer(pack, dtype="<u2", count=2, offset=base+28)
        offset = int.from_bytes(pack[base+36:base+40], "little")
        image = np.frombuffer(pack, dtype="<u2", count=int(width) * height, offset=offset)
        rgb = (image.reshape(height, width, 1) >> [0, 5, 10]) & 31
        if with_alpha:
            alpha = np.full((height, width), 255, dtype=np.uint8)
            if pack[base+32]:
                pos = offset + image.nbytes
                alpha = np.frombuffer(pack, dtype=np.uint8, count=image.size, offset=pos).reshape(height, width)
            return rgb, alpha
        return rgb
    raise AssertionError((name, entry))


def check_setting_tabs(name, settings, chrome):
    # The sequence leaves Display selected in both languages. Recreate
    # the 60-pixel button and ARM9's five-bit blend, outside the label.
    y, x = np.indices((20, 60))
    rim = (y < 2) | (y >= 18) | (x < 4) | (x >= 56)
    cols = np.r_[:27, [27]*6, 27:54]
    for i in range(4):
        part = "seg54_on" if i == 1 else "seg54_off"
        image, alpha = pack_image(name, part, with_alpha=True)
        actual = settings[26:46, 2+i*64:62+i*64]
        bg = chrome[26:46, 2+i*64:62+i*64]
        k = (alpha[:, cols, None].astype(np.int32) * 33) >> 8
        expected = (image[:, cols] * k + bg * (32-k)) >> 5
        assert np.array_equal(actual[rim], expected[rim]), ("settings tab", name, i)


def check_menu(name, menu, selected=0, count=8):
    # Wide 119px controls retain the left/right edges of the 58px
    # transport keys. Compare the complete outline including alpha.
    chrome = pack_image(name, "bot_settings")
    rows, cols = np.indices((32, 119))
    edge = (rows < 5) | (rows >= 26) | (cols < 3) | (cols >= 116)
    expanded = np.r_[:29, [29]*61, 29:58]
    for i in range(count):
        image, alpha = pack_image(name, "btn4_on" if i == selected else "btn4_off", with_alpha=True)
        x, y = 6 + 125*(i % 2), 30 + 40*(i // 2)
        k = (alpha[:, expanded, None].astype(np.int32)*33) >> 8
        back = chrome[y:y+32, x:x+119]
        expected = (image[:, expanded]*k + back*(32-k)) >> 5
        actual = menu[y:y+32, x:x+119]
        assert np.array_equal(actual[edge], expected[edge]), ("X menu button", name, i)
    assert np.array_equal(menu[22:, :5], chrome[22:, :5]), ("menu border", name)


def context_menus(mode):
    """Exercise the common renderer with four- and eight-item menus.

    LEFT from the first item turns to the page of the drawer."""
    card = Card(mode, "contexts", song="B.flac")
    doc = card.root / "B.md"
    original = "# 문서\n\n본문".encode()
    doc.write_bytes(original)
    seq = Sequence(965)
    for frame, key in [(120, X), (162, UP), (210, A), (251, X), (294, RIGHT), (338, A),
                       (380, DOWN), (417, X), (454, LEFT), (491, B), (533, UP), (578, A),
                       (649, X), (693, A), (749, X), (797, DOWN), (836, B), (875, B), (924, X)]:
        seq.press(frame, key)
    card.run("contexts", seq, {155: "files", 200: "move", 282: "library", 323: "libfiles",
                              446: "docmenu", 484: "second", 680: "player", 778: "edit",
                              822: "moveitem", 951: "return"})
    for caption, selected, count in (("files", 0, 8), ("move", 6, 8), ("library", 0, 8),
                                     ("libfiles", 1, 8), ("docmenu", 0, 4), ("second", 1, 8),
                                     ("player", 0, 8), ("edit", 0, 8), ("moveitem", 2, 8),
                                     ("return", 0, 8)):
        screen = np.asarray(Image.open(card.out / f"{caption}.png"))
        check_menu("crystal", screen[192:] >> 3, selected, count)
    assert doc.read_bytes() == original
    card.signal(620, 914, [601, 1103])
    print(f"{mode} X menu PASS: files, library, document (4), player, queue, cursor and audio")


def check_theme_frames(path, ids):
    for i, name in enumerate(ids):
        slot = i % 9
        if not slot:
            both = np.asarray(Image.open(path / (f"grid{i//9+1}.png" if i else "grid.png"))) >> 3
            grid = both[192:]
            # D-pad focus starts on Crystal. Going from the last tile of a
            # page to a shorter next page clamps to the last theme.
            selected = min(i + 8, len(ids) - 1) if i else ids.index("crystal")
            tile = selected % 9
            tx, ty = 6 + tile % 3 * 84, 30 + tile // 3 * 46
            preview = grid[ty:ty+32, tx:tx+32].repeat(2, axis=0).repeat(2, axis=1)
            assert np.array_equal(both[28:92, 24:88], preview), ("chooser sample", ids[selected])
        screen = np.asarray(Image.open(path / (name + ".png")))[192:] >> 3
        # Button strip excludes the changing play/pause overlay in the middle.
        actual = screen[75:137]
        expected = pack_image(name, "bot_play")[75:137]
        mask = np.ones(actual.shape[:2], dtype=bool)
        mask[:, 116:140] = False
        x, y = 6 + slot % 3 * 84, 30 + slot // 3 * 46
        original = pack_image(name, "cover_note")
        thumb = (original.reshape(32, 2, 32, 2, 3).sum(axis=(1, 3)) + 2) // 4
        assert np.array_equal(actual[mask], expected[mask]), ("button strip", name)
        assert np.array_equal(grid[y:y+32, x:x+32], thumb), ("thumbnail", name)

        # Fonts, sliders and the current lyric legitimately cover part of the
        # matching background. Require the uncovered pixels, not a PNG hash.
        for suffix, part, base, minimum in (("eq", "bot_eq", 192, .77),
                                            ("lyrics", "top_lyrics", 0, .84)):
            raw = np.asarray(Image.open(path / f"{name}-{suffix}.png")) >> 3
            chrome = pack_image(name, part)
            match = (raw[base+23:base+192] == chrome[23:]).all(axis=2).mean()
            assert match > minimum, (name, suffix, match)
        # Five 28-pixel setting rows replace the eight 21-pixel rows.
        # Compare every exposed separator and the margins pixel-for-pixel.
        settings = np.asarray(Image.open(path / f"{name}-settings.png"))[192:] >> 3
        chrome = pack_image(name, "bot_settings")
        check_setting_tabs(name, settings, chrome)
        if TEST_MODE == "spu":
            check_menu(name, np.asarray(Image.open(path / f"{name}-menu.png"))[192:] >> 3)
        gaps = np.array([y for y in range(47, 192) if y >= 186 or (y-49) % 28 in (0,1,2,25,26,27)])
        assert np.array_equal(settings[gaps], chrome[gaps]), ("settings rows", name)
        assert np.array_equal(settings[47:, :3], chrome[47:, :3]), ("settings margin", name)
        motion = [np.asarray(Image.open(path / f"{name}-motion{j}.png")) for j in range(1,7)]
        # Studio follows measured stereo peaks, which can be constant on this tone.
        if name != "studio":
            assert len({f[98:118,116:248].tobytes() for f in motion}) >= 2, ("motion",name)
        for frame in motion[1:]:
            assert np.array_equal(frame[24:98,:], motion[0][24:98,:]), ("art/metadata",name)
        meter = np.asarray(Image.open(path / f"{name}-spectrum.png")) >> 3
        ini = (SOURCE / "themes" / name / "theme.ini").read_text()
        palette = dict(line.split("=", 1) for line in ini.splitlines() if "=" in line)
        bg = np.frombuffer(bytes.fromhex(palette.get("scope_bg", "0a121e")), dtype=np.uint8) >> 3
        assert np.array_equal(meter[45, 3], bg)
        # More than the empty frequency grid and the two baselines.
        assert np.count_nonzero((meter[42:107, 9:247] != bg).any(axis=2)) > 1100
        assert np.count_nonzero((meter[127:171, 26:138] != bg).any(axis=2)) > 300


def themes(mode, english=False):
    scenario = "english" if english else "themes"
    card = Card(mode, scenario, song="stress.flac")
    ids = THEMES
    assert 9 < len(ids) <= 32  # more than one chooser page, at most MAX_SKINS (skin.c)
    shift = 150 if english else 0
    stride = 440 if TEST_MODE == "spu" else 424
    turns = (len(ids) - 1) // 9  # chooser pages turned with the stylus
    end = 240 + shift + stride*len(ids) + 60*turns
    # Use the same long, synthesized stereo test signal. Supply original
    # Korean metadata and LRC to check real text, including narrow panels.
    # The track starts near frame 150 and must outlast the tour: 112 s cover
    # 14 themes, a longer list gets a longer render of the same signal.
    seconds = math.ceil((end + 370 - 150 - shift) / 59.8261)
    source = "stress.flac"
    if seconds > STRESS_SECONDS:
        seconds += 2
        source = f"stress-{seconds}.flac"
        once(source, lambda: make_stress(source, seconds))
    else:
        seconds = STRESS_SECONDS
    subprocess.run(["ffmpeg", "-loglevel", "error", "-nostdin", "-y", "-i", source,
                    "-c:a", "copy", "-metadata", "title=여름의 주파수", "-metadata", "album=Summer Mix 2007",
                    str(card.root / "A.flac")], check=True)
    lines = ["창가에 걸린 파란 하늘", "가방 속의 작은 라디오", "두 정거장만 더 가면",
             "반짝이는 바다를 만나", "이어폰 한 쪽을 건네면", "같은 노래를 따라 불러",
             "너와 나의 여름 주파수", "이 순간을 간직할래"]
    (card.root / "A.lrc").write_text("".join(
        f"[{t//60:02}:{t%60:02}.00]{lines[t//2%len(lines)]}\n" for t in range(0, seconds, 2)),
        encoding="utf8")
    s = Sequence(end+370)
    if english:
        # Use the actual Korean-to-English shortcut. Keep the same tagged
        # Korean track, lyrics and view order throughout the second pass.
        for n, key in enumerate((START, X, X, A, START)):
            s.press(100 + n*30, key)
    s.press(100+shift, Y)
    s.press(150+shift, A)
    shots = {}
    for i, name in enumerate(ids):
        start = 240 + shift + stride*i + 60*((i - 1)//9 if i else 0)
        s.press(start, START)
        s.press(start + 26, X)
        s.press(start + 50, A)
        if not i:
            shots[start + 83] = "grid"
        elif i % 9 == 0:
            # The chooser opens on the page of the theme in use, the last
            # tile of the previous page.
            s.touch(start+92, 232, 175)
            start += 60
            shots[start+72] = f"grid{i//9+1}"
        s.touch(start + 92, 43 + 84 * (i % 3), 45 + 46 * (i % 9 // 3))
        shots[start + 128] = name + "-settings"
        s.touch(start + 146, 32, 34)  # sound tab
        s.touch(start + 168, 116, 152)
        shots[start + 196] = name + "-eq"
        s.press(start + 212, START)
        shots[start + 232] = name
        for j in range(1, 7):
            shots[start + 232 + j*6] = name + f"-motion{j}"
        s.press(start + 275, Y)
        shots[start + 300] = name + "-lyrics"
        s.press(start + 310, Y)
        s.press(start + 340, Y)
        shots[start + 380] = name + "-spectrum"
        s.press(start + 393, Y)
        if TEST_MODE == "spu":
            s.press(start + 407, X)
            shots[start + 423] = name + "-menu"
            s.press(start + 427, B)
    s.press(end + 12, Y)
    s.press(end + 42, Y)
    s.log_playback(end + 125)
    shots[end + 320] = "saved"
    card.run("pick", s, shots)
    check_theme_frames(card.out, ids)
    rows = card.diagnostic()
    assert len(rows) >= 60
    cfg = card.config()
    assert cfg["theme_id"] == ids[-1] and cfg["english"] == str(int(english))
    gap = max(card.signal(f, f + 320, [601, 1103]) for f in range(210 + shift, end - 245, 270))
    if english:
        for name in ids:
            ko = np.asarray(Image.open(OUTPUT / f"themes-{mode}" / f"{name}.png"))
            en = np.asarray(Image.open(card.out / f"{name}.png"))
            assert np.array_equal(ko[24:98, 116:248], en[24:98, 116:248]), ("metadata", name)
            assert np.count_nonzero(ko[194:210] != en[194:210]) > 200, ("tabs", name)
    # A fresh boot must restore the last selected pack even after an earlier
    # directory disappears. The old numeric index would now be out of range.
    (card.data / "themes" / ids[0]).rename(card.data / "removed")
    card.run("restore", Sequence(170), {140: "restored"})
    restored = np.asarray(Image.open(card.out / "restored.png"))[192:] >> 3
    still = pack_image(ids[-1], "bot_play")[75:137, :100]
    assert np.array_equal(restored[75:137, :100], still), "theme restore"
    print(f"{mode} {scenario} PASS: {len(ids)} x {6 if TEST_MODE == 'spu' else 5} views, exact thumbnails and button strips, ID restore, FLAC 24/96, "
          f"{len(rows)} windows, longest low level {gap} samples, "
          f"min stack {min(r['stack_free_bytes'] for r in rows)} B")


def cue_match(audio, encoded, music=False):
    from chimes import RATE, decode
    reference = np.array(decode(encoded), np.float64)
    samples = np.interp(np.arange(0, len(reference)-1, RATE/48000), np.arange(len(reference)), reference)
    actual = audio.astype(np.float64).mean(axis=1)
    size = 1 << (len(samples)+len(actual)-2).bit_length()
    a = np.fft.rfft(actual, size)
    b = np.fft.rfft(samples, size)
    if music:
        # The same six continuous sines are present before and after each
        # event. Omit only their bands when estimating the UI gain.
        freq = np.fft.rfftfreq(size, 1/48000)
        for f in (601, 6971, 14767, 1103, 3397, 11291):
            b[abs(freq-f) < 55] = 0
    corr = np.fft.irfft(a * np.conj(b), size)[:len(actual)-len(samples)+1].max()
    ref = np.fft.irfft(b, size)
    gain = corr / np.dot(ref, ref)
    similarity = corr / (np.linalg.norm(actual)*np.linalg.norm(ref)+1)
    return float(gain), float(similarity)


CHIME_EVENTS = [(0, "apply"), (31, "move"), (75, "open"), (117, "back")]


def tour_chimes(s, first):
    """From the open chooser, exercise all four actions in every theme."""
    s.touch(first, 40, 45)
    for i in range(len(THEMES)):
        start = first + 144*i
        if i:
            s.press(start, RIGHT)
        s.press(start+31, DOWN)
        s.press(start+53, UP)
        s.press(start+75, A)
        s.press(start+117, B)


def sound_test(mode):
    from chimes import bank
    sounds = bank()
    assert 0 < len(THEMES) <= 32
    card = Card(mode, "chimes")
    s = Sequence(224+144*len(THEMES)+72)
    s.press(120, START)
    s.press(150, X)
    s.press(180, A)
    s.press(202, RIGHT)  # Hear the highlighted theme without applying it
    tour_chimes(s, 224)
    card.run("sound",s,{})
    card.silence(60,114)
    card.silence(len(s.frames)-65,len(s.frames)-1)
    highlight = THEMES[(THEMES.index("crystal")+1) % len(THEMES)]
    signal = card.pcm[card.frames[201]:card.frames[222]]
    gain, score = cue_match(signal, sounds[highlight]["move"])
    assert .10 < gain < .14 and score > .96, (highlight, score, gain)
    scores = []
    for i,name in enumerate(THEMES):
        for f,event in CHIME_EVENTS:
            start=224+144*i+f
            data=card.pcm[card.frames[start-1]:card.frames[start+21]]
            assert np.array_equal(data[:,0],data[:,1]), (name,event)
            gain, similarity=cue_match(data,sounds[name][event])
            assert .10 < gain < .14 and similarity > .96, (name,event,similarity,gain)
            scores.append(similarity)
            # The offline gallery auditions actual samples from the ROM.
            # Trim only excess silence, retaining 5 ms of guard at each end.
            active = np.flatnonzero(np.abs(data[:,0].astype(int)) > 4)
            lo = max(0, active[0]-240)
            hi = min(len(data), active[-1]+241)
            with wave.open(str(card.out / f"{name}-{event}.wav"),"wb") as output:
                output.setparams((1,2,48000,0,"NONE","NONE"))
                output.writeframes(data[lo:hi,0].astype("<i2").tobytes())
    print(f"{mode} chimes PASS: {len(scores)} ROM clips, min correlation {min(scores):.4f}, equal L/R")


# Displaced VBlank boundaries tolerated between two runs of one sequence.
MIX_BOUNDARY_LIMIT = 8


def check_mix_clock(a, b, limit=MIX_BOUNDARY_LIMIT):
    """Indices of VBlank boundaries that differ by one sample between two runs.

    ReadOutput drains after a VBlank. As in display_load(), a sample can
    land on either side of the frame boundary. Only that is allowed: a
    boundary one sample early or late whose neighbours, before and after,
    agree again. Equal frame counts, first and final totals are required, so
    no PCM is added, removed or allowed to drift. Two neighbouring displaced
    boundaries, a larger step or more than `limit` of them fail.
    """
    a = np.asarray(a, dtype=np.int64)
    b = np.asarray(b, dtype=np.int64)
    assert a.ndim == b.ndim == 1 and a.shape == b.shape and len(a) >= 2, ("mix frame count", a.shape, b.shape)
    assert a[0] == b[0] and a[-1] == b[-1], ("mix length", int(a[0]), int(b[0]), int(a[-1]), int(b[-1]))
    delta = a - b
    moved = np.flatnonzero(delta)
    worst = int(np.abs(delta).max())
    assert worst <= 1, ("mix boundary beyond one sample", worst, moved[:8].tolist())
    # The ends agree, so every displaced boundary has two neighbours.
    adjacent = np.flatnonzero((delta[1:] != 0) & (delta[:-1] != 0))
    assert not len(adjacent), ("persistent sample offset", adjacent[:8].tolist())
    assert len(moved) <= limit, ("too many displaced boundaries", len(moved), limit, moved[:16].tolist())
    return moved


def check_mix_alignment(a, b, centres, cues, span=400):
    """The PCM itself is aligned sample for sample around each moved boundary.

    Lag 0 must fit at least as well as a shift of up to two samples. Without
    a cue in the window the two runs must be identical there.
    """
    assert a.shape == b.shape and cues.shape == a.shape[:1], (a.shape, b.shape, cues.shape)
    lags = (-2, -1, 1, 2)
    for centre in centres:
        lo, hi = int(centre) - span, int(centre) + span
        assert lo >= 2 and hi + 2 <= len(a), ("boundary too close to the end", centre)
        x = a[lo:hi].astype(np.int64)
        error = {lag: int(np.abs(x - b[lo + lag:hi + lag]).sum()) for lag in (0, *lags)}
        assert error[0] <= min(error[lag] for lag in lags), ("PCM shifted at boundary", centre, error)
        if not cues[lo:hi].any():
            assert error[0] == 0, ("PCM differs at boundary", centre, error[0])


def check_mix_rules():
    """Short synthetic cases for the boundary and alignment checks."""
    def rejected(check, *args, **kwargs):
        try:
            check(*args, **kwargs)
        except AssertionError:
            return True
        return False

    base = np.arange(0, 12 * 800 + 1, 800)
    one = base.copy()
    one[5] -= 1
    late = base.copy()
    late[5] += 1
    assert check_mix_clock(one, base).tolist() == [5] and check_mix_clock(base, late).tolist() == [5]
    assert check_mix_clock(base, base).tolist() == []
    spaced = base.copy()
    spaced[[2, 4, 6]] += 1
    assert check_mix_clock(spaced, base, limit=3).tolist() == [2, 4, 6]
    two = base.copy()
    two[5] += 2
    drift = base.copy()
    drift[5:7] -= 1                             # not restored at the next VBlank
    accumulated = base.copy()
    accumulated[5:] -= 1                        # also changes the final total
    longer = base.copy()
    longer[-1] += 1
    first = base.copy()
    first[0] += 1
    for case in (two, drift, accumulated, longer, first, base[:-1]):
        assert rejected(check_mix_clock, case, base), case.tolist()
    assert rejected(check_mix_clock, spaced, base, limit=2)

    t = np.arange(base[-1])
    pcm = np.stack([20000 * np.sin(t * 0.07), 15000 * np.sin(t * 0.11)], axis=1).astype(np.int16)
    quiet = np.zeros(len(pcm), dtype=bool)
    check_mix_alignment(pcm, pcm.copy(), [one[5]], quiet)
    cue = pcm.copy()
    cue[3600:4400] += (1500 * np.sin(t[3600:4400] * 0.5)).astype(np.int16)[:, None]
    marked = quiet.copy()
    marked[3600:4400] = True
    check_mix_alignment(cue, pcm, [4000], marked)
    assert rejected(check_mix_alignment, np.roll(pcm, 1, axis=0), pcm, [4000], quiet)
    assert rejected(check_mix_alignment, np.roll(cue, 1, axis=0), pcm, [4000], marked)
    assert rejected(check_mix_alignment, cue, pcm, [4000], quiet)   # a change outside a cue window


def mix_test(mode):
    # The ARM9 clipping counter only sees music. Check the final SPU mix
    # against a matching run whose effects are silent during playback.
    from chimes import bank
    check_mix_rules()
    first = 425
    end = first + 144*len(THEMES)
    cards = []
    for kind, x, level in (("audible", 235, "3"), ("silent", 146, "1")):
        card = Card(mode, kind, song="loud.flac")
        s = Sequence(end+530)
        for f, key in [(100, Y), (140, A), (270, START), (345, X), (380, A)]:
            s.press(f, key)
        s.touch(311, x, 106)
        tour_chimes(s, first)
        s.press(end+12, A)
        # Rapid changes restart the dedicated effects channel.
        for i in range(42):
            s.press(end+44+i*6, RIGHT if i%2 else LEFT, 3)
        s.press(end+320, B)
        s.press(end+348, START)
        card.run(kind, s, {341: "level", end+115: "burst", end+438: "after"})
        cfg = card.config()
        assert (cfg["headroom"], cfg["volume"], cfg["theme_id"], cfg["effects"]) == (
            "1", "0", THEMES[-1], level), cfg
        cards.append(card)
    active, quiet = cards
    moved = check_mix_clock(active.frames, quiet.frames)
    assert active.pcm.shape == quiet.pcm.shape and len(active.pcm) == active.frames[-1]
    frames = active.frames
    # Promote before subtracting so a clipped endpoint cannot wrap.
    residual = active.pcm.astype(np.int32) - quiet.pcm
    # All non-cue intervals have to match exactly throughout the tour, not
    # just at the end. Applying a pack can defer the chime while it loads.
    outside = np.ones(len(residual), dtype=bool)
    for f in (311, 345, 380, end+12, end+320, end+348, *(end+44+i*6 for i in range(42))):
        outside[frames[f-1]:frames[f+21]] = False
    for i in range(len(THEMES)):
        for offset in (0, 31, 53, 75, 117):
            f = first + 144*i + offset
            outside[frames[f-1]:frames[f + (28 if offset == 0 else 21)]] = False
    assert not np.any(residual[outside]), (mode, "PCM changed outside effect windows")
    # The sample that changed sides belongs to the same PCM position in both
    # runs: check the columns around it, including boundaries in cue windows.
    check_mix_alignment(active.pcm, quiet.pcm, frames[moved], ~outside)
    shown = ", ".join(f"VBlank {int(f)} {int(active.frames[f] - quiet.frames[f]):+d}" for f in moved)
    print(f"{mode} mix clock: {len(moved)} single-sample boundaries restored at the next VBlank"
          f"{' (' + shown + ')' if shown else ''}, {len(active.pcm)} stereo samples in both runs, "
          f"{outside.sum()} identical stereo samples outside cue windows")
    peak, mixed = [abs(c.pcm[frames[260]:].astype(np.int32)).max() for c in (quiet, active)]
    assert 28000 < peak < mixed < 32767, (peak, mixed)
    sounds = bank()
    scores = []
    for i, name in enumerate(THEMES):
        for offset, event in CHIME_EVENTS:
            f = first + 144*i + offset
            gain, score = cue_match(residual[frames[f-1]:frames[f+21]], sounds[name][event])
            assert .048 < gain < .07 and score > .96, (mode, name, event, gain, score)
            scores.append(score)
    tail = residual[frames[end+390]:]
    assert len(tail) >= 96000 and not np.any(tail)
    print(f"{mode} mix PASS: near-full-scale stereo, {len(scores)} effects and 42 rapid presses, "
          f"peaks {peak}/{mixed}, min correlation {min(scores):.4f}, {len(tail)} identical final frames")


def saver_styles(mode):
    card = Card(mode, "styles", song="stress.flac")
    s = Sequence(1790)
    s.press(120, A)
    s.press(220, START)
    s.touch(260, 90, 34)
    for f in (300, 334, 368):
        s.touch(f, 230, 175)
    shots = {390: "display", 1750: "awake"}
    for i, style in enumerate(("analog", "vinyl", "night", "cassette")):
        frame = 410 + i*300
        if i:
            s.touch(frame-45, 230, 175)
        s.touch(frame, 180, 175)
        shots[frame+55] = "saver-"+style
        shots[frame+148] = "saver-"+style+"-later"
        s.press(frame+205, A)
    s.press(1600, START)
    card.run("styles", s, shots)
    screens = []
    for style in ("analog", "vinyl", "night", "cassette"):
        first, second = [np.asarray(Image.open(card.out / f"saver-{style}{suffix}.png"))[:192]
                         for suffix in ("", "-later")]
        assert not np.array_equal(first, second), style
        assert all(np.any(first != other, axis=2).sum() > 8000 for other in screens)
        screens.append(first)
    assert card.config()["saver"] == "6"
    gap = max(card.signal(f, f+250, [601,1103]) for f in range(180,1500,250))
    ref = Card(mode, "styles-control", song="stress.flac")
    uninterrupted = Sequence(len(s.frames))
    uninterrupted.press(120, A)
    ref.run("continuous", uninterrupted, {})
    assert np.array_equal(ref.pcm, card.pcm), (mode, "saver previews changed stereo output")
    print(f"{mode} saver styles PASS: four moving designs, wake, saved Cassette, "
          f"longest gap {gap} samples, {len(ref.pcm)} identical stereo frames")


def preferences(mode, english=True):
    scenario = "preferences" if english else "preferences-ko"
    card = Card(mode, scenario, song="stress.flac")
    shutil.copyfile("A.mp3", card.root / "B.mp3")
    s = Sequence(3050)
    # Language, X -> shuffle, lid lock, clock preview, track saver, economy.
    s.press(120, START)
    for f, x, y in [(150,160,33), (180,211 if english else 120,62), (210,131,90), (240,161,44), (270,96,120),
                    (330,212,118), (360,98,34), (390,230,176), (420,180,176),
                    (510,230,176), (540,102,146), (570,220,35), (600,126,90),
                    (630,211,60), (660,34,35), (690,100,106), (930,144,106),
                    (1180,180,176)]:
        s.touch(f,x,y)
    for f, key in [(300,B), (480,A), (721,DOWN), (751,UP), (790,START), (830,A),
                   (900,START), (960,DOWN), (992,UP), (1030,START),
                   (1060,X), (1120,START), (1150,X), (1260,A), (1300,START)]:
        s.press(f,key)
    s.lid(1330,170)
    s.press(1360,R)
    s.press(1390,SELECT|START|L|R,15)
    s.press(1430,A)
    s.touch(2530,128,106)
    s.press(2600,START)
    s.touch(2630,193,106)  # soft, audible while playing
    s.press(2670,DOWN)
    s.touch(2700,235,106)  # normal
    s.press(2740,UP)
    s.press(2780,START)
    s.press(2830,START)
    s.touch(2860,146,106)  # restore idle
    s.press(2900,START)
    shots = {202:"input-en", 235:"buttons-en", 262:"actions-en", 294:"assigned-en",
             353:"locked-en", 457:"saver-clock", 500:"display-en", 650:"device-en",
             707:"sound-en", 1090:"player-en", 1230:"saver-track", 1322:"playing",
             1470:"closed", 1550:"reopened", 2030:"saver-auto", 2490:"closed-idle",
             2570:"awake", 2765:"normal", 3000:"end"}
    if not english:
        shots = {f: name.replace("-en", "-ko") for f, name in shots.items()}
    card.run("preferences",s,shots)
    config = card.config()
    expected = dict(english=str(int(english)), effects="1", still="1", saver="2", lid_lock="1", idle="1",
                    economy="1", buttons="AAOAAAAAAAAA", shuffle="1", path=f"{card.label}:/A.flac")
    assert {k: config[k] for k in expected} == expected, config
    card.silence(703,780)
    gap=max(card.signal(f,f+310,[601,1103]) for f in range(899,2741,300))
    from chimes import synth, encode
    expected_sound = encode(synth("crystal", "apply"))
    gains = []
    for f in (930, 2630, 2700, 2860):
        data = card.pcm[card.frames[f-1]:card.frames[f+21]]
        gains.append(cue_match(data, expected_sound, music=True)[0])
    assert max(gains[0],gains[3]) < .014 < gains[1] < .04 < gains[2] < .08, gains

    second = Sequence(710)
    second.press(144,X)
    second.touch(184,225,30)
    second.touch(223,60,127)  # mute
    second.press(260,START)
    second.touch(300,163,34)
    second.touch(335,122,90)
    second.press(371,B)
    second.press(410,START)
    second.touch(454,225,30)
    second.touch(493,60,127)
    second.press(536,A)
    card.run("resume",second,{115:"restored",205:"menu",250:"muted",322:"input-restored",
                              360:"keys-restored",430:"unmapped",632:"resumed"})
    card.silence(56,132)
    card.silence(246,490)
    card.signal(580,704,[601,1103])
    saved = card.config()
    assert saved["shuffle"] == "0" and saved["volume"] == "0" and saved["english"] == expected["english"], saved
    assert int(saved["pos_ms"]) > int(config["pos_ms"])
    if TEST_MODE == "spu":
        check_menu("crystal", np.asarray(Image.open(card.out / "menu.png"))[192:] >> 3)
        assert saved["top_cycle"] == "15" and saved["top_view"] == "0"
        # A touch on each Off segment omits lyrics and diagnostics.
        cycle = Sequence(790)
        for f, key in ((120, A), (202, START), (235, X), (270, Y), (393, B),
                       (432, START), (472, Y), (542, Y), (611, Y)):
            cycle.press(f, key)
        cycle.touch(310, 160, 90)
        cycle.touch(350, 160, 118)
        caption = "cycle-en" if english else "cycle-ko"
        card.run("choose", cycle, {180: "before", 380: caption, 517: "scope", 586: "cover", 665: "scope2"})
        card.signal(170, 766, [601,1103])
        pair = card.config()
        assert (pair["top_cycle"], pair["top_view"]) == ("9", "3"), pair
        reboot = Sequence(785)
        for f, key in ((140, A), (217, Y), (300, START), (344, X), (430, X),
                       (489, START), (539, Y)):
            reboot.press(f, key)
        reboot.touch(386, 34, 119)
        card.run("rotation", reboot, {191: "restored-scope", 259: "restored-cover",
                                       416: "saved-cycle", 462: "all-on", 601: "lyrics"})
        card.signal(210, 755, [601,1103])
        after = card.config()
        assert (after["top_cycle"], after["top_view"]) == ("15", "1"), after
        def region(label, base=0):
            screen = np.asarray(Image.open(card.out / f"{label}.png"))
            return screen[base+23:base+192] >> 3
        for name in ("cover", "restored-cover"):
            assert np.array_equal(region(name)[:95, 8:112], region("before")[:95, 8:112])
        for name in ("scope","scope2","restored-scope"):
            assert not np.array_equal(region(name)[:95, 8:112], region("before")[:95, 8:112])
        assert np.array_equal(region(caption, 192)[:, 134:], region("saved-cycle", 192)[:, 134:])
        assert (region("lyrics") == pack_image("crystal", "top_lyrics")[23:]).all(axis=2).mean() > .84
        print(f"{mode} {scenario} cycle PASS: Art / Scope, skipped Lyrics / Info, reboot and reset")
    language = "English" if english else "Korean"
    print(f"{mode} {scenario} PASS: {language}, X shuffle, lid chord, saver, idle off/wake, mute, "
          f"persistence, gap {gap} samples, cue gains {gains[1]:.4f}/{gains[2]:.4f}")


def scope_sequence(frames):
    """Start the same stereo FLAC, apply EQ and leave the scope active."""
    s = Sequence(frames)
    for frame, key in [(100, Y), (140, A), (250, START), (342, X), (420, B),
                       (464, B), (510, Y), (546, Y), (582, Y)]:
        s.press(frame, key)
    s.touch(305, 116, 152)
    return s


def stress(mode):
    card = Card(mode, "stress", song="stress.flac")
    s = scope_sequence(5880)
    s.lid(2560, 600)
    for f in (5110, 5150, 5190):
        s.press(f, Y)
    s.log_playback(5400)
    card.run("stress", s, {383: "eq", 2200: "spectrum", 3260: "reopened",
                           5360: "diagnostics", 5650: "saved"})
    rows = card.diagnostic()
    live = [r for r in rows if r["state"] == 1 and r["visible"] and
            r["top_view"] == 3 and r["eq"] and r["bits"] == 24 and r["rate_hz"] == 96000]
    assert len(live) >= 60, len(live)
    # Several smaller transforms keep memory usage bounded for the long clip.
    gap = max(card.signal(f, min(f+330, 5840), [601, 1103]) for f in range(230, 5700, 300))
    fifo = min(r["window_min_frames"] for r in live if r["window_min_frames"] is not None)
    typical = int(np.median([r["fifo_frames"] for r in live]))
    worst = max(r["window_ui_us"] for r in live)
    assert fifo > 0 and worst > 0
    avg = sum(r["draw_permille"] for r in live) / len(live) / 10
    print(f"{mode} stress PASS: 5880 frames, FLAC 24/96 + EQ, {len(live)} visible spectrum windows, "
          f"UI mean {avg:.2f}%, longest redraw {worst} us, window min FIFO {fifo}, "
          f"median FIFO {typical}, longest low level {gap} samples, no reported errors")
    return len(card.pcm), hashlib.sha256(card.pcm).hexdigest()


def display_load(mode, lid_audio):
    """Compare the same song with and without screen power transitions."""
    card = Card(mode, "display", song="stress.flac")
    s = scope_sequence(6060)
    for frame, key in [(1580, START), (1710, START), (2710, START), (2880, START),
                       (5460, A), (5540, Y), (5580, Y), (5620, Y)]:
        s.press(frame, key)
    s.touch(1620, 222, 34)     # Device
    s.touch(1660, 214, 60)     # Power save
    s.touch(2740, 90, 34)      # Display
    s.touch(2760, 230, 176)     # Digital clock
    s.touch(2780, 230, 176)    # Track saver
    s.touch(2810, 222, 34)     # Device
    s.touch(2850, 168, 90)     # Turn both screens off after 30 s
    s.log_playback(5700)
    card.run("display", s, {1070: "normal", 2210: "economy", 2873: "timeout",
                            4200: "saver-track", 5060: "closed-idle", 5520: "awake",
                            5940: "saved"})
    cfg = card.config()
    assert (cfg["economy"], cfg["idle"], cfg["saver"]) == ("1","2","2"), cfg
    rows = card.diagnostic()
    gap = max(card.signal(f, f+300, [601,1103]) for f in range(230, 5660, 290))
    samples = display_windows(rows)
    avg = [sum(r["draw_permille"] for r in block) / len(block) / 10 for block in samples]
    assert avg[0] > avg[1] > avg[2] >= avg[3] == 0, avg
    assert any(r["window_ui_us"] for r in samples[2])
    assert not any(r["window_ui_us"] for r in samples[3])
    print(f"{mode} display PASS: 24/96 + EQ, normal / economy / saver / off, "
          f"UI time % {[round(v, 3) for v in avg]}, counts {[len(b) for b in samples]}, "
          f"longest low level {gap} samples, awake with A")

    # Run an independent control, from a fresh card, without any further
    # input. Default effects are silent during playback. Compare the entire
    # emulator output including transitions, no gain or timing compensation.
    ref = Card(mode, "continuous", song="stress.flac")
    ref.run("continuous", scope_sequence(len(s.frames)), {1070: "scope", 5520: "still-on"})
    cfg = ref.config()
    assert (cfg["top_view"], cfg["eq_on"], cfg["economy"], cfg["idle"], cfg["saver"]) == (
        "3", "1", "0", "0", "0"), cfg
    # The emulator may account for a sample at a VBlank boundary in
    # either video frame. Bound that accounting difference independently
    # of the exact full-stream PCM and lid comparisons below.
    delta = np.abs(ref.frames - card.frames)
    assert delta.max() <= 1 and delta[-1] == 0, (mode, "frame timing", delta.max())
    print(f"{mode} VBlank sample boundaries: {np.count_nonzero(delta)} differ, max {delta.max()} sample")
    assert np.array_equal(ref.pcm, card.pcm), (mode, "power transitions changed stereo output")
    length, digest = lid_audio
    assert 0 < length <= len(ref.pcm)
    assert hashlib.sha256(ref.pcm[:length]).hexdigest() == digest, (mode, "lid changed stereo output")
    print(f"{mode} PCM PASS: {len(ref.pcm)} stereo frames identical across display modes, "
          f"{length} with lid cycle, control SHA256 {hashlib.sha256(ref.pcm).hexdigest()}")


def check_fft_path(mode, adapted):
    # Golden pixel masks of the built-in FONT_12 status, independent of the
    # palette. A valid spectrum alone cannot tell ARM fallback from Teak.
    if adapted:
        label = "Teak FFT"
        expected = "aba75700918ea7fd4003e9411da400503717488736f42ecbb48776272744ff72"
    else:
        label = "ARM9 fallback"
        expected = "4d86c4e686e721c3e8e7a48d8e3c6cca037f6a4254803ad15253b1d16939f4ad"
    files = [OUTPUT / f"themes-{mode}" / (name + "-spectrum.png") for name in THEMES]
    files.extend(OUTPUT / f"stress-{mode}" / (name + ".png") for name in ("spectrum", "reopened"))
    for path in files:
        area = np.asarray(Image.open(path))[174:190, 9:178]
        mask = (area != area[0, 0]).any(axis=-1)
        assert hashlib.sha256(mask.tobytes()).hexdigest() == expected, (path, label)
    print(f"{mode} {label} PASS: {len(files)} status labels, including after lid reopen")


def lid_and_display(device):
    lid_audio = stress(device)
    if TEST_MODE == "spu":
        display_load(device, lid_audio)


def viewers(device):
    media_viewer(device)        # makes the inputs of the others
    native_media(device)
    cancel_document(device)
    for ext in ("dpg", "mkv", "flv", "mpg"):
        movie_transport(device, ext)


def click_wheel(mode):
    card = Card(mode, "wheel", song="stress.flac")
    cfg = b"theme_id=ipod\nvolume=-8\nidle=0\neffects=0\n"
    (card.root / "_dsimusic.cfg").write_bytes(f"#DSM1 {len(cfg):08X} {zlib.crc32(cfg):08X}\n".encode()+cfg)
    s = Sequence(950)
    s.press(100, Y)
    s.press(150, A)
    # Start at MENU and rotate clockwise by 90 degrees. Passing over
    # Next must not skip or pause the track when the stylus lifts.
    for j, (x, y) in enumerate(((128,52),(150,56),(168,68),(180,86),(184,108))):
        s.touch(230+5*j, x, y)
    s.touch(300,128,108)
    s.touch(340,184,108)
    s.touch(345,168,148)
    s.touch(400,128,164)
    s.touch(475,128,164)
    # MENU > Music > All tracks. Return, rotate one detent to Up Next, select it.
    for frame,y in [(600,52),(645,108),(690,108),(745,52),(790,52)]:
        s.touch(frame,128,y)
    s.touch(835,128,52)
    s.touch(840,150,56)
    s.touch(880,128,108)
    card.run("wheel",s,{215:"before",278:"louder",321:"seek",348:"scrub",450:"paused",545:"resumed",
                        625:"home",670:"music",722:"songs",864:"next",925:"queue"})
    screens=[np.asarray(Image.open(card.out / f"{page}.png")) for page in ("home","music","songs","next","queue")]
    for screen in screens:
        assert np.array_equal(screen[192+74:192+136,50:92],screens[0][192+74:192+136,50:92])
    assert len({screen[16:192].tobytes() for screen in screens})==5, "Five distinct wheel navigation states"
    card.signal(625,925,[601,1103])
    card.signal(175,285,[601,1103])
    card.silence(430,470)
    card.signal(501,570,[601,1103])
    saved=card.config()
    assert saved["theme_id"]=="ipod" and -5 <= int(saved["volume"]) <= -2 and int(saved["pos_ms"])>11000, saved
    print(f"{mode} wheel PASS: volume {saved['volume']} dB, seek {saved['pos_ms']} ms, pause and resume")

def theme_tour(device):
    themes(device)
    if device == "sd" and TEST_MODE == "spu":
        themes(device, english=True)    # compared with the Korean pictures


def play(case):
    function, *args = case
    text = StringIO()
    with redirect_stdout(text):
        globals()[function](*args)
    return text.getvalue()


if __name__ == "__main__":
    print("melonDS DSi direct boot, FreeBIOS, generated firmware, no NAND, virtual media")
    print("ROM SHA256", hashlib.sha256(ROM.read_bytes()).hexdigest())
    fixtures()
    # Every case has a virtual card and a console of its own. The longest come first.
    cases = [("lid_and_display", "sd"), ("lid_and_display", "slot")]
    if TEST_MODE == "spu":
        make_song("loud.flac", 96000, 60, "0.999*sin(2*PI*997*t)", "0.999*sin(2*PI*1499*t)", "Sine pair")
        cases += [("viewers", "sd"), ("viewers", "slot"), ("mix_test", "sd"), ("mix_test", "slot"),
                  ("theme_tour", "sd"), ("theme_tour", "slot"), ("preferences", "sd", False)]
    else:
        cases += [("theme_tour", "sd"), ("theme_tour", "slot")]
    for device in ("sd", "slot"):
        cases += [("preferences", device), ("sound_test", device),
                  ("transport", device), ("restart", device)]
        if TEST_MODE == "spu":
            cases += [("click_wheel", device), ("first_library", device), ("m4a_music", device), ("saver_styles", device), ("playlist_names", device), ("context_menus", device),
                      ("codec_songs", device), ("long_seek", device), ("empty_songs", device)]
    if sys.argv[3:]:                        # names of cases: only these
        cases = [case for case in cases if case[0] in sys.argv[3:]]
    with ProcessPoolExecutor(min(6, os.cpu_count() or 1)) as pool:
        for text in pool.map(play, cases):
            print(text, end="", flush=True)
    if TEST_MODE in ("teak", "teak-dma"):
        for device in ("sd", "slot"):       # pictures of the theme tour and the stress run
            check_fft_path(device, TEST_MODE == "teak-dma")
