"""TTA against ffmpeg, bit for bit."""
import struct
import subprocess
import zlib
from functools import partial

import numpy as np

import lossless
from common import SAMPLES, SAN, WORK, check, decode, ff, fuzz, info, reference, source, stress


def same(name, *args, rate=44100, channels=2, bits=16, filt=None, seconds=3):
    path = WORK / name
    ff("-i", source(rate, seconds, channels), *(["-af", filt] if filt else []), "-c:a", "tta", "-sample_fmt",
       {8: "u8", 16: "s16", 24: "s32"}[bits], *args, path)
    pcm, fields = decode(path)
    ref = reference(path)
    if channels > 2:
        ref = lossless.mix(ref)
    check(fields["codec"] == "TTA" and int(fields["rate"]) == rate, str(fields))
    check(int(fields["frames"]) == len(pcm) == len(ref), f"length {fields['frames']} {len(pcm)} {len(ref)}")
    check(np.array_equal(pcm, ref), f"differs from {np.flatnonzero((pcm != ref).any(axis=1))[:4]}")
    seek = stress(path, 3)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, 16, 400)
    return f"{bits} bit, {len(pcm)} frames"


def broken_table():
    """A seek table with a bad checksum: the frames are found while playing."""
    path = WORK / "table.tta"
    ff("-i", source(44100, 6), "-c:a", "tta", "-sample_fmt", "s16", path)
    ref = reference(path)
    data = bytearray(path.read_bytes())
    data[22] ^= 0x55
    path.write_bytes(data)
    pcm, _ = decode(path)
    check(np.array_equal(pcm, ref), "differs")
    seek = stress(path, 6)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")


def damaged_frame():
    """The other frames stay exact, and the length does not change."""
    path = WORK / "damaged.tta"
    ff("-i", source(44100, 6), "-c:a", "tta", "-sample_fmt", "s16", path)
    ref = reference(path)
    data = bytearray(path.read_bytes())
    frame = 44100 * 256 // 245
    count = (len(ref) - 1) // frame + 1
    sizes = struct.unpack_from(f"<{count}I", data, 22)
    at = 22 + 4 * count + 4 + sizes[0] + sizes[1] // 2
    data[at:at + 8] = b"\xff" * 8
    path.write_bytes(data)
    pcm, _ = decode(path)
    check(len(pcm) == len(ref), "length")
    wrong = np.flatnonzero((pcm != ref).any(axis=1))
    check(len(wrong) and wrong[0] >= frame and wrong[-1] < 2 * frame, f"damage spreads {wrong[:1]} {wrong[-1:]}")


def cut():
    path = WORK / "cut.tta"
    ff("-i", source(44100, 6), "-c:a", "tta", "-sample_fmt", "s16", path)
    ref = reference(path)
    path.write_bytes(path.read_bytes()[:-300000])
    pcm, _ = decode(path)
    frame = 44100 * 256 // 245
    good = len(pcm) // frame - 1
    check(good >= 1 and np.array_equal(pcm[:good * frame], ref[:good * frame]), "differs")
    fuzz(path, 8)


def refused(kind):
    path = WORK / f"refused{kind}.tta"
    head = b"TTA1" + struct.pack("<HHHII", 2, 2, 16, 44100, 100000)
    data = head + struct.pack("<I", zlib.crc32(head)) + bytes(4000)
    if kind == 2:
        data = b"TTA2" + data[4:]
    path.write_bytes(data)
    run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True)
    check(run.returncode == 2, f"exit {run.returncode}")
    check(("TTA2" if kind == 2 else "encrypted") in run.stderr, run.stderr)
    return run.stderr.strip()


def tags():
    path = WORK / "tags.tta"
    ff("-i", source(44100, 3), "-c:a", "tta", "-sample_fmt", "s16", "-fflags", "+bitexact", path)
    ref = reference(path)
    lossless.tagged(path)
    for mode in ("info", "probe"):
        lossless.has_tags(info(path, mode))
    check(np.array_equal(decode(path)[0], ref), "differs")


def sample(name):
    path = SAMPLES / "lossless" / name
    if not path.exists():
        return f"SKIP, no {path}"
    pcm, _ = decode(path)
    ref = reference(path)
    n = min(len(pcm), len(ref))
    whole = n // 46080 * 46080 if "partial" in name else n     # The last frame is cut off
    check(whole > 40000 and np.array_equal(pcm[:whole], ref[:whole]), f"differs, {len(pcm)} {len(ref)}")
    return f"{whole} frames"


def arm(bits, channels, rate):
    path = WORK / f"arm{bits}{channels}.tta"
    ff("-i", source(rate, 3, channels), "-c:a", "tta", "-sample_fmt", {8: "u8", 16: "s16", 24: "s32"}[bits], path)
    return lossless.arm(path)


def high_rate(rate):
    """The core halves these rates, so only the bare decoder can be exact."""
    path = WORK / f"high{rate}.tta"
    ff("-i", source(rate, 2), "-c:a", "tta", "-sample_fmt", "s32", path)
    fields = info(path)
    check(int(fields["rate"]) == rate // 2, str(fields))
    fuzz(path, 8, 400)
    return lossless.arm(path, reference(path))


def cases():
    out = []
    for bits in (8, 16, 24):
        for ch in (1, 2):
            out.append((f"{bits} bit, {ch} ch", partial(same, f"a{bits}{ch}.tta", bits=bits, channels=ch)))
    for rate in (8000, 11025, 22050, 32000, 48000, 88200, 96000):
        out.append((f"{rate} Hz", partial(same, f"r{rate}.tta", rate=rate, bits=24 if rate > 48000 else 16, seconds=2)))
    out += [(f"{rate} Hz", partial(high_rate, rate)) for rate in (176400, 192000)]
    for ch in (3, 4, 6, 8):
        out.append((f"{ch} channels", partial(same, f"c{ch}.tta", channels=ch, bits=24 if ch == 6 else 16, seconds=2)))
    # Silence, then full scale: long runs of ones and zero residuals.
    out.append(("bursts", partial(same, "burst.tta", bits=24, filt="volume='if(lt(mod(t,0.5),0.25),0,8)':eval=frame")))
    out.append(("bursts 16", partial(same, "burst16.tta", filt="volume='if(lt(mod(t,0.5),0.25),0,8)':eval=frame")))
    out += [("no seek table", broken_table), ("damaged frame", damaged_frame), ("cut off", cut), ("tags", tags)]
    out += [("encrypted", partial(refused, 1)), ("TTA2", partial(refused, 2))]
    out += [(name, partial(sample, name)) for name in ("inside.tta", "luckynight-partial.tta")]
    out += [(f"ARM {b} bit {c} ch", partial(arm, b, c, r)) for b, c, r in ((8, 2, 22050), (16, 2, 44100), (24, 2, 96000), (16, 1, 44100), (24, 6, 48000))]
    return out
