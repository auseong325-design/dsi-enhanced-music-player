#!/usr/bin/env python3
"""Run the complete optional sample ZIP in the same stage as test_reading.py."""
import hashlib
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile

import numpy as np

from test_reading import differ, frame, portrait
from test_rom import A, B, DOWN, HERE, RIGHT, START, UP, X, Y, Card, Sequence, SOURCE, make_song

VERSION = "0.53.0-dev"
SONG = "samples.flac"
MUSIC = [911, 1103]
NAMES = ("text", "md", "pdf", "pages", "avi", "mp4", "dpg", "jpeg",
         "webp", "gif", "epub", "cbz", "webm", "ts", "force")
STEP = 280
# Music must resume within this many VBlanks of leaving a video with B.
RESUME_LIMIT = 20
# Video output can stay loud for a few VBlanks after B, and the next input
# arrives 38 VBlanks (DOWN) and 69 VBlanks (A) later. Search and check only
# inside that gap.
RESUME_SKIP = 3
RESUME_SEARCH = 60
RESUME_RUN = 3
RESUME_WINDOW = (25, 60)
# The public player has no Xvid decoder. An Xvid AVI in the sample ZIP is
# converted once per run with the PC converter, as a user would, and only
# the copy on the emulator card is replaced. The ZIP stays as it is.
PRESET = "balanced"
PREPARED = {}


def video_tags(data):
    """FourCCs of the first video stream of an AVI: stream handler and compression."""
    if data[:4] != b"RIFF" or data[8:12] != b"AVI ":
        return set()
    head = data[:65536]
    i = head.find(b"strh")
    while i >= 0:
        if head[i + 8:i + 12] == b"vids":
            tags = {head[i + 12:i + 16].upper()}
            j = head.find(b"strf", i)
            if j >= 0:
                tags.add(head[j + 24:j + 28].upper())    # BITMAPINFOHEADER.biCompression
            return tags
        i = head.find(b"strh", i + 4)
    return set()


def prepared(name, data):
    """MJPEG AVI made from an Xvid sample by prepare_media, once per run.

    Returns the converted file and its SHA-256. The file keeps the sample's
    name, so the card lists it in the same place.
    """
    key = hashlib.sha256(data).digest()
    if key not in PREPARED:
        from prepare_media import prepare
        work = Path(tempfile.mkdtemp(prefix="xvid-prepared-", dir=HERE))
        original = work / "original" / Path(name).name
        original.parent.mkdir()
        original.write_bytes(data)
        out, = prepare(original, work / "converted", PRESET)
        converted = out.read_bytes()
        assert out.name == original.name, (out.name, original.name)
        assert b"MJPG" in video_tags(converted) and b"XVID" not in video_tags(converted), out
        assert original.read_bytes() == data, "converter changed its source"
        PREPARED[key] = (out, hashlib.sha256(converted).digest())
        print(f"{name}: Xvid sample converted with prepare_media '{PRESET}' to MJPEG AVI "
              f"({len(data):,} B -> {len(converted):,} B), reused for every pass", flush=True)
    return PREPARED[key]


def tone(a, freq):
    """Per-channel amplitude of `freq` in `a`, Hann-windowed projection."""
    n = len(a)
    w = np.hanning(n)
    t = np.arange(n) / 48000
    return np.array([2 * abs(np.dot(a[:, c] * w, np.exp(-2j * np.pi * f * t))) / w.sum()
                     for c, f in enumerate(freq)])


def music_frame(card, f):
    """One VBlank of the restored FLAC: both channels loud and nearly pure tone.

    Video tracks reach about 9800 but at other frequencies, and a partial
    VBlank where music starts in the middle fails the purity ratio.
    """
    a = card.pcm[card.frames[f]:card.frames[f + 1]].astype(np.int32)
    peak = abs(a).max(axis=0)
    return bool(np.all(peak > 5000) and np.all(tone(a, MUSIC) > 0.85 * peak))


def resume_delay(card, b):
    """VBlanks from B to the first of RESUME_RUN consecutive music VBlanks."""
    for k in range(RESUME_SKIP, RESUME_SEARCH - RESUME_RUN + 2):
        if all(music_frame(card, b + k + i) for i in range(RESUME_RUN)):
            return k
    return None


def resume_window(card, b):
    first, last = RESUME_WINDOW
    a = card.pcm[card.frames[b + first]:card.frames[b + last]].astype(np.int32)
    n = len(a)
    spectrum = np.fft.rfft(a * np.hanning(n)[:, None], axis=0)
    measured = abs(spectrum).argmax(axis=0) * (48000 / n)
    peak = abs(a).max(axis=0)
    ok = (np.max(abs(measured - MUSIC)) < 2 and np.all(peak > 5000) and peak.max() < 30000
          and np.all(tone(a, MUSIC) > 0.9 * peak))
    return ok, measured, peak


def check_resume(card, mode, base):
    """Measure how long the FLAC takes to return after each video's B.

    Runs before the screenshot checks so that a late return, which also
    shifts every following input, is reported as its own cause.
    """
    failed = []
    for j in (4, 5, 6, 12, 13, 14):
        b = base + STEP * j + (355 if NAMES[j] == "force" else 211)
        # A video or the silent fallback must own the output just before B,
        # otherwise an early return or a missed input would look instant.
        before = music_frame(card, b - 1)
        delay = None if before else resume_delay(card, b)
        ok, measured, peak = resume_window(card, b)
        if before:
            shown = "music already playing before B"
        elif delay is None:
            shown = f"none within {RESUME_SEARCH} VBlanks"
        else:
            shown = f"{delay} VBlanks ({(card.frames[b + delay] - card.frames[b]) / 48:.0f} ms)"
        print(f"{mode} {j + 1:02} {NAMES[j]} music after B: {shown}; "
              f"B+{RESUME_WINDOW[0]}..{RESUME_WINDOW[1]} {measured.round(1).tolist()} Hz "
              f"peak {peak.tolist()}", flush=True)
        if delay is None or delay > RESUME_LIMIT or not ok:
            failed.append((NAMES[j], "before B" if before else delay))
    assert not failed, (mode, "music resumed late or wrong after B", failed, RESUME_LIMIT)


def sample(mode, archive, english=False):
    shift = 150 if english else 0
    base = 430 + shift
    card = Card(mode, "samples-en" if english else "samples", song=SONG)
    with ZipFile(archive) as z:
        assert len(z.infolist()) == len(NAMES)
        before = {}
        for i, name in enumerate(sorted(z.namelist()), 1):
            assert name.startswith(f"DSi Music Samples/{i:02} ") and name.count("/") == 1
            assert "\\" not in name and ".." not in name
            before[name] = hashlib.sha256(z.read(name)).digest()
        z.extractall(card.root)
        archived = dict(before)
        replaced = {}
        for name in sorted(before):
            data = z.read(name)
            if not name.lower().endswith(".avi") or b"XVID" not in video_tags(data):
                continue
            path, digest = prepared(name, data)
            (card.root / name).write_bytes(path.read_bytes())
            before[name] = digest
            replaced[name] = (path, digest)
            print(f"{mode}{'-en' if english else ''} card: {name} is the converted MJPEG copy; "
                  "the archived Xvid file is unchanged", flush=True)
    last = base + (len(NAMES) - 1) * STEP
    s = Sequence(last + 500)
    if english:
        # Change language from a fresh card. Leave the same Korean
        # filenames, book and audio in place for both passes.
        for n, key in enumerate((START, X, X, A, START)):
            s.press(100 + n * 30, key)
    for when, key in [(109, Y), (154, DOWN), (196, A), (260, B), (315, UP), (358, A)]:
        s.press(when + shift, key, 8)
    shots = {133 + shift: "root", 234 + shift: "music", 340 + shift: "select",
             400 + shift: "files", last + 452: "last"}
    for j, name in enumerate(NAMES):
        start = base + STEP * j
        s.press(start, A, 8)
        if name == "force":
            for when, key in [(78, X), (110, DOWN), (140, RIGHT), (170, A)]:
                s.press(start + when, key, 8)
            shots[start + 150] = "menu"
            shots[start + 269] = name
            shots[start + 326] = "force-next"
            s.press(start + 355, B, 9)
            break
        shots[start + (142 if name == "jpeg" else 104)] = name
        if name == "epub":
            s.press(start + 122, START, 7)
            shots[start + 143] = "tools"
            s.press(start + 151, A, 7)
        elif j < 4 or name in ("jpeg", "webp"):
            s.press(start + (151 if name == "jpeg" else 122), X, 7)
        elif name == "cbz":
            s.press(start + 122, Y, 7)
        shots[start + 192] = name + "-next"
        s.press(start + 211, B, 9)
        s.press(start + 249, DOWN, 7)
    card.run("samples", s, {}, capture=shots)
    check_resume(card, mode + '-en' if english else mode, base)
    images = {name: frame(card, when, name) for when, name in shots.items()}
    for name in NAMES:
        ink = differ(images[name][:192], images[name + "-next"][:192])
        assert ink > 300, (name, ink)
        if name in ("jpeg", "webp", "gif", "cbz", "webm", "ts", "force"):
            # Check actual coloured water, including the dusk scene. An
            # animated loading message must not count as a view.
            for side in (name, name + "-next"):
                sea = images[side][122:160, 110:146]
                assert 20 < sea.mean() < 170 and sea[..., 2].mean() > 60, side
    assert portrait(images["epub-next"][:192]) and portrait(images["epub-next"][192:]), mode
    for name, expected in before.items():
        assert hashlib.sha256((card.root / name).read_bytes()).digest() == expected
    # The ZIP still holds the original files, the Xvid one included, and the
    # converted copy that is reused by the next pass is intact.
    with ZipFile(archive) as z:
        assert {name: hashlib.sha256(z.read(name)).digest() for name in z.namelist()} == archived
    for name, (path, digest) in replaced.items():
        assert hashlib.sha256(path.read_bytes()).digest() == digest, path
    assert card.config()["english"] == str(int(english))
    card.signal(226 + shift, base + STEP * 4 - 10, MUSIC)
    card.signal(base + STEP * 7 - 10, base + STEP * 12 - 10, MUSIC)
    for j in (4, 5, 6, 12, 13):
        start = base + STEP * j
        card.signal(start + 85, start + 180, [733, 1169] if j < 7 else [601, 1103])
    card.silence(last + 259, last + 335)
    card.signal(last + 420, last + 490, MUSIC)
    language = "English" if english else "Korean"
    converted = (f", {len(replaced)} Xvid AVI played as the PC-converted MJPEG copy "
                 "(archive original kept)") if replaced else ""
    print(f"{mode} samples PASS, {language} UI, {len(NAMES)} Korean filenames, reading with "
          f"stereo music, video sound and silent fallback, music restored, sources unchanged{converted}",
          flush=True)
    return images["tools"]


if __name__ == "__main__":
    make_song(SONG, 44100, 110, "0.36*sin(2*PI*911*t)", "0.24*sin(2*PI*1103*t)", "Now playing")
    modes = sys.argv[3] if len(sys.argv) > 3 else "both"
    source = SOURCE / f"DSi-Music-{VERSION}-Samples.zip"
    expected = source.with_suffix(".zip.sha256").read_text(encoding="ascii").split()
    assert expected == [hashlib.sha256(source.read_bytes()).hexdigest(), source.name]
    for route in (("sd", "slot") if modes == "both" else (modes,)):
        ko = sample(route, source)
        en = sample(route, source, english=True)
        assert not differ(ko[:192], en[:192]), (route, "same original Korean text")
        assert differ(ko[192:], en[192:]) > 500, (route, "reading tools language")
