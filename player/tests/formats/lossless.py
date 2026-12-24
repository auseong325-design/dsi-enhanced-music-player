"""Shared by the tests of TTA, WavPack, Monkey's Audio and ALAC."""
import fcntl
import os
import random
import shutil
import struct
import subprocess
from pathlib import Path

import numpy as np

from common import DECODE, HERE, WORK, Failure, check

FORMATS = HERE / "../../formats.twl"
WONDERFUL = Path(os.environ.get("WONDERFUL_TOOLCHAIN", "/opt/wonderful"))
GCC = WONDERFUL / "toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc"
MASKS = {1: 0x4, 2: 0x3, 3: 0x7, 4: 0x33, 5: 0x37, 6: 0x3f, 7: 0x13f, 8: 0x63f}
SIDES = ((1000, 0, 707, 0, 707, 0, 707, 0, 500, 707, 0), (0, 1000, 707, 0, 0, 707, 0, 707, 500, 0, 707))


def mix(pcm, mask=0):
    """The stereo mix of mix.h, exactly."""
    count = pcm.shape[1]
    mask = mask or MASKS[count]
    speakers = [b for b in range(11) if mask >> b & 1]
    gain = [[side[b] for b in speakers] for side in SIDES]
    top = max(map(sum, gain))
    out = np.empty((len(pcm), 2), "i4")
    for c in range(2):
        total = np.full(len(pcm), 1 << 29, "i8")
        for k in range(count):
            total += pcm[:, k].astype("i8") * (gain[c][k] * (1 << 30) // top)
        out[:, c] = total >> 30
    return out


def tagged(path):
    """Adds an ID3v2 tag in front, an APEv2 tag with a cover and an ID3v1 tag."""
    def frame(name, text):
        body = b"\x03" + text.encode()
        return name + struct.pack(">IH", len(body), 0) + body
    front = frame(b"TPE1", "가수")
    front = b"ID3\x03\0\0" + bytes([0, 0, len(front) >> 7, len(front) & 127]) + front
    items = b""
    for key, value, kind in ((b"Title", "제목 하나".encode(), 0), (b"Album", b"Album", 0), (b"Track", b"7", 0),
                             (b"Cover Art (Front)", b"c.jpg\0" + b"\xff\xd8" + bytes(500), 2)):
        items += struct.pack("<II", len(value), kind) + key + b"\0" + value
    tail = lambda flags: b"APETAGEX" + struct.pack("<IIII", 2000, len(items) + 32, 4, flags) + bytes(8)
    old = b"TAG" + bytes(125)
    path.write_bytes(front + path.read_bytes() + tail(0xa0000000) + items + tail(0x80000000) + old)


def has_tags(fields):
    got = tuple(fields[k] for k in ("title", "artist", "album", "track"))
    check(got == ("제목 하나", "가수", "Album", "7"), str(fields))
    check(fields["art"].endswith(",502"), f"cover {fields['art']}")


def build(name, command, sources):
    """Runs a compiler once for all test processes. Returns the program."""
    out = WORK / name
    WORK.mkdir(parents=True, exist_ok=True)
    with open(WORK / f"{name}.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        newest = max(p.stat().st_mtime for p in sources)
        if not out.exists() or out.stat().st_mtime < newest:
            part = out.with_suffix(".part")
            run = subprocess.run([*map(str, command), "-o", str(part)], capture_output=True, text=True)
            if run.returncode:
                raise Failure(f"build of {name}: {run.stderr[-1500:]}")
            part.replace(out)
    return out


def arm(path, reference=None, define=None):
    """The ARM build, assembly included, must give the same samples as the host,
    or as the reference as far as that goes. It has no half-band filter for rates above 96 kHz.
    define: a macro for the decoders, NAME=VALUE."""
    emulator = Path.home() / "qemu/root/usr/bin/qemu-arm"
    emulator = os.environ.get("QEMU") or (str(emulator) if emulator.exists() else shutil.which("qemu-arm"))
    if not emulator or not GCC.exists():
        return "SKIP, no qemu-arm or no ARM compiler"
    names = [d for d in ("alac", "tta", "wv", "ape") if (FORMATS / d).is_dir() and list((FORMATS / d).glob("*.c"))]
    sources = [p for d in names for p in sorted((FORMATS / d).iterdir()) if p.suffix in (".c", ".s")] + [HERE / "alac_packets.c"]
    watch = sources + [p for d in names for p in (FORMATS / d).glob("*.h")] + [HERE / "lossless_arm.c"]
    lib = GCC.parent.parent / "arm-none-eabi/lib/thumb/arm946e-s"
    program = build(f"lossless-{define}.arm" if define else "lossless.arm", [
        GCC, "-mcpu=arm946e-s+nofp", "-marm", "-O2", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-fshort-enums",
        *[f"-DHAVE_{d.upper()}" for d in names], *([f"-D{define}"] if define else []), "-DALAC_OPS=alac_test_ops", f"-I{FORMATS}/alac", f"-I{FORMATS}/common", f"-I{HERE}/../../engine",
        f"-I{HERE}/../../codecs/helix", f"-I{HERE}/../../common", "-nostdlib",
        "-Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack", HERE / "lossless_arm.c",
        *[a for p in sources for a in (["-x", "assembler-with-cpp", p, "-x", "none"] if p.suffix == ".s" else [p])],
        lib / "libc.a", "-lgcc"], watch)
    outs = [WORK / f"arm-{os.getpid()}-{random.randrange(1 << 30)}.{k}" for k in ("arm", "host")]
    run = subprocess.run(["timeout", "60", emulator, "-cpu", "arm926", str(program), str(path), str(outs[0])], capture_output=True, text=True)
    check(run.returncode == 0, f"ARM exit {run.returncode} {run.stderr[-300:]} {run.stdout[-300:]}")
    a = np.fromfile(outs[0], "<i4")
    outs[0].unlink()
    if reference is not None:
        b = reference.reshape(-1)
        a = a[:len(b)]
    else:
        host = subprocess.run([DECODE, "raw", str(path), str(outs[1])], capture_output=True, text=True)
        check(host.returncode == 0, f"host exit {host.returncode}")
        b = np.fromfile(outs[1], "<i4")
        outs[1].unlink()
    check(len(a) == len(b) and len(a) >= 33 and np.array_equal(a, b),
          f"ARM differs from C, {len(a)} {len(b)} at {np.flatnonzero(a[:len(b)] != b[:len(a)])[:4]}")
    return f"{len(a)} samples equal"
