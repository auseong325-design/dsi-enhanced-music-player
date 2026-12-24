"""WAVE, Wave64, AIFF, AU, CAF and VOC against ffmpeg, bit for bit."""
import struct
from functools import partial

import numpy as np

from common import HERE, WORK, check, decode, ff, fuzz, info, reference, snr, source, stress

INTS = "u8 s16le s24le s32le f32le f64le alaw mulaw".split()
BIG = "s8 s16be s24be s32be f32be f64be alaw mulaw".split()


def same(name, codec, *args, rate=44100, channels=2, padding=0, jump=0, model=None):
    path = WORK / name
    ff("-i", source(rate, 3, channels), "-c:a", codec, *args, path)
    pcm, fields = decode(path)
    ref = model(path) if model else reference(path)
    check(int(fields["frames"]) == len(pcm), f"frames {fields['frames']} but {len(pcm)} decoded")
    # ffmpeg pads the last ADPCM block, we stop at the stored sample count.
    check(0 <= len(ref) - len(pcm) <= padding, f"length {len(pcm)}, expected {len(ref)}")
    check(np.array_equal(pcm, ref[:len(pcm)]), f"differs, {snr(pcm, ref):.1f} dB")
    seek = stress(path, 3)
    check(seek["worst"] <= jump and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, 24, 200)
    return f"{fields['codec']} {fields['bits']} bit"


def ima(path):
    """The IMA reference sums shifted steps. ffmpeg multiplies, which rounds differently."""
    data = path.read_bytes()
    at = data.index(b"fmt ") + 8
    channels, block = struct.unpack_from("<H", data, at + 2)[0], struct.unpack_from("<H", data, at + 12)[0]
    at = data.index(b"data") + 8
    table = [int(v) for v in (HERE / "../../formats.twl/pcm/pcm.c").read_text().split("ima_step[89] = {")[1]
             .split("}")[0].replace("\n", " ").split(",")]
    move = [-1, -1, -1, -1, 2, 4, 6, 8]
    out = []
    for b in range(at, len(data) - block + 1, block):
        part = []
        for c in range(channels):
            value, index = struct.unpack_from("<hB", data, b + 4 * c)
            line = [value]
            for g in range(b + 4 * channels + 4 * c, b + block, 4 * channels):
                for byte in data[g:g + 4]:
                    for n in (byte & 15, byte >> 4):
                        step = table[index]
                        diff = (step >> 3) + (step if n & 4 else 0) + (step >> 1 if n & 2 else 0) + (step >> 2 if n & 1 else 0)
                        value = max(-32768, min(32767, value - diff if n & 8 else value + diff))
                        index = max(0, min(88, index + move[n & 7]))
                        line.append(value)
            part.append(line)
        out.append(np.array(part).T)
    return np.concatenate(out).astype("i4") << 16


def surround(layout, count):
    """The mix must not clip, keep the front pair apart and put the centre in both."""
    path = WORK / f"mix{count}.wav"
    order = "|".join(f"{i}.0-{name}" for i, name in enumerate("FL FR FC LFE BL BR SL SR".split()[:count]))
    parts = "".join(f"sine=f={200 + 150 * i}:d=2[c{i}];" for i in range(count))
    ff("-f", "lavfi", "-i", parts + "".join(f"[c{i}]" for i in range(count)) +
       f"join=inputs={count}:channel_layout={layout}:map={order},volume=18dB", "-c:a", "pcm_s24le", path)
    pcm, fields = decode(path)
    check(fields["channels"] == "2" and len(pcm) == 88200, str(fields))
    level = np.abs(np.fft.rfft(pcm.astype("f8") / 2 ** 31 * np.hanning(len(pcm))[:, None], axis=0)) / 22050
    tone = lambda i, side: level[(200 + 150 * i) * 2, side]
    check(tone(0, 0) > 0.1 and tone(0, 1) < 1e-4 and tone(1, 1) > 0.1 and tone(1, 0) < 1e-4,
          f"front pair {[(tone(i, 0), tone(i, 1)) for i in range(3)]}")
    check(abs(tone(2, 0) - tone(2, 1)) < 1e-4 and tone(2, 0) > 0.05, "centre")
    check(np.abs(pcm).max() < 2 ** 31 - 1, "clipped")
    return f"{count} channels to stereo"


def tags():
    path = WORK / "tags.wav"
    ff("-i", source(44100, 3), "-c:a", "pcm_s16le", "-metadata", "title=제목 하나", "-metadata", "artist=가수",
       "-metadata", "album=Album", "-metadata", "track=7", path)
    for mode in ("info", "probe"):
        f = info(path, mode)
        check((f["title"], f["artist"], f["album"], f["track"]) == ("제목 하나", "가수", "Album", "7"), str(f))


def streamed():
    """Recorders and pipes leave the sizes at zero or all ones."""
    path = WORK / "piped.wav"
    ff("-i", source(44100, 3), "-c:a", "pcm_s16le", "-fflags", "+bitexact", path)
    data = bytearray(path.read_bytes())
    ref = reference(path)
    at = data.index(b"data") + 4
    for size in (0, 0xffffffff):
        data[at:at + 4] = struct.pack("<I", size)
        path.write_bytes(data)
        pcm, _ = decode(path)
        check(np.array_equal(pcm, ref), f"size {size:x}")


def voc(bits):
    """Creative ADPCM: a reference model of the hardware against our decoder."""
    scale = {4: [0, 1, 2, 4], 3: [0, 1, 2, 4, 5], 2: [0, 1, 2, 4, 8, 16]}[bits]
    top = {4: 5, 3: 3, 2: 1}[bits]
    rnd = np.random.default_rng(bits)
    body = bytes([100]) + rnd.integers(0, 256, 4000, "u1").tobytes()
    value, step, out = 100, 0, [100]
    for b in body[1:]:
        codes = [b >> 4, b & 15] if bits == 4 else [b >> 5, b >> 2 & 7, (b & 3) << 1] if bits == 3 else \
                [b >> 6, b >> 4 & 3, b >> 2 & 3, b & 3]
        for c in codes:
            sign, mag = c >> (bits - 1), c & ((1 << (bits - 1)) - 1)
            diff = (2 * mag + 1) * scale[step] if step else mag
            value = min(255, max(0, value - diff if sign else value + diff))
            step = min(len(scale) - 1, step + 1) if mag >= top else max(0, step - 1) if mag == 0 else step
            out.append(value)
    path = WORK / f"adpcm{bits}.voc"
    size = len(body) + 2
    head = b"Creative Voice File\x1a" + struct.pack("<HHH", 26, 0x10a, 0x1129)
    path.write_bytes(head + bytes([1]) + struct.pack("<I", size)[:3] + bytes([256 - 1000000 // 11025, 5 - bits]) + body + b"\0")
    pcm, fields = decode(path)
    check(np.array_equal(pcm[:, 0] >> 24, np.array(out) - 128), "values")
    check(stress(path, 3)["worst"] == 0, "seek")
    fuzz(path, 24, 64)
    return fields["codec"]


def cases():
    out = []
    for c in INTS:
        out.append((f"wav {c}", partial(same, f"{c}.wav", f"pcm_{c}")))
    for c in ("s16le", "s24le", "f32le"):
        out.append((f"w64 {c}", partial(same, f"{c}.w64", f"pcm_{c}")))
    out.append(("rf64", partial(same, "rf64.wav", "pcm_s16le", "-rf64", "always")))
    for c in ("s8 s16be s24be s32be f32be f64be alaw mulaw s16le").split():
        out.append((f"aiff {c}", partial(same, f"{c}.aiff", f"pcm_{c}")))
    for c in BIG:
        out.append((f"au {c}", partial(same, f"{c}.au", f"pcm_{c}")))
    for c in ("s8 s16le s16be s24le s24be s32le f32le f64be alaw mulaw").split():
        out.append((f"caf {c}", partial(same, f"{c}.caf", f"pcm_{c}")))
    for c in ("u8", "s16le", "alaw", "mulaw"):
        out.append((f"voc {c}", partial(same, f"{c}.voc", f"pcm_{c}")))
    for ch in (1, 2):
        out.append((f"wav ima {ch}", partial(same, f"ima{ch}.wav", "adpcm_ima_wav", channels=ch, padding=2048, model=ima)))
        out.append((f"wav ms {ch}", partial(same, f"ms{ch}.wav", "adpcm_ms", channels=ch, padding=2048)))
        # A packet header has 9 bits of the predictor, so a seek may be 127 steps off.
        out.append((f"aiff ima4 {ch}", partial(same, f"ima{ch}.aiff", "adpcm_ima_qt", channels=ch, jump=0.0045)))
        out.append((f"caf ima4 {ch}", partial(same, f"ima{ch}.caf", "adpcm_ima_qt", channels=ch, jump=0.0045)))
    out.append(("wav mono 8 kHz", partial(same, "mono8.wav", "pcm_s16le", rate=8000, channels=1)))
    out += [("tags", tags), ("open sizes", streamed)]
    out += [(f"surround {n}", partial(surround, layout, n)) for layout, n in (("3.0", 3), ("5.1", 6), ("7.1", 8))]
    out += [(f"voc adpcm {b}", partial(voc, b)) for b in (2, 3, 4)]
    return out
