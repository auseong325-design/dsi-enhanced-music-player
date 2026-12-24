"""Game Boy Advance songs: small cartridges written here, against models of the hardware."""
import os
import shutil
import struct
import subprocess
import zlib
from functools import partial

import numpy as np

from common import SAMPLES, SAN, WORK, Failure, check, decode, fuzz, info, snr, stress

RATE = 47605
CLOCK = 1 << 24
TOOLS = (shutil.which("arm-none-eabi-gcc") or "/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc")[:-3]


def psf(version, program, tags="", crc=None):
    body = zlib.compress(program, 9) if program is not None else b""
    head = b"PSF" + bytes([version]) + struct.pack("<III", 0, len(body), zlib.crc32(body) if crc is None else crc)
    return head + body + (b"[TAG]" + (tags if isinstance(tags, bytes) else tags.encode()) if tags else b"")


def assemble(source, base=0x08000000):
    """Machine code of ARM source text."""
    stem = WORK / f"asm-{os.getpid()}-{abs(hash(source))}"
    subprocess.run([TOOLS + "as", "-mcpu=arm7tdmi", "-o", f"{stem}.o", "-"], input=source, text=True, check=True)
    subprocess.run([TOOLS + "ld", "-Ttext", hex(base), "-o", f"{stem}.elf", f"{stem}.o"], check=True,
                   stderr=subprocess.DEVNULL)
    subprocess.run([TOOLS + "objcopy", "-O", "binary", f"{stem}.elf", f"{stem}.bin"], check=True)
    out = open(f"{stem}.bin", "rb").read()
    for end in ("o", "elf", "bin"):
        os.unlink(f"{stem}.{end}")
    return out


def build(source, *defines):
    """A cartridge from C source, with START's conventions."""
    stem = WORK / f"cc-{os.getpid()}-{abs(hash((source, defines)))}"
    flags = ["-mcpu=arm7tdmi", "-mthumb-interwork", "-marm", "-O2", "-std=gnu11", "-ffreestanding", "-fno-toplevel-reorder", "-w"]
    subprocess.run([TOOLS + "gcc", *flags, *defines, "-nostdlib", "-Wl,-Ttext=0x08000400,--section-start=.boot=0x08000000,--section-start=.iwram=0x03000000",
                    "-x", "c", "-", "-x", "none", "-lgcc", "-o", f"{stem}.elf"], input=source, text=True, check=True)
    # The fast code follows the cartridge. The program copies it.
    out = b""
    for keep in (["-R", ".iwram"], ["-j", ".iwram"]):
        subprocess.run([TOOLS + "objcopy", "-O", "binary", *keep, f"{stem}.elf", f"{stem}.bin"], check=True)
        out += open(f"{stem}.bin", "rb").read().ljust(0x10000 if not out else 0, b"\0")
    for end in ("elf", "bin"):
        os.unlink(f"{stem}.{end}")
    return out


def gsf(name, rom, tags="length=4\nfade=0", at=0x08000000, entry=0x08000000):
    path = WORK / name
    path.write_bytes(psf(0x22, struct.pack("<III", entry, at, len(rom)) + rom, tags))
    return path


START = """
    .arm
    .global _start
_start:
    ldr sp, =0x03007f00
    ldr r12, =0x04000000
"""
PSG_ON = """
    mov r0, #0x80
    strh r0, [r12, #0x84]
    ldr r0, =0xff77
    strh r0, [r12, #0x80]
    mov r0, #2
    strh r0, [r12, #0x82]
"""


def pitch(x):
    """Frequency of the strongest partial, with parabolic interpolation."""
    n = len(x)
    m = np.log(np.abs(np.fft.rfft(x * np.blackman(n))) + 1e-9)
    k = int(np.argmax(m[1:-1])) + 1
    return (k + 0.5 * (m[k-1] - m[k+1]) / (m[k-1] - 2 * m[k] + m[k+1])) * RATE / n


def play(path, seconds=None):
    pcm, fields = decode(path)
    check(fields["codec"] == "GSF" and fields["rate"] == str(RATE) and fields["channels"] == "2", str(fields))
    check(int(fields["frames"]) == len(pcm), f"{fields['frames']} frames, {len(pcm)} decoded")
    return pcm.astype("f8") / 2 ** 31


def square():
    rom = assemble(START + PSG_ON + """
    mov r0, #0
    strh r0, [r12, #0x60]
    ldr r0, =0xf080         @ 50%, full volume, no envelope
    strh r0, [r12, #0x62]
    ldr r0, =0x8000 + 1750  @ 131072 / 298 = 439.8 Hz
    strh r0, [r12, #0x64]
1:  b 1b
    """)
    x = play(gsf("square.gsf", rom))
    check(np.array_equal(x[:, 0], x[:, 1]), "sides differ")
    x = x[RATE:, 0]
    want = 131072 / 298
    check(abs(pitch(x) - want) < 0.02, f"pitch {pitch(x)} not {want}")
    level = np.sort(np.abs(x))[len(x) // 2]
    check(abs(level - 15 * 8 * 64 / 32768) < 0.01, f"level {level}")
    # Everything that is not a harmonic is an alias or noise.
    n = len(x)
    p = np.abs(np.fft.rfft(x * np.blackman(n))) ** 2
    f = np.arange(len(p)) * RATE / n
    near = np.abs(f / want - np.round(f / want)) * want < 4
    dirt = 10 * np.log10(p[(~near) & (f > 100) & (f < 16000)].sum() / p.sum())
    check(dirt < -55, f"aliases {dirt:.1f} dB")
    return f"aliases {dirt:.0f} dB"


HEAD = r"""
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef signed char s8; typedef short s16; typedef int s32; typedef unsigned long long u64;
#define IO16(a) (*(volatile u16 *)(0x04000000 + (a)))
#define IO32(a) (*(volatile u32 *)(0x04000000 + (a)))
#define FAST __attribute__((section(".iwram"), noinline))
__asm__(
"    .section .boot, \"ax\"\n    .arm\n    .global _start\n_start:\n"
"    ldr sp, =0x03005f00\n    ldr r0, =0x03000000\n    ldr r1, =0x08010000\n    ldr r2, =0x03003000\n"
"1:  ldmia r1!, {r3-r10}\n    stmia r0!, {r3-r10}\n    cmp r0, r2\n    blo 1b\n    ldr r0, =start\n    bx r0\n    .ltorg\n");
"""

# A sound driver with the memory layout and the calling sequence of Nintendo's
# kit, so that the replacement of its mixer can be compared with plain emulation.
DRIVER = r"""
typedef struct { u16 type; u8 pad, loop; u32 freq, start, size; s8 data[]; } wave_t;
typedef struct {
    u8 status, type, right, left, attack, decay, sustain, release, key, env, out_right, out_left, echo, echo_length, x[2];
    u32 y[2]; u32 count, fraction, frequency; const wave_t *wave; const s8 *at; u32 z[5];
} channel_t;
typedef struct {
    u32 ident; u8 counter, reverb, channels, volume, freq, mode, c15, period, lines, gap[3];
    u32 samples, rate, step, psg, head, next, rest[10]; channel_t channel[12]; s8 buffer[2][0x630];
} info_t;
_Static_assert(sizeof(channel_t) == 0x40 && __builtin_offsetof(info_t, channel) == 0x50 && sizeof(info_t) == 0xfb0, "layout");
#define INFO ((info_t *)0x03006000)
typedef struct { u16 frame; u8 channel, wave; u32 frequency; u8 right, left, attack, decay, sustain, release, type, echo; } note_t;
#ifndef RATE
#define RATE 224
#endif
#ifndef REVERB
#define REVERB 0
#endif

__asm__(
"    .section .boot, \"ax\"\n"
"    .thumb\n    .thumb_func\n    .global sound_main\n    .align 2\nsound_main:\n"
"    ldr r0, =0x03007ff0\n    ldr r0, [r0]\n    ldr r2, =0x68736d53\n    ldr r3, [r0]\n    cmp r2, r3\n    beq 1f\n    bx lr\n"
"1:  add r3, #1\n    str r3, [r0]\n    push {r4-r7, lr}\n    mov r1, r8\n    mov r2, r9\n    mov r3, r10\n    mov r4, r11\n"
"    push {r0-r4}\n    sub sp, #0x18\n    ldr r3, =sequence\n    bl 2f\n    ldr r0, [sp, #0x18]\n    ldr r3, [r0, #0x10]\n    mov r8, r3\n"
"    ldr r6, =0x630\n    ldr r5, =0x350\n    ldr r3, =fast_entry + 1\n2:  bx r3\n    .ltorg\n"
"    .arm\n");
__asm__(
"    .section .iwram, \"ax\"\n    .thumb\n    .thumb_func\n    .global fast_entry\n    .align 2\nfast_entry:\n"
"    mov r7, r7\n    ldr r3, =mixer\n    bl 3f\n    ldr r0, [sp, #0x18]\n    ldr r3, =0x68736d53\n    str r3, [r0]\n    add sp, #0x1c\n"
"    pop {r0-r7}\n    mov r8, r0\n    mov r9, r1\n    mov r10, r2\n    mov r11, r3\n    pop {r3}\n3:  bx r3\n    .ltorg\n    .arm\n");

WAVES
const note_t notes[] = { NOTES, {0xffff} };
FAST u32 divide(u32 a, u32 b) { __asm__ volatile("mov r0, %0\n mov r1, %1\n swi 0x60000\n mov %0, r0" : "+r"(a) : "r"(b) : "r0", "r1", "r2", "r3"); return a; }

void sequence(void)
{
    static info_t *const I = INFO;
    u32 now = *(u32 *)0x03005ff0;
    for (const note_t *n = notes; n->frame != 0xffff; n++)
    {
        if (n->frame != now) continue;
        channel_t *c = I->channel + n->channel;
        if (!n->frequency) { c->status |= 0x40; continue; }
        c->status = 0x80;
        c->type = n->type; c->right = n->right; c->left = n->left; c->attack = n->attack; c->decay = n->decay;
        c->sustain = n->sustain; c->release = n->release; c->wave = waves[n->wave]; c->frequency = n->frequency;
        c->echo = n->echo; c->echo_length = n->echo ? 20 : 0;
    }
    *(u32 *)0x03005ff0 = now + 1;
}

FAST int envelope(channel_t *c, info_t *I)
{
    int s = c->status, e = c->env;
    if (!(s & 0xc7)) return 0;
    if (s & 0x80)
    {
        if (s & 0x40) { c->status = 0; return 0; }
        s = 3; e = 0;
        c->at = c->wave->data; c->count = c->wave->size; c->fraction = 0;
        if (c->wave->loop & 0xc0) s |= 0x10;
        goto attack;
    }
    if (s & 4) { if ((s8)--c->echo_length <= 0) { c->status = 0; return 0; } goto done; }
    if (s & 0x40) { e = e * c->release >> 8; if (e <= c->echo) goto echo; goto done; }
    if ((s & 3) == 2)
    {
        e = e * c->decay >> 8;
        if (e <= c->sustain) { e = c->sustain; if (!e) goto echo; s--; }
        goto done;
    }
    if ((s & 3) != 3) goto done;
attack:
    e += c->attack;
    if (e >= 255) { e = 255; s--; }
    goto done;
echo:
    if (!c->echo) { c->status = 0; return 0; }
    e = c->echo; s |= 4;
done:
    c->status = s; c->env = e;
    e = (I->volume + 1) * e >> 4;
    c->out_right = c->right * e >> 8;
    c->out_left = c->left * e >> 8;
    return 1;
}

FAST void mixer(void)
{
    info_t *I = INFO;
    int n = I->samples, slot = I->counter > 1 ? I->period - (I->counter - 1) : 0;
    s8 *R = I->buffer[0] + slot * n, *L = I->buffer[1] + slot * n;
    s8 *R2 = I->buffer[0] + (slot + 1 < I->period ? slot + 1 : 0) * n, *L2 = R2 + 0x630;
    for (int i = 0; i < n; i++) R[i] = L[i] = (R[i] + L[i] + R2[i] + L2[i]) * I->reverb >> 9;
    for (int k = 0; k < I->channels; k++)
    {
        channel_t *c = I->channel + k;
        if (!envelope(c, I)) continue;
        const wave_t *w = c->wave;
        u32 step = c->type & 8 ? 1 << 23 : I->step * c->frequency, f = c->fraction;
        s32 left = c->count, vr = c->out_right, vl = c->out_left;
        const s8 *p = c->at;
        for (int i = 0; i < n; i++)
        {
            int a = p[0], b = left > 1 ? p[1] : c->status & 0x10 ? w->data[w->start] : 0, v = a + ((b - a) * (s32)(f >> 7) >> 16);
            R[i] += v * vr >> 8;
            L[i] += v * vl >> 8;
            f += step;
            int m = f >> 23;
            f &= 0x7fffff;
            p += m;
            left -= m;
            if (left <= 0)
            {
                if (!(c->status & 0x10)) { c->status = 0; break; }
                while (left <= 0) left += w->size - w->start, p -= w->size - w->start;
            }
        }
        c->fraction = f; c->count = left; c->at = p;
    }
}

static void restart(void)
{
    info_t *I = INFO;
    IO16(0xc6) = 0; IO16(0xd2) = 0; IO16(0x82) = 0xa90e;
    IO32(0xbc) = (u32)I->buffer[0]; IO32(0xc0) = 0x040000a0; IO32(0xc4) = 0xb6000004;
    IO32(0xc8) = (u32)I->buffer[1]; IO32(0xcc) = 0x040000a4; IO32(0xd0) = 0xb6000004;
}

FAST void interrupt(void)
{
    info_t *I = INFO;
    u32 f = IO16(0x202) & IO16(0x200);
    IO16(0x202) = f;
    *(volatile u16 *)0x03007ff8 |= f;
    if ((s8)--I->counter <= 0)
    {
        I->counter = I->period;
        restart();
    }
}

void start(void)
{
    info_t *I = INFO;
    for (u32 *p = (u32 *)I; p < (u32 *)(I + 1); p++) *p = 0;
    *(u32 *)0x03005ff0 = 0;
    *(info_t **)0x03007ff0 = I;
    *(void **)0x03007ffc = interrupt;
    I->channels = CHANNELS; I->volume = VOLUME; I->reverb = REVERB; I->samples = RATE; I->period = divide(1584, RATE); I->counter = 1;
    I->rate = divide(RATE * 16777216ull >> 10, 280896 >> 10); I->rate = RATE * 59.7275; I->step = divide(divide(16777216, I->rate) + 1, 2);
    IO16(0x84) = 0x80; IO16(0x82) = 0xa90e; IO16(0x88) = 0x4200;
    IO16(0x100) = 65536 - divide(280896, RATE);
    restart();
    IO16(0x102) = 0x80;
    I->ident = 0x68736d53;
    IO16(4) = 8; IO16(0x200) = 1; IO16(0x208) = 1;
    void sound_main(void);
    for (;;)
    {
        __asm__ volatile("swi 0x50000" ::: "r0", "r1", "r2", "r3");
        __asm__ volatile("mov lr, pc\n bx %0" :: "r"((u32)sound_main | 1) : "r0", "r1", "r2", "r3", "r12", "lr", "cc");
    }
}
"""


def wave(name, x, start=None, rate=8000):
    """A sample for the driver. start: of the loop."""
    data = ",".join(str(int(v)) for v in np.clip(np.round(np.asarray(x)), -128, 127))
    return f"const struct {{ wave_t h; s8 d[{len(x) + 4}]; }} {name} = {{{{0, 0, {0 if start is None else 64}, {rate * 1024}, {start or 0}, {len(x)}}}, {{{data}}}}};\n"


def song(name, waves, notes, tags="length=4\nfade=0", channels=8, volume=15, reverb=0, rate=224, trial=None):
    """notes: (frame, channel, wave, Hz of the sample rate, right, left, attack, decay, sustain, release, type, echo),
    or (frame, channel) to release."""
    text = "".join(wave(f"w{i}", *w) for i, w in enumerate(waves))
    text += "const wave_t *const waves[] = {" + ",".join(f"&w{i}.h" for i in range(len(waves))) + "};\n"
    lines = ["{" + ",".join(map(str, n if len(n) > 2 else (*n, 0, 0))) + "}" for n in notes]
    source = HEAD + DRIVER.replace("WAVES", text, 1).replace("NOTES", ",".join(lines), 1)
    rom = build(source, f"-DCHANNELS={channels}", f"-DVOLUME={volume}", f"-DREVERB={reverb}", f"-DRATE={rate}")
    out = [gsf(name, rom, tags)]
    for t in trial or ():
        out.append(gsf(name.replace(".gsf", f".{t}.gsf"), rom, tags + f"\n_trial={t}"))
    return out


# Cartridges that check themselves. They play a tone when they are done: one
# pitch for success, or the number of the first check that failed.
SELF = r"""
#define failed (*(volatile u32 *)0x03005f80)
#define ticks (*(volatile u32 *)0x03005f84)
#define EW ((volatile u32 *)0x02000000)
static void check(u32 id, u32 got, u32 want) { if (got != want && !failed) failed = id; }
static void near(u32 id, u32 got, u32 want, u32 by) { if (got - want + by > 2 * by && !failed) failed = id; }
#define CALL(n, a, b, c) ({ register u32 r0 __asm__("r0") = (u32)(a), r1 __asm__("r1") = (u32)(b), r2 __asm__("r2") = (u32)(c); \
    register u32 r3 __asm__("r3"); __asm__ volatile("swi " #n " << 16" : "+r"(r0), "+r"(r1), "+r"(r2), "=r"(r3) :: "memory", "cc"); \
    out1 = r1; out3 = r3; r0; })
static u32 out1, out3;
static void done(void)
{
    IO16(0x208) = 0;
    IO16(0x84) = 0; IO16(0x84) = 0x80; IO16(0x80) = 0xff77; IO16(0x82) = 2; IO16(0x60) = 0; IO16(0x62) = 0xf080;
    IO16(0x64) = 0x8000 + (failed ? 1000 + failed * 8 : 1750);
    for (;;);
}
"""


def program(name, body, tags="length=3\nfade=0", *defines):
    return gsf(name, build(HEAD + SELF.replace("static u32 out1, out3;", "").replace("static void done", "static void done", 1)
                           .replace("#define CALL", "#define out1 (*(volatile u32 *)0x03005f88)\n#define out3 (*(volatile u32 *)0x03005f8c)\n#define CALL", 1)
                           + body, *defines), tags)


def verdict(path):
    f = pitch(play(path)[-RATE // 2:, 0])
    code = 2048 - 131072 / f if f > 60 else -1
    check(abs(code - 1750) < 0.1, "silent" if code < 0 else f"check {(code - 1000) / 8:.1f} failed")


def lz77(data):
    out, i = bytearray(struct.pack("<I", 0x10 | len(data) << 8)), 0
    while i < len(data):
        at, flags = len(out), 0
        out.append(0)
        for bit in range(8):
            if i >= len(data):
                break
            best = max(((next((n for n in range(18) if i + n >= len(data) or data[i + n] != data[i + n - back]), 18), back)
                        for back in range(2, min(i, 300) + 1)), default=(0, 0))
            if best[0] >= 3:
                flags |= 0x80 >> bit
                out += bytes([(best[0] - 3) << 4 | (best[1] - 1) >> 8, (best[1] - 1) & 255])
                i += best[0]
            else:
                out.append(data[i])
                i += 1
        out[at] = flags
    return bytes(out)


def words(name, data):
    data = data.ljust((len(data) + 3) // 4 * 4, b"\0")
    return f"const u32 {name}[] = {{{','.join(map(hex, struct.unpack(f'<{len(data) // 4}I', data)))}}};\n"


def calls():
    text = b"abracadabra, abracadabra! " * 9 + bytes(range(70)) + b"\0" * 40
    run = b"".join(bytes([0x80 | 7, c, 2, c, 1, 2]) for c in range(20))     # 10 times c, then c 1 2
    plain = b"".join(bytes([c] * 10 + [c, 1, 2]) for c in range(20))
    # Four symbols of 8 bits: 0, 10, 110, 111. The tree in the order of the hardware.
    symbols = bytes([65, 66, 67, 68])
    tree = bytes([3, 0x80, 65, 0x80, 66, 0xc0, 67, 68])
    code = {65: "0", 66: "10", 67: "110", 68: "111"}
    message = bytes(symbols[k * k % 7 % 4] for k in range(160))
    bits = "".join(code[c] for c in message)
    bits += "0" * (-len(bits) % 32)
    huff = struct.pack("<I", 0x28 | len(message) << 8) + tree + b"".join(
        struct.pack("<I", int(bits[k:k+32], 2)) for k in range(0, len(bits), 32))
    diff8 = struct.pack("<I", 0x81 | 64 << 8) + bytes([5] + [3] * 63)
    diff16 = struct.pack("<I", 0x82 | 64 << 8) + struct.pack("<32H", 500, *[1000] * 31)
    c = words("text", text) + words("packed", lz77(text)) + words("run", struct.pack("<I", 0x30 | len(plain) << 8) + run)
    c += words("plain", plain) + words("huff", huff) + words("message", message)
    c += words("diff8", diff8) + words("diff16", diff16) + words("wave", struct.pack("<II", 0, 13379 * 1024))
    keys = [(60, 0), (72, 128), (40, 255), (179, 0), (100, 7)]
    c += "const u32 keys[][3] = {" + ",".join(
        f"{{{k},{f},{int(13379 * 1024 / 2 ** ((180 - k - f / 256) / 12))}}}" for k, f in keys) + "};\n"
    c += f"""
static void same(u32 id, volatile u32 *a, const u32 *b, u32 bytes)
{{ for (u32 i = 0; i < bytes / 4; i++) check(id, a[i], b[i]); }}
void start(void)
{{
    failed = 0;
    check(1, CALL(6, -1000, 7, 0), -142); check(2, out1, -6); check(3, out3, 142);
    check(4, CALL(7, 7, 100, 0), 14); check(5, out1, 2);
    check(6, CALL(8, 1000000, 0, 0), 1000); check(7, CALL(8, 0xffffffff, 0, 0), 65535);
    near(8, CALL(9, 0x4000, 0, 0), 0x2000, 2); near(9, CALL(10, -0x1000, 0x1000, 0), 0x6000, 2);
    CALL(11, text, EW, {len(text) // 2}); same(10, EW, text, {len(text) & ~3});
    CALL(11, text, EW + 256, 0x04000000 | {len(text) // 4}); same(11, EW + 256, text, {len(text) & ~3});
    EW[0] = 0x12345678; CALL(11, EW, EW + 1, 0x05000000 | 20); check(12, EW[20], 0x12345678); check(13, EW[21] == 0x12345678, 0);
    CALL(12, text, EW, 61); same(14, EW, text, 256);
    CALL(17, packed, EW + 1024, 0); same(15, EW + 1024, text, {len(text) & ~3});
    CALL(18, packed, 0x06000000, 0); same(16, (u32 *)0x06000000, text, {len(text) & ~3});
    CALL(20, run, EW, 0); same(17, EW, plain, {len(plain) & ~3}); CALL(21, run, EW + 512, 0); same(18, EW + 512, plain, {len(plain) & ~3});
    CALL(19, huff, EW, 0); same(19, EW, message, {len(message)});
    static const u8 source[4] = {{0x1b, 0xff, 0x00, 0x80}};
    static const struct {{ u16 n; u8 in, out; u32 base; }} unpack = {{4, 2, 8, 5}};
    CALL(16, source, EW, &unpack); check(20, EW[0], 0x00060708); check(21, EW[1], 0x08080808); check(22, EW[2], 0); check(23, EW[3], 0x07000000);
    CALL(22, diff8, EW, 0); for (u32 i = 0; i < 64; i++) check(24, ((volatile u8 *)EW)[i], (5 + 3 * i) & 255);
    CALL(24, diff16, EW, 0); for (u32 i = 0; i < 32; i++) check(25, ((volatile u16 *)EW)[i], (500 + 1000 * i) & 0xffff);
    for (u32 i = 0; i < {len(keys)}; i++) near(26 + i, CALL(0x1f, wave, keys[i][0], keys[i][1]), keys[i][2], keys[i][2] >> 11);
    done();
}}
"""
    verdict(program("calls.gsf", c))


def memory():
    verdict(program("memory.gsf", r"""
const u32 rom[4] = {0x44332211, 0x88776655, 0xccbbaa99, 0x00ffeedd};
#define LOAD(op, a) ({ u32 v; __asm__ volatile(op " %0, [%1]" : "=r"(v) : "r"(a)); v; })
void start(void)
{
    failed = 0;
    EW[5] = 0xcafe1234;
    check(1, *(volatile u32 *)0x02040014, 0xcafe1234); check(2, *(volatile u32 *)0x02fc0014, 0xcafe1234);
    *(volatile u32 *)0x03007ff4 = 77; check(3, *(volatile u32 *)0x03fffff4, 77);
    *(volatile u16 *)0x06010002 = 0x55aa; check(4, *(volatile u16 *)0x06018002, 0x55aa);
    u32 a = (u32)rom;
    check(5, *(volatile u32 *)(a + 0x02000000), 0x44332211); check(6, *(volatile u32 *)(a + 0x04000004), 0x88776655);
    check(7, LOAD("ldr", a + 1), 0x11443322); check(8, LOAD("ldr", a + 2), 0x22114433); check(9, LOAD("ldr", a + 3), 0x33221144);
    check(10, LOAD("ldrh", a + 2), 0x4433); check(11, LOAD("ldrsh", a + 10), 0xffffccbb); check(12, LOAD("ldrsb", a + 7), 0xffffff88);
    EW[6] = 0; *(volatile u8 *)(EW + 6) = 1; ((volatile u8 *)EW)[27] = 0x80; check(13, EW[6], 0x80000001);
    u32 b = (u32)(EW + 8), v = 0x01020304;
    __asm__ volatile("str %0, [%1]" :: "r"(v), "r"(b + 2) : "memory"); check(14, EW[8], v);
    __asm__ volatile("swp %0, %1, [%2]" : "=&r"(v) : "r"(9), "r"(b) : "memory"); check(15, v, 0x01020304); check(16, EW[8], 9);
    __asm__ volatile("swpb %0, %1, [%2]" : "=&r"(v) : "r"(7), "r"(b + 1) : "memory"); check(17, v, 0); check(18, EW[8], 0x709);
    // Lists of registers, in all four orders
    __asm__ volatile("mov r0, #1\n mov r1, #2\n mov r2, #3\n mov r3, %0\n stmia r3!, {r0-r2}\n stmib r3!, {r0-r2}\n str r3, [%0, #40]" :: "r"(EW + 32) : "r0", "r1", "r2", "r3", "memory");
    check(19, EW[42], (u32)(EW + 38)); check(20, EW[34], 3); check(21, EW[36], 1); check(22, EW[38], 3);
    __asm__ volatile("mov r0, #4\n mov r1, #5\n mov r3, %0\n stmda r3!, {r0, r1}\n stmdb r3!, {r0, r1}\n str r3, [%0, #4]" :: "r"(EW + 60) : "r0", "r1", "r3", "memory");
    check(23, EW[61], (u32)(EW + 56)); check(24, EW[60], 5); check(25, EW[59], 4); check(26, EW[57], 5); check(27, EW[56], 4);
    // Nothing there
    *(volatile u32 *)0x01000000 = 5; check(28, *(volatile u32 *)0x01000000, 0);
    *(volatile u32 *)0x08000010 = 5; check(29, EW[5], 0xcafe1234);
    check(30, *(volatile u16 *)0x04000130, 0x3ff);
    done();
}
"""))


CLOCKS = """
FAST void interrupt(void)
{
    u32 f = IO16(0x200) & IO16(0x202);
    IO16(0x202) = f;
    *(volatile u16 *)0x03007ff8 |= f;
    for (u32 i = 0; i < 16; i++) if (f >> i & 1) EW[0x100 + i]++;
}
static u32 clock(void)
{
    u32 a, b, c;
    do { a = IO16(0x10c); b = IO16(0x108); c = IO16(0x10c); } while (a != c);
    return a << 16 | b;
}
void start(void)
{
    failed = 0;
    for (u32 i = 0; i < 16; i++) EW[0x100 + i] = 0;
    *(void **)0x03007ffc = interrupt;
    // Timers 2 and 3 together count cycles.
    IO16(0x108) = 0; IO16(0x10c) = 0; IO16(0x10e) = 0x84; IO16(0x10a) = 0x80;
    IO16(4) = 8; IO16(0x200) = 1; IO16(0x208) = 1;
    CALL(5, 0, 0, 0);
    u32 t = clock();
    for (u32 i = 0; i < 10; i++) CALL(5, 0, 0, 0);
    near(1, clock() - t, 280896 * 10, 60);
    near(2, IO16(6), 160, 0);
    check(3, EW[0x100], 11);
    // A timer with its interrupt: 1000 cycles, for five frames
    IO16(0x100) = 65536 - 1000; IO16(0x200) = 1 | 8; IO16(0x102) = 0xc0;
    t = EW[0x103];
    for (u32 i = 0; i < 5; i++) CALL(5, 0, 0, 0);
    near(4, EW[0x103] - t, 280896 * 5 / 1000, 2);
    IO16(0x102) = 0;
    // Prescaler and cascade: 256 cycles times 100
    IO16(0x100) = 65536 - 100; IO16(0x104) = 0; IO16(0x106) = 0x84; IO16(0x102) = 0x82;
    t = clock();
    while (IO16(0x104) < 20);
    near(5, clock() - t, 256 * 100 * 20, 300);
    IO16(0x102) = 0; IO16(0x106) = 0;
    // A value stays when the timer stops, and reloads when it starts
    IO16(0x100) = 500; IO16(0x102) = 0x83; for (u32 i = 0; i < 1000; i++) IO16(0x54); IO16(0x102) = 0;
    u32 v = IO16(0x100); check(6, v > 500 && v < 600, 1); check(7, IO16(0x100), v);
    IO16(0x102) = 0x83; check(8, IO16(0x100), 500); IO16(0x102) = 0;
    // Lines
    IO16(4) = 8 | 16 | 32 | 100 << 8; IO16(0x200) = 1 | 2 | 4;
    CALL(5, 0, 0, 0);
    EW[0x101] = EW[0x102] = 0;
    CALL(4, 1, 4, 0); check(9, IO16(6), 100);
    CALL(5, 0, 0, 0); check(10, EW[0x102], 1); near(11, EW[0x101], 228, 1);
    IO16(4) = 8; IO16(0x200) = 1;
    // Halt goes on without the master switch
    IO16(0x208) = 0; IO16(0x202) = 0xffff; v = EW[0x100]; CALL(2, 0, 0, 0);
    check(12, EW[0x100], v); check(13, IO16(0x202) & 1, 1); IO16(0x208) = 1; IO16(0x54); IO16(0x54); check(14, EW[0x100], v + 1);
    // Waiting for a flag that is already there
    t = clock(); CALL(5, 0, 0, 0); CALL(4, 0, 1, 0); near(15, clock() - t, 280896, 280896);
    // Memory transfers
    for (u32 i = 0; i < 64; i++) EW[i] = i * 0x01010101 + 3, EW[i + 64] = 0;
    IO32(0xd4) = (u32)EW; IO32(0xd8) = (u32)(EW + 64); IO32(0xdc) = 0x84000040;
    for (u32 i = 0; i < 64; i++) check(16, EW[i + 64], EW[i]);
    check(17, IO16(0xde) & 0x8000, 0);
    IO32(0xd4) = (u32)EW; IO32(0xd8) = (u32)(EW + 64) + 126; IO32(0xdc) = 0x80200040;
    for (u32 i = 0; i < 64; i++) check(18, ((volatile u16 *)(EW + 64))[63 - i], ((volatile u16 *)EW)[i]);
    IO32(0xd4) = (u32)EW + 4; IO32(0xd8) = (u32)(EW + 64); IO32(0xdc) = 0x85000010;
    for (u32 i = 0; i < 16; i++) check(19, EW[i + 64], EW[1]);
    // Once per frame, with an interrupt
    IO16(0x200) = 1 | 0x800; v = EW[0x10b];
    IO32(0xd4) = (u32)EW; IO32(0xd8) = (u32)(EW + 64); IO32(0xdc) = 0xd6400001;
    for (u32 i = 0; i < 4; i++) CALL(5, 0, 0, 0);
    IO16(0xde) = 0;
    check(20, EW[0x10b] - v, 4); check(21, EW[64], EW[3]);
    done();
}
"""


def clocks():
    verdict(program("clocks.gsf", CLOCKS))
    # The same with slow accesses to the cartridge
    verdict(program("clocks2.gsf", CLOCKS.replace("failed = 0;", "failed = 0; IO16(0x204) = 0x4317;", 1)))


def ror(v, n):
    n &= 31
    return (v >> n | v << (32 - n)) & 0xffffffff


def shift(v, kind, n, c, immediate):
    """Barrel shifter: value and carry."""
    if immediate and not n:
        if kind == 0:
            return v, c
        if kind == 3:
            return v >> 1 | c << 31, v & 1
        n = 32
    if not n:
        return v, c
    if kind == 0:
        return (v << n & 0xffffffff if n < 32 else 0), (v >> (32 - n) & 1 if n <= 32 else 0)
    if kind == 1:
        return (v >> n if n < 32 else 0), (v >> (n - 1) & 1 if n <= 32 else 0)
    if kind == 2:
        s = v - (v >> 31 << 32)
        return (s >> min(n, 31)) & 0xffffffff, s >> min(n - 1, 31) & 1
    return ror(v, n), ror(v, n) >> 31


def alu(code, a, b, flags, c):
    """Result and flags (NZCV) of a data instruction. c: carry of the shifter."""
    old = flags >> 1 & 1
    def add(x, y, carry):
        t = x + y + carry
        v = t & 0xffffffff
        return v, (v >> 31) << 3 | (not v) << 2 | (t >> 32) << 1 | ((~(x ^ y) & (x ^ v)) >> 31 & 1)
    n = lambda x: x ^ 0xffffffff
    if code in (2, 10):
        return add(a, n(b), 1)
    if code == 3:
        return add(b, n(a), 1)
    if code in (4, 11):
        return add(a, b, 0)
    if code == 5:
        return add(a, b, old)
    if code == 6:
        return add(a, n(b), old)
    if code == 7:
        return add(b, n(a), old)
    v = {0: a & b, 8: a & b, 1: a ^ b, 9: a ^ b, 12: a | b, 13: b, 14: a & n(b), 15: n(b)}[code]
    return v, (v >> 31) << 3 | (not v) << 2 | c << 1 | flags & 1


def processor():
    """Random data instructions in both instruction sets, against a model of the manual."""
    rnd = np.random.RandomState(4)
    pick = lambda *v: int(v[rnd.randint(len(v))])
    value = lambda: pick(0, 1, 0x7fffffff, 0x80000000, 0xffffffff, *(int(x) for x in rnd.randint(0, 1 << 32, 4, "u8")))
    text, digest = [START, "    mov r7, #0\n"], 0
    groups = []
    for k in range(1200):
        a, b, s, flags = value(), value(), pick(0, 1, 2, 31, 32, 33, 64, 255, 256, 0x1ff), int(rnd.randint(16))
        thumb, carry = k % 2, flags >> 1 & 1
        lines = [f"    ldr r1, ={a}", f"    ldr r2, ={b}", f"    ldr r3, ={s}", "    mov r0, #0", "    mov r4, #0"]
        high = 0
        if not thumb and k % 10 == 0:       # Multiply
            kind = pick(0, 1, 4, 5, 6, 7)
            word = 0xe0100091 | kind << 21 | 2 << 8 | (0 << 16 | 3 << 12 if kind < 2 else 4 << 16)
            if kind < 2:
                v = (a * b + (s if kind else 0)) & 0xffffffff
                f = (v >> 31) << 3 | (not v) << 2 | flags & 3
            else:
                x, y = (a, b) if kind < 6 else (a - (a >> 31 << 32), b - (b >> 31 << 32))
                t = x * y & (1 << 64) - 1       # The sum starts at zero
                v, high = t & 0xffffffff, t >> 32
                f = (t >> 63) << 3 | (not t) << 2 | flags & 3
            code = 0
        elif not thumb:
            code = int(rnd.randint(16))
            mode = pick(0, 1, 2)
            word = 0xe0100000 | code << 21 | (0 if code in (13, 15) else 1 << 16)
            if mode == 0:
                imm = int(rnd.randint(4096))
                turn = imm >> 7 & 30
                b, c = ror(imm & 255, turn), ror(imm & 255, turn) >> 31 if turn else carry
                word |= 1 << 25 | imm
            elif mode == 1:
                kind, n = pick(0, 1, 2, 3), pick(0, 1, 31, int(rnd.randint(32)))
                b, c = shift(b, kind, n, carry, True)
                word |= n << 7 | kind << 5 | 2
            else:
                kind = pick(0, 1, 2, 3)
                b, c = shift(b, kind, s & 255, carry, False)
                word |= 3 << 8 | kind << 5 | 16 | 2
            v, f = alu(code, a, b, flags, c)
            if 8 <= code < 12:
                v = 0
        else:
            # d = r1, s = r2 or r3; the result moves to r0 afterwards
            form = pick(0, 1, 2, 3)
            if form == 0:
                kind, n = pick(0, 1, 2), int(rnd.randint(32))
                word = kind << 11 | n << 6 | 2 << 3 | 1
                v, c = shift(b, kind, n, carry, True)
                v, f = alu(13, 0, v, flags, c)
            elif form == 1:
                sub, n = pick(0, 1), int(rnd.randint(8))
                word = 0x1c00 | sub << 9 | n << 6 | 2 << 3 | 1
                v, f = alu(2 if sub else 4, b, n, flags, carry)
            elif form == 2:
                op, n = pick(0, 1, 2, 3), int(rnd.randint(256))
                word = 0x2000 | op << 11 | 1 << 8 | n
                v, f = alu((13, 10, 4, 2)[op], a, n, flags, carry)
                v = a if op == 1 else v
            else:
                op = int(rnd.randint(16))
                word = 0x4000 | op << 6 | (3 if op in (2, 3, 4, 7) else 2) << 3 | 1
                if op in (2, 3, 4, 7):
                    v, c = shift(a, {2: 0, 3: 1, 4: 2, 7: 3}[op], s & 255, carry, False)
                    v, f = alu(13, 0, v, flags, c)
                elif op == 9:
                    v, f = alu(3, b, 0, flags, carry)
                elif op == 13:
                    v = a * b & 0xffffffff
                    f = (v >> 31) << 3 | (not v) << 2 | flags & 3
                else:
                    v, f = alu({0: 0, 1: 1, 5: 5, 6: 6, 8: 8, 10: 10, 11: 11, 12: 12, 14: 14, 15: 15}[op], a, b, flags, carry)
                    v = a if op in (8, 10, 11) else v
        lines += [f"    msr cpsr_f, #0x{flags}0000000" if flags < 10 else f"    msr cpsr_f, #0x{flags:x}0000000"]
        if thumb:
            lines += ["    add r6, pc, #1", "    bx r6", "    .thumb", f"    .hword {word}", "    bx pc", "    nop", "    .arm", "    mov r0, r1"]
        else:
            lines += [f"    .word {word}"]
        lines += ["    mrs r5, cpsr", "    add r7, r0, r7, ror #27", "    eor r7, r7, r5, lsr #28", "    add r7, r4, r7, ror #3"]
        digest = (v + ror(digest, 27)) & 0xffffffff
        digest ^= f
        digest = (high + ror(digest, 3)) & 0xffffffff
        text += lines
        if k % 40 == 39:
            groups.append(digest)
            text += [f"    ldr r0, ={digest}", "    cmp r0, r7", f"    movne r0, #{len(groups)}", "    bne report"]
        if k % 20 == 19:
            text += ["    b 1f", "    .ltorg", "1:"]
    text += ["    mov r0, #0", "report:", PSG_ON.replace("r0", "r1"), "    mov r1, #0", "    strh r1, [r12, #0x60]",
             "    ldr r1, =0xf080", "    strh r1, [r12, #0x62]", "    ldr r1, =0x8000 + 1000", "    add r1, r1, r0, lsl #3",
             "    cmp r0, #0", "    ldreq r1, =0x8000 + 1750", "    strh r1, [r12, #0x64]", "1:  b 1b", ""]
    verdict(gsf("processor.gsf", assemble("\n".join(text)), "length=2\nfade=0"))
    return "1200 instructions"


def fifo():
    """Two sines through the sample channels: rate, sides, volumes and purity."""
    t = np.arange(32768 * 4) / 32768
    a, b = (np.round(100 * np.sin(2 * np.pi * f * t) + np.random.RandomState(1).uniform(-.5, .5, len(t))).astype("i1") for f in (441, 1003))
    rom = assemble(START + """
    mov r0, #0x80
    strh r0, [r12, #0x84]
    ldr r0, =0xa906         @ A right at 100%, B left at 50%
    strh r0, [r12, #0x82]
    ldr r1, =0x040000bc
    ldr r2, =0x08001000
    ldr r3, =0x040000a0
    ldr r4, =0xb6000000
    stmia r1!, {r2-r4}
    add r2, r2, #0x20000
    add r3, r3, #4
    stmia r1!, {r2-r4}
    ldr r0, =0x80fe00       @ 512 cycles
    str r0, [r12, #0x100]
1:  b 1b
    """)
    x = play(gsf("fifo.gsf", rom.ljust(0x1000, b"\0") + a.tobytes() + b.tobytes(), "length=3\nfade=0"))[RATE // 2:]
    n = np.arange(len(x)) / RATE
    out = []
    for side, f, level in ((1, 441, 100 / 128), (0, 1003, 50 / 128)):
        base = np.stack([np.sin(2 * np.pi * f * n), np.cos(2 * np.pi * f * n), np.ones(len(n))]).T
        fit = np.linalg.lstsq(base, x[:, side], rcond=None)[0]
        got, rest = np.hypot(*fit[:2]), x[:, side] - base @ fit
        dirt = 10 * np.log10((rest ** 2).mean() / (got ** 2 / 2))
        check(abs(got / level - 1) < 0.01, f"level {got} not {level}")
        check(dirt < -44, f"noise {dirt:.1f} dB")
        out.append(f"{dirt:.0f}")
    return f"noise {', '.join(out)} dB"


def tones():
    """The generators over time: envelope, sweep, length, wave memory, noise."""
    def tone(name, *writes, seconds=2):
        body = "".join(f"    ldr r0, ={v}\n    ldr r1, ={r}\n    strh r0, [r12, r1]\n" for r, v in writes)
        return play(gsf(name, assemble(START + PSG_ON + body + "1:  b 1b\n"), f"length={seconds}\nfade=0"))[:, 0]
    level = lambda x, t: np.abs(x[int((t - .02) * RATE):int((t + .02) * RATE)]).mean()
    # Down from 15 every 4/64 s
    x = tone("envelope.gsf", (0x68, 0xf480), (0x6c, 0x8000 + 1750))
    full = 15 * 64 * 8 / 32768
    for k in (2, 7, 12):
        got = level(x, (k * 4 + 2) / 64)
        check(abs(got / full * 15 - (15 - k)) < 0.35, f"envelope step {k}: {got / full * 15:.2f}")
    check(level(x, 1.5) < 1e-3, "envelope does not end")
    # Upwards by 1/64 of itself every 2/128 s
    x = tone("sweep.gsf", (0x60, 0x26), (0x62, 0xf080), (0x64, 0x8000 + 1000))
    f, at = 1000, 0
    while f + (f >> 6) < 2048 and at < 0.5:
        f, at = f + (f >> 6), at + 2 / 128
    got = pitch(np.tile(x[int((at - .006) * RATE):int((at + .006) * RATE)], 1))
    check(abs(got / (131072 / (2048 - f)) - 1) < 0.04, f"sweep reached {got:.0f} Hz, not {131072 / (2048 - f):.0f}")
    check(level(x, 1.8) < 1e-3, "sweep does not end")
    # 44 steps of 1/256 s
    x = tone("length.gsf", (0x62, 0xf080 | 20), (0x64, 0xc000 + 1750))
    end = np.flatnonzero(np.abs(np.diff(x)) > 0.02)[-1] / RATE     # The last edge
    check(abs(end - 44 / 256) < 0.005, f"length {end}")
    # A sawtooth in wave memory, written to the bank that does not play
    table = [(0x90 + 2 * k, (4*k) << 4 | (4*k+1) | ((4*k+2) << 4 | (4*k+3)) << 8) for k in range(4)]
    table += [(0x98 + 2 * k, (4*k) << 4 | (4*k+1) | ((4*k+2) << 4 | (4*k+3)) << 8) for k in range(4)]
    x = tone("wave.gsf", (0x70, 0x40), *table, (0x70, 0x80), (0x72, 0x2000), (0x74, 0x8000 + 1750))
    want = 2097152 / 16 / (2048 - 1750)     # Two periods of 16 steps
    got = pitch(x[RATE // 2:])
    check(abs(got - want) < 0.05, f"wave {got} not {want}")
    n = np.arange(RATE) / RATE
    # The 16 levels of a generator span a quarter of the range of a sample channel, -1 to 1
    first = 2 * abs((x[RATE // 2:RATE // 2 + RATE] * np.exp(-2j * np.pi * want * n)).mean())
    ideal = 2 * abs((np.arange(16) * np.exp(-2j * np.pi * np.arange(16) / 16)).mean()) / 32 * np.sinc(1 / 16)
    check(abs(first / ideal - 1) < 0.02, f"wave level {first:.4f} not {ideal:.4f}")
    # Short noise repeats after 127 steps of 1/32768 s
    x = tone("noise.gsf", (0x78, 0xf000), (0x7c, 0x8000 | 3 << 4 | 8 | 1))[RATE // 2:]
    spec = np.abs(np.fft.rfft(x[:RATE] * np.hanning(RATE)))
    base = 32768 / 127
    peaks = np.zeros(len(spec), bool)
    for k in range(1, 80):
        peaks[int(k * base) - 3:int(k * base) + 5] = True
    check((spec[~peaks][100:20000] ** 2).sum() < 0.01 * (spec[peaks] ** 2).sum(), "noise is not periodic")
    # Long noise is flat below its clock
    x = tone("noise15.gsf", (0x78, 0xf000), (0x7c, 0x8000 | 2 << 4 | 1))[RATE // 2:]
    spec = np.abs(np.fft.rfft(x[:RATE])) ** 2
    bands = [10 * np.log10(spec[a:a + 2000].mean()) for a in range(500, 14000, 2000)]
    check(max(bands) - min(bands) < 2.5, f"noise bands {np.round(bands, 1)}")


def scale():
    """A short piece for the driver."""
    sine = 100 * np.sin(2 * np.pi * np.arange(256) / 32)
    saw = np.concatenate([np.linspace(-90, 90, 40)] * 12)
    decay = 110 * np.sin(2 * np.pi * np.arange(3000) / 25) * np.exp(-np.arange(3000) / 700)
    notes = [(f, f // 12 % 8, f // 12 % 3, int(8000 * 2 ** ((f // 12 * 5 % 17) / 12)), 34, 24, 255, 250, 180, 200, 0, 0)
             for f in range(0, 230, 12)]
    notes += [(f + 9, f // 12 % 8) for f in range(0, 230, 24)]
    return [(sine, 0), (saw, 120), (decay,)], sorted(notes)


def low(x, cut=2500):
    k = np.sinc(np.arange(-200, 201) * 2 * cut / RATE) * np.hanning(401)
    return np.stack([np.convolve(c, k / k.sum(), "same") for c in x.T]).T


def mixer(name, waves, notes, limit, **more):
    """Our mixer in place of the driver's against plain emulation, below 2.5 kHz."""
    ours, plain = song(name, waves, notes, trial=(1,), **more)
    a, b = low(play(ours)), low(play(plain))
    best = max((snr(a[1000:-1000], b[1000 + d:len(b) - 1000 + d]), d) for d in range(-12, 13))
    check(best[0] > limit, f"differs, {best[0]:.1f} dB at {best[1]}")
    check(info(ours)["frames"] == info(plain)["frames"], "length")
    return f"{best[0]:.0f} dB"


def driver():
    waves, notes = scale()
    out = [mixer("mix.gsf", waves, notes, 18), mixer("reverb.gsf", waves, notes, 14, reverb=60),
           mixer("mix18.gsf", waves, notes, 18, rate=304, volume=12)]
    # Echo, the fixed rate, and a very high note
    odd = [(0, 0, 0, 9000, 90, 40, 60, 0, 255, 180, 0, 30), (40, 0), (60, 1, 1, 1, 50, 90, 255, 240, 100, 200, 8, 0),
           (120, 2, 0, 90000, 60, 60, 20, 250, 0, 100, 0, 0), (170, 1)]
    out.append(mixer("odd.gsf", waves, odd, 14))
    return ", ".join(out)


def strangers():
    """Drivers that only look like the known one must be emulated as they are."""
    waves, notes = scale()
    global DRIVER
    keep = DRIVER
    try:
        for i, (old, new) in enumerate((("e = e * c->decay >> 8;", "e = e * c->decay >> 7; if (e > 255) e = 250;"),
                                        ("f += step;", "f += step * 2;"))):
            check(keep.count(old) == 1, old)
            DRIVER = keep.replace(old, new)
            ours, plain = song(f"stranger{i}.gsf", waves, notes, "length=3\nfade=0", trial=(1,))
            check(np.array_equal(play(ours), play(plain)), f"driver {i} was replaced")
    finally:
        DRIVER = keep


def libraries():
    code = START + PSG_ON + """
    mov r0, #0
    strh r0, [r12, #0x60]
    ldr r0, =0xf080
    strh r0, [r12, #0x62]
    ldr r1, =0x08070000
    ldrh r0, [r1]
    ldrh r2, [r1, #2]
    add r0, r0, r2
    strh r0, [r12, #0x64]
1:  b 1b
    """
    rom = assemble(code)
    folder = WORK / "set"
    folder.mkdir(exist_ok=True)
    def put(name, image, at, tags, entry=0x08000000):
        body = struct.pack("<III", entry, at, len(image)) + image if image is not None else None
        (folder / name).write_bytes(psf(0x22, body, tags))
        return folder / name
    tone = lambda path: 2048 - 131072 / pitch(play(path)[-RATE // 2:, 0])
    put("deep.gsflib", rom, 0x08000000, "")
    # Loads the deepest one first, then itself. A wrong entry point must not count.
    put("Game.gsflib", struct.pack("<HH", 0x8000, 0) + bytes(60), 0x08070000, "_lib=deep.gsflib", 0x08001234)
    put("more.gsflib", struct.pack("<H", 100), 0x08070002, "")
    for i, code in enumerate((1000, 1500)):
        path = put(f"song{i}.minigsf", struct.pack("<H", 0x8000 + code), 0x08070000, "_lib=Game.gsflib\nlength=2\nfade=0")
        check(abs(tone(path) - code) < 0.1, f"song {i}: {tone(path)}")
    path = put("two.minigsf", struct.pack("<H", 0x8000 + 1200), 0x08070000, "_lib=Game.gsflib\n_lib2=more.gsflib\n_lib4=none\nlength=2\nfade=0")
    check(abs(tone(path) - 1300) < 0.1, f"second library: {tone(path)}")
    path = put("only.minigsf", None, 0, "_lib=song1.minigsf\nlength=2\nfade=0")
    check(abs(tone(path) - 1500) < 0.1, "no program of its own")
    path = put("missing.minigsf", rom, 0x08000000, "_lib=nowhere.gsflib")
    run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True)
    check(run.returncode == 2 and "nowhere.gsflib" in run.stderr, run.stderr)
    put("a.gsflib", None, 0, "_lib=b.gsflib")
    put("b.gsflib", None, 0, "_lib=a.gsflib")
    run = subprocess.run([SAN, "info", str(put("ring.minigsf", rom, 0x08000000, "_lib=a.gsflib"))], capture_output=True, text=True)
    check(run.returncode == 2 and "Too many" in run.stderr, run.stderr)
    fuzz(folder / "song0.minigsf", 24)
    # Memory: 16 MiB with little in it is fine, 16 MiB of data is not.
    sparse = bytearray(1 << 24)
    sparse[:len(rom)] = rom
    sparse[0x70000:0x70002] = struct.pack("<H", 0x8000 + 1750)
    sparse[-4:] = b"last"
    verdict(put("sparse.gsf", bytes(sparse), 0x08000000, "length=2\nfade=0"))
    full = np.random.RandomState(1).randint(0, 256, 9 << 20, "u1").tobytes()
    run = subprocess.run([SAN, "info", str(put("full.gsf", full, 0x08000000, ""))], capture_output=True, text=True)
    check(run.returncode == 2 and "too large" in run.stderr, run.stderr)


def labels():
    rom = assemble(START + "1:  b 1b\n")
    def fields(tags, **more):
        path = WORK / "labels.gsf"
        path.write_bytes(psf(0x22, struct.pack("<III", 0x08000000, 0x08000000, len(rom)) + rom, tags))
        f = info(path)
        check(f == {k: v for k, v in info(path, "probe").items() if k != "songs"}, "probe differs")
        for k, v in more.items():
            check(f[k] == str(v), f"{k}: {f[k]} not {v}")
    fields("utf8=1\ntitle=노래 하나\nartist = Ann\ngame=Spiel\ngenre=Pop\nyear=2003\nlength=1:02.5\nfade=3",
           title="노래 하나", artist="Ann", album="Spiel", genre="Pop", frames=int(62.5 * RATE) + 3 * RATE, codec="GSF")
    fields("title=ゲーム音楽\ngame=漢字".encode("shift_jis"), title="ゲーム音楽", album="漢字", frames=(150 + 8) * RATE)
    fields("title=게임 음악".encode("cp949"), title="게임 음악")
    fields("TITLE=a\nlength=2,25\r\nfade=0", title="a", frames=int(2.25 * RATE))
    fields("length=1:00:01", frames=3601 * RATE)
    fields("length=3 min.\nfade=0", frames=3 * RATE)
    fields("length=2.\nfade=.5", frames=2 * RATE + RATE // 2)
    fields("length=rubbish\n=\n==\ntitle", frames=(150 + 8) * RATE)


def loudness():
    waves, notes = scale()
    x = play(song("volume1.gsf", waves, notes, "length=2\nfade=1")[0])
    y = play(song("volume2.gsf", waves, notes, "length=2\nfade=1\nvolume=0.5")[0])
    check(len(x) == 3 * RATE and np.abs(x * .5 - y).max() < 1e-4, "volume")
    check(np.abs(x[-RATE // 50:]).max() < 2e-3 and np.abs(x[2 * RATE:2 * RATE + 4000]).max() > 0.02, "fade")


def seeking():
    waves, notes = scale()
    out = []
    for name, more, limit in (("seek.gsf", {}, 2e-3), ("seek_reverb.gsf", {"reverb": 50}, 0.02)):
        for path in song(name, waves, notes, "length=6\nfade=1", trial=(1,), **more):
            s = stress(path, 7)
            check(s["moved"] == 0 and s["frames"] == 7 * RATE, str(s))
            check(s["worst"] <= limit, f"{path.name} {s}")
            out.append(f"{s['worst']:.0e}")
    s = stress(gsf("seek_tone.gsf", assemble(START + PSG_ON + """
    mov r0, #8
    strh r0, [r12, #4]
    mov r0, #1
    ldr r1, =0x200
    strh r0, [r12, r1]
    ldr r0, =0xf480
    strh r0, [r12, #0x68]
    mov r4, #0
1:  add r4, r4, #37
    bic r4, r4, #0xc00
    ldr r0, =0x8400
    add r0, r0, r4
    strh r0, [r12, #0x6c]
    ldr r1, =0x202          @ Wait for the vertical blank
    swi 0x20000
    mov r0, #1
    strh r0, [r12, r1]
    b 1b
    """), "length=6\nfade=0"), 6)
    check(s["moved"] == 0 and s["worst"] < 2e-3, str(s))
    # The pitch hangs on all of the past. More memory in use leaves room for fewer checkpoints, then for one
    for size in (60, 250):
        s = stress(gsf(f"seek_long{size}.gsf", assemble(START + PSG_ON + f"""
    mov r0, #8
    strh r0, [r12, #4]
    mov r0, #1
    ldr r1, =0x200
    strh r0, [r12, r1]
    ldr r0, =0xf080
    strh r0, [r12, #0x68]
    mov r4, #0x02000000
    mov r5, #{size * 1024}
    mov r1, #0x55
    mov r0, r5
1:  subs r0, r0, #4
    str r1, [r4, r0]
    bne 1b
    mov r6, #0
2:  ldr r0, [r4, r6, lsl #2]
    add r7, r7, r0
    add r7, r7, r7, lsl #3
    add r7, r7, #1
    str r7, [r4, r6, lsl #2]
    add r6, r6, #1
    and r6, r6, #63
    ldr r0, =0x8400
    add r0, r0, r7, lsr #23
    strh r0, [r12, #0x6c]
    ldr r1, =0x202          @ Wait for the vertical blank
    swi 0x20000
    mov r0, #1
    strh r0, [r12, r1]
    b 2b
    """), "length=400\nfade=0"), 400)
        check(s["moved"] == 0 and s["frames"] == 400 * RATE and s["worst"] < 2e-3, f"{size} KiB: {s}")
    # Nothing is written for longer than 2^31 cycles
    tone = "    ldr r0, =0xf080\n    strh r0, [r12, #0x62]\n    ldr r0, =0x8400\n    strh r0, [r12, #0x64]\n"
    s = stress(gsf("seek_still.gsf", assemble(START + PSG_ON + tone + """
    mov r4, #0x02000000
    mov r5, #0x3e800        @ All of this goes into a checkpoint, so there are two
1:  subs r5, r5, #4
    str r12, [r4, r5]
    bne 1b
2:  b 2b
"""), "length=400\nfade=0"), 400)
    check(s["moved"] == 0 and s["worst"] < 2e-3, f"still: {s}")
    # All of them do play something, and the changing ones change
    for name, some in (("seek_tone", 6), ("seek_long60", 6), ("seek_long250", 6), ("seek_still", 1)):
        x = play(WORK / f"{name}.gsf", 4)[RATE:, 0]
        check(np.abs(x).mean() > 0.05, f"{name} is silent")
        cross = [int((np.diff(np.sign(x[a:a + 4000])) != 0).sum()) for a in range(0, 2 * RATE, 4000)]
        check(len(set(cross)) >= some, f"{name} does not change: {cross}")
    return "worst " + ", ".join(out)


HOSTILE = {
    "busy": "ldr r1, =0x02000000\n1: add r0, r0, #1\n str r0, [r1, r0, lsl #2]\n b 1b",
    "rewrite": "ldr r1, =0x02000000\n ldr r2, =0xe2800001\n ldr r4, =0xe12fff1e\n1: add r2, r2, #1\n bic r2, r2, #0x80\n str r2, [r1]\n str r4, [r1, #4]\n mov lr, pc\n bx r1\n b 1b",
    "storm": "ldr r0, =0x02000000\n ldr r1, =0xe12fff1e\n str r1, [r0]\n ldr r1, =0x03007ffc\n str r0, [r1]\n mov r0, #0x78\n str r0, [r12, #0x200]\n mov r0, #1\n"
             " str r0, [r12, #0x208]\n ldr r0, =0xc0ffff\n str r0, [r12, #0x100]\n str r0, [r12, #0x104]\n str r0, [r12, #0x108]\n1: b 1b",
    "transfer": "ldr r1, =0x040000b0\n1: ldr r2, =0x04000000\n ldr r3, =0x040000a0\n ldr r4, =0xa6000000\n mov r5, r2\n mov r6, #0x02000000\n ldr r7, =0xa6000000\n stmia r1, {r2-r7}\n"
                " ldr r2, =0x04000060\n mov r3, r2\n ldr r4, =0x84000000\n ldr r0, =0x040000d4\n stmia r0, {r2-r4}\n b 1b",
    "nowhere": "ldr r0, =0x0bfffff0\n bx r0",
    "deep": "mov r0, #0xf0000000\n mov sp, r0\n1: stmdb sp!, {r0-r12, lr}\n swi 0x10000\n swi 0x110000\n swi 0x130000\n swi 0xb0000\n swi 0x40000\n mov r2, sp\n b 1b",
    "sound": "ldr r1, =0x04000060\n mov r2, #0x80\n strh r2, [r12, #0x84]\n1: add r0, r0, r0, lsl #3\n add r0, r0, #0x5b\n and r3, r0, #0x3e\n strh r0, [r1, r3]\n mov r2, #0x80\n strh r2, [r12, #0x84]\n b 1b",
    "halt": "mov r0, #0\n str r0, [r12, #0x208]\n strb r0, [r12, #0x301]\n1: b 1b",
}


def hostile(name):
    """Programs that try to hang or to leave their memory. Any sound is fine."""
    path = gsf(f"hostile_{name}.gsf", assemble(START + HOSTILE[name] + "\n    .ltorg\n"), "length=2\nfade=0")
    fuzz(path, 1)
    run = subprocess.run([SAN, "stress", str(path), "2"], capture_output=True, text=True, timeout=50)
    check(run.returncode == 0, run.stderr[-1500:])


def damaged(part):
    """Damaged programs in a sound container."""
    waves, notes = scale()
    if part < 2:
        path = song(f"damaged{part}.gsf", waves, notes, "length=1\nfade=0" + ("\n_trial=1" if part else ""))[0]
        rom = bytearray(zlib.decompress(path.read_bytes()[16:].split(b"[TAG]")[0]))[12:]
        used = [*range(0x1000), *range(0x10000, len(rom))]
    else:
        rom, used = bytearray(assemble(START)), []
    rnd = np.random.RandomState(part)
    for k in range(8):
        bad = bytearray(rom)
        if part == 2:
            bad += rnd.randint(0, 256, 30000, "u1").tobytes()
        for _ in range(int(rnd.choice((1, 4, 30)))):
            if used:
                bad[used[rnd.randint(len(used))]] = rnd.randint(256)
        path = gsf(f"damaged{part}_{k}.gsf", bytes(bad), "length=1\nfade=0" + ("\n_trial=1" if part == 1 else ""))
        run = subprocess.run([SAN, "stress", str(path), "1"], capture_output=True, text=True, timeout=50)
        check(run.returncode == 0, f"{path.name}: {run.stderr[-1500:]}")


def container():
    fuzz(WORK / gsf("fuzz.gsf", assemble(START + PSG_ON + "1:  b 1b\n"), "title=a\nlength=1\nfade=0").name, 60, 400)


def cases():
    return [("square", square), ("system calls", calls), ("memory", memory), ("clocks", clocks), ("processor", processor),
            ("sample channels", fifo), ("generators", tones), ("driver", driver), ("unknown drivers", strangers),
            ("libraries", libraries), ("tags", labels), ("volume and fade", loudness), ("seeking", seeking), ("fuzz", container),
            *[(f"hostile {n}", partial(hostile, n)) for n in HOSTILE],
            *[(f"damaged {k}", partial(damaged, k)) for k in range(3)]]
