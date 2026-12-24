"""Monkey's Audio against files of the author's encoder, bit for bit."""
import os
import shutil
import struct
import subprocess
from functools import partial

import numpy as np

import lossless
from common import SAMPLES, SAN, WORK, check, decode, ff, fuzz, info, reference, source, stress

LOUD = "volume='if(lt(mod(t,0.5),0.25),0,8)':eval=frame"
OPPOSITE = "pan=stereo|c0=c0|c1=-0.9*c0+0.1*c1,volume=6"       # Their difference has 33 bits


def encoder():
    own = SAMPLES.parent / "lossless/ref/ape/mac"
    return os.environ.get("MAC_APE") or shutil.which("mac") or (str(own) if own.exists() else None)


def encode(name, level, rate=44100, channels=2, bits=16, filt=None, seconds=3):
    """A WAV and the same as APE, or None without the encoder."""
    program = encoder()
    if not program:
        return None
    wav, path = WORK / f"ape_{name}.wav", WORK / f"ape_{name}.ape"
    kind = {8: "pcm_u8", 16: "pcm_s16le", 24: "pcm_s24le", 32: "pcm_s32le", "float": "pcm_f32le"}[bits]
    ff("-i", source(rate, seconds, channels), *(["-af", filt] if filt else []), "-c:a", kind, "-fflags", "+bitexact", wav)
    path.unlink(missing_ok=True)
    run = subprocess.run([program, str(wav), str(path), f"-c{level}"], capture_output=True, text=True)
    check(run.returncode == 0 and path.exists(), (run.stdout + run.stderr)[-300:])
    return wav, path


def same(name, level, arm=False, rounds=12, rate=44100, channels=2, bits=16, **more):
    made = encode(name, level, rate=rate, channels=channels, bits=bits, **more)
    if not made:
        return "SKIP, no encoder"
    wav, path = made
    pcm, fields = decode(path)
    ref = reference(wav)
    if channels > 2:
        ref = lossless.mix(ref)
    check(fields["codec"] == "APE" and int(fields["rate"]) == rate, str(fields))
    check(int(fields["frames"]) == len(pcm) == len(ref), f"length {fields['frames']} {len(pcm)} {len(ref)}")
    wrong = np.abs(pcm.astype("i8") - ref) > (128 if bits == "float" else 0)
    check(not wrong.any(), f"differs from {np.flatnonzero(wrong.any(axis=1))[:4]} of {len(ref)}")
    seek = stress(path, 2)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, rounds, 400)
    return f"{fields['bits']} bit, {len(pcm)} frames" + (f", ARM {lossless.arm(path)}" if arm else "")


def plain(level, bits):
    """The slow form of the filters, which takes over when weights get large."""
    made = encode(f"plain{level}{bits}", level, bits=bits, seconds=2)
    return lossless.arm(made[1], reference(made[0]), "APE_ROOM=15000") if made else "SKIP, no encoder"


def table(path):
    """File offsets of the frames, and the samples of one."""
    data = path.read_bytes()
    first, second, size = struct.unpack_from("<III", data, 8)
    return list(struct.unpack_from(f"<{size // 4}I", data, first + second)), struct.unpack_from("<I", data, first + 4)[0]


def damaged():
    """The other frames stay exact, and the length does not change."""
    made = encode("damaged", 1000, seconds=24)
    if not made:
        return "SKIP, no encoder"
    ref, path = reference(made[0]), made[1]
    at, size = table(path)
    data = bytearray(path.read_bytes())
    where = (at[1] + at[2]) // 2
    data[where:where + 8] = b"\xff" * 8
    path.write_bytes(data)
    pcm, _ = decode(path)
    check(len(pcm) == len(ref), "length")
    wrong = np.flatnonzero((pcm != ref).any(axis=1))
    check(len(wrong) and wrong[0] >= size and wrong[-1] < 2 * size, f"damage spreads {wrong[:1]} {wrong[-1:]}")


def cut():
    made = encode("cut", 2000, seconds=24)
    if not made:
        return "SKIP, no encoder"
    ref, path = reference(made[0]), made[1]
    at, size = table(path)
    path.write_bytes(path.read_bytes()[:at[2] + 1000])
    pcm, _ = decode(path)
    check(len(pcm) == 3 * size and np.array_equal(pcm[:2 * size], ref[:2 * size]), f"differs, {len(pcm)}")
    fuzz(path, 4)


def tags():
    made = encode("tags", 1000)
    if not made:
        return "SKIP, no encoder"
    ref, path = reference(made[0]), made[1]
    lossless.tagged(path)
    for mode in ("info", "probe"):
        lossless.has_tags(info(path, mode))
    check(np.array_equal(decode(path)[0], ref), "differs")


# Files with whole sums, which only show at the end of the first frame. How many
# samples of ffmpeg to trust, as it gets the last ones or the rest wrong.
WHOLE = {"24bit-interim-mono-continuation.ape": 4610, "24bit-interim-stereo.ape": 2304, "NoLegacy-cut.ape": 13824,
         "24bit-interim-mono-fast.ape": 33}
# Files where ffmpeg takes cut sums for whole ones, and up to where it is right.
CUT = {"sine-24bit-mac1326-c5000.ape": 63559, "sine-24bit-mono-mac1326-c5000.ape": 5813}


def sample(name):
    path = SAMPLES / "lossless" / name
    if not path.exists():
        return f"SKIP, no {path.name}"
    if int.from_bytes(path.read_bytes()[4:6], "little") < 3930:
        opened = subprocess.run([lossless.DECODE, "info", str(path)], capture_output=True, text=True)
        check("too old" in opened.stdout + opened.stderr, "not refused")
        return "refused, too old"
    ref = reference(path)
    if name in WHOLE:
        return "whole sums, ARM " + lossless.arm(path, ref[:WHOLE[name]], "APE_WIDE=2")
    pcm, fields = decode(path)
    n = CUT.get(name) or min(len(pcm), len(ref))
    if "partial" in name:
        size = 73728 * 4
        n = n // size * size or n // 2      # The last frame is not whole
    check(n > 5000 and np.array_equal(pcm[:n], ref[:n]),
          f"differs from {np.flatnonzero((pcm[:n] != ref[:n]).any(axis=1))[:4]}, {len(pcm)} {len(ref)}")
    seek = stress(path, 2)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, 4)
    return f"{fields['bits']} bit, {n} frames, ARM {lossless.arm(path)}"


def cases():
    out = []
    for level in range(1000, 6000, 1000):
        for bits in (8, 16, 24):
            for ch in (1, 2):
                out.append((f"{level}, {bits} bit, {ch} ch", partial(same, f"l{level}{bits}{ch}", level, bits=bits, channels=ch, seconds=2,
                                                                     arm=ch == 2 or bits == 16, rounds=4 if level > 3000 else 12)))
    for rate in (8000, 22050, 48000, 96000):
        out.append((f"{rate} Hz", partial(same, f"r{rate}", 2000, rate=rate, bits=24 if rate > 48000 else 16, seconds=2)))
    out += [(f"bursts {level} {bits}", partial(same, f"burst{level}{bits}", level, bits=bits, filt=LOUD, arm=True))
            for level in (1000, 2000, 4000) for bits in (16, 24)]
    out += [(f"bursts {level} 32", partial(same, f"burst{level}32", level, bits=32, filt=OPPOSITE, seconds=2, arm=level < 2000, rounds=4)) for level in (1000, 3000)]
    out += [(f"quiet {level}", partial(same, f"quiet{level}", level, filt="volume=0.0003", arm=True)) for level in (2000, 4000)]
    out.append(("equal channels", partial(same, "equal", 2000, filt="pan=stereo|c0=c0|c1=c0", arm=True)))
    out.append(("silence", partial(same, "silence", 3000, filt="volume='if(lt(t,1.5),1,0)':eval=frame", arm=True)))
    out.append(("silence only", partial(same, "none", 2000, filt="volume=0")))
    out.append(("several frames", partial(same, "long", 2000, seconds=24, arm=True, rounds=4)))
    out += [(f"32 bit, {level}", partial(same, f"w{level}", level, bits=32, seconds=2, arm=level < 3000, rounds=4)) for level in (1000, 2000, 4000)]
    out += [("32 bit, mono", partial(same, "w1", 2000, bits=32, channels=1, seconds=2)),
            ("float", partial(same, "float", 2000, bits="float", seconds=2, arm=True))]
    out += [(f"{ch} channels, {bits} bit", partial(same, f"c{ch}{bits}", 2000, channels=ch, bits=bits, seconds=2, arm=ch == 6))
            for ch, bits in ((3, 16), (4, 16), (5, 24), (6, 16), (6, 24), (8, 24))]
    out += [(f"large weights, {level}, {bits} bit", partial(plain, level, bits)) for level, bits in ((2000, 16), (4000, 16), (4000, 24))]
    out += [("damaged frame", damaged), ("cut off", cut), ("tags", tags)]
    folder = SAMPLES / "lossless"
    names = sorted(p.name for p in folder.glob("*.ape")) if folder.is_dir() else ["samples"]
    out += [(n, partial(sample, n)) for n in names]
    return out
