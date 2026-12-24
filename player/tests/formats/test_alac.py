"""ALAC packets against ffmpeg, bit for bit. The containers have their own tests."""
import json
import struct
import subprocess
from functools import partial

import numpy as np

import lossless
from common import HERE, SAMPLES, WORK, check, ff, reference, source

FLAGS = ["-g", "-O1", "-std=gnu11", "-fwrapv", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
         "-fno-sanitize=shift", f"-I{lossless.FORMATS}/alac", "-Wall"]


def tool():
    parts = [HERE / "alac_packets.c", lossless.FORMATS / "alac/alac.c"]
    return lossless.build("alac_packets", ["gcc", *FLAGS, *parts], parts + sorted((lossless.FORMATS / "alac").glob("*.h")))


def unpack(path):
    """The cookie and the packets of a file, with ffprobe's help."""
    probe = json.loads(subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_packets", "-of",
                                                "json", "-show_entries", "packet=pos,size", str(path)]))
    data = path.read_bytes()
    at = data.find(b"alac", max(data.find(b"stsd") + 20, 0)) - 4
    check(at > 0, "no cookie")
    packets = [data[int(p["pos"]):int(p["pos"]) + int(p["size"])] for p in probe["packets"]]
    return data[at:at + 36], packets


def pack(path, cookie, packets):
    path.write_bytes(b"ALP1" + struct.pack("<II", len(cookie), len(packets)) + cookie
                     + b"".join(struct.pack("<I", len(p)) for p in packets) + b"".join(packets))


def run(*args):
    out = subprocess.run([tool(), *map(str, args)], capture_output=True, text=True)
    check(out.returncode == 0, f"exit {out.returncode} {out.stderr[-800:]}")
    return out.stdout.strip()


def compare(path, ref, mask=0, rounds=6):
    """Exact on the host and as ARM code, then damaged packets."""
    out = path.with_suffix(".raw")
    fields = dict(f.split("=") for f in run("raw", path, out).split())
    pcm = np.fromfile(out, "<i4").reshape(-1, int(fields["channels"]))
    out.unlink()
    if ref.shape[1] > 2:
        ref = lossless.mix(ref, mask)
    check(len(ref) <= len(pcm) < len(ref) + int(fields["length"]) + 1, f"length {len(pcm)} {len(ref)}")
    n = len(ref)
    check(np.array_equal(pcm[:n], ref), f"differs from {np.flatnonzero((pcm[:n] != ref).any(axis=1))[:4]}")
    note = lossless.arm(path, pcm)
    fuzz = run("fuzz", path, rounds)
    return f"{fields['bits']} bit, {n} frames, ARM {note}, {fuzz}"


def same(name, *args, rate=44100, channels=2, bits=16, filt=None, seconds=3, layout=None, mask=0):
    path = WORK / f"alac_{name}.m4a"
    chain = ([filt] if filt else []) + ([f"aformat=channel_layouts={layout}"] if layout else [])
    ff("-i", source(rate, seconds, channels), *(["-af", ",".join(chain)] if chain else []), "-c:a", "alac", "-sample_fmt",
       {16: "s16p", 24: "s32p"}[bits], *args, path)
    test = path.with_suffix(".alac")
    pack(test, *unpack(path))
    return compare(test, reference(path), mask)


class Bits:
    def __init__(self):
        self.value, self.count = 0, 0

    def put(self, value, bits):
        self.value = self.value << bits | (int(value) & ((1 << bits) - 1))
        self.count += bits

    def bytes(self):
        pad = -self.count % 8
        return (self.value << pad).to_bytes((self.count + pad) // 8, "big")


def rice(b, residuals, width, mb=10, pb=40, kb=14):
    """The adaptive code, from the published description."""
    zero, i = 0, 0
    def code(n, k, m, limit):
        ones, v = divmod(n, m)
        if ones >= 9:
            b.put(0x1ff, 9)
            b.put(n, limit)
        else:
            b.put((1 << ones) - 1, ones)
            b.put(0, 1)
            b.put(v + 1, k) if v else b.put(0, k - 1)
    while i < len(residuals):
        r = int(residuals[i])
        u = (r << 1 if r >= 0 else (-r << 1) - 1) - zero
        k = min(((mb >> 9) + 3).bit_length() - 1, kb)
        code(u, k, (1 << k) - 1, width)
        mb = 0xffff if u > 0xffff else pb * (u + zero) + mb - (pb * mb >> 9)
        zero, i = 0, i + 1
        if mb < 128 and i < len(residuals):
            run = 0
            while i + run < len(residuals) and run < 65535 and residuals[i + run] == 0:
                run += 1
            k = 32 - mb.bit_length() - 24 + ((mb + 16) >> 6)
            code(run, k, (1 << k) - 1, 16)
            i, mb, zero = i + run, 0, int(run < 65535)


def made(bits, order, extra=0, verbatim=False, channels=2, length=4096, noise=1 << 9):
    """Packets that ffmpeg does not write, from an encoder that only needs to be right."""
    rng = np.random.default_rng(bits * 100 + order)
    top = 1 << (bits - 1)
    t = np.arange(length * 3)
    pcm = np.stack([np.sin(t * 0.031 * (c + 1)) * top * 0.6 + rng.normal(0, 1, len(t)) * noise for c in range(channels)], 1)
    pcm = np.clip(pcm, -top, top - 1).astype("i8")
    pcm[length + 300:length + 1500] = 0
    packets = []
    for at in (0, length, 2 * length):
        size = length if at < 2 * length else length // 3
        part = pcm[at:at + size]
        b = Bits()
        b.put(channels - 1, 3)
        b.put(0, 16)
        b.put((size < length) << 3 | (extra // 8) << 1 | verbatim, 4)
        if size < length:
            b.put(size, 32)
        if verbatim:
            for v in part.reshape(-1):
                b.put(v, bits)
        else:
            high = part >> extra
            if channels == 2:       # The left channel and the difference, mixed with 1 / 4
                d = high[:, 0] - high[:, 1]
                lanes = [high[:, 0] - d + (d >> 2), d]
                b.put(2 << 8 | 1, 16)
            else:
                lanes = [high[:, 0]]
                b.put(0, 16)
            width = bits - extra + channels - 1
            for _ in lanes:
                b.put(9 << 8 | 4 << 5 | order, 16)
                for k in range(order if order < 31 else 31):
                    b.put(0, 16)
            if extra:
                for v in part.reshape(-1):
                    b.put(v, extra)
            for lane in lanes:
                rice(b, predicted([int(v) for v in lane], order, width), width)
        b.put(7, 3)
        packets.append(b.bytes())
    cookie = struct.pack(">IBBBBBBHIII", length, 0, bits, 40, 10, 14, channels, 255, 0, 0, 48000)
    path = WORK / f"made_{bits}_{order}_{extra}_{int(verbatim)}_{channels}.alac"
    pack(path, cookie, packets)
    pcm = pcm[:2 * length + length // 3]
    return compare(path, (pcm << (32 - bits)).astype("i4"), rounds=30)


def predicted(x, order, width):
    """Residuals of the adaptive predictor that starts from zero weights."""
    half = 1 << (width - 1)
    if order == 0:
        return x
    out = x[:1] + [x[i] - x[i - 1] for i in range(1, len(x) if order == 31 else min(order + 1, len(x)))]
    if order == 31:
        return out
    coef = [0] * order          # coef[0] belongs to the newest sample
    for i in range(order + 1, len(x)):
        top = x[i - order - 1]
        total = sum(c * (x[i - 1 - k] - top) for k, c in enumerate(coef)) + 256
        r = x[i] - top - (((total + (1 << 31)) % (1 << 32) - (1 << 31)) >> 9)       # 32 bit sums, like the reference
        r = (r + half) % (2 * half) - half
        out.append(r)
        left = abs(r)
        for k in range(order - 1, -1, -1):
            if left <= 0:
                break
            d = top - x[i - 1 - k]
            sign = (d > 0) - (d < 0)
            coef[k] -= sign if r > 0 else -sign
            left -= (order - k) * (abs(d) >> 9 if r > 0 else -(-abs(d) >> 9))
    return out


def sample(name):
    path = SAMPLES / "lossless" / name
    if not path.exists():
        return "SKIP, no sample"
    test = WORK / (path.stem + "_real.alac")
    pack(test, *unpack(path))
    return compare(test, reference(path), rounds=0)


def cases():
    out = [(f"{bits} bit, {ch} ch", partial(same, f"{bits}{ch}", bits=bits, channels=ch)) for bits in (16, 24) for ch in (1, 2)]
    for order in (1, 2, 3, 4, 5, 7, 8, 9, 16, 30):
        out.append((f"order {order}", partial(same, f"o{order}", "-min_prediction_order", order, "-max_prediction_order", order,
                                              bits=24 if order & 1 else 16, seconds=1)))
    out.append(("fixed prediction", partial(same, "fixed", "-compression_level", 1, seconds=1)))
    out.append(("not compressed", partial(same, "raw", "-compression_level", 0, bits=24, seconds=1)))
    out += [(f"{rate} Hz", partial(same, f"r{rate}", rate=rate, bits=24, seconds=1)) for rate in (8000, 96000, 192000)]
    for ch, layout, mask in ((3, "3.0", 7), (4, "4.0", 0x107), (5, "5.0", 0x37), (6, "5.1", 0x3f), (7, "6.1(back)", 0x13f),
                             (8, "7.1(wide)", 0xff)):
        out.append((f"{ch} channels", partial(same, f"c{ch}", channels=ch, layout=layout, mask=mask, bits=24 if ch == 6 else 16, seconds=1)))
    loud = "volume='if(lt(mod(t,0.5),0.25),0,8)':eval=frame"
    out += [(f"bursts {bits}", partial(same, f"burst{bits}", filt=loud, bits=bits, seconds=2)) for bits in (16, 24)]
    out.append(("very quiet", partial(same, "quiet", filt="volume=0.00003", seconds=2)))
    for bits, extra in ((16, 0), (20, 0), (24, 0), (24, 8), (24, 16), (32, 8), (32, 16)):
        out.append((f"own encoder, {bits} bit, {extra} low", partial(made, bits, 8, extra)))
    out += [(f"own encoder, order {o}", partial(made, 16, o)) for o in (0, 4, 12, 31)]
    out += [(f"plain {bits} bit", partial(made, bits, 0, 0, True, 1 + bits // 32)) for bits in (20, 32)]
    out.append(("inside.m4a", partial(sample, "inside.m4a")))
    return out
