"""WavPack against ffmpeg and the reference encoder, bit for bit."""
import os
import shutil
import struct
import subprocess
from functools import partial
from pathlib import Path

import numpy as np

import lossless
from common import SAMPLES, SAN, WORK, check, decode, ff, fuzz, info, reference, source, stress

LOUD = "volume='if(lt(mod(t,0.5),0.25),0,8)':eval=frame"


def encoder():
    own = SAMPLES.parent / "lossless/ref/wv/wavpack"
    return os.environ.get("WAVPACK") or shutil.which("wavpack") or (str(own) if own.exists() else None)


def compare(path, ref, mask=0, near=0, rounds=12, arm=False, rate=None):
    pcm, fields = decode(path)
    if ref.shape[1] > 2:
        ref = lossless.mix(ref, mask)
    check(fields["codec"] == "WavPack" and (not rate or int(fields["rate"]) == rate), str(fields))
    check(int(fields["frames"]) == len(pcm) == len(ref), f"length {fields['frames']} {len(pcm)} {len(ref)}")
    wrong = np.abs(pcm.astype("i8") - ref) > near
    check(not wrong.any(), f"differs from {np.flatnonzero(wrong.any(axis=1))[:4]}")
    seek = stress(path, 3)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, rounds)
    return f"{fields['bits']} bit, {len(pcm)} frames" + (f", ARM {lossless.arm(path)}" if arm else "")


def same(name, *args, rate=44100, channels=2, bits=16, filt=None, seconds=3, layout=None, mask=0, **more):
    path = WORK / f"wv_{name}.wv"
    chain = ([filt] if filt else []) + ([f"aformat=channel_layouts={layout}"] if layout else [])
    ff("-i", source(rate, seconds, channels), *(["-af", ",".join(chain)] if chain else []), "-c:a", "wavpack", "-sample_fmt",
       {8: "u8p", 16: "s16p", 24: "s32p", 32: "s32p", "float": "fltp"}[bits],
       *(["-bits_per_raw_sample", 24] if bits == 24 else []), *args, path)
    ref = reference(path)
    return compare(path, ref, mask, near=128 if bits == "float" else 0, rate=rate, **more)


def cli(name, *args, rate=44100, channels=2, bits=16, filt=None, seconds=3, wvc=False, lossy=False, raw=None, **more):
    """The reference encoder. Lossless: against the source, lossy: against ffmpeg."""
    program = encoder()
    if not program:
        return "SKIP, no wavpack"
    wav, path = WORK / f"wvc_{name}.wav", WORK / f"wvc_{name}.wv"
    kind = {8: "pcm_u8", 16: "pcm_s16le", 24: "pcm_s24le", 32: "pcm_s32le", "float": "pcm_f32le"}[bits]
    ff("-i", source(rate, seconds, channels), *(["-af", filt] if filt else []), "-c:a", kind, *(raw or []), wav)
    run = subprocess.run([program, "-q", "-y", *map(str, args), str(wav), "-o", str(path)], capture_output=True, text=True)
    check(run.returncode == 0, run.stderr)
    ref = reference(path if lossy else wav)
    if lossy:
        path.with_suffix(".wvc").unlink(missing_ok=True)
    check(not wvc or path.with_suffix(".wvc").exists(), "no correction file")
    return compare(path, ref, near=128 if bits == "float" else 0, rate=rate, **more)


def damaged(kind):
    """Broken or missing blocks: the rest stays in place and exact."""
    path = WORK / f"wv_{kind}.wv"
    ff("-i", source(44100, 6), "-c:a", "wavpack", "-frame_size", 22050, "-sample_fmt", "s16p", path)
    ref = reference(path)
    data = path.read_bytes()
    blocks, at = [], 0
    while data[at:at + 4] == b"wvpk":
        size, = struct.unpack_from("<I", data, at + 4)
        first, frames = struct.unpack_from("<II", data, at + 16)
        blocks.append((at, size + 8, first, frames))
        at += size + 8
    at, size, first, frames = blocks[3]
    if kind == "damaged":
        path.write_bytes(data[:at + size // 2] + b"\xff" * 40 + data[at + size // 2 + 40:])
    elif kind == "missing":
        path.write_bytes(data[:at] + data[at + size:])
    else:
        path.write_bytes(data[:at + 10] + data[at + 13:])
    pcm, _ = decode(path)
    check(len(pcm) == len(ref), f"length {len(pcm)} {len(ref)}")
    wrong = np.flatnonzero((pcm != ref).any(axis=1))
    check(len(wrong) and wrong[0] >= first and wrong[-1] < first + frames, f"spreads {wrong[:1]} {wrong[-1:]} {first} {frames}")
    if kind != "damaged":
        check(not pcm[first:first + frames].any(), "not silent")


def unknown_length():
    path = WORK / "wv_pipe.wv"
    ff("-i", source(44100, 6), "-c:a", "wavpack", "-frame_size", 22050, "-sample_fmt", "s16p", path)
    ref = reference(path)
    data = bytearray(path.read_bytes())
    at = 0
    while data[at:at + 4] == b"wvpk":
        struct.pack_into("<I", data, at + 12, 0xffffffff)
        at += struct.unpack_from("<I", data, at + 4)[0] + 8
    path.write_bytes(data)
    return compare(path, ref)


def tags():
    path = WORK / "wv_tags.wv"
    ff("-i", source(44100, 3), "-c:a", "wavpack", "-sample_fmt", "s16p", "-fflags", "+bitexact", path)
    ref = reference(path)
    lossless.tagged(path)
    pcm, fields = decode(path)
    check(np.array_equal(pcm, ref), "differs")
    lossless.has_tags(fields)
    lossless.has_tags(info(path, "probe"))


def sample(name, near=0):
    path = SAMPLES / "lossless/wv" / name
    if not path.exists():
        return "SKIP, no sample"
    ref = reference(path)
    pcm, fields = decode(path)
    if ref.shape[1] > 2:
        layout = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries", "stream=channel_layout", "-of", "csv=p=0",
                                          str(path)], text=True).strip()
        ref = lossless.mix(ref, {"4.0": 0x107, "quad": 0x33, "5.1": 0x3f, "5.1(side)": 0x60f, "6.1": 0x70f, "7.1": 0x63f}[layout])
    n = min(len(ref), len(pcm))
    check(n > 1000 and len(ref) - n < 2, f"length {len(pcm)} {len(ref)}")
    wrong = np.abs(pcm[:n].astype("i8") - ref[:n]) > near
    check(not wrong.any(), f"differs from {np.flatnonzero(wrong.any(axis=1))[:4]} of {n}")
    return f"{fields['bits']} bit, {n} frames, ARM {lossless.arm(path)}"


def refused():
    path = SAMPLES / "lossless/wv/dsd.wv"
    if not path.exists():
        return "SKIP, no sample"
    run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True)
    check(run.returncode == 2 and "DSD" in run.stderr, run.stderr)
    return run.stderr.strip()


def cases():
    out = [(f"ffmpeg level {i}", partial(same, f"l{i}", "-compression_level", i, bits=24 if i & 1 else 16, seconds=2, arm=True))
           for i in range(9)]
    out += [(f"ffmpeg {b} bit, {ch} ch", partial(same, f"b{b}{ch}", bits=b, channels=ch))
            for b in (8, 16, 24, 32, "float") for ch in (1, 2)]
    out += [(f"{r} Hz", partial(same, f"r{r}", rate=r, seconds=2)) for r in (8000, 22050, 37800, 96000)]
    for ch, layout, mask in ((3, "2.1", 0xb), (4, "quad", 0x33), (6, "5.1", 0x3f), (8, "7.1", 0x63f)):
        out.append((f"{ch} channels", partial(same, f"c{ch}", channels=ch, layout=layout, mask=mask, seconds=2, arm=ch == 6)))
    out += [(f"bursts {b}", partial(same, f"burst{b}", bits=b, filt=LOUD, arm=True)) for b in (16, 24)]
    for name, args in (("fast", ["-f"]), ("normal", []), ("high", ["-h"]), ("very high", ["-hh"]), ("extra", ["-hh", "-x4"]),
                       ("left and right", ["-j0"]), ("middle and side", ["-j1", "-x1"])):
        for b in (16, 24):
            out.append((f"{name}, {b} bit", partial(cli, f"{name[:9].replace(' ', '_')}{b}", *args, bits=b, seconds=2, arm=True)))
    out += [(f"loud, very high, {b} bit", partial(cli, f"loud{b}", "-hh", bits=b, filt=LOUD, seconds=2, arm=True)) for b in (16, 24)]
    out += [(f"{b} bit, {ch} ch, {m}", partial(cli, f"w{b}{ch}{m}", m, bits=b, channels=ch, seconds=2, arm=True))
            for b, ch, m in ((8, 2, "-h"), (32, 2, "-h"), ("float", 2, "-h"), ("float", 1, "-hh"), (16, 1, "-hh"), (24, 1, "-h"))]
    out.append(("quiet float", partial(cli, "tiny", bits="float", filt="volume=0.00001", seconds=2, arm=True)))
    out.append(("12 in 16 bit", partial(cli, "shift", bits=16, filt="acrusher=bits=6:mix=1:mode=lin:aa=0", seconds=2)))
    out.append(("equal channels", partial(cli, "false", filt="pan=stereo|c0=c0|c1=c0", seconds=2, arm=True)))
    for name, args in (("256k", ["-b256"]), ("384k high", ["-b384", "-hh"]), ("shaped", ["-b320", "-s0.7"]), ("4.5 bit", ["-b4.5", "-j0"])):
        out.append((f"lossy {name}", partial(cli, f"lossy{name[:4]}", *args, lossy=True, seconds=2, arm=True)))
        out.append((f"with .wvc, {name}", partial(cli, f"both{name[:4]}", *args, "-c", wvc=True, seconds=2)))
    out.append(("lossy mono", partial(cli, "lossy1", "-b200", channels=1, lossy=True, seconds=2, arm=True)))
    out.append(("with .wvc, mono", partial(cli, "both1", "-b200", "-c", channels=1, wvc=True, seconds=2)))
    out.append(("lossy 24 bit", partial(cli, "lossy24", "-b600", bits=24, lossy=True, seconds=2, arm=True)))
    out.append(("with .wvc, 24 bit", partial(cli, "both24", "-b600", "-c", bits=24, wvc=True, seconds=2)))
    out.append(("with .wvc, float", partial(cli, "bothf", "-b600", "-c", bits="float", wvc=True, seconds=2)))
    out.append(("with .wvc, cross", partial(cli, "cross", "-b400", "-cc", "-hh", wvc=True, seconds=2)))
    out += [(k, partial(damaged, k)) for k in ("damaged", "missing", "shifted")]
    out += [("unknown length", unknown_length), ("tags", tags), ("DSD", refused)]
    folder = SAMPLES / "lossless/wv"
    names = sorted(p.name for p in folder.glob("*.wv") if p.name != "dsd.wv") if folder.is_dir() else ["samples"]
    out += [(n, partial(sample, n, 128 if "float" in n else 0)) for n in names]
    return out
