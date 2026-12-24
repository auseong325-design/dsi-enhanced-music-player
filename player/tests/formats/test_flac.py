"""FLAC, native: bit for bit against ffmpeg, the mix of more channels, and seeks that read little."""
import random
import re
import subprocess
from functools import partial

import numpy as np

import lossless
from common import SAN, WORK, check, decode, ff, fuzz, info, reference, source, stress

# ffmpeg calls three and four channels 2.1 and 4.0, and says so in a comment.
MASKS = {3: 0xb, 4: 0x107, 7: 0x70f}


def same(name, *args, rate=44100, channels=2, bits=16, filt=None, seconds=6, mask=None):
    path = WORK / name
    ff("-i", source(rate, seconds, channels if channels <= 2 else 2),
       *(["-af", filt] if filt else []), "-c:a", "flac", "-sample_fmt", "s16" if bits == 16 else "s32", *args, path)
    pcm, fields = decode(path)
    ref = reference(path)
    if ref.shape[1] > 2:
        ref = lossless.mix(ref, mask or MASKS.get(ref.shape[1], 0))
    check(fields["codec"] == "FLAC" and int(fields["rate"]) == rate, str(fields))
    check(int(fields["frames"]) == len(pcm) == len(ref), f"length {fields['frames']} {len(pcm)} {len(ref)}")
    check(np.array_equal(pcm, ref), f"differs from {np.flatnonzero((pcm != ref).any(axis=1))[:4]}")
    seek = stress(path, seconds)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, 16, 400)
    return f"{bits} bit, {len(pcm)} frames"


def pan(count):
    """Every channel gets a different part of the source."""
    return f"pan={count}c|" + "|".join(f"c{k}={(k + 1) / count:.3f}*c{k & 1}" for k in range(count))


def cheap(name, rate, bits, seconds, filt, *args):
    """A seek reads a few pieces of the file, wherever it goes."""
    path = WORK / name
    if not path.exists():
        part = path.with_suffix(".part.flac")
        ff("-f", "lavfi", "-i", filt.format(d=seconds, r=rate), "-ac", "2", "-c:a", "flac", "-sample_fmt",
           "s16" if bits == 16 else "s32", *args, part)
        part.replace(path)
    out = subprocess.run([SAN.replace("-san", ""), "seeks", str(path), "1500"], capture_output=True, text=True)
    check(out.returncode == 0, out.stdout[-300:] + out.stderr[-300:])
    got = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", out.stdout)}
    check(got["lost"] == 0, str(got))
    check(got["worst"] < 700000 and got["mean"] < 330000, f"reads too much: {got}")
    return str(got)


def table(kind):
    """Seek tables: a good one, one of another file, one with bytes that say nothing."""
    path = WORK / f"table-{kind}.flac"
    ff("-i", source(44100, 6), "-c:a", "flac", "-sample_fmt", "s16", path)
    ref, data = reference(path), path.read_bytes()
    at = 4
    while True:
        last, size = data[at] & 128, int.from_bytes(data[at + 1:at + 4], "big")
        if last:
            break
        at += 4 + size
    body = at + 4 + size
    # Frame starts by their headers: 4608 frames each, numbered from 0
    starts, n = [], 0
    for i in range(body, len(data) - 6):
        if data[i] == 255 and data[i + 1] == 0xF8 and data[i + 4] == n and n < 128 and data[i + 2] >> 4 == 5:
            starts.append(i - body)
            n += 1
    check(len(starts) > 20, f"{len(starts)} frames")
    rnd, points = random.Random(3), b""
    for k in range(0, len(starts), 6):
        off = {"good": starts[k], "other": starts[k] + rnd.randrange(1, 3000), "wild": rnd.randrange(len(data) * 2)}[kind]
        points += (k * 4608).to_bytes(8, "big") + off.to_bytes(8, "big") + (4608).to_bytes(2, "big")
    points += b"\xff" * 8 + bytes(10)
    block = b"\x03" + len(points).to_bytes(3, "big") + points
    path.write_bytes(data[:at] + block + data[at:])
    pcm, _ = decode(path)
    check(np.array_equal(pcm, ref), "differs")
    seek = stress(path, 6)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")


def unknown_length():
    """A stream that was not finished: no length, still playable and seekable."""
    path = WORK / "open.flac"
    ff("-i", source(44100, 6), "-c:a", "flac", "-sample_fmt", "s16", path)
    ref, data = reference(path), bytearray(path.read_bytes())
    data[21] &= 0xF0
    data[22:26] = bytes(4)
    path.write_bytes(data)
    pcm, _ = decode(path)
    check(np.array_equal(pcm, ref), "differs")


def tag_mask():
    """The speakers of a file with unusual ones are in a comment."""
    path = WORK / "mask.flac"
    ff("-i", source(44100, 3), "-af", pan(4), "-c:a", "flac", "-sample_fmt", "s16", "-metadata",
       "WAVEFORMATEXTENSIBLE_CHANNEL_MASK=0x0107", path)
    pcm, _ = decode(path)
    check(np.array_equal(pcm, lossless.mix(reference(path), 0x107)), "differs")


def probe():
    path = WORK / "probe51.flac"
    ff("-i", source(48000, 3), "-af", pan(6), "-c:a", "flac", "-sample_fmt", "s16", "-metadata", "title=여섯", path)
    fields = info(path, "probe")
    check(fields["title"] == "여섯" and fields["channels"] == "2", str(fields))


def cases():
    pink = "anoisesrc=r={r}:d={d}:a=0.3:c=pink"
    tone = "aevalsrc=0.36*sin(2*PI*601*t)+0.07*sin(2*PI*6971*t)|0.24*sin(2*PI*1103*t):s={r}:d={d}"
    # Quiet, loud, quiet: the bytes are far from even
    uneven = "aevalsrc=random(0)*0.9*between(mod(t\\,60)\\,20\\,30)+0.0004*random(1):s={r}:d={d}"
    return [
        ("44.1 kHz 16 bit", partial(same, "f16.flac")),
        ("mono", partial(same, "mono.flac", channels=1)),
        ("96 kHz 24 bit", partial(same, "f24.flac", rate=96000, bits=24)),
        ("best compression", partial(same, "best.flac", "-compression_level", "12")),
        ("small blocks", partial(same, "small.flac", "-frame_size", "192", seconds=3)),
        *[(f"{n} channels", partial(same, f"ch{n}.flac", filt=pan(n), channels=n, seconds=3)) for n in range(3, 9)],
        ("5.1 at 24 bit", partial(same, "ch6-24.flac", filt=pan(6), channels=6, bits=24, rate=48000, seconds=3)),
        ("speakers in a comment", tag_mask),
        ("tags of 5.1", probe),
        ("seeks in noise", partial(cheap, "pink.flac", 44100, 16, 240, pink)),
        ("seeks in tones at 24/96", partial(cheap, "tone.flac", 96000, 24, 110, tone)),
        ("seeks in uneven music", partial(cheap, "uneven.flac", 44100, 16, 240, uneven)),
        ("seeks with large blocks", partial(cheap, "large.flac", 96000, 24, 60, tone, "-frame_size", "16384")),
        ("seek table", partial(table, "good")),
        ("seek table of another file", partial(table, "other")),
        ("wild seek table", partial(table, "wild")),
        ("length not known", unknown_length),
    ]
