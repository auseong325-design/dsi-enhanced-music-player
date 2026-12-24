#!/usr/bin/env python3
"""DS Music (NTR) emulator test on the native NDS console of melonDS.

usage: test_ntr.py WORKDIR EVIDENCE_DIR
WORKDIR holds ./run (melonds_ntr.cpp) and ds_music.nds. Creates synthetic
fixtures (FFmpeg tones; no personal files), drives buttons, touch and the lid,
then checks the audio output, the player probe and the card afterwards.

Every boot is a cold start of the harness. Scenarios with their own card:
  covers    MP3 artwork, folder cover, 8-bit and 32-bit PCM
  media     mixed folders, text and photo views, lyrics and playlist playback
  timer     full 15-minute sleep timer when NTR_LONG_TESTS=1
  main      one long session: playback, formats, transport, browser, touch
  persist   five power cycles: settings edited while idle, paused and
            stopped, resume point, favourites, lid sleep, screen blanking
  scan      a slow folder read with its progress display, long UTF-8 names
  load      a heavy VBR track while a folder of 4137 long names that differ
            only at their end is read and sorted
  longpath  three power cycles: resume points whose folder or favourite
            path is longer than 255 bytes (nested Korean folders)
  readonly  a card that refuses writes
  nocard    no card in the slot
"""
import json
import os
import random
import shutil
import struct
import subprocess
import sys
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image

RATE = 33513982 / 1024
# melonDS output of a -6 dBFS tone at the default volume 24 (-10.5 dB) is ~260 RMS.
TONE_RMS, SILENT_RMS = 120, 40
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L, X, Y = (1 << i for i in range(12))


def tone(path, freq, rate, seconds, codec, channels=2, extra=(), meta=None):
    path.parent.mkdir(parents=True, exist_ok=True)
    cmd = ["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i",
           f"sine=frequency={freq}:sample_rate={rate}:duration={seconds}",
           "-af", "volume=-6dB", "-ac", str(channels)]
    for k, v in (meta or {}).items():
        cmd += ["-metadata", f"{k}={v}"]
    cmd += ["-c:a", codec, *extra, str(path)]
    subprocess.run(cmd, check=True)


ALBUM_HZ = [440, 1000, 660, 1500, 300]
# Naive 159- and 63-byte cuts of this path and title end inside a character.
UTF_DIRS = ["UTF", "가나다라마바사아자차카타파하 폴더", "둘째 단계 폴더 이름도 일부러 길게 지었습니다"]
UTF_FILE = "긴 경로 끝에 놓인 한글 이름 파일.mp3"
UTF_TITLE = "A" + "가나다라마바사아자차" * 3
SCAN_COUNT = 1500
ODD = "01 A..B.mp3"
# Five nested folders: the folder of the tracks alone is more than 255 bytes.
DEEP_DIRS = ["Deep"] + [f"{i}단계 한글 폴더 이름을 일부러 길게 지었습니다" for i in range(1, 6)]
DEEP_TRACKS = [("01 깊은 곳 첫째 곡.mp3", 820, "deep-one"), ("02 깊은 곳 둘째 곡.mp3", 560, "deep-two")]
RECORD, RECORD_STEP = 540, 1024      # settings.c: record size, distance of the two copies


def make_album(album):
    tone(album / "01 Tone A.mp3", 440, 44100, 10, "libmp3lame", extra=["-b:a", "192k"],
         meta={"title": "첫 번째 곡", "artist": "테스트 악단", "album": "DS 앨범"})
    tone(album / "02 Tone B.mp3", 1000, 48000, 6, "libmp3lame", extra=["-b:a", "128k"],
         meta={"title": "Second", "artist": "Test", "album": "DS Album"})
    tone(album / "03 Tone C.flac", 660, 44100, 6, "flac", extra=["-sample_fmt", "s16"])
    tone(album / "04 Hi-res.flac", 1500, 96000, 4, "flac", extra=["-sample_fmt", "s32",
         "-bits_per_raw_sample", "24"])
    tone(album / "05 Mono.mp3", 300, 32000, 6, "libmp3lame", channels=1, extra=["-b:a", "96k"])


def utf_path():
    """Card path of the long-name fixture: more than 160 bytes with the
    'fat:/' prefix, and byte 159 in the middle of a character."""
    dirs = list(UTF_DIRS)
    for _ in range(3):
        full = ("fat:/" + "/".join(dirs + [UTF_FILE])).encode()
        if len(full) > 170 and full[159] & 0xC0 == 0x80:
            return dirs
        dirs[1] += "x"
    raise AssertionError("no mid-character cut")


def fixtures(sd, album):
    shutil.copytree(album, sd / "Music" / "Album")
    broken = sd / "Music" / "Broken"
    broken.mkdir(parents=True)
    rnd = random.Random(7)
    # Random bytes without 0xFF: no MPEG sync word anywhere.
    (broken / "a bad.mp3").write_bytes(bytes(rnd.randrange(255) for _ in range(65536)))
    tone(broken / "b good.mp3", 880, 44100, 20, "libmp3lame", extra=["-b:a", "128k"])
    big = sd / "Big"
    big.mkdir()
    for i in range(600):
        name = f"track {i:03d}.mp3" if i % 2 else f"한글 노래 {i:03d}.mp3"
        (big / name).write_bytes(b"")
    for i in range(30):
        (big / f"folder {i:02d}").mkdir()
    (sd / "notes.txt").write_text("not music\n")


class Seq:
    def __init__(self):
        self.lines, self.marks, self.shots = [], {}, {}
        self.lid = 0

    @property
    def frame(self):
        return len(self.lines)

    def wait(self, n, pad=0, touch=None):
        for _ in range(n):
            x, y = touch if touch else (-1, -1)
            self.lines.append(f"{pad} {self.lid} {x} {y} 0")

    def press(self, mask, hold=3, gap=6):
        self.wait(hold, mask)
        self.wait(gap)

    def files(self):
        """From row 0 of the root to the first file, behind Favorites, Settings and the drawer."""
        for _ in range(3):
            self.press(DOWN)

    def combo(self, mask):
        """SELECT + button."""
        self.wait(3, SELECT)
        self.press(SELECT | mask)

    def tap(self, x, y, hold=4, gap=8):
        self.wait(hold, touch=(x, y))
        self.wait(gap)

    def mark(self, name):
        self.marks[name] = self.frame

    def shot(self, name):
        self.wait(1)
        self.lines[-1] = self.lines[-1][:-1] + "1"
        self.shots[name] = self.frame - 1

    def set_lid(self, closed):
        self.lid = 1 if closed else 0


def script():
    s = Seq()
    s.wait(150)
    s.shot("root")                       # Favorites, Settings, Drawer, Big, Music
    for _ in range(4):
        s.press(DOWN)
    s.press(A)                           # Music
    s.wait(20)
    s.press(A)                           # Album
    s.wait(30)
    s.shot("folder")
    s.mark("play")
    s.press(A)                           # 01 Tone A (10 s, 44.1 kHz MP3)
    s.wait(300)
    s.shot("playing")
    s.wait(460)                          # into 02 (48 kHz MP3), gapless
    s.mark("pause")
    s.press(START)
    s.wait(90)
    s.mark("resume")
    s.press(START)
    s.wait(1500)                         # 02 -> 03 FLAC -> 04 96k/24 -> 05 mono 32k
    s.mark("ended")
    s.wait(60)
    s.shot("ended")
    for _ in range(3):
        s.press(X)
    s.mark("volume_up")
    s.press(Y)
    s.wait(3, SELECT)
    s.press(SELECT | X)                  # favourite: 05 Mono
    s.mark("favorite")
    s.wait(30)
    s.press(B)                           # Music
    s.wait(10)
    s.press(B)                           # root
    s.wait(10)
    for _ in range(3):
        s.press(UP)                      # Settings (row 1)
    s.press(A)
    s.wait(20)
    s.press(A)                           # Language -> English
    s.wait(20)
    s.shot("settings")
    s.press(B)                           # root, cursor on Settings
    s.wait(20)
    # Touch: select Favorites (row 0), open it, select and play its entry.
    s.tap(100, 24 + 10)
    s.tap(100, 24 + 10)
    s.wait(20)
    s.tap(100, 24 + 10)
    s.mark("fav_play")
    s.wait(120)
    s.shot("favorites")
    s.mark("lid_close")
    s.set_lid(True)
    s.wait(90)
    s.mark("lid_closed")
    s.set_lid(False)
    s.wait(30)
    # Transport: volume down by touch.
    s.tap(180, 170)
    s.mark("touch_vol")
    # Broken folder: the damaged file is skipped, the next one plays.
    s.press(SELECT | B)                  # root
    s.wait(20)
    for _ in range(4):
        s.press(DOWN)                    # Music
    s.press(A)
    s.wait(20)
    s.press(DOWN)                        # Broken
    s.press(A)
    s.wait(20)
    s.mark("broken")
    s.press(A)                           # a bad.mp3
    s.wait(150)
    s.mark("broken_done")
    # Seek: hold R in the good file.
    s.mark("big")
    s.press(SELECT | B)
    s.wait(20)
    s.files()                            # Big
    s.press(A)
    s.wait(60)
    for _ in range(10):
        s.press(RIGHT)
    s.shot("big")
    s.mark("big_done")
    # Scroll strip (630 rows): both ends, also one pixel short, the middle
    # and a drag down the whole strip.
    s.tap(248, 149)
    s.shot("scroll_end")
    s.tap(248, 24)
    s.shot("scroll_start")
    s.tap(248, 148)
    s.shot("scroll_end_1")
    s.tap(248, 25)
    s.shot("scroll_start_1")
    s.tap(248, 87)
    s.shot("scroll_middle")
    for y in range(30, 150, 6):
        s.wait(1, touch=(248, y))
    s.wait(3, touch=(248, 149))
    s.wait(8)
    s.shot("scroll_drag")
    # Direct output path: Settings -> Output, then play 01 again.
    s.press(SELECT | B)
    s.wait(20)
    s.press(DOWN)                        # Settings
    s.press(A)
    s.wait(10)
    for _ in range(3):
        s.press(DOWN)                    # Output
    s.press(A)
    s.wait(10)
    s.press(SELECT | B)
    s.wait(20)
    for _ in range(4):
        s.press(DOWN)
    s.press(A)
    s.wait(20)
    s.press(A)
    s.wait(30)
    s.mark("direct")
    s.press(A)
    s.wait(60)
    s.mark("seek")
    s.wait(40, R)                        # hold R ~0.7 s: seek forward
    s.wait(120)
    s.mark("seek_done")
    s.wait(200)
    s.mark("end")
    return s


def probe_rows(path):
    # Strict UTF-8: a path or title cut inside a character fails here. The
    # harness separates fields by one space and rows by one line feed only.
    lines = path.read_bytes().decode("utf-8").split("\n")
    head = lines[0].split(" ")
    rows = []
    for line in lines[1:]:
        if not line:
            continue
        parts = line.split(" ")
        assert len(parts) == len(head), f"probe row: {line!r}"
        row = {k: int(v) for k, v in zip(head, parts[:-2])}
        row["path"], row["title"] = parts[-2], parts[-1]
        rows.append(row)
    return rows


def scroll_top(y, total):
    """player/ntr/arm9/util.c scroll_top_at()."""
    top_max = total - 6
    h = max(13, 122 * 6 // total)
    travel = 122 - h
    pos = 2 * (y - 26) - h
    if pos <= 0:
        return 0
    if pos >= 2 * travel:
        return top_max
    return (pos * top_max + travel) // (2 * travel)


def at(rows, frame):
    best = rows[0]
    for r in rows:
        if r["frame"] <= frame:
            best = r
    return best


def windows(pcm, frames, start, end, size=2048):
    """Dominant frequency and RMS per window between two frame marks."""
    a, b = int(frames[start]), int(frames[end - 1])
    out = []
    for i in range(a, b - size, size):
        w = pcm[i:i + size, 0].astype(np.float64)
        rms = float(np.sqrt(np.mean(w * w)))
        spec = np.abs(np.fft.rfft(w * np.hanning(size)))
        k = int(np.argmax(spec[1:]) + 1)
        total = float(np.sum(spec[1:] ** 2)) or 1.0
        purity = float(np.sum(spec[max(1, k - 3):k + 4] ** 2) / total)
        out.append((i / RATE, k * RATE / size, rms, purity))
    return out


def save_png(raw, dest):
    img = Image.frombytes("RGB", (256, 384), raw, "raw", "BGRX")
    img.save(dest)


class Boot:
    """One cold boot of the harness and what it recorded."""

    def __init__(self, work, card, name, seq, mode="card"):
        folder = work / card
        self.out = folder / name
        self.out.mkdir(parents=True)
        self.label, self.seq = f"{card}/{name}", seq
        rom = folder / "ds_music.nds"
        if not rom.exists():
            shutil.copyfile(work / "ds_music.nds", rom)
        for stale in folder.glob("slot.img*"):
            stale.unlink()          # the card is sd/, rebuilt at every boot
        (folder / "sequence.txt").write_text("\n".join(seq.lines) + "\n")
        r = subprocess.run([str(work / "run"), mode], cwd=folder, capture_output=True, text=True)
        self.summary = (f"{self.label}: {len(seq.lines)} frames ({len(seq.lines) / 59.83:.0f} s emulated), "
                        f"{r.stderr.strip().splitlines()[-1] if r.stderr.strip() else 'no output'}")
        assert r.returncode == 0, f"{self.label}: harness exit {r.returncode}\n{r.stderr}"
        for item in ["out.s16", "frames.txt", "probe.txt", "sequence.txt"]:
            shutil.move(str(folder / item), str(self.out / item))
        for frame in seq.shots.values():
            shutil.move(str(folder / f"shot-{frame}.raw"), str(self.out / f"shot-{frame}.raw"))
        self.rows = probe_rows(self.out / "probe.txt")
        self.pcm = np.fromfile(self.out / "out.s16", "<i2").reshape(-1, 2)
        self.frames = np.loadtxt(self.out / "frames.txt", dtype=np.int64)

    def at(self, frame):
        return at(self.rows, frame)

    def mark(self, name, plus=0):
        return self.at(self.seq.marks[name] + plus)

    def shot(self, name):
        return self.at(self.seq.shots[name])

    def between(self, a, b):
        return [r for r in self.rows if a <= r["frame"] <= b]

    def windows(self, start, end):
        return windows(self.pcm, self.frames, start, end)

    def tones(self, start, end, expect):
        """Order of the expected tones heard between two frames."""
        order = []
        for _, f, rms, purity in self.windows(start, end):
            if rms > TONE_RMS and purity > 0.95:
                hz = min(expect, key=lambda x: abs(x - f))
                if abs(hz - f) < 40 and (not order or order[-1] != hz):
                    order.append(hz)
        return order


class Checks:
    def __init__(self, group):
        self.group, self.items, self.boots = group, [], []

    def __call__(self, name, cond, detail=""):
        self.items.append((name, bool(cond), str(detail)))

    def boot(self, *args, **kw):
        b = Boot(*args, **kw)
        self.boots.append(b)
        return b


def open_album(s, music_row):
    """From the root with the cursor on row 0: play Music/Album/01."""
    for _ in range(music_row):
        s.press(DOWN)
    s.press(A)                           # Music
    s.wait(20)
    s.press(A)                           # Album
    s.wait(30)
    s.press(A)                           # 01 Tone A


def bits(value, row):
    return value >> (4 * row) & 15


def resume_record(card):
    """The resume point in the newest valid copy of settings.bin (chosen as
    settings.c does), fields as bytes up to their terminator: 'dir' and
    'name' are the split form, 'path' the same 512 bytes read as one."""
    data = (card / "settings.bin").read_bytes()
    best = None
    for off in (0, RECORD_STEP):
        rec = data[off:off + RECORD]
        if len(rec) < RECORD or rec[:4] != b"NDSM":
            continue
        h = 2166136261
        for byte in rec[:RECORD - 4]:
            h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
        if h != struct.unpack_from("<I", rec, RECORD - 4)[0]:
            continue
        seq = struct.unpack_from("<H", rec, 18)[0]
        if best is None or 0 < ((seq - best[0]) & 0xFFFF) < 0x8000:
            best = (seq, rec)
    assert best, "no valid settings record"
    rec = best[1]
    return {"size": len(data), "list": rec[17], "ms": struct.unpack_from("<I", rec, 20)[0],
            "dir": rec[24:280].split(b"\0")[0], "name": rec[280:536].split(b"\0")[0],
            "path": rec[24:536].split(b"\0")[0]}


# --- main -------------------------------------------------------------------
def group_main(work, album, check):
    sd = work / "main" / "sd"
    fixtures(sd, album)
    b = check.boot(work, "main", "session", script())
    seq, rows, pcm, frames = b.seq, b.rows, b.pcm, b.frames

    first = rows[0]
    check("native DS mode (isDSiMode() == 0)", all(r["dsi_mode"] == 0 for r in rows))
    check("DLDI card mounted", first["card_ok"] == 1)
    root = at(rows, seq.shots["root"])
    check("root list: 3 fixed rows + Big + Music + notes", root["list_count"] == 6, str(root["list_count"]))

    # Main album run: 440 -> 1000 -> 660 -> 1500 -> 300 Hz.
    w = windows(pcm, frames, seq.marks["play"] + 40, seq.marks["ended"])
    pause_t = (frames[seq.marks["pause"]] / RATE, frames[seq.marks["resume"] + 20] / RATE)
    order = b.tones(seq.marks["play"] + 40, seq.marks["ended"], ALBUM_HZ)
    check("album played in order (gapless joins, MP3 44.1/48k, FLAC 16/24-bit, 96k, mono 32k)",
          order == ALBUM_HZ, str(order))
    playing = [x for x in w if not (pause_t[0] - 0.1 <= x[0] <= pause_t[1] + 0.1)]
    # Ignore the last tone's tail after the queue ended.
    end_t = None
    for t, f, rms, purity in playing:
        if abs(f - 300) < 40 and rms > TONE_RMS:
            end_t = t
    silent = [round(t, 2) for t, f, rms, p in playing if rms < SILENT_RMS and end_t and t < end_t - 0.1]
    check("no dropouts while playing (window RMS)", not silent, str(silent[:10]))
    impure = [round(t, 2) for t, f, rms, p in playing
              if rms > TONE_RMS and p < 0.97 and end_t and t < end_t - 0.1]
    # Track joins fall into a window or two each.
    check("clean tone between joins (spectral purity >= 0.97)", len(impure) <= 8, str(impure))
    pause_w = [x for x in w if pause_t[0] + 0.3 <= x[0] <= pause_t[1] - 0.45]    # Sound returns within 0.1 s
    check("pause silences output", pause_w and max(x[2] for x in pause_w) < 5,
          f"{max((x[2] for x in pause_w), default=-1):.1f}")
    ended = at(rows, seq.marks["ended"] + 40)
    check("queue ended after the last track", ended["state"] == 4, str(ended["state"]))
    run_rows = [r for r in rows if seq.marks["play"] <= r["frame"] <= seq.marks["ended"]]
    check("no underruns in the album run", run_rows[-1]["underruns"] == 0, str(run_rows[-1]["underruns"]))
    check("no underruns in the whole run", rows[-1]["underruns"] == 0, str(rows[-1]["underruns"]))
    check("no ARM7 ack timeouts", rows[-1]["ack_timeouts"] == 0, str(rows[-1]["ack_timeouts"]))

    # The probe is sampled every 15 frames: look at the span between marks.
    vols = [r["volume"] for r in rows if seq.marks["ended"] <= r["frame"] <= seq.marks["favorite"]]
    # 24 + 3 (X) - 1 (Y); the 27 state lasts fewer frames than the probe period.
    check("volume keys", vols and vols[-1] == 26, str(vols))
    fav = at(rows, seq.marks["fav_play"] + 100)
    check("favourite plays from the Favorites list", fav["path"].endswith("05_Mono.mp3") and fav["state"] == 2,
          fav["path"])
    settings = at(rows, seq.shots["settings"])
    check("language setting switches to English", settings["english"] == 1)
    closed = at(rows, seq.marks["lid_closed"])
    check("lid closed: keeps playing", closed["lid"] == 1 and closed["state"] in (1, 2), str(closed["state"]))
    tv = [r["volume"] for r in rows if seq.marks["touch_vol"] <= r["frame"] <= seq.marks["broken"]]
    check("touch transport volume -", tv and tv[-1] == 25, str(tv))
    broken = at(rows, seq.marks["broken_done"])
    check("damaged file skipped, next file plays", broken["path"].endswith("b_good.mp3") and
          broken["state"] == 2 and broken["open_failures"] >= 1, f'{broken["path"]} {broken["open_failures"]}')
    big = at(rows, seq.shots["big"])
    check("large folder listed (630 entries)", big["list_count"] == 630 and big["cursor"] == 60,
          f'{big["list_count"]} cursor {big["cursor"]}')
    bigw = windows(pcm, frames, seq.marks["big"], seq.marks["big_done"])
    check("audio continues while a 630-entry folder loads",
          bigw and min(x[2] for x in bigw) > TONE_RMS, f"min rms {min((x[2] for x in bigw), default=0):.0f}")
    tops = {k: b.shot(k)["list_top"] for k in ("scroll_end", "scroll_start", "scroll_end_1",
                                               "scroll_start_1", "scroll_middle", "scroll_drag")}
    check("scroll strip reaches the last and the first page (y 149/148, 24/25 of 630 rows)",
          tops["scroll_end"] == 624 and tops["scroll_end_1"] == 624 and tops["scroll_start"] == 0 and
          tops["scroll_start_1"] == 0, str(tops))
    check("scroll strip middle and drag", tops["scroll_middle"] == scroll_top(87, 630) == 312 and
          tops["scroll_drag"] == 624, str(tops))
    d = at(rows, seq.marks["direct"] + 200)
    check("direct output path (SPU timer for 44.1 kHz)", d["direct"] == 1 and d["timer"] == 380 and d["state"] == 2,
          f'timer {d["timer"]} state {d["state"]}')
    dw = windows(pcm, frames, seq.marks["direct"] + 60, seq.marks["seek"])
    check("direct path tone 440 Hz", dw and all(abs(x[1] - 440) < 20 for x in dw if x[2] > TONE_RMS), "")
    before, after = at(rows, seq.marks["seek"]), at(rows, seq.marks["seek_done"])
    check("hold R seeks forward", after["elapsed_ms"] > before["elapsed_ms"] + 5000,
          f'{before["elapsed_ms"]} -> {after["elapsed_ms"]}')
    last = rows[-1]
    check("no decode errors on valid files", last["decode_errors"] == 0, str(last["decode_errors"]))
    check("no failed card writes", last["save_failures"] == 0, str(last["save_failures"]))
    card = sd / "_dsmusic"
    saved = (card / "settings.bin").read_bytes() if (card / "settings.bin").exists() else b""
    check("settings saved to fat:/_dsmusic/settings.bin", len(saved) > 500 and saved[:4] == b"NDSM", str(len(saved)))
    favs = (card / "favorites.txt").read_text() if (card / "favorites.txt").exists() else ""
    check("favorites.txt written", favs.strip() == "Music/Album/05 Mono.mp3", repr(favs))
    check("fixtures untouched", (sd / "notes.txt").read_text() == "not music\n" and
          len(list((sd / "Big").iterdir())) == 630)
    return b


def timing_report(b):
    rows = b.rows
    last = rows[-1]
    peak = max(rows, key=lambda r: r["cpu_decode"])
    timing = {
        "cpu_decode_peak_permille": peak["cpu_decode"],
        "cpu_decode_peak_at": peak["path"],
        "cpu_ui_peak_permille": max(r["cpu_ui"] for r in rows),
        "max_step_us": last["max_step_us"],
        "max_ui_us": last["max_ui_us"],
        "max_io_us": last["max_io_us"],
        "level_min_samples": last["level_min"],
        "heap_used_bytes_last": last["heap_used"],
        "heap_arena_peak_bytes": max(r["heap_peak"] for r in rows),
        "underruns_total": last["underruns"],
        "ui_frames": last["ui_frames"],
        "per_track_cpu_permille": {},
        "note": "permille of the ARM9 per 1 s window; 'steady' = ring nearly full (no prefill burst)",
    }
    timing["per_track_split_permille"] = {}
    for r in rows:
        if r["state"] == 2 and r["cpu_decode"]:
            k = r["path"].rsplit("/", 1)[-1]
            cur = timing["per_track_split_permille"].get(k)
            if not cur or r["cpu_decode"] > cur["total"]:
                timing["per_track_split_permille"][k] = {
                    "total": r["cpu_decode"], "decode": r["cpu_dec"], "filter": r["cpu_filter"],
                    "output": r["cpu_out"], "open": r["cpu_open"]}
    timing["max_us"] = {k: last[k] for k in ("max_dec_us", "max_filter_us", "max_out_us", "max_open_us")}
    for r in rows:
        if r["state"] == 2 and r["cpu_decode"]:
            k = r["path"].rsplit("/", 1)[-1]
            timing["per_track_cpu_permille"][k] = max(timing["per_track_cpu_permille"].get(k, 0), r["cpu_decode"])
    steady = {}
    for r in rows:
        if r["state"] == 2 and r["level"] > 45000:
            k = r["path"].rsplit("/", 1)[-1] + (" (direct)" if r["direct"] else "")
            acc = steady.setdefault(k, [0, 0, 0, 0, 0])
            acc[0] += 1
            for i, f in enumerate(("cpu_dec", "cpu_filter", "cpu_out", "cpu_ui")):
                acc[i + 1] += r[f]
    timing["steady_permille"] = {k: {"windows": v[0], "decode": round(v[1] / v[0]), "filter": round(v[2] / v[0]),
                                     "output": round(v[3] / v[0]), "ui": round(v[4] / v[0])}
                                 for k, v in steady.items()}
    return timing


# --- persist: power cycles ------------------------------------------------------
def group_persist(work, album, check):
    sd = work / "persist" / "sd"
    shutil.copytree(album, sd / "Music" / "Album")
    tone(sd / "Odd" / ODD, 520, 44100, 6, "libmp3lame", extra=["-b:a", "128k"])
    tone(sd / "Zlong" / "long.mp3", 480, 44100, 60, "libmp3lame", extra=["-b:a", "128k"])
    card = sd / "_dsmusic"
    # Root rows: Favorites, Settings, Drawer, Music, Odd, Zlong.

    # 1. Nothing has played since boot: three edits, then idle.
    s = Seq()
    s.wait(150)
    s.press(DOWN)
    s.press(A)                           # Settings
    s.wait(20)
    s.press(A)                           # Language -> English
    s.combo(Y)                           # palette 0 -> 1
    s.press(X)                           # volume 24 -> 25
    s.mark("edited")
    s.wait(330)
    s.shot("idle_saved")
    b = check.boot(work, "persist", "1-idle", s)
    end = b.rows[-1]
    check("idle since boot: language, palette and volume applied",
          (end["volume"], end["palette"], end["english"], end["state"]) == (25, 1, 1, 0),
          f'{end["volume"]}/{end["palette"]}/{end["english"]} state {end["state"]}')
    early = b.mark("edited", 100)
    check("idle since boot: one write, after the 2 s settle time",
          early["saves"] == 0 and end["saves"] == 1 and end["save_failures"] == 0 and end["save_state"] == 0,
          f'{early["saves"]} -> {end["saves"]} saves, {end["save_failures"]} failures')
    check("idle since boot: settings.bin on the card",
          (card / "settings.bin").exists() and (card / "settings.bin").read_bytes()[:4] == b"NDSM")

    # 2. Cold restart: the edits are back. Then pause and edit again.
    s = Seq()
    s.wait(150)
    s.shot("restored")
    open_album(s, 3)
    s.wait(200)
    s.press(START)                       # pause
    s.mark("paused")
    s.wait(40)
    s.press(X)                           # volume 25 -> 26
    s.mark("paused_edit")
    s.wait(300)
    s.shot("paused_saved")
    b = check.boot(work, "persist", "2-paused", s)
    r = b.shot("restored")
    check("cold restart keeps the idle edits (volume/palette/english 25/1/1)",
          (r["volume"], r["palette"], r["english"]) == (25, 1, 1) and r["saves"] == 0,
          f'{r["volume"]}/{r["palette"]}/{r["english"]}, {r["saves"]} writes while idle')
    before, end = b.mark("paused_edit", 20), b.rows[-1]
    check("paused: a later edit is written",
          end["state"] == 3 and end["volume"] == 26 and end["saves"] == before["saves"] + 1 and
          end["save_failures"] == 0, f'state {end["state"]}, saves {before["saves"]} -> {end["saves"]}')
    paused_ms = end["elapsed_ms"]
    rec = resume_record(card)
    check("ordinary resume point keeps the split form: folder and name, 256 bytes each",
          rec["list"] == 0 and rec["dir"] == b"fat:/Music/Album/" and rec["name"] == b"01 Tone A.mp3" and
          rec["size"] == RECORD_STEP + RECORD, f'list {rec["list"]} {rec["dir"]!r} {rec["name"]!r} {rec["size"]} bytes')

    # 3. Cold restart: resume point and volume. Then favourite a file whose
    #    name holds "..", let the queue end and edit while stopped.
    s = Seq()
    s.wait(180)
    s.shot("resumed")
    s.combo(B)                           # root
    s.wait(20)
    for _ in range(4):
        s.press(DOWN)                    # Odd
    s.press(A)
    s.wait(30)
    s.press(A)                           # 01 A..B.mp3 (6 s)
    s.wait(90)
    s.combo(X)                           # favourite
    s.mark("favorited")
    s.wait(420)
    s.mark("stopped")
    s.combo(B)
    s.wait(20)
    s.press(DOWN)
    s.press(A)                           # Settings
    s.wait(20)
    s.press(DOWN)                        # Resume: paused -> play -> off
    s.press(A)
    s.press(A)
    s.mark("stopped_edit")
    s.wait(300)
    s.shot("stopped_saved")
    b = check.boot(work, "persist", "3-stopped", s)
    r = b.shot("resumed")
    check("cold restart resumes the paused track at its position",
          r["state"] == 3 and r["path"].endswith("01_Tone_A.mp3") and abs(r["elapsed_ms"] - paused_ms) < 300 and
          r["volume"] == 26, f'state {r["state"]} {r["path"]} {r["elapsed_ms"]} ms (paused at {paused_ms})')
    fav = b.mark("favorited", 30)
    check("favourite added for a name with '..'", fav["fav_count"] == 1 and fav["path"].endswith("01_A..B.mp3"),
          f'{fav["fav_count"]} {fav["path"]}')
    stopped, end = b.mark("stopped_edit", 20), b.rows[-1]
    check("stopped: a later edit is written",
          b.mark("stopped")["state"] == 4 and end["state"] == 4 and end["saves"] == stopped["saves"] + 1 and
          end["save_failures"] == 0, f'state {end["state"]}, saves {stopped["saves"]} -> {end["saves"]}')
    names = sorted(p.name for p in card.iterdir())
    check("favorites.txt committed, no temporary copies left",
          (card / "favorites.txt").read_bytes() == f"Odd/{ODD}\n".encode() and
          names == ["favorites.txt", "settings.bin"], str(names))

    # 4. Cold restart with resume off: nothing plays. The favourite is back
    #    and marked in its folder. Then an edit followed by the lid at once.
    s = Seq()
    s.wait(180)
    s.shot("idle_boot")
    for _ in range(4):
        s.press(DOWN)                    # Odd
    s.press(A)
    s.wait(40)
    s.shot("fav_idle")
    s.press(B)                           # root, cursor on Odd
    s.wait(20)
    for _ in range(4):
        s.press(UP)                      # Favorites
    s.press(A)
    s.wait(30)
    s.shot("fav_list")
    s.press(X)                           # volume 26 -> 27
    s.mark("lid_edit")
    s.set_lid(True)                      # well inside the settle time
    s.wait(120)
    s.mark("lid_closed")
    s.set_lid(False)
    s.wait(120)
    s.shot("lid_open")
    b = check.boot(work, "persist", "4-idle-favorite", s)
    r = b.shot("idle_boot")
    check("cold restart: favourite with '..' in its name loaded, nothing playing",
          r["fav_count"] == 1 and r["state"] == 0 and r["path"] == "-" and r["volume"] == 26,
          f'{r["fav_count"]} favourites, state {r["state"]}')
    r = b.shot("fav_idle")
    check("favourite mark shown in the folder while nothing plays",
          r["state"] == 0 and r["list_count"] == 1 and bits(r["row_flags"], 0) == 5,
          f'row flags {r["row_flags"]:#x}')
    r = b.shot("fav_list")
    check("Favorites list after the restart", r["list_kind"] == 1 and r["list_count"] == 1 and
          bits(r["row_flags"], 0) == 5, f'kind {r["list_kind"]} count {r["list_count"]}')
    before, closed, end = b.mark("lid_edit", -12), b.mark("lid_closed"), b.rows[-1]
    check("lid closed while idle: pending edit written at once, console sleeps and wakes",
          end["volume"] == 27 and end["saves"] == before["saves"] + 1 and end["lid"] == 0 and
          end["loops"] > closed["loops"] + 30 and end["save_failures"] == 0,
          f'saves {before["saves"]} -> {end["saves"]}, loops {closed["loops"]} -> {end["loops"]}')

    # 5. Cold restart: the lid-time write is on the card. Screen blanking
    #    30 s after the last input during playback (one 60 s track; the
    #    volume press moves the periodic write away from that moment), then
    #    a wake-only button press.
    s = Seq()
    s.wait(150)
    s.shot("after_lid")
    s.press(DOWN)
    s.press(A)                           # Settings
    s.wait(20)
    for _ in range(4):
        s.press(DOWN)                    # Screen off: never -> 30 s
    s.press(A)
    s.combo(B)
    s.wait(20)
    for _ in range(5):
        s.press(DOWN)                    # Zlong
    s.press(A)
    s.wait(30)
    s.press(A)                           # long.mp3
    s.wait(480)
    s.press(Y)                           # last input, 8 s into the track
    s.mark("blank_input")
    s.wait(1740)                         # 29 s later: still lit
    s.mark("lit")
    s.wait(240)                          # 33 s: dark
    s.mark("dark")
    s.press(START)                       # only wakes the screens
    s.wait(60)
    s.shot("woke")
    b = check.boot(work, "persist", "5-blank", s)
    check("cold restart keeps the edit made before closing the lid", b.shot("after_lid")["volume"] == 27,
          str(b.shot("after_lid")["volume"]))
    lit, dark, end = b.mark("lit"), b.mark("dark"), b.rows[-1]
    tail = [r["ui_frames"] for r in b.between(b.seq.marks["dark"] - 60, b.seq.marks["dark"])]
    check("screens blank after 30 s of playback, position written then",
          lit["ui_frames"] > b.mark("lit", -60)["ui_frames"] and len(set(tail)) == 1 and dark["state"] == 2 and
          dark["saves"] == lit["saves"] + 1, f'ui frames {tail[:1]}, saves {lit["saves"]} -> {dark["saves"]}')
    check("a button press only wakes the screens", end["state"] == 2 and end["ui_frames"] > dark["ui_frames"] and
          end["underruns"] == 0 and end["save_failures"] == 0, f'state {end["state"]}')


# --- scan: slow folder, long UTF-8 names -------------------------------------------
def group_scan(work, album, check):
    sd = work / "scan" / "sd"
    shutil.copytree(album, sd / "Music" / "Album")
    scan = sd / "Scan"
    scan.mkdir()
    for i in range(SCAN_COUNT):
        (scan / (f"{i:04d} 읽기 표시 시험용으로 일부러 길게 만든 파일 이름 " + "x" * 100 + ".mp3")).write_bytes(b"")
    dirs = utf_path()
    utf = sd.joinpath(*dirs)
    tone(utf / UTF_FILE, 700, 44100, 5, "libmp3lame", extra=["-b:a", "128k"],
         meta={"title": UTF_TITLE, "artist": "긴 이름", "album": "UTF-8"})
    # Root rows: Favorites, Settings, Drawer, Music, Scan, UTF.

    s = Seq()
    s.wait(150)
    open_album(s, 3)
    s.wait(120)
    s.combo(B)                           # root (six entries: quick)
    s.wait(30)
    s.mark("quick")
    for _ in range(4):
        s.press(DOWN)                    # Scan
    s.mark("scan")
    s.press(A)
    for i in range(12):                  # look at the display while it reads
        s.wait(29)
        s.shot(f"reading{i:02d}")
    s.wait(540)
    s.mark("scan_done")
    s.shot("scan_list")
    s.press(B)                           # root again (quick), cursor on Scan
    s.wait(30)
    s.mark("quick2")
    s.press(DOWN)                        # UTF
    for _ in range(4):
        s.press(A)                       # three folders deep, then the file
        s.wait(30)
    s.wait(90)
    s.shot("utf8")
    b = check.boot(work, "scan", "session", s)
    span = b.between(b.seq.marks["scan"], b.seq.marks["scan_done"])
    active = [r["scan_seen"] for r in span if r["scan_seen"]]
    first = next((r["frame"] for r in span if r["scan_seen"]), None)
    done = next((r["frame"] for r in span if r["list_count"] == SCAN_COUNT), None)
    check("slow folder read shows its progress (entries visited, rising)",
          len(active) >= 2 and active == sorted(active) and active[-1] <= SCAN_COUNT + 16 and
          b.mark("scan")["scan_seen"] == 0, f"{active[:4]}..{active[-2:]} in {len(active)} samples")
    delay = (first - b.seq.marks["scan"]) / 59.83 if first else -1
    check("progress appears after about 200 ms, not earlier", 0.2 <= delay <= 0.75, f"{delay:.2f} s")
    end = b.mark("scan_done")
    check("progress cleared when the list is ready",
          done is not None and end["scan_seen"] == 0 and end["list_count"] == SCAN_COUNT and
          all(r["scan_seen"] == 0 for r in span if r["frame"] >= done),
          f'{end["list_count"]} entries after {(done - b.seq.marks["scan"]) / 59.83 if done else -1:.1f} s')
    drawn = end["scan_frames"]
    check("progress frames drawn while reading, at most 10 per second",
          0 < drawn <= ((done or 0) - b.seq.marks["scan"]) / 59.83 * 10 + 2, str(drawn))
    check("quick folder opens draw no progress",
          b.mark("scan")["scan_frames"] == 0 and b.rows[-1]["scan_frames"] == drawn and
          b.mark("quick2")["list_count"] == 6, f'{b.mark("scan")["scan_frames"]} / {b.rows[-1]["scan_frames"]}')
    w = b.windows(b.seq.marks["scan"], b.seq.marks["scan_done"])
    quiet = [round(x[0], 2) for x in w if x[2] < TONE_RMS]
    check("audio keeps playing during the slow read (no underrun, no silent window)",
          not quiet and end["underruns"] == 0 and end["state"] == 2, f'{quiet[:6]} underruns {end["underruns"]}')
    shown = sorted(k for k in b.seq.shots if k.startswith("reading") and b.shot(k)["scan_seen"])
    check("screenshot taken while the indicator is shown", bool(shown), str(shown[:3]))

    r = b.shot("utf8")
    full = ("fat:/" + "/".join(dirs + [UTF_FILE])).encode()
    want_path = full[:159].decode("utf-8", "ignore").replace(" ", "_")
    want_title = UTF_TITLE.encode()[:63].decode("utf-8", "ignore")
    check("long UTF-8 path in the probe is cut between characters",
          r["path"] == want_path and len(want_path.encode()) in (157, 158) and r["state"] == 2,
          f'{len(r["path"].encode())} bytes')
    check("long UTF-8 title in the probe is cut between characters",
          r["title"] == want_title and len(want_title.encode()) == 61, f'{len(r["title"].encode())} bytes')
    check("no underruns, decode errors or failed writes with the slow folder",
          b.rows[-1]["underruns"] == 0 and b.rows[-1]["decode_errors"] == 0 and b.rows[-1]["save_failures"] == 0)
    return shown[:2]


# --- load: heavy track, large folder of long names ------------------------------------
LOAD_COUNT = 4137                    # more than a list holds (4096)
# 152 bytes shared, only the number at the end differs: every comparison of
# the sort reads through all of them. 160 characters are 14 FAT entries per
# file, so the folder stays below the 65536 entries FAT allows.
LOAD_STEM = "Radio Archives - " + "Cloudy nights on the avenue - " * 4 + "Late edition - "
LOW_LEVEL = 16384                    # main.c: the ring level the pump defends


def group_load(work, album, check):
    sd = work / "load" / "sd"
    (sd / "Music").mkdir(parents=True)
    # 44.1 kHz VBR, two tones per channel: decoding and filtering take about
    # a third of the CPU, so a starved pump shows within two seconds.
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i",
                    "aevalsrc=0.36*sin(2*PI*440*t)+0.06*sin(2*PI*185*t)|"
                    "0.16*sin(2*PI*880*t)+0.04*sin(2*PI*260*t):s=44100:d=80",
                    "-c:a", "libmp3lame", "-q:a", "1", str(sd / "Music" / "01 load.mp3")], check=True)
    years = sd / "Years"
    years.mkdir()
    for i in range(LOAD_COUNT):
        (years / f"{LOAD_STEM}{i + 1:04d}.mp3").write_bytes(b"")
    # Root rows: Favorites, Settings, Drawer, Music, Years.

    s = Seq()
    s.wait(150)
    s.files()
    s.press(A)                           # Music
    s.wait(36)
    s.press(A)                           # 01 load.mp3
    s.wait(190)
    s.press(B)                           # root, cursor on Music
    s.wait(40)
    s.press(DOWN)                        # Years
    s.wait(30)
    s.mark("open")
    s.press(A)
    s.wait(1800)                         # read about 4 s, sort about 19 s
    s.mark("listed")
    s.shot("load_list")
    s.tap(246, 149)                      # scroll bar: end of the list
    s.wait(60)
    s.shot("load_last")
    b = check.boot(work, "load", "session", s)
    start, end = b.mark("open"), b.mark("listed")
    span = b.between(b.seq.marks["open"], b.seq.marks["listed"])
    done = next((r["frame"] for r in span if r["list_count"] == 4096), None)
    took = (done - b.seq.marks["open"]) / 59.83 if done else -1
    check("heavy track plays before the folder is opened",
          start["state"] == 2 and start["rate"] == 44100 and start["underruns"] == 0 and start["list_count"] == 5,
          f'state {start["state"]}')
    check("large folder of long names is listed up to the entry limit",
          done is not None and end["list_count"] == 4096 and end["scan_seen"] == 0 and
          b.shot("load_last")["cursor"] >= 4090, f'{end["list_count"]} entries after {took:.1f} s')
    check("progress is drawn while the folder is read and sorted",
          end["scan_frames"] > 10 and b.rows[-1]["scan_frames"] == end["scan_frames"], str(end["scan_frames"]))
    # Every 512 samples (16 ms) of both channels, as heard.
    a, e = int(b.frames[b.seq.marks["open"]]), int(b.frames[b.seq.marks["listed"]])
    blocks = b.pcm[a:a + (e - a) // 512 * 512].reshape(-1, 512, 2).astype(np.float64)
    low = np.sqrt(np.mean(blocks ** 2, axis=1)).min(axis=0)
    check("heavy track is heard without a gap while the folder is read and sorted",
          (low > 75).all() and end["underruns"] == 0 and end["state"] == 2 and end["ack_timeouts"] == 0,
          f'lowest block RMS {low[0]:.0f} / {low[1]:.0f} in {len(blocks)}, underruns {end["underruns"]}')
    # The lowest ring level since boot is the one of the track start: the
    # read and the sort must not come below it (they keep the ring full).
    check("the output ring stays filled during the read and the sort",
          end["level_min"] >= min(start["level_min"], LOW_LEVEL) and end["level"] >= LOW_LEVEL,
          f'lowest {end["level_min"]} samples (before {start["level_min"]}), {end["level"]} at the end')
    check("no decode errors or failed writes under load",
          b.rows[-1]["decode_errors"] == 0 and b.rows[-1]["save_failures"] == 0 and b.rows[-1]["underruns"] == 0)


# --- longpath: resume points beyond 255 bytes ------------------------------------------
def group_longpath(work, album, check):
    sd = work / "longpath" / "sd"
    shutil.copytree(album, sd / "Music" / "Album")
    deep = sd.joinpath(*DEEP_DIRS)
    for name, hz, title in DEEP_TRACKS:
        tone(deep / name, hz, 44100, 40, "libmp3lame", extra=["-b:a", "128k"], meta={"title": title})
    card = sd / "_dsmusic"
    folder = "fat:/" + "/".join(DEEP_DIRS) + "/"
    full = (folder + DEEP_TRACKS[1][0]).encode()
    rel = full[len(b"fat:/"):]
    assert len(folder.encode()) > 255 and len(rel) > 255 and len(full) <= 511, (len(folder.encode()), len(full))
    want_path = full[:159].decode("utf-8", "ignore").replace(" ", "_")
    hz = [t[1] for t in DEEP_TRACKS] + ALBUM_HZ
    # Root rows: Favorites, Settings, Drawer, Deep, Music.

    # 1. A track with an ordinary resume point first, then the second track
    #    six folders down: favourite it and pause.
    s = Seq()
    s.wait(150)
    open_album(s, 4)
    s.wait(200)
    s.mark("prior")
    s.combo(B)                           # root
    s.wait(20)
    for _ in range(3):
        s.press(DOWN)                    # Deep
    for _ in DEEP_DIRS:
        s.press(A)                       # one folder down
        s.wait(30)
    s.press(DOWN)
    s.press(A)                           # 02, 40 s
    s.wait(240)
    s.combo(X)                           # favourite: its path below the root is over 255 bytes
    s.wait(60)
    s.press(START)                       # pause
    s.wait(120)
    s.shot("deep_paused")
    b = check.boot(work, "longpath", "1-deep", s)
    prior, end = b.mark("prior"), b.rows[-1]
    check("deep folder: track plays from a folder path of more than 255 bytes",
          prior["path"].endswith("01_Tone_A.mp3") and prior["saves"] >= 1 and end["state"] == 3 and
          end["title"] == "deep-two" and end["path"] == want_path and end["list_count"] == 2 and
          end["fav_count"] == 1 and end["underruns"] == 0 and end["save_failures"] == 0,
          f'{len(folder.encode())} byte folder, state {end["state"]} {end["title"]}')
    rec = resume_record(card)
    check("deep folder: resume point stored whole as one path, record size unchanged",
          rec["list"] == 2 and rec["path"] == full and abs(rec["ms"] - end["elapsed_ms"]) < 300 and
          rec["size"] == RECORD_STEP + RECORD, f'list {rec["list"]}, {len(rec["path"])} bytes, {rec["size"]} byte file')
    check("deep folder: favourite of more than 255 bytes written",
          (card / "favorites.txt").read_bytes() == rel + b"\n", f"{len(rel)} bytes")
    paused_ms = end["elapsed_ms"]

    # 2. Cold restart: that track, not the one before it. Then play it from
    #    the Favorites list and pause again.
    s = Seq()
    s.wait(180)
    s.shot("resumed")
    s.combo(B)                           # root, cursor on Favorites
    s.wait(20)
    s.press(A)
    s.wait(30)
    s.press(A)                           # the only favourite
    s.wait(200)
    s.press(START)                       # pause
    s.wait(120)
    s.shot("fav_paused")
    b = check.boot(work, "longpath", "2-favorite", s)
    r, end = b.shot("resumed"), b.rows[-1]
    check("cold restart resumes the track in the deep folder at its position",
          r["state"] == 3 and r["title"] == "deep-two" and r["path"] == want_path and
          abs(r["elapsed_ms"] - paused_ms) < 300 and r["list_kind"] == 0 and r["list_count"] == 2 and
          r["cursor"] == 1 and r["fav_count"] == 1,
          f'state {r["state"]} {r["title"]} {r["elapsed_ms"]} ms (paused at {paused_ms}), cursor {r["cursor"]}')
    check("long favourite plays from the Favorites list",
          end["state"] == 3 and end["title"] == "deep-two" and end["list_kind"] == 1 and end["count"] == 1 and
          end["save_failures"] == 0, f'state {end["state"]} {end["title"]} queue {end["count"]}')
    rec = resume_record(card)
    check("long favourite: resume point stored whole as one path",
          rec["list"] == 3 and rec["path"] == full and abs(rec["ms"] - end["elapsed_ms"]) < 300 and
          rec["size"] == RECORD_STEP + RECORD, f'list {rec["list"]}, {len(rec["path"])} bytes')
    paused_ms = end["elapsed_ms"]

    # 3. Cold restart: the favourite, in the Favorites list. Play on.
    s = Seq()
    s.wait(180)
    s.shot("fav_resumed")
    s.press(START)
    s.mark("play")
    s.wait(150)
    s.mark("played")
    s.shot("fav_playing")
    b = check.boot(work, "longpath", "3-resumed", s)
    r, end = b.shot("fav_resumed"), b.rows[-1]
    check("cold restart resumes the long favourite in the Favorites list at its position",
          r["state"] == 3 and r["title"] == "deep-two" and abs(r["elapsed_ms"] - paused_ms) < 300 and
          r["list_kind"] == 1 and r["list_count"] == 1 and r["cursor"] == 0 and r["count"] == 1,
          f'state {r["state"]} {r["title"]} {r["elapsed_ms"]} ms (paused at {paused_ms}), list {r["list_kind"]}')
    order = b.tones(b.seq.marks["play"] + 30, b.seq.marks["played"], hz)
    check("the resumed long favourite is the track that is heard",
          order == [DEEP_TRACKS[1][1]] and end["state"] == 2 and end["underruns"] == 0 and
          end["decode_errors"] == 0 and end["save_failures"] == 0, f'{order} state {end["state"]}')


# --- readonly, nocard ----------------------------------------------------------
def group_readonly(work, album, check):
    sd = work / "readonly" / "sd"
    shutil.copytree(album, sd / "Music" / "Album")
    s = Seq()
    s.wait(150)
    open_album(s, 3)
    s.mark("play")
    s.wait(1200)
    s.press(X)                           # an edit that cannot be written either
    s.wait(1200)
    s.mark("ended")
    s.shot("readonly")
    b = check.boot(work, "readonly", "session", s, mode="readonly")
    end = b.rows[-1]
    order = b.tones(b.seq.marks["play"], b.seq.marks["ended"], ALBUM_HZ)
    check("read-only card: the album still plays in order, no underrun",
          order == ALBUM_HZ and end["underruns"] == 0 and end["state"] == 4 and end["volume"] == 25,
          f'{order} underruns {end["underruns"]}')
    # Five track changes, the end, an edit and 40 s of playback: the old
    # code tried (and reported) a write for each. Now: the first attempt and
    # the retry after 30 s.
    check("read-only card: failed writes are spaced out (no flood)",
          1 <= end["save_failures"] <= 2 and end["saves"] == 0,
          f'{end["save_failures"]} failed, {end["saves"]} written')
    check("read-only card: nothing created on it", not (sd / "_dsmusic").exists())


def group_nocard(work, album, check):
    (work / "nocard").mkdir()
    s = Seq()
    s.wait(200)
    s.shot("nocard")
    s.press(DOWN)
    s.press(A)                           # Settings
    s.wait(20)
    s.press(A)                           # Language
    s.press(X)
    s.combo(Y)
    s.press(START)                       # nothing to play
    s.wait(330)
    s.shot("nocard_settings")
    b = check.boot(work, "nocard", "session", s, mode="nocard")
    r, end = b.shot("nocard"), b.rows[-1]
    check("no card: boots to the root with its three fixed rows",
          r["card_ok"] == 0 and r["list_count"] == 3 and r["state"] == 0 and r["ui_frames"] > 0,
          f'card {r["card_ok"]} rows {r["list_count"]}')
    check("no card: edits apply, nothing is written or reported as failed",
          (end["volume"], end["palette"], end["english"]) == (25, 1, 1) and end["saves"] == 0 and
          end["save_failures"] == 0 and end["save_state"] == 0 and end["loops"] > r["loops"],
          f'{end["saves"]} written, {end["save_failures"]} failed')


def group_pocket(work, album, check):
    sd = work / "pocket" / "sd"
    skins = sd / "_dsmusic" / "skins"
    skins.mkdir(parents=True)
    names = ["lagoon", "classicamp", "tape", "luna"]
    for skin in sorted((Path(__file__).resolve().parents[1]/"skins").glob("*.dsk")):
        if skin.stem not in names:
            shutil.copyfile(skin, skins/skin.name)
            names.append(skin.stem)
    (skins/"zz-broken.dsk").write_bytes(b"DSK1"+bytes(96))
    tone(sd/"01 바다.mp3", 520, 44100, 80, "libmp3lame",
         meta={"title":"저녁의 파도", "artist":"DS Music", "album":"Summer Mix 2007"})
    tone(sd/"02 달빛.mp3", 740, 44100, 80, "libmp3lame",
         meta={"title":"달빛", "artist":"DS Music", "album":"Summer Mix 2007"})
    (sd/"03 Letter.txt").write_text("".join(f"{i} 포구에서 온 편지\n" for i in range(1, 51)), encoding="utf8")
    Image.new("RGB", (240, 180), (239, 96, 24)).save(sd/"04 Sunset.png")
    Image.new("RGB", (190, 130), (38, 96, 236)).save(sd/"05 Ocean.jpg")
    s=Seq()
    s.wait(175)
    s.files()
    s.press(A)
    s.wait(118)
    for i,name in enumerate(names):
        if i:
            s.combo(Y)
            s.wait(20)
        s.shot(name)
    s.combo(Y)
    s.wait(35)
    s.shot("fallback")
    s.combo(UP)
    s.wait(25)
    s.tap(64,78)   # initial ㄷ
    s.tap(15,78)   # initial ㅂ
    s.wait(12)
    s.shot("find")
    s.press(Y)
    s.press(Y)
    for x,y in [(64,78),(189,108),(89,108),(15,78),(215,108),(65,140)]:
        s.tap(x,y)
    s.wait(15)
    s.shot("typed")
    s.press(A)
    s.wait(95)
    s.shot("hit")
    s.combo(RIGHT)
    s.wait(60)
    s.shot("scope")
    s.press(B)
    s.combo(START)
    s.wait(70)
    s.shot("clock")
    s.press(RIGHT)
    s.wait(24)
    s.shot("vinyl")
    s.press(RIGHT)
    s.wait(25)
    s.shot("stars")
    s.press(B)
    s.press(DOWN)
    s.press(A)
    s.wait(35)
    s.press(RIGHT)
    s.combo(X)
    s.wait(19)
    s.shot("mark")
    s.press(RIGHT)
    s.wait(18)
    s.shot("third")
    s.press(B)
    s.wait(132)
    s.press(A)
    s.wait(36)
    s.shot("reopen")
    s.combo(A)
    s.wait(20)
    s.shot("recall")
    s.press(B)
    s.press(DOWN)
    s.press(A)
    s.wait(40)
    s.combo(START)
    s.wait(42)
    s.shot("first")
    s.wait(315)
    s.shot("second")
    s.press(B)
    s.combo(LEFT)
    s.wait(1860)
    s.shot("automatic")
    s.press(START)
    s.wait(30)
    s.shot("awake")
    b=check.boot(work,"pocket","desk",s)
    def pix(name):
        raw=(b.out/f"shot-{s.shots[name]}.raw").read_bytes()
        return np.frombuffer(raw,dtype=np.uint8).reshape(384,256,4)[:192,:,2::-1]
    check("all skins", len(names)==22 and all(b.shot(n)["palette"]==i for i,n in enumerate(names)),
          [b.shot(n)["palette"] for n in names])
    check("invalid skin falls back", b.shot("fallback")["palette"]==0 and
          np.array_equal(pix("fallback")[24:120,8:104],pix("lagoon")[24:120,8:104]))
    check("initial and composed result", np.array_equal(pix("find")[42:],pix("typed")[42:]) and "달빛" in b.shot("hit")["path"], b.shot("hit")["path"])
    check("scope response", np.count_nonzero(pix("scope")[54:154,:,1]>140)>130)
    check("saver change", all(np.count_nonzero(pix(x)!=pix(y))>5000
          for x,y in [("clock","vinyl"),("vinyl","stars")]))
    check("page recall and mark", np.array_equal(pix("mark"),pix("recall")) and
          np.array_equal(pix("third"),pix("reopen")) and not np.array_equal(pix("mark"),pix("third")))
    check("slides", pix("first")[96,120,0]>215 and pix("second")[96,120,2]>210)
    check("idle clock and wake", np.count_nonzero(pix("automatic")!=pix("clock"))<7000 and
          b.shot("awake")["state"]==2)
    check("pocket ring", b.rows[-1]["underruns"]==0, b.rows[-1]["underruns"])
    s2=Seq()
    s2.wait(200)
    s2.press(DOWN)
    s2.press(A)
    s2.wait(44)
    s2.shot("restored")
    next_boot=check.boot(work,"pocket","boot",s2)
    raw=(next_boot.out/f"shot-{s2.shots['restored']}.raw").read_bytes()
    check("bookmark survives restart",np.array_equal(pix("mark"),np.frombuffer(raw,dtype=np.uint8).reshape(384,256,4)[:192,:,2::-1]))


def group_synth(work, album, check):
    import extras
    sd = work / "synth" / "sd"
    extras.synth_files(sd)
    s = Seq()
    s.wait(160)
    s.press(DOWN)
    s.press(DOWN)
    formats = ["mod", "xm", "s3m", "nsf", "gbs", "vgm"]
    for name in formats:
        s.press(DOWN)
        s.press(A)
        s.wait(150)
        s.shot(name)
    b = check.boot(work, "synth", "music", s)
    for name in formats:
        r = b.shot(name)
        t = s.shots[name]
        w = b.windows(t-56, t)
        peak = max((v[2] for v in w), default=0)
        check(name+" sound", r["path"].endswith("."+name) and r["state"] == 2 and peak>20,
              (r["path"], r["state"], r["elapsed_ms"], round(peak)))
    check("synthesis heap stays within main RAM", max(r["heap_peak"] for r in b.rows) < 2*1024*1024)
    check("synthesis ring", b.rows[-1]["underruns"]==0, b.rows[-1]["underruns"])


def group_cinema(work, album, check):
    import extras
    extras.cinema(work / "cinema" / "sd")
    s = Seq()
    s.wait(160)
    s.files()
    s.press(A)
    s.wait(120)
    s.shot("movie")
    s.wait(95)
    s.shot("next")
    s.press(B)
    s.press(DOWN)
    s.press(A)
    s.wait(90)
    s.shot("png")
    s.press(B)
    s.press(DOWN)
    s.press(A)
    s.wait(23)
    for i in range(5):
        s.shot("gif"+str(i))
        s.wait(16)
    b = check.boot(work, "cinema", "view", s)
    def pix(name):
        data = (b.out / f"shot-{s.shots[name]}.raw").read_bytes()
        return np.frombuffer(data, dtype=np.uint8).reshape(384, 256, 4)[:192,:,2::-1]
    check("DPG motion", np.count_nonzero(pix("movie")[40:150,48:208]!=pix("next")[40:150,48:208])>4000)
    check("DPG audio", b.tones(s.shots["movie"], s.shots["next"], [620]) == [620])
    c = pix("png")[95,128]
    check("PNG colors", c[0]>200 and c[2]<60, c)
    colors = [int(pix("gif"+str(i))[95,128,0]) for i in range(5)]
    check("GIF motion", max(colors)>210 and min(colors)<60, colors)
    check("movie ring", b.rows[-1]["underruns"]==0, b.rows[-1]["underruns"])


def group_convert(work, album, check):
    sd = work / "convert" / "sd"
    sd.mkdir(parents=True)
    source = sd.parent / "clip.mp4"
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                    "testsrc2=size=240x160:rate=25:duration=7", "-f", "lavfi", "-i",
                    "sine=frequency=700:duration=7", "-c:v", "mpeg4", "-c:a", "aac",
                    "-shortest", str(source)], check=True)
    subprocess.run([sys.executable, str(Path(__file__).resolve().parents[1]/"tools/to_dpg.py"),
                    str(source), str(sd/"Film.dpg")], check=True)
    s = Seq()
    s.wait(175)
    s.files()
    s.press(A)
    s.wait(100)
    s.shot("first")
    s.wait(65)
    s.shot("second")
    s.press(START)
    s.wait(30)
    s.shot("paused")
    s.press(START)
    s.wait(65)
    s.shot("again")
    b = check.boot(work, "convert", "play", s)
    def frame(name):
        return (b.out / f"shot-{s.shots[name]}.raw").read_bytes()[:192*256*4]
    check("converted movie motion", frame("first")!=frame("second") and frame("second")!=frame("again"))
    check("converted MP2", b.tones(s.shots["first"], s.shots["second"], [700]) == [700])
    check("pause and resume", b.shot("paused")["state"]==3 and b.shot("again")["state"]==2)
    check("movie ring", b.rows[-1]["underruns"]==0, b.rows[-1]["underruns"])


def group_timer(work, album, check):
    sd = work / "timer" / "sd"
    tone(sd / "Radio.wav", 480, 16000, 924, "pcm_u8", channels=1)
    s = Seq()
    s.wait(150)
    s.files()
    s.press(A)
    s.wait(130)
    s.mark("timer")
    s.combo(DOWN)
    s.wait(20)
    s.shot("armed")
    s.wait(54100)
    b = check.boot(work, "timer", "sleep", s)
    start = s.marks["timer"] + 3
    paused = next((r["frame"] for r in b.rows if r["frame"] > start and r["state"] == 3), 0)
    seconds = (paused-start)/59.826
    check("15 minute automatic pause", 899 <= seconds <= 901 and b.rows[-1]["state"] == 3,
          f"{seconds:.2f} seconds, final state {b.rows[-1]['state']}")
    check("audible before and quiet after", b.tones(start+53500, start+53700, [480]) == [480] and
          np.abs(b.pcm[-32768:].astype(float)).mean() < SILENT_RMS)
    check("no underruns during 15 minutes", b.rows[-1]["underruns"] == 0)


def group_covers(work, album, check):
    sd = work / "covers" / "sd"
    sd.mkdir(parents=True)
    # Different sleeves, with a solid central patch for the pixel probes.
    from PIL import ImageDraw
    for dest, size, color in [(sd / "cover.jpg", 390, (16, 198, 77)), (work / "art.jpg", 401, (205, 19, 25))]:
        sleeve = Image.new("RGB", (size, size), color)
        draw = ImageDraw.Draw(sleeve)
        draw.ellipse((240, 42, 346, 148), fill=(255, 240, 168))
        draw.polygon([(0, 125), (220, 295), (size, 185), (size, size), (0, size)], fill=(19, 58, 74))
        draw.polygon([(0, 270), (115, 305), (size, 254), (size, size), (0, size)], fill=(23, 32, 56))
        sleeve.save(dest)
    tone(work / "test.mp3", 450, 44100, 12, "libmp3lame")
    subprocess.run(["ffmpeg", "-v", "error", "-i", str(work / "test.mp3"), "-i", str(work / "art.jpg"),
                    "-map", "0:a", "-map", "1:v", "-c", "copy", "-id3v2_version", "3",
                    "-disposition:v", "attached_pic", str(sd / "01 Photo.mp3")], check=True)
    tone(sd / "02 Mono.wav", 700, 32000, 9, "pcm_u8", channels=1)
    tone(sd / "03 Studio.wav", 920, 44100, 9, "pcm_s32le")
    s = Seq()
    s.wait(150)
    s.files()
    s.press(A)
    for i, name in enumerate(("id3", "folder", "studio")):
        if i:
            s.press(R)
        s.wait(170)
        s.shot(name)
    s.combo(DOWN)
    s.wait(20)
    s.shot("sleep")
    b = check.boot(work, "covers", "player", s)
    def rgb(name):
        raw = (b.out / f"shot-{s.shots[name]}.raw").read_bytes()
        return np.frombuffer(raw, dtype=np.uint8).reshape(384, 256, 4)[72, 56, 2::-1]
    check("ID3 JPEG before folder cover", rgb("id3")[0] > 175 and rgb("id3")[1] < 60, rgb("id3"))
    check("cover.jpg on WAV", rgb("folder")[1] > 170 and rgb("folder")[0] < 60, rgb("folder"))
    heard = b.tones(210, s.frame-1, [450, 700, 920])
    check("MP3, 8-bit mono and 32-bit stereo WAV", heard == [450, 700, 920], heard)
    check("no underruns during cover reads", b.rows[-1]["underruns"] == 0)


def group_media(work, album, check):
    # The browser and play queue share an entry array. Only sound files
    # may reach the queue, even when pictures sort between two tracks.
    sd = work / "media" / "sd"
    sd.mkdir(parents=True)
    tone(sd / "01 Radio.wav", 550, 44100, 30, "pcm_s16le")
    (sd / "01 Radio.lrc").write_text("[00:00.00]우리 동네 라디오\n[00:02.00]창문을 열면\n"
                                       "[00:05.00]여름이 들려온다\n", encoding="utf8")
    (sd / "02 편지.txt").write_bytes(("7월 19일, 맑음\r\n\r\n"
                                       "오랜만에 서랍에서 꺼낸 라디오.\r\n"
                                       "주파수를 조금씩 돌리다 보니\r\n"
                                       "그 여름에 듣던 노래가 나왔다.\r\n\r\n"
                                       "테이프 맨 끝에 녹음해 뒀는데\r\n"
                                       "마지막 소절이 잘려서 늘 거기서\r\n"
                                       "다시 처음으로 감곤 했지.\r\n\r\n"
                                       "두 번째 쪽\r\n" + "가나다 ABC " * 90).encode("cp949"))
    pic = Image.new("RGB", (799, 501), (8, 48, 145))
    for y in range(501):
        pic.paste((20, 57 + y//4, 148 + y//5), (0, y, 799, y+1))
    from PIL import ImageDraw
    pen = ImageDraw.Draw(pic)
    pen.ellipse((475, 54, 601, 180), fill=(255, 236, 163))
    pen.polygon([(0, 380), (245, 197), (560, 460), (799, 295), (799, 501), (0, 501)], fill=(24, 89, 82))
    pic.save(sd / "03 Hill.jpg")
    pic.transpose(Image.Transpose.FLIP_LEFT_RIGHT).save(sd / "04 Hill.bmp")
    (sd / "05 Mix.m3u8").write_text("#EXTM3U\n../outside.wav\n02 편지.txt\n06 Sea.wav\n"
                                     "01 Radio.wav\n06 Sea.wav\n", encoding="utf-8-sig")
    tone(sd / "06 Sea.wav", 890, 48000, 5, "pcm_s24le", channels=1)
    src = {p.name: p.read_bytes() for p in sd.iterdir()}
    s = Seq()
    s.wait(145)
    # Behind the fixed rows sound files and playlists come ahead of the others.
    s.files()
    s.press(A)
    s.wait(42)
    s.shot("wav")
    s.press(SELECT)
    s.wait(20)
    s.shot("early")
    s.wait(91)
    s.shot("lyrics")
    s.press(B)
    for label in ("book", "jpeg", "bmp", "playlist"):
        if label == "playlist":
            for _ in range(4):
                s.press(UP)
        else:
            for _ in range(3 if label == "book" else 1):
                s.press(DOWN)
        s.press(A)
        s.wait(108)
        s.shot(label)
        if label == "book":
            s.press(RIGHT)
            s.wait(20)
            s.shot("next")
        if label != "playlist":
            s.press(B)
    s.press(A)
    s.wait(92)
    s.shot("mono")
    s.press(R)
    s.wait(80)
    s.shot("again")
    s.press(B)
    s.wait(42)
    s.shot("back")
    b = check.boot(work, "media", "views", s)
    def pixels(key):
        data = (b.out / f"shot-{s.shots[key]}.raw").read_bytes()
        return np.frombuffer(data, dtype=np.uint8).reshape(384, 256, 4)[:192, :, :3]
    check("non-audio entries excluded", b.shot("wav")["count"] == 2)
    check("lyrics advance", np.count_nonzero(pixels("early")[22:165] != pixels("lyrics")[22:165]) > 400)
    check("CP949 page turn", np.count_nonzero(pixels("book")[22:165] != pixels("next")[22:165]) > 900)
    for name, x in (("jpeg", 170), ("bmp", 85)):
        rgb = pixels(name)[54, x, ::-1]
        check(name + " centered and scaled", rgb[0] > 230 and rgb[1] > 200 and
              np.all(pixels(name)[0] == 0), str(rgb))
    w = b.windows(s.shots["wav"], s.shots["playlist"])
    check("continuous audio while reading", w and min(x[2] for x in w) > TONE_RMS and
          b.shot("playlist")["underruns"] == 0)
    check("M3U8 duplicates, filtering, relative paths", b.shot("playlist")["list_kind"] == 3 and
          b.shot("playlist")["list_count"] == 3 and b.shot("mono")["count"] == 3)
    flags = b.shot("mono")["row_flags"]
    check("only the audible duplicate marked", bits(flags, 0) & 2 and not bits(flags, 2) & 2, hex(flags))
    heard = b.tones(s.shots["wav"], s.shots["back"], [550, 890])
    check("16-bit stereo and 24-bit mono WAV", heard == [550, 890, 550], str(heard))
    check("playlist back", b.shot("back")["list_kind"] == 0 and b.shot("back")["cursor"] == 4)
    check("all media unchanged", all((sd / key).read_bytes() == data for key, data in src.items()))


def main():
    work, evidence = Path(sys.argv[1]), Path(sys.argv[2])
    evidence.mkdir(parents=True, exist_ok=True)
    album = work / "tones" / "Album"
    make_album(album)
    groups = [("convert", group_convert), ("pocket", group_pocket), ("synth", group_synth), ("cinema", group_cinema), ("covers", group_covers), ("media", group_media), ("main", group_main), ("persist", group_persist), ("scan", group_scan), ("load", group_load),
              ("longpath", group_longpath), ("readonly", group_readonly), ("nocard", group_nocard)]
    if os.environ.get("NTR_LONG_TESTS") == "1":
        groups.append(("timer", group_timer))
    only = os.environ.get("NTR_TEST_GROUPS")        # debugging aid: "scan,nocard"
    if only:
        groups = [g for g in groups if g[0] in only.split(",")]
    checks = {name: Checks(name) for name, _ in groups}

    def run(item):
        name, fn = item
        try:
            return fn(work, album, checks[name])
        except Exception:           # reported with the group's other checks
            import traceback
            checks[name]("scenario completed", False, traceback.format_exc())
            return None

    # Independent cards: one emulator each, side by side.
    with ThreadPoolExecutor(max_workers=min(len(groups), os.cpu_count() or 1)) as pool:
        returned = dict(zip((name for name, _ in groups), pool.map(run, groups)))

    results, failures = {}, []
    for name, _ in groups:
        for b in checks[name].boots:
            print(b.summary)
    for name, _ in groups:
        for title, ok, detail in checks[name].items:
            key = title if name == "main" else f"{name}: {title}"
            results[key] = {"ok": ok, "detail": detail}
            print(("PASS " if ok else "FAIL ") + key + (f": {detail}" if detail else ""))
            if not ok:
                failures.append(key)

    # Evidence.
    for name, _ in groups:
        for b in checks[name].boots:
            prefix = "" if name == "main" else b.label.replace("/", "-") + "-"
            for shot, frame in b.seq.shots.items():
                if shot.startswith("reading") and shot not in (returned.get("scan") or []):
                    continue
                save_png((b.out / f"shot-{frame}.raw").read_bytes(), evidence / f"{prefix}{shot}.png")
            shutil.copyfile(b.out / "probe.txt",
                            evidence / ("probe.txt" if name == "main" else f"probe-{prefix[:-1]}.txt"))
    session = returned.get("main")
    if session:
        with wave.open(str(evidence / "album.wav"), "wb") as wf:
            a, e = int(session.frames[session.seq.marks["play"]]), int(session.frames[session.seq.marks["ended"]])
            wf.setnchannels(2)
            wf.setsampwidth(2)
            wf.setframerate(32728)
            wf.writeframes(session.pcm[a:e].tobytes())
        timing = timing_report(session)
        (evidence / "timing.json").write_text(json.dumps(timing, indent=2, ensure_ascii=False))
        print(json.dumps(timing, indent=2, ensure_ascii=False))
    (evidence / "results.json").write_text(json.dumps(results, indent=2, ensure_ascii=False))
    if failures:
        print("FAILED:", ", ".join(failures))
        sys.exit(1)
    if only:
        print("PARTIAL RUN (NTR_TEST_GROUPS): not a complete test")
        sys.exit(1)
    print(f"all NTR emulator checks passed ({len(results)})")


if __name__ == "__main__":
    main()
