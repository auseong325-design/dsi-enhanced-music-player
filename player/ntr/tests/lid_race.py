#!/usr/bin/env python3
"""DS Music (NTR): lid reopened while the console is entering sleep.

usage: lid_race.py WORKDIR
WORKDIR holds ./run (melonds_ntr.cpp) and ds_music.nds (links are fine). Every
run boots in its own new, empty folder made inside WORKDIR (tempfile), with an
empty card (sd/) and the player idle (nothing playing, so the player's own lid
sleep applies). The harness runs there and reads the ROM through a link; that
folder alone is removed afterwards. Nothing else in WORKDIR (sd/, slot.img*,
other files) is created, changed or removed. Exit status 0 when every check
passes.

The ARM9 main loop asks for sleep (systemSleep) once the lid has stayed closed
for 300 ms with nothing audible. The ARM7 then lowers the speaker bias, arms
the lid-open IRQ and looks at the lid once more right before it sleeps; a lid
already open by then cancels the sleep. A lid opened in between used to leave
the console asleep with the lid open.

  race      close for each delay, open 54 frames: the player must run in
            the last 30 of them; then close 4, open 55: must run again
  sweep     the same for every delay 15..40 frames (finer boundary)
  sleeps    closed 120 frames: no loop progress in the last 80 of them
            (the real sleep still happens), then it wakes on opening
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_ntr import Seq, at, probe_rows  # noqa: E402

RACE = [1, 5, 14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 30, 60]
SWEEP = list(range(15, 41))


def run(work, seq):
    # Each boot gets a fresh, empty folder of its own inside WORKDIR: nothing
    # the player wrote in an earlier run (settings.bin) carries over, and no
    # file already in WORKDIR is touched. Only this folder is removed again.
    with tempfile.TemporaryDirectory(prefix="lid-race-", dir=work) as tmp:
        tmp = Path(tmp)
        rom = tmp / "ds_music.nds"
        try:
            os.symlink(work / "ds_music.nds", rom)
        except OSError:
            shutil.copyfile(work / "ds_music.nds", rom)
        (tmp / "sd").mkdir()
        (tmp / "sequence.txt").write_text("\n".join(seq.lines) + "\n")
        p = subprocess.run([str(work / "run")], cwd=tmp, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT)
        if p.returncode:
            sys.exit(f"run failed {p.returncode}: {p.stdout[-400:]!r}")
        return probe_rows(tmp / "probe.txt")


def progress(rows, start, end):
    return at(rows, end)["loops"] - at(rows, start)["loops"]


def flips(work, delays):
    s = Seq()
    s.wait(172)
    for d in delays:
        s.set_lid(True)
        s.wait(d)
        s.set_lid(False)
        s.wait(54)
        s.mark(f"open-{d}")
        s.set_lid(True)
        s.wait(4)
        s.set_lid(False)
        s.wait(55)
        s.mark(f"recover-{d}")
    rows = run(work, s)
    stuck = [d for d in delays if progress(rows, s.marks[f"open-{d}"] - 30, s.marks[f"open-{d}"] - 1) <= 0]
    lost = [d for d in delays
            if progress(rows, s.marks[f"recover-{d}"] - 30, s.marks[f"recover-{d}"] - 1) <= 0]
    return stuck, lost, rows[-1]["loops"]


def sleeps(work):
    s = Seq()
    s.wait(172)
    s.set_lid(True)
    s.mark("closed")
    s.wait(120)
    s.mark("closed_end")
    s.set_lid(False)
    s.wait(60)
    s.mark("open")
    rows = run(work, s)
    asleep = progress(rows, s.marks["closed"] + 40, s.marks["closed_end"] - 1)
    awake = progress(rows, s.marks["open"] - 30, s.marks["open"] - 1)
    return asleep, awake


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    work = Path(sys.argv[1]).resolve()
    for need in ("run", "ds_music.nds"):
        if not (work / need).is_file():
            sys.exit(f"{work / need}: missing (WORKDIR must hold run and ds_music.nds)")
    ok = True
    for name, delays in (("race", RACE), ("sweep", SWEEP)):
        stuck, lost, loops = flips(work, delays)
        print(f"{name}: delays {delays[0]}..{delays[-1]} asleep-with-lid-open {stuck} "
              f"not-woken-after-reflip {lost} final-loops {loops}", flush=True)
        ok &= not stuck and not lost and loops > 0
    asleep, awake = sleeps(work)
    print(f"sleeps: loop progress while closed (frames 40..119) {asleep}, after opening {awake}")
    ok &= asleep == 0 and awake > 0
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
