#!/usr/bin/env python3
"""Every codec file of the DS player on the emulated console.

usage: test_codecs.py WORKDIR [FILE...]
WORKDIR holds ./run (melonds_ntr.cpp) and ds_music.nds. Without files: small
generated songs, one cold boot each, then all of them in one queue. With files:
only a table of what they cost (percent of the 67 MHz ARM9), over DS_SECONDS.
"low" is the least sound left in the buffer after the first two seconds.
"""
import os
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests/formats"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
from test_ntr import A, B, DOWN, L, R, SELECT, START, UP, X, Boot, Seq, save_png, tone  # noqa: E402

SECONDS = float(os.environ.get("DS_SECONDS", 6))


def generated(folder):
    """name -> (file, frequency or None)"""
    import extras
    import test_ape as ape
    import test_gsf as gba
    import test_midi as midi
    import test_sdat as nds
    folder.mkdir(parents=True)
    made = {}

    def sine(name, codec, hz, *extra, rate=44100):
        tone(folder / name, hz, rate, SECONDS + 2, codec, extra=extra)
        made[name] = hz
    sine("a wave.aiff", "pcm_s16be", 440)
    sine("b layer.mp2", "mp2", 520, "-b:a", "192k")
    sine("c vorbis.ogg", "libvorbis", 610, "-q:a", "5")
    sine("d flac.oga", "flac", 700)
    sine("e aac.m4a", "aac", 790, "-b:a", "192k")
    sine("f adts.aac", "aac", 880, "-b:a", "128k", rate=48000)
    sine("g alac.m4a", "alac", 970)
    sine("h true.tta", "tta", 1060)
    sine("i pack.wv", "wavpack", 1150)
    sine("j media.wma", "wmav2", 1240, "-b:a", "128k")
    sine("k stream.adx", "adpcm_adx", 1330, rate=32000)
    sine("k2 speech.opus", "libopus", 1420, "-b:a", "128k", rate=48000)
    if ape.encoder():
        tone(folder / "ape.wav", 1510, 44100, SECONDS + 2, "pcm_s16le")
        subprocess.run([ape.encoder(), folder / "ape.wav", folder / "k3 monkey.ape", "-c2000"], check=True, capture_output=True)
        (folder / "ape.wav").unlink()
        made["k3 monkey.ape"] = 1510
    gba.WORK = folder
    beep = gba.assemble(gba.START + gba.PSG_ON + """
    mov r0, #0
    strh r0, [r12, #0x60]
    ldr r0, =0xf080
    strh r0, [r12, #0x62]
    ldr r0, =0x86d6
    strh r0, [r12, #0x64]
1:  b 1b
""")
    (folder / "k4 pocket.gsf").write_bytes(gba.psf(0x22, struct.pack("<III", 0x08000000, 0x08000000, len(beep)) + beep, "length=20\nfade=0"))
    made["k4 pocket.gsf"] = None         # A square is no pure tone
    events = [(0, midi.program(48))] + [(240 * i, midi.on(60 + i % 12, 110)) for i in range(40)] + \
             [(240 * i + 230, midi.off(60 + i % 12)) for i in range(40)]
    (folder / "l seq.mid").write_bytes(plain_midi(sorted(events, key=lambda e: e[0])))
    made["l seq.mid"] = None
    items = [x for i in range(40) for x in (nds.note(60 + i % 12, 110, 40), nds.wait(48))]
    square = nds.sbnk([(2, nds.params(wave=3))])
    archive = nds.sdat([(nds.sseq(items), 0, 127, 64, 0)], [(square, [0])], [nds.swar([nds.DC])])
    (folder / "m game.sdat").write_bytes(archive)
    (folder / "m2 packed.ncsf").write_bytes(nds.psf(0x25, archive, struct.pack("<I", 0)))
    made["m game.sdat"] = made["m2 packed.ncsf"] = None
    extras.synth_files(folder / "x")
    for f in sorted((folder / "x").iterdir()):
        name = "n " + f.name.split(" ", 1)[-1]
        shutil.move(f, folder / name)
        made[name] = None
    return {n: (folder / n, hz) for n, hz in made.items()}


def plain_midi(events):
    def number(n):
        out = [n & 127]
        while n := n >> 7:
            out.insert(0, n & 127 | 128)
        return bytes(out)
    data, last = b"", 0
    for tick, message in events:
        data += number(tick - last) + message
        last = tick
    data += b"\0\xff\x2f\0"
    return b"MThd" + bytes([0, 0, 0, 6, 0, 0, 0, 1, 1, 224]) + b"MTrk" + len(data).to_bytes(4, "big") + data


def alone(work, file, seconds=SECONDS):
    key = "one-" + "".join(c if c.isalnum() else "_" for c in file.name)
    sd = work / key / "sd" / "M"
    sd.mkdir(parents=True)
    shutil.copy(file, sd / file.name)
    s = Seq()
    s.wait(150)
    s.files()
    s.press(A)
    s.wait(20)
    s.press(A)
    s.mark("play")
    s.wait(int(seconds * 60))
    s.mark("end")
    s.wait(2)
    return Boot(work, key, "run", s)


def cost(b):
    rows = [r for r in b.between(b.seq.marks["play"], b.seq.marks["end"]) if r["state"] == 2]
    full = [r for r in rows if r["level"] > 45000] or rows[-3:]
    mean = lambda k: sum(r[k] for r in full) / max(1, len(full)) / 10
    end = b.mark("end")
    return (f"{mean('cpu_dec'):6.1f} {mean('cpu_filter'):6.1f} {mean('cpu_ui'):6.1f}  worst {end['max_dec_us'] / 1000:6.1f} ms"
            f"  low {min(r['level'] for r in rows[len(rows) // 3:] or rows or [{'level': 0}]):6}"
            f"  open {end['max_open_us'] / 1000:6.0f} ms  heap {end['heap_used'] // 1024:5} KiB  gaps {end['underruns']}")


def timeline(b):
    """The sound in the buffer, once a second"""
    rows = [r for r in b.between(b.seq.marks["play"], b.seq.marks["end"]) if r["state"] == 2]
    return " ".join(str(r["level"] // 1024) for r in rows[::max(1, len(rows) // 14)])


def heard(b, hz):
    windows = b.windows(b.seq.marks["end"] - 120, b.seq.marks["end"])
    loud = max((w[2] for w in windows), default=0)
    if not hz:
        return loud > 20, f"rms {loud:.0f}"
    near = [w for w in windows if abs(w[1] - hz) < 17 and w[3] > 0.95]
    return loud > 120 and len(near) >= len(windows) - 1, f"{len(near)}/{len(windows)} windows at {hz} Hz, rms {loud:.0f}"


def numbered(work, check):
    """Songs inside one file: a queue of their own, the resume point, a favourite."""
    import test_sdat as nds
    sd = work / "songs-in-file" / "sd"
    (sd / "M").mkdir(parents=True)
    square = nds.sbnk([(2, nds.params(wave=3))])
    tunes = [nds.sseq([nds.note(48 + 12 * k, 110, 4000), nds.wait(4800)]) for k in range(3)]
    (sd / "M" / "B game.sdat").write_bytes(
        nds.sdat([(t, 0, 127, 64, 0) for t in tunes], [(square, [0])], [nds.swar([nds.DC])]))
    for name, hz in (("A.mp3", 700), ("C.mp3", 900)):
        tone(sd / "M" / name, hz, 44100, 8, "libmp3lame", extra=["-b:a", "128k"])
    s = Seq()
    s.wait(150)
    s.files()
    s.press(A)
    s.wait(20)
    s.press(DOWN)
    s.press(A)
    for name in ("one", "two", "three", "after"):
        s.wait(100)
        s.shot(name)
        if name == "two":
            s.wait(3, SELECT)
            s.press(SELECT | X)
            s.wait(20)
        s.press(L if name == "after" else R)
    s.wait(100)
    s.shot("again")
    s.wait(400)                 # The resume point reaches the card
    b = Boot(work, "songs-in-file", "first", s)
    rows = [b.shot(n) for n in ("one", "two", "three", "after", "again")]
    want = [f"B_game.sdat*{n}" for n in (1, 2, 3)] + ["C.mp3", "B_game.sdat*3"]
    check("songs of a file in order", all(r["path"].endswith(w) and r["state"] == 2 for r, w in zip(rows, want)),
          [r["path"] for r in rows])
    check("songs of a file in the queue", [r["count"] for r in rows] == [5] * 5, [r["count"] for r in rows])
    s2 = Seq()
    s2.wait(260)
    s2.shot("resumed")
    s2.press(START)
    s2.wait(60)
    s2.shot("sound")
    s2.press(B)
    s2.wait(20)
    s2.press(UP)
    s2.press(UP)
    s2.press(UP)
    s2.press(A)
    s2.wait(20)
    s2.shot("favourites")
    s2.press(A)
    s2.wait(100)
    s2.shot("favourite")
    b2 = Boot(work, "songs-in-file", "second", s2)
    save_png((b2.out / f"shot-{s2.shots['favourites']}.raw").read_bytes(), work / "favourites.png")
    row = b2.shot("resumed")
    check("a numbered song comes back", row["path"].endswith("B_game.sdat*3") and row["count"] == 5, row["path"])
    row = b2.shot("favourite")
    check("a numbered favourite", row["path"].endswith("B_game.sdat*2") and row["count"] == 1 and row["state"] == 2,
          (row["path"], row["count"], row["list_kind"], row["list_count"]))


def on_card(work, song, check):
    """A launcher that hides the ROM from the program: codecs come from the card, or a message says what to do."""
    from check_ds import codec_files, crc16
    rom = bytearray((work / "ds_music.nds").read_bytes())
    codecs = codec_files(bytes(rom))
    rom[0x40:0x50] = bytes(16)              # No file system
    struct.pack_into("<H", rom, 0x15e, crc16(rom[:0x15e]))
    for key, files in (("card-codecs", codecs), ("no-codecs", {})):
        folder = work / key
        (folder / "sd/M").mkdir(parents=True)
        (folder / "ds_music.nds").write_bytes(rom)
        shutil.copy(song, folder / "sd/M")
        for name, data in files.items():
            (folder / "sd/_dsmusic/codecs").mkdir(parents=True, exist_ok=True)
            (folder / "sd/_dsmusic/codecs" / name).write_bytes(data)
        s = Seq()
        s.wait(150)
        s.files()
        s.press(A)
        s.wait(20)
        s.press(A)
        s.wait(30)
        s.shot("screen")
        s.wait(120)
        s.mark("end")
        b = Boot(work, key, "run", s)
        save_png((b.out / f"shot-{s.shots['screen']}.raw").read_bytes(), work / f"{key}.png")
        row = b.mark("end")
        playing = row["state"] == 2 and row["path"].endswith(song.name.replace(" ", "_"))
        check(key, playing if files else not playing and row["open_failures"], (row["state"], row["path"], row["open_failures"]))


def main():
    work = Path(sys.argv[1])
    files = [Path(f) for f in sys.argv[2:]]
    failed = []

    def check(name, ok, detail):
        print(("PASS " if ok else "FAIL ") + f"{name}: {detail}")
        if not ok:
            failed.append(name)
    songs = {f.name: (f, None) for f in files} or generated(work / "songs")
    with ThreadPoolExecutor(max_workers=10) as pool:
        boots = dict(zip(songs, pool.map(lambda n: alone(work, songs[n][0], 14 if files else SECONDS), songs)))
    print(f"{'':28} decode filter     ui")
    for name, b in boots.items():
        print(f"{name[:28]:28} {cost(b)}" + (f"  [{timeline(b)}]" if files else ""))
    if files:
        return
    for name, b in boots.items():
        row = b.mark("end")
        ok, detail = heard(b, songs[name][1])
        check(name, ok and row["state"] == 2 and row["path"].endswith(name.replace(" ", "_")) and
              not row["open_failures"] and not row["underruns"] and not row["decode_errors"], detail)

    # Everything in one queue: codecs come and go, none of their memory stays.
    sd = work / "all" / "sd" / "M"
    sd.mkdir(parents=True)
    for name, (file, _) in songs.items():
        if not name.startswith("n "):
            shutil.copy(file, sd / name)
    s = Seq()
    s.wait(150)
    s.files()
    s.press(A)
    s.wait(20)
    s.press(A)
    for i, name in enumerate(n for n in songs if not n.startswith("n ")):
        s.wait(90)
        s.mark(name)
        s.press(DOWN)
        s.press(A)
    s.wait(120)
    s.press(B)
    s.wait(60)
    s.mark("end")
    b = Boot(work, "all", "run", s)
    for name in s.marks:
        if name != "end":
            row = b.mark(name)
            check("queue: " + name, row["path"].endswith(name.replace(" ", "_")) and row["state"] == 2, row["path"])
    row = b.mark("end")
    check("queue: no failures", not row["open_failures"] and not row["decode_errors"] and not row["underruns"],
          (row["open_failures"], row["decode_errors"], row["underruns"]))
    numbered(work, check)
    on_card(work, songs["h true.tta"][0], check)
    if failed:
        sys.exit("FAILED: " + ", ".join(failed))
    print("DS codec files PASS")


if __name__ == "__main__":
    main()
