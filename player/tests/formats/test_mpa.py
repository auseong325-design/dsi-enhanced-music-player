"""MPEG Layer I and II against a double precision model and ffmpeg (whose output
has 16 bits). ffmpeg has no Layer I encoder, so a small one is part of this test."""
import os
import shutil
import subprocess
from functools import partial
from pathlib import Path

import numpy as np

import mpa_model
from common import WORK, check, decode, ff, fuzz, info, reference, source, stress




def layer1(path, rate=44100, kbps=384, channels=2, joint=False, seconds=4, lsf=False, vary=False):
    """Fixed allocation from the band levels. Good enough to test a decoder."""
    n = rate * seconds // 384
    t = np.arange(n * 384 + 512) / rate
    left = 0.3 * np.sin(2 * np.pi * 440 * t) + 0.2 * np.sin(2 * np.pi * rate * 0.11 * t) + 0.05 * np.sin(2 * np.pi * rate * 0.23 * t)
    pcm = np.stack([left, 0.7 * left if joint else np.roll(left, 100) * 0.8])[:channels]
    # Analysis filter bank straight from the standard. C[i] is D[i] / 32 with
    # the sign of odd blocks of 64 removed, which cancels in both directions.
    import math
    proto = np.array([math.sin(math.pi * (i + 0.5) / 512) ** 2 * np.sinc((i - 256) / 64) / 64 for i in range(512)])
    m = np.cos((2 * np.arange(32)[:, None] + 1) * (np.arange(512)[None, :] - 16) * np.pi / 64)
    bank = proto * m
    sub = np.zeros((channels, n * 12, 32))
    for c in range(channels):
        x = np.concatenate([np.zeros(480), pcm[c]])
        for s in range(n * 12):
            sub[c, s] = bank @ x[s * 32:s * 32 + 512][::-1]
    scales = np.array([2 ** (1 - i / 3) for i in range(63)])
    rates = [0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256] if lsf else list(range(0, 480, 32))
    out = bytearray()
    index = {44100: 0, 48000: 1, 32000: 2, 22050: 0, 24000: 1, 16000: 2}[rate]
    rest = 0
    for f in range(n):
        br = kbps if not vary or f % 5 else kbps // 2
        slots = 12000 * br // rate
        rest += 12000 * br % rate
        pad = rest >= rate
        rest -= rate * pad
        size = (slots + pad) * 4
        ext, bound = 1, 8 if joint else 32
        bits = []
        put = lambda v, k: bits.extend((v >> i) & 1 for i in range(k - 1, -1, -1))
        put(0xfff, 12), put(0 if lsf else 1, 1), put(3, 2), put(1, 1), put(rates.index(br), 4), put(index, 2)
        put(int(pad), 1), put(0, 1), put(1 if joint else 0 if channels == 2 else 3, 2), put(ext, 2), put(0, 4)
        part = sub[:, f * 12:f * 12 + 12].copy()
        if joint:
            part[:, :, bound:] = part.mean(0)[None, :, bound:]
        peak = np.abs(part).max(1)
        sf = np.array([[max(0, np.searchsorted(-scales, -p, "right") - 1) for p in row] for row in peak])
        budget = size * 8 - 32 - (32 * channels - (32 - bound) * (channels - 1)) * 4
        alloc = np.zeros((channels, 32), int)
        order = sorted(((-peak[c, b], c, b) for c in range(channels) for b in range(32) if c == 0 or b < bound))
        for want in (3, 7, 11, 14):
            for _, c, b in order:
                add = (want + 1 - (alloc[c, b] + 1 if alloc[c, b] else 0)) * 12
                if not alloc[c, b]:
                    add += 6 * (channels if b >= bound else 1)
                if peak[c, b] > 1e-6 and add <= budget:
                    budget -= add
                    alloc[c, b] = want
        if joint:
            alloc[1, bound:] = alloc[0, bound:]
        for b in range(32):
            for c in range(channels if b < bound else 1):
                put(int(alloc[c, b]), 4)
        for b in range(32):
            for c in range(channels):
                if alloc[c, b]:
                    put(int(sf[c, b]), 6)
        for s in range(12):
            for b in range(32):
                for c in range(channels if b < bound else 1):
                    if alloc[c, b]:
                        k = int(alloc[c, b]) + 1
                        level = 2 ** k - 1
                        q = int(np.floor((part[c, s, b] / scales[sf[c, b]] + 1) / 2 * level))
                        put(min(max(q, 0), level - 1), k)
        bits += [0] * (size * 8 - len(bits))
        out += np.packbits(bits).tobytes()
    path.write_bytes(out)


def compare(path, floor, channels, rounds=40):
    ref = reference(path)
    pcm, fields = decode(path)
    check(ref.shape[1] == channels == pcm.shape[1], f"channels {fields}")
    check(int(fields["frames"]) == len(pcm) == len(ref), f"frames {fields['frames']} {len(pcm)} {len(ref)}")
    model, rate = mpa_model.decode(path.read_bytes())
    check(rate == int(fields["rate"]) and len(model) == len(pcm), f"model {rate} {len(model)}")
    error = [10 * np.log10(np.mean((x / 2 ** 31 - np.clip(model, -1, 1)) ** 2)) for x in (pcm, ref)]
    check(error[0] < floor and error[0] < error[1], f"error {error[0]:.1f} dBFS, ffmpeg {error[1]:.1f}")
    seek = stress(path, 3)
    check(seek["worst"] < 1e-6 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, rounds, 4096)
    return f"{fields['codec']} {fields['rate']} Hz {fields['kbps']}k error {error[0]:.1f} dBFS (ffmpeg {error[1]:.1f})"


def two(rate, kbps, channels=2):
    path = WORK / f"l2_{rate}_{kbps}_{channels}.mp2"
    ff("-i", source(rate, 4, channels), "-c:a", "mp2", "-b:a", f"{kbps}k", path)
    return compare(path, -103, channels)


def one(name, floor=-103, **args):
    path = WORK / f"l1_{name}.mp1"
    layer1(path, **args)
    return compare(path, floor, args.get("channels", 2))


def mixed():
    """Two bit rates in one file, junk in the middle and a wrong extension."""
    a, b = WORK / "vbr_a.mp2", WORK / "vbr_b.mp2"
    ff("-i", source(44100, 4), "-c:a", "mp2", "-b:a", "192k", a)
    ff("-i", source(44100, 4), "-c:a", "mp2", "-b:a", "320k", b)
    path = WORK / "vbr.mpa"
    path.write_bytes(a.read_bytes() + b.read_bytes())
    text = compare(path, -103, 2)
    data = a.read_bytes()
    broken = WORK / "junk.mp2"
    broken.write_bytes(data[:30000] + bytes(700) + data[30000:])
    pcm, fields = decode(broken)
    ref, _ = decode(a)
    check(abs(len(pcm) - len(ref)) <= 2 * 1152, f"length {len(pcm)} {len(ref)}")
    check(np.array_equal(pcm[-20000:], ref[-20000:]), "tail differs")
    free = WORK / "free.mp2"            # Bit rate index 0 with the same frames
    ff("-i", source(48000, 4), "-c:a", "mp2", "-b:a", "256k", WORK / "fixed.mp2")
    data = bytearray((WORK / "fixed.mp2").read_bytes())
    ref, _ = decode(WORK / "fixed.mp2")
    for at in range(0, len(data), 768):
        data[at + 2] &= 15
    free.write_bytes(data)
    pcm, fields = decode(free)
    check(np.array_equal(pcm, ref) and stress(free, 3)["moved"] == 0, f"free format {fields}")
    fuzz(free, 40, 4096)
    mp3 = WORK / "layer3.mpa"
    ff("-i", source(44100, 4), "-c:a", "libmp3lame", "-f", "mp3", mp3)
    check(info(mp3)["codec"] == "MP3" == info(mp3, "probe")["codec"], "Layer III")
    return text


def tags():
    path, plain, head = WORK / "tags.mp2", WORK / "plain.mp2", WORK / "head.mp3"
    ff("-i", source(48000, 4), "-c:a", "mp2", plain)
    ff("-i", source(48000, 1), "-metadata", "title=제목", "-metadata", "artist=가수", "-id3v2_version", 3, head)
    tag = head.read_bytes()
    size = 10 + sum(b << 7 * (3 - i) for i, b in enumerate(tag[6:10]))
    path.write_bytes(tag[:size] + plain.read_bytes())
    for mode in ("info", "probe"):
        f = info(path, mode)
        check(f.get("title") == "제목" and f["frames"] == str(-(-48000 * 4 // 1152) * 1152), str(f))


ARM_TEST = r"""
#include <stdint.h>
void polyphase32(int32_t *restrict out, const int *restrict v, int stride);
#undef __arm__
#define polyphase32 model
#include "polyphase32.c"
#undef polyphase32
static int run(void)
{
    static int v[64 * 17];
    static int32_t a[64], b[64];
    uint32_t seed = 1;
    for (int round = 0; round < 4000; round++)
    {
        for (int i = 0; i < 64 * 17; i++) v[i] = (int32_t)(seed = seed * 1664525 + 1013904223) >> (4 + round % 24);
        int stride = 1 + round % 2;
        for (int i = 0; i < 64; i++) a[i] = b[i] = i;
        polyphase32(a, v, stride);
        model(b, v, stride);
        for (int i = 0; i < 64; i++) if (a[i] != b[i]) return 1;
    }
    return 0;
}
__attribute__((used, noreturn)) void _start(void)
{
    register int r0 __asm__("r0") = run();
    register int r7 __asm__("r7") = 1;
    __asm__ volatile("svc 0" : : "r"(r0), "r"(r7));
    __builtin_unreachable();
}
"""


def on_arm():
    """The assembly window against its model in C."""
    gcc = Path(os.environ.get("WONDERFUL_TOOLCHAIN", "/opt/wonderful")) / "toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc"
    emulator = Path.home() / "qemu/root/usr/bin/qemu-arm"
    emulator = str(emulator) if emulator.exists() else shutil.which("qemu-arm")
    if not emulator or not gcc.exists():
        return "no qemu-arm or ARM compiler, skipped"
    folder = Path(__file__).resolve().parents[2] / "formats.twl/mpa"
    (WORK / "window.c").write_text(ARM_TEST)
    subprocess.run([gcc, "-mcpu=arm946e-s+nofp", "-marm", "-O2", "-std=gnu11", "-fwrapv", f"-I{folder}", "-nostdlib", "-Wl,-Ttext=0x10000,-z,noexecstack",
                    WORK / "window.c", "-x", "assembler-with-cpp", folder / "polyphase_arm.s", "-x", "none", "-lgcc", "-o", WORK / "window.arm"], check=True)
    check(subprocess.run([emulator, "-cpu", "arm926", str(WORK / "window.arm")]).returncode == 0, "the assembly differs")
    return "4000 blocks equal"


def cases():
    out = [(f"Layer II {r} {k}k {c} ch", partial(two, r, k, c)) for r, k, c in
           [(44100, 192, 2), (44100, 384, 2), (48000, 256, 2), (32000, 128, 2), (44100, 32, 1), (48000, 48, 1),
            (32000, 48, 1), (44100, 96, 1), (22050, 64, 2), (24000, 160, 2), (16000, 32, 1)]]
    out += [("Layer I 384k", partial(one, "384")), ("Layer I joint", partial(one, "joint", joint=True, kbps=192)),
            ("Layer I mono 48k", partial(one, "mono", channels=1, rate=48000, kbps=128)),
            ("Layer I 24k", partial(one, "lsf", rate=24000, kbps=128, lsf=True)),
            ("Layer I variable", partial(one, "vbr", vary=True))]
    return out + [("mixed", mixed), ("tags", tags), ("ARM code", on_arm)]
