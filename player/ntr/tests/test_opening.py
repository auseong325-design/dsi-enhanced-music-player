#!/usr/bin/env python3
"""The picture while the player starts on the emulated DS (see tests/opening_film.py).

usage: test_opening.py WORKDIR      with ./run (melonds_ntr.cpp) and ds_music.nds, as for test_ntr.py
"""
import os
import struct
import sys
from pathlib import Path

sys.path.append(str(Path(__file__).resolve().parents[2] / "tests"))
from opening_film import FADES, artwork, check, check_sound, pixels     # noqa: E402
from test_ntr import *     # noqa: E402

FRAMES = 300
os.environ["OPENING"] = "1"                     # the console starts at the first frame


def options(quiet):
    """pocket.bin as pocket.c writes it: one valid copy."""
    body = struct.pack("<II4B", 0x31534D44, 1, 0, 0, 0, quiet) + bytes(24 * 16)
    check = 2166136261
    for b in body:
        check = (check ^ b) * 16777619 & 0xFFFFFFFF
    return (body + struct.pack("<I", check)).ljust(1024, b"\0")


def film(work, name, press=None, mode="card", pocket=None):
    folder = work / "opening" / name
    if pocket:
        (folder / "sd/_dsmusic").mkdir(parents=True, exist_ok=True)
        (folder / "sd/_dsmusic/pocket.bin").write_bytes(pocket)
    tone(folder / "sd/A.mp3", 440, 44100, 20, "libmp3lame", extra=("-b:a", "128k"))
    (folder / "sequence.txt").write_text("".join(
        f"{A if press and press <= i < press + 5 else 0} 0 -1 -1 1\n" for i in range(FRAMES)))
    shutil.copyfile(work / "ds_music.nds", folder / "ds_music.nds")
    subprocess.run([str(work / "run"), mode], cwd=folder, check=True, capture_output=True)
    raw = np.stack([np.fromfile(folder / f"shot-{i}.raw", np.uint8).reshape(384, 256, 4)[..., 2::-1] for i in range(FRAMES)])
    for i in range(FRAMES):
        (folder / f"shot-{i}.raw").unlink()
    return folder, raw.astype(int), np.fromfile(folder / "out.s16", "<i2").reshape(-1, 2).astype(int), np.loadtxt(folder / "frames.txt", dtype=int)


def switch_off(work):
    """Off in the settings, by hand. What the card keeps of it."""
    folder = work / "opening/switch"
    tone(folder / "sd/A.mp3", 440, 44100, 20, "libmp3lame", extra=("-b:a", "128k"))
    s = Seq()
    s.wait(130)
    s.press(DOWN)
    s.press(A)                          # Settings
    s.wait(12)
    for _ in range(10):
        s.press(DOWN)
    s.shot("on")
    s.press(A)
    s.wait(8)
    s.shot("off")
    s.wait(200)                         # saved two seconds after the last change
    (folder / "sequence.txt").write_text("\n".join(s.lines) + "\n")
    shutil.copyfile(work / "ds_music.nds", folder / "ds_music.nds")
    subprocess.run([str(work / "run"), "card"], cwd=folder, check=True, capture_output=True)
    on, off = (np.fromfile(folder / f"shot-{s.shots[n]}.raw", np.uint8).reshape(384, 256, 4)[..., 2::-1] for n in ("on", "off"))
    Image.fromarray(off).save(folder / "off.png")
    rows = np.flatnonzero((on != off).any(axis=(1, 2)))
    assert len(rows) and rows.max() - rows.min() < 24, ("more than one row changed", rows)
    return (folder / "sd/_dsmusic/pocket.bin").read_bytes()


def main():
    work = Path(sys.argv[1]).resolve()
    want = artwork("ds")
    folder, raw, sound, at = film(work, "whole")
    first, whole, ready = check("ds", raw, raw[-1], want)
    for i in (*range(first + 1, whole + 1, 4), whole + 12, ready):
        Image.fromarray(raw[i].astype(np.uint8)).save(folder / f"{i - first:03d}.png")
    bell = check_sound("ds", sound, at, first, whole)
    print(f"PASS opening: artwork after {whole - first} frames, bell at {bell:.1f}, player after {ready - first}")
    for press in (first + 12, first + 45):
        _, cut, sound, at = film(work, f"cut-{press - first}", press)
        early = next(i for i in range(press, FRAMES) if pixels(cut[i, 192:], raw[-1, 192:]).mean() < .2)
        assert early - press <= FADES + 12, (press, early)
        assert not pixels(cut[-1], raw[-1]).any(), (press, "the press reached the player")
        assert abs(sound[at[first]:at[press]]).max() > 1000, press
        assert abs(sound[at[press + FADES // 2 + 4]:]).max() < 16, (press, "it goes on after the press")
        print(f"PASS press at {press - first}: player after {early - first}")
    kept = switch_off(work)
    assert kept[:12] == options(1)[:12], kept[:12].hex()
    for quiet, pocket in ((0, options(0)), (1, options(1)), (2, kept)):
        _, raw, sound, at = film(work, f"quiet-{quiet}", pocket=pocket)
        begun, done, there = check("ds", raw, raw[-1], want)
        assert (done - begun, there - begun) == (whole - first, ready - first), (quiet, begun, done, there)
        assert (abs(sound).max() < 16) == bool(quiet), (quiet, abs(sound).max())
    print("PASS setting: the same picture, silent once it is switched off in the settings")
    folder, raw, *_ = film(work, "nocard", mode="nocard")
    first, whole, ready = check("ds without a card", raw, raw[-1], want)
    print(f"PASS no card: player after {ready - first}")


if __name__ == "__main__":
    main()
