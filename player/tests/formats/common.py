"""Shared helpers of the format tests. DECODE and DECODE_SAN name the tools."""
import os
import random
import re
import shutil
import subprocess
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
DECODE = os.environ.get("DECODE", str(HERE / "build/decode"))
SAN = os.environ.get("DECODE_SAN", str(HERE / "build/decode-san"))
WORK = Path(os.environ.get("FORMAT_WORK", HERE / "build/media"))
SAMPLES = Path(os.environ.get("FORMAT_SAMPLES", WORK / "samples"))   # Real files, optional
FF = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y"]
MUSIC = ("sine=f=220:d={d}[a];sine=f=3500:d={d}[b];anoisesrc=d={d}:c=pink:a=0.25:seed=47605[n];"
         "[a][b][n]amix=inputs=3:normalize=0,volume=0.9[m];[m]asplit[l][r0];[r0]adelay=7[r];"
         "[l][r]join=inputs=2:channel_layout=stereo")


class Failure(Exception):
    pass


def check(ok, text):
    if not ok:
        raise Failure(text)


def ff(*args):
    subprocess.run([*FF, *map(str, args)], check=True)


def source(rate=44100, seconds=6, channels=2):
    """A 32-bit WAV with tones and pink noise, made once."""
    WORK.mkdir(parents=True, exist_ok=True)
    out = WORK / f"src_{rate}_{seconds}_{channels}.wav"
    if not out.exists():
        part = out.with_suffix(f".{os.getpid()}.wav")
        ff("-f", "lavfi", "-i", MUSIC.format(d=seconds), "-ar", rate, "-ac", channels, "-c:a", "pcm_s32le", part)
        part.replace(out)
    return out


def reference(path, *args, before=()):
    """ffmpeg's decode as Q31 (frames, channels). before: options of the input."""
    channels = int(subprocess.check_output(
        ["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=channels", "-of", "csv=p=0",
         str(path)], text=True).split()[0].strip(","))
    raw = subprocess.check_output([*FF, *before, "-i", str(path), *map(str, args), "-map", "0:a:0", "-f", "s32le", "-c:a",
                                   "pcm_s32le", "-"])
    if "-ac" in args:
        channels = int(args[args.index("-ac") + 1])
    return np.frombuffer(raw, "<i4").reshape(-1, channels)


def info(path, mode="info", tool=None, extra=()):
    out = subprocess.run([tool or SAN, mode, str(path), *map(str, extra)], capture_output=True, text=True, errors="replace")
    check(out.returncode == 0, f"{mode} {Path(path).name}: exit {out.returncode} {out.stderr[-600:]}")
    fields = {}
    for line in out.stdout.splitlines():
        if re.match(r"(title|artist|album)=", line):
            key, value = line.split("=", 1)
            fields[key] = value
        else:
            fields.update(re.findall(r"(\w+)=(\S*)", line))
    return fields


def decode(path, tool=None):
    """Our decode as Q31 (frames, channels), and the track information."""
    fields = info(path)
    out = WORK / f"out-{os.getpid()}-{random.randrange(1 << 30)}.raw"
    run = subprocess.run([tool or SAN, "raw", str(path), str(out)], capture_output=True, text=True, errors="replace")
    check(run.returncode == 0, f"raw {Path(path).name}: exit {run.returncode} {run.stderr[-600:]}")
    pcm = np.fromfile(out, "<i4").reshape(-1, int(fields["channels"]))
    out.unlink()
    return pcm, fields


def snr(ours, ref):
    n = min(len(ours), len(ref))
    a, b = ours[:n].astype("f8"), ref[:n].astype("f8")
    noise = np.mean((a - b) ** 2)
    return 200.0 if noise == 0 else 10 * np.log10(np.mean(b ** 2) / noise)


def noise(ours, ref):
    """RMS difference of two Q31 signals in dB of full scale."""
    n = min(len(ours), len(ref))
    power = np.mean((ours[:n].astype("f8") - ref[:n]) ** 2) / 2.0 ** 62
    return 10 * np.log10(power) if power else -200.0


def stress(path, seconds=8):
    """Random seeks against a linear decode. Returns the worst error (full scale 1)."""
    run = subprocess.run([SAN, "stress", str(path), str(seconds)], capture_output=True, text=True, errors="replace")
    check(run.returncode == 0 and "FAIL" not in run.stdout,
          f"stress {Path(path).name}: exit {run.returncode} {run.stdout} {run.stderr[-600:]}")
    return {k: float(v) for k, v in re.findall(r"(\w+)=(\S+)", run.stdout)}


def fuzz(path, rounds=40, head=4096):
    """Damaged copies must not crash, hang or trip a sanitizer."""
    data = Path(path).read_bytes()
    rnd = random.Random(Path(path).name)
    for i in range(rounds):
        bad = bytearray(data)
        kind = i % 4
        if kind == 0:
            bad = bad[:rnd.randrange(1, len(bad) + 1)]
        for _ in range(rnd.choice((1, 3, 20))):
            if not bad:
                break
            top = min(len(bad), head) if kind < 3 else len(bad)
            bad[rnd.randrange(top)] = rnd.choice((0, 255, 127, 128, rnd.randrange(256)))
        name = WORK / f"fuzz-{os.getpid()}-{i}{Path(path).suffix}"
        name.write_bytes(bad)
        try:
            run = subprocess.run([SAN, "survive", str(name)], capture_output=True, text=True, errors="replace", timeout=60)
        except subprocess.TimeoutExpired:
            keep = WORK / f"hang-{i}-{Path(path).name}"
            shutil.move(name, keep)
            raise Failure(f"hang: {keep}")
        if run.returncode:
            keep = WORK / f"crash-{i}-{Path(path).name}"
            shutil.move(name, keep)
            raise Failure(f"crash: {keep}\n{run.stderr[-1500:]}")
        name.unlink()
