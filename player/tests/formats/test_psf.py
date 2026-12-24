"""PlayStation songs: small programs written here, against models of the hardware."""
import re
import struct
import subprocess
import zlib
from functools import partial

import numpy as np

from common import HERE, SAN, WORK, check, decode, fuzz, info, noise, stress

RATE = 44100
CLOCK = 33868800
BASE = 0x80010000


# --- An assembler ------------------------------------------------------------

NAMES = "zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra".split()
REGS = {f"${n}": i for i, n in enumerate(NAMES)} | {f"${i}": i for i in range(32)}
THREE = dict(add=32, addu=33, sub=34, subu=35, xor=38, nor=39, slt=42, sltu=43) | {"and": 36, "or": 37}
SHIFT = dict(sll=0, srl=2, sra=3)
SHIFTV = dict(sllv=4, srlv=6, srav=7)
IMM = dict(addi=8, addiu=9, slti=10, sltiu=11, andi=12, ori=13, xori=14)
MEM = dict(lb=32, lh=33, lwl=34, lw=35, lbu=36, lhu=37, lwr=38, sb=40, sh=41, swl=42, sw=43, swr=46)
TWO = dict(mult=24, multu=25, div=26, divu=27)
ONE = dict(mfhi=(16, 11), mthi=(17, 21), mflo=(18, 11), mtlo=(19, 21), jr=(8, 21))
BRANCH = dict(blez=(6, 0), bgtz=(7, 0), bltz=(1, 0), bgez=(1, 1), bltzal=(1, 16), bgezal=(1, 17))


def assemble(source, base=BASE):
    """Machine code. A jump gets an empty slot behind it, unless it ends in a dot."""
    items, labels, at = [], {}, base
    for line in source.replace(";", "\n").splitlines():
        line = line.split("#")[0].strip()
        while m := re.match(r"([\w.]+):\s*", line):
            labels[m[1]] = at
            line = line[m.end():]
        if not line:
            continue
        op, _, rest = line.partition(" ")
        args = [a.strip() for a in rest.split(",")] if rest.strip() else []
        filled = op.endswith(".") and op != "."
        op = op.rstrip(".") if filled else op
        jump = op in BRANCH or op in ("beq", "bne", "b", "j", "jal", "jr", "jalr")
        size = 8 if op in ("li", "la") else 4 * len(args) if op == ".word" else 2 * len(args) if op == ".half" else int(args[0], 0) if op == ".space" else 4
        items.append((at, op, args))
        at += size
        if jump and not filled:
            items.append((at, "nop", []))
            at += 4
    def value(text):
        return int(eval(text, {}, labels)) if not text.isdigit() else int(text)
    out = bytearray()
    for at, op, a in items:
        reg = lambda i: REGS[a[i]]
        if op == ".word":
            out += b"".join(struct.pack("<I", value(x) & 0xffffffff) for x in a)
            continue
        if op == ".half":
            out += b"".join(struct.pack("<H", value(x) & 0xffff) for x in a)
            continue
        if op == ".space":
            out += bytes(int(a[0], 0))
            continue
        if op in ("li", "la"):
            v = value(a[1]) & 0xffffffff
            words = [0x3c000000 | reg(0) << 16 | v >> 16, 0x34000000 | reg(0) << 21 | reg(0) << 16 | v & 0xffff]
            out += struct.pack("<2I", *words)
            continue
        away = lambda i: (value(a[i]) - at - 4 >> 2) & 0xffff
        if op == "nop": w = 0
        elif op == "move": w = reg(1) << 21 | reg(0) << 11 | 33
        elif op in THREE: w = reg(1) << 21 | reg(2) << 16 | reg(0) << 11 | THREE[op]
        elif op in SHIFT: w = reg(1) << 16 | reg(0) << 11 | value(a[2]) << 6 | SHIFT[op]
        elif op in SHIFTV: w = reg(2) << 21 | reg(1) << 16 | reg(0) << 11 | SHIFTV[op]
        elif op in TWO: w = reg(0) << 21 | reg(1) << 16 | TWO[op]
        elif op in ONE: w = reg(0) << ONE[op][1] | ONE[op][0]
        elif op == "jalr": w = reg(0) << 21 | 31 << 11 | 9
        elif op == "syscall": w = 12
        elif op == "break": w = 13
        elif op in IMM: w = IMM[op] << 26 | reg(1) << 21 | reg(0) << 16 | value(a[2]) & 0xffff
        elif op == "lui": w = 0x3c000000 | reg(0) << 16 | value(a[1]) & 0xffff
        elif op in MEM:
            m = re.fullmatch(r"(.*)\((\$\w+)\)", a[1])
            w = MEM[op] << 26 | REGS[m[2]] << 21 | reg(0) << 16 | value(m[1] or "0") & 0xffff
        elif op in ("beq", "bne"): w = (4 if op == "beq" else 5) << 26 | reg(0) << 21 | reg(1) << 16 | away(2)
        elif op == "b": w = 4 << 26 | away(0)
        elif op in BRANCH: w = BRANCH[op][0] << 26 | reg(0) << 21 | BRANCH[op][1] << 16 | away(1)
        elif op in ("j", "jal"): w = (2 if op == "j" else 3) << 26 | value(a[0]) >> 2 & 0x3ffffff
        elif op in ("mfc0", "mtc0"): w = 0x40000000 | (4 << 21 if op == "mtc0" else 0) | reg(0) << 16 | int(a[1]) << 11
        elif op == "rfe": w = 0x42000010
        else: raise ValueError(op)
        out += struct.pack("<I", w)
    return bytes(out)


# --- Files -------------------------------------------------------------------

def psf(program, tags="", version=1, crc=None):
    body = zlib.compress(program, 9) if program is not None else b""
    head = b"PSF" + bytes([version]) + struct.pack("<III", 0, len(body), zlib.crc32(body) if crc is None else crc)
    return head + body + (b"[TAG]" + (tags if isinstance(tags, bytes) else tags.encode()) if tags else b"")


def exe(code, base=BASE, start=None, sp=0x801ffff0, region="North America"):
    code += bytes(-len(code) % 2048)
    head = bytearray(2048)
    head[:8] = b"PS-X EXE"
    struct.pack_into("<IIII", head, 0x10, base if start is None else start, 0, base, len(code))
    struct.pack_into("<I", head, 0x30, sp)
    text = f"Sony Computer Entertainment Inc. for {region} area".encode()
    head[0x4c:0x4c + len(text)] = text
    return bytes(head) + code


def song(name, source, tags="length=2\nfade=0", **more):
    path = WORK / name
    path.write_bytes(psf(exe(assemble(source), **more), tags))
    return path


def play(path):
    """Samples in units of 16 bits."""
    pcm, fields = decode(path)
    check(fields["codec"] == "PSF" and fields["rate"] == str(RATE) and fields["channels"] == "2" and fields["bits"] == "16", str(fields))
    check(int(fields["frames"]) == len(pcm), f"{fields['frames']} frames, {len(pcm)} decoded")
    return pcm.astype("f8") / 65536


def pitch(x):
    """Frequency of the strongest partial, with parabolic interpolation."""
    n = len(x)
    m = np.log(np.abs(np.fft.rfft(x * np.blackman(n))) + 1e-9)
    k = int(np.argmax(m[1:-1])) + 1
    return (k + 0.5 * (m[k-1] - m[k+1]) / (m[k-1] - 2 * m[k] + m[k+1])) * RATE / n


# --- Models of the sound chip ------------------------------------------------

FILTERS = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))
clamp = lambda v: max(-32768, min(32767, v))


def adpcm(x, loop=None, filters=range(5)):
    """Blocks for the samples x, a multiple of 28. loop: block to return to."""
    out, a, b = bytearray(), 0, 0
    blocks = len(x) // 28
    for k in range(blocks):
        part, best = [int(v) for v in x[28 * k:28 * k + 28]], None
        for f in filters if k else (0,):
            for shift in range(13):
                p, q, error, codes = a, b, 0, []
                for v in part:
                    guess = p * FILTERS[f][0] + q * FILTERS[f][1] + 32 >> 6
                    c = max(-8, min(7, round((v - guess) * 2 ** shift / 4096)))
                    y = clamp((c << 12 >> shift) + guess)
                    error += (y - v) ** 2
                    codes.append(c & 15)
                    p, q = y, p
                    if best and error >= best[0]:
                        break
                else:
                    best = (error, f, shift, codes, p, q)
        _, f, shift, codes, a, b = best
        flags = (4 if k == loop else 0) | ((3 if loop is not None else 1) if k == blocks - 1 else 0)
        out += bytes([f << 4 | shift, flags]) + bytes(codes[i] | codes[i+1] << 4 for i in range(0, 28, 2))
    return bytes(out)


def samples(data, count):
    """What the voice reads from the blocks, with their loop."""
    out, a, b, at, back = [], 0, 0, 0, 0
    while len(out) < count:
        head, flags = data[at], data[at + 1]
        if flags & 4:
            back = at
        shift, (f, g) = head & 15, FILTERS[head >> 4]
        for i in range(28):
            c = data[at + 2 + i // 2] >> 4 * (i & 1) & 15
            v = clamp(((c ^ 8) - 8 << 12 >> shift) + (a * f + b * g + 32 >> 6))
            a, b = v, a
            out.append(v)
        at += 16
        if flags & 1:
            if not flags & 2:
                out += [0] * (count - len(out))
                break
            at = back
    return np.array(out[:count], "i8")


TABLE = np.array([[int(v) for v in g.split(",")] for g in re.findall(r"\{(-?\d[^{}]*)\}", (HERE.parents[1] / "formats.twl/psf/gauss.c").read_text())], "i8")


def resample(x, step, frames):
    """The voice before its envelope. step: Q12, one value or one for each frame."""
    at = np.concatenate([[0], np.cumsum(np.broadcast_to(step, frames))[:-1]])
    x = np.concatenate([[0, 0, 0], x, np.zeros(4, "i8")])
    k = TABLE[at >> 4 & 255]
    return sum(k[:, i] * x[(at >> 12) + i] >> 15 for i in range(4))


def ramp(rate, down, curved, level, counter=0, negative=False):
    """One envelope after the other: yields the level after every frame."""
    shift, step = rate >> 2, 7 - (rate & 3)
    if down != negative:
        step = ~step
    step <<= max(0, 11 - shift)
    while True:
        s, inc = step, 0x8000 >> max(0, shift - 11)
        if curved and not down and level > 0x6000:
            if shift < 10: s >>= 2
            elif shift > 10: inc >>= 2
            else: s >>= 1; inc >>= 1
        if curved and down:
            s = s * level >> 15
        if rate != 0x7f:
            counter += max(inc, 1)
        if counter & 0x8000:
            counter = 0
            level += s
            if not down: level = max(-0x8000, min(0x7fff, level))
            elif negative: level = max(-0x8000, min(0, level))
            else: level = max(0, level)
        yield level


def envelope(adsr1, adsr2, frames, off=None):
    out, level, phase, target = [], 0, 0, ((adsr1 & 15) + 1) << 11
    run = ramp(adsr1 >> 8 & 0x7f, False, adsr1 >> 15, 0)
    for t in range(frames):
        if t == off:
            phase, run = 3, ramp((adsr2 & 31) << 2 if adsr2 & 31 != 31 else 0x7f, True, adsr2 >> 5 & 1, level)
        out.append(level)
        level = next(run)
        if phase == 0 and level >= 0x7fff:
            phase, run = 1, ramp(adsr1 >> 2 & 0x3c, True, True, level)
        if phase == 1 and level <= target:
            phase, run = 2, ramp(adsr2 >> 6 & 0x7f, adsr2 >> 14 & 1, adsr2 >> 15, level)
    return np.array(out, "i8")


# --- Programs ----------------------------------------------------------------

UPLOAD = """
    li $s0, 0x1f801c00
    li $t0, 0x200
    sh $t0, -0xadc($s0)         # Counter 2
    li $t0, 0xc000
    sh $t0, 0x1aa($s0)
    la $a0, blocks
    la $a1, blocks_end
    li $t0, 0x200               # Address 0x1000
    sh $t0, 0x1a6($s0)
    li $t0, 0xc010
    sh $t0, 0x1aa($s0)
up: lhu $t0, 0($a0)
    addiu $a0, $a0, 2
    sh $t0, 0x1a8($s0)
    bne $a0, $a1, up
    li $t0, 0xc000
    sh $t0, 0x1aa($s0)
    la $a0, table
    la $a1, table_end
set:lhu $t0, 0($a0)
    lhu $t1, 2($a0)
    addiu $a0, $a0, 4
    addu $t0, $t0, $s0
    sh $t1, 0($t0)
    bne $a0, $a1, set
"""
MAIN = {0x180: 0x3fff, 0x182: 0x3fff}
# Waits on counter 2 at an eighth of the clock, in frames of the sound chip (96 counts)
WAIT = """
wait:                           # a0 frames
    li $v1, 0x1f801120
    sll $v0, $a0, 6
    sll $a0, $a0, 5
    addu $a0, $a0, $v0
    lhu $v0, 0($v1)
w1: lhu $t0, 0($v1)
    subu $t1, $t0, $v0
    andi $t1, $t1, 0xffff
    subu $a0, $a0, $t1
    bgtz. $a0, w1
    move $v0, $t0
    jr $ra
"""


def data(blocks, registers):
    rows = [v for r, x in registers for v in (r, x)]
    words = lambda label, v: f"{label}:\n" + "\n".join(".half " + ", ".join(str(int(x)) for x in v[i:i + 16]) for i in range(0, len(v), 16)) + f"\n{label}_end:\n"
    return "\n    .space 0\n" + words("blocks", list(struct.unpack(f"<{len(blocks) // 2}H", blocks))) + words("table", rows)


def voice(i, address=0x1000, step=0x1000, left=0x3fff, right=0x3fff, adsr=(0x00ff, 0)):
    return [(16 * i, left), (16 * i + 2, right), (16 * i + 4, step), (16 * i + 6, address >> 3), (16 * i + 8, adsr[0]), (16 * i + 10, adsr[1])]


def chip(name, blocks, registers, tags="length=2\nfade=0", after=""):
    source = UPLOAD + after + "\nstop: b stop\n" + WAIT + data(blocks, [*MAIN.items(), *registers])
    return song(name, source, tags)


def best(ours, model, reach=6):
    """Error in dB of full scale at the best shift. The start is not known to the frame."""
    n = len(model)
    start = int(np.argmax(np.abs(ours) > 0))
    first = int(np.argmax(np.abs(model) > 0))
    errors = {}
    for k in range(max(0, start - first - reach), start - first + reach):
        part = ours[k:k + n]
        if len(part) == n:
            # The attack may be a straight line instead of steps.
            errors[k] = 10 * np.log10(np.mean((part - model)[first + 4:] ** 2) / 2 ** 30 + 1e-12)
    k = min(errors, key=errors.get)
    return errors[k], k


def sine(cycles, blocks, level=20000):
    n = 28 * blocks
    return level * np.sin(2 * np.pi * cycles * np.arange(n) / n)


def voices():
    """Sample data with all filters, three pitches, loops and an end."""
    x = sine(5, 9) + 6000 * np.sin(2 * np.pi * 31 * np.arange(252) / 252)
    out = []
    for name, loop, step in (("loop", 0, 0x1000), ("slow", 3, 0x2ab), ("fast", 1, 0x3b00), ("end", None, 0x800)):
        blocks = adpcm(x, loop)
        ours = play(chip(f"voice_{name}.psf", blocks, voice(0, step=step) + [(0x188, 1)]))
        frames = 60000 if loop is not None else 20000
        model = resample(samples(blocks, (frames * step >> 12) + 8), step, frames)
        model = model * envelope(0x00ff, 0, frames) * 0x7ffe >> 30
        if loop is None:                    # Cut off at once
            model[-(-(28 * len(blocks) // 16 << 12) // step):] = 0
        check(np.array_equal(ours[:, 0], ours[:, 1]), "sides differ")
        error, k = best(ours[:, 0], model)
        check(error < -80, f"{name}: {error:.1f} dB")
        out.append(f"{error:.0f}")
    return ", ".join(out) + " dB"


DC = bytes([0x00, 4]) + b"\x77" * 14 + bytes([0x00, 3]) + b"\x77" * 14      # 0x7000, for ever

ENVELOPES = {
    "instant": (0x00ff, 0x0000), "linear": (0x2d5a, 0x8a49), "curved": (0xa9c7, 0xce2e), "slow": (0x3c93, 0x1f31),
    "rising": (0x1864, 0x9ac8), "falling": (0x9143, 0x5c8d), "keep": (0x20f8, 0x1fdf), "steep": (0x8000, 0xc020),
}


def envelopes():
    """All phases, linear and curved, read from the level of a constant sample."""
    errors = []
    level = int(resample(np.full(60, 0x7000), 0x1000, 40)[-1])
    for name, adsr in ENVELOPES.items():
        off = 30000
        ours = play(chip(f"envelope_{name}.psf", DC, voice(0, adsr=adsr) + [(0x188, 1)], after=f"""
    li $a0, 20000
    jal wait
    li $a0, 10000
    jal wait
    li $t0, 1
    sh $t0, 0x18c($s0)
    """))[:, 0]
        results = []
        for late in range(-4, 40):
            model = envelope(*adsr, 80000, off + late) * level * 0x7ffe >> 30
            model[:4] = 0
            results.append(best(ours, model, 9)[0])
            if results[-1] > min(results) + 6:
                break
        check(min(results) < -72, f"{name}: {min(results):.1f} dB")
        errors.append(min(results))
    return f"worst {max(errors):.0f} dB"


def sweeps():
    """Volumes that move by themselves: of a voice, and of the whole chip."""
    out = []
    level = int(resample(np.full(60, 0x7000), 0x1000, 40)[-1])
    for name, mode, down, curved in (("up", 0x8000 | 45, 0, 0), ("up_curved", 0xc000 | 41, 0, 1), ("down", 0xa000 | 50, 1, 0), ("down_curved", 0xe000 | 42, 1, 1)):
        for main in (0, 1):
            first = 0x3fff if down else 0
            where = 0x180 if main else 0
            # The left side moves, the right one stays.
            path = chip(f"sweep_{name}{main}.psf", DC, voice(0, left=0x3fff if main else first) + [(0x180, first if main else 0x3fff), (0x188, 1)], after=f"""
    li $a0, 1000
    jal wait
    li $t0, {mode}
    sh $t0, {where}($s0)
    """)
            x = play(path)
            run = ramp(mode & 0x7f, down, curved, first * 2)
            model = [first * 2] * 1000
            model += [next(run) for _ in range(20000)]
            errors = [best(x[:, 0] if first else np.concatenate([[1], x[:, 0]]), np.concatenate([np.array(model[k:]) * level * 0x7ffe >> 30 if first else
                      np.concatenate([[1], np.array(model[1000:]) * level * 0x7ffe >> 30])]), 1200 if not first else 45)[0] for k in (range(0, 40, 3) if first else (0,))]
            check(min(errors) < -70, f"{name}{main}: {min(errors):.1f} dB")
            out.append(min(errors))
            check(np.ptp(x[2000:, 1]) <= 2, "the other side moves")
    return f"worst {max(out):.0f} dB"


def noises():
    for mode in (0x1c, 0x2b, 0x36):
        path = chip(f"noise_{mode}.psf", DC, voice(0) + [(0x1aa, 0xc000 | mode << 8), (0x194, 1), (0x188, 1)])
        x = play(path)[:, 0]
        # The signs of the levels are the bits of the register.
        level, timer, out = 1, 0, []
        for _ in range(150000):
            timer -= 4 + (mode & 3)
            if timer < 0:
                bit = (level >> 15 ^ level >> 12 ^ level >> 11 ^ level >> 10 ^ 1) & 1
                level = (level << 1 | bit) & 0xffff
                timer += 0x20000 >> (mode >> 2)
                if timer < 0:
                    timer += 0x20000 >> (mode >> 2)
            out.append((level ^ 0x8000) - 0x8000)
        model = np.array(out) * 0x7fff * 0x7ffe >> 30
        a, b = x[1000:9000], model.astype("f8")
        n = 1 << 18
        match = np.fft.irfft(np.fft.rfft(b, n) * np.conj(np.fft.rfft(a, n)), n)
        k = int(np.argmax(match[:140000]))
        error = np.abs(model[k:k + 8000] - a).max()
        check(error <= 4, f"mode {mode:#x}: {error}")


def modulation():
    """The output of voice 0 bends the pitch of voice 1."""
    slow, tone = adpcm(sine(1, 8, 24000), 0), adpcm(sine(8, 2), 0)
    path = chip("bend.psf", slow + tone, voice(0, step=0x100, left=0, right=0) + voice(1, 0x1000 + len(slow), 0x1200) + [(0x190, 2), (0x188, 3)])
    ours, frames = play(path)[:, 0], 60000
    bend = resample(samples(slow, 6000), 0x100, frames) * envelope(0x00ff, 0, frames) >> 15
    step = np.minimum((0x1200 * (bend + 0x8000) >> 15) & 0xffff, 0x4000)
    model = resample(samples(tone, 200000), step, frames) * envelope(0x00ff, 0, frames) * 0x7ffe >> 30
    error, _ = best(ours, model)
    check(error < -75, f"{error:.1f} dB")
    return f"{error:.0f} dB"


ROOMS = {
    "room": (0x26c0, "007D 005B 6D80 54B8 BED0 0000 0000 BA80 5800 5300 04D6 0333 03F0 0227 0374 01EF 0334 01B5 0000 0000 0000 0000 0000 0000 0000 0000 01B4 0136 00B8 005C 8000 8000"),
    "studio": (0x1f40, "0033 0025 70F0 4FA8 BCE0 4410 C0F0 9C00 5280 4EC0 03E4 031B 03A4 02AF 0372 0266 031C 025D 025C 018E 022F 0135 01D2 00B7 018F 00B5 00B4 0080 004C 0026 8000 8000"),
    "hall": (0xade0, "01A5 0139 6000 5000 4C00 B800 BC00 C000 6000 5C00 15BA 11BB 14C2 10BD 11BC 0DC1 11C0 0DC3 0DC0 09C1 0BC4 07C1 0A00 06CD 09C2 05C1 05C0 041A 0274 013A 8000 8000"),
}
FIR = [-1, 0, 2, 0, -10, 0, 35, 0, -103, 0, 266, 0, -616, 0, 1332, 0, -2960, 0, 10246, 16384, 10246, 0, -2960, 0, 1332, 0, -616, 0, 266, 0, -103, 0, 35, 0, -10, 0, 2, 0, -1]


def reverberate(x, r, size, odd):
    """The formula of the documentation, for a stereo input at 44100 Hz."""
    base, ram, cursor = 0x80000 - size, {}, 0
    signed = [v - 0x10000 if v & 0x8000 else v for v in r]
    apf1, apf2, iir, c1, c2, c3, c4, wall, v1, v2 = signed[:10]
    same, comb1, comb2, dsame, diff, comb3, comb4, ddiff, m1, m2, vin = (r[i:i + 2] for i in range(10, 32, 2))
    vin = signed[30:]
    where = lambda units, less=0: (cursor + units * 8 - less) % size
    get = lambda units, less=0: ram.get(where(units, less), 0)
    padded = np.concatenate([np.zeros((38, 2), "i8"), x])
    low = np.stack([np.clip(np.convolve(padded[:, s], FIR, "valid") >> 15, -32768, 32767) for s in range(2)])
    out = np.zeros((len(x) + 40, 2), "i8")
    for t in range(len(x)):
        s = (t + odd) & 1
        entry = int(low[s][t]) * vin[s] >> 15
        old = get(same[s], 2)
        a = clamp((clamp(entry + (get(dsame[s]) * wall >> 15) - old) * iir >> 15) + old)
        ram[where(same[s])] = a
        old = get(diff[s], 2)
        a = clamp((clamp(entry + (get(ddiff[1 - s]) * wall >> 15) - old) * iir >> 15) + old)
        ram[where(diff[s])] = a
        v = clamp((get(comb1[s]) * c1 >> 15) + (get(comb2[s]) * c2 >> 15) + (get(comb3[s]) * c3 >> 15) + (get(comb4[s]) * c4 >> 15))
        for d, m, k in ((apf1, m1[s], v1), (apf2, m2[s], v2)):
            old = get(m - d)
            v = clamp(v - (old * k >> 15))
            ram[where(m)] = v
            v = clamp((v * k >> 15) + old)
        out[t, s] = v
        if s:
            cursor = (cursor + 2) % size
    # Every second frame of a side is zero, so the filter has a gain of two.
    return np.stack([np.clip(np.convolve(out[:len(x), s], FIR)[:len(x)] >> 14, -32768, 32767) for s in range(2)], 1)


def reverb(name):
    """A short sound in three rooms, against the documented formula."""
    size, text = ROOMS[name]
    r = [int(v, 16) for v in text.split()]
    rnd = np.random.RandomState(3)
    x = rnd.randint(-20000, 20000, 56) * np.hanning(56)
    blocks = adpcm(x)
    chosen = [(0x1c0 + 2 * i, v) for i, v in enumerate(r)] + [(0x1a2, 0x80000 - size >> 3), (0x184, 0x7000), (0x186, 0x6000), (0x198, 1), (0x1aa, 0xc080)]
    ours = play(chip(f"reverb_{name}.psf", blocks, voice(0, left=0x3fff, right=0x2000, step=0x0c00) + chosen + [(0x188, 1)], "length=1\nfade=0"))
    frames = 20000
    dry = resample(samples(blocks, 60000), 0x0c00, frames) * envelope(0x00ff, 0, frames)
    dry = np.stack([dry * 0x7ffe >> 30, dry * 0x4000 >> 30], 1)
    errors = []
    for odd in range(2):
        wet = reverberate(dry, r, size, odd)
        model = np.stack([dry[:, s] + (wet[:, s] * v >> 15) for s, v in enumerate((0x7000, 0x6000))], 1) * 0x7ffe >> 15
        errors.append(max(best(ours[:, s], model[:, s])[0] for s in range(2)))
    tail = 10 * np.log10(np.mean(model[4000:, 0] ** 2.) / 2 ** 30)
    check(tail > -70, f"no tail: {tail:.1f} dB")
    check(min(errors) < -78, f"{errors} dB, tail {tail:.0f} dB")
    return f"{min(errors):.0f} dB, tail {tail:.0f} dB"


# --- Processor ---------------------------------------------------------------

M32 = 0xffffffff
signed = lambda v: (v & M32 ^ 0x80000000) - 0x80000000
# Plays a tone whose pitch tells the number of the first check that failed, in s7.
REPORT = """
report:
    li $s0, 0x1f801c00
    li $t0, 0xc000
    sh $t0, 0x1aa($s0)
    li $t0, 0x200
    sh $t0, 0x1a6($s0)
    la $a0, tone
    li $a1, 16
r1: lhu $t0, 0($a0)
    addiu $a0, $a0, 2
    sh $t0, 0x1a8($s0)
    addiu $a1, $a1, -1
    bne $a1, $zero, r1
    li $t0, 0x3fff
    sh $t0, 0x180($s0)
    sh $t0, 0x182($s0)
    sh $t0, 0($s0)
    sh $t0, 2($s0)
    sll $t1, $s7, 3
    addiu $t1, $t1, 0x800
    sh $t1, 4($s0)
    li $t0, 0x200
    sh $t0, 6($s0)
    li $t0, 0xff
    sh $t0, 8($s0)
    sh $zero, 10($s0)
    li $t0, 1
    sh $t0, 0x188($s0)
r2: b r2
""" + "tone: .half " + ", ".join(str(v) for v in struct.unpack("<16H", adpcm(sine(2, 2), 0))) + "\n"


def verdict(path, count=None):
    x = play(path)[-RATE // 2:, 0]
    check(np.abs(x).max() > 1000, "silent")
    code = (pitch(x) * 28 * 4096 / RATE - 0x800) / 8
    check(abs(code) < 0.05, f"check {code:.2f} failed")


def execute(name, r, a, b, n):
    """One instruction on the registers r. a, b: numbers of the sources, n: immediate or shift."""
    x, y, s = r[a], r[b], (n & 0xffff ^ 0x8000) - 0x8000
    if name in THREE:
        return {"add": x + y, "addu": x + y, "sub": x - y, "subu": x - y, "and": x & y, "or": x | y, "xor": x ^ y, "nor": ~(x | y),
                "slt": signed(x) < signed(y), "sltu": x < y}[name] & M32
    if name in IMM:
        return {"addi": x + s, "addiu": x + s, "slti": signed(x) < s, "sltiu": x < (s & M32), "andi": x & n, "ori": x | n, "xori": x ^ n}[name] & M32
    if name in SHIFT or name in SHIFTV:
        n = n if name in SHIFT else x & 31
        return {"sll": y << n, "srl": y >> n, "sra": signed(y) >> n}[name[:3]] & M32
    if name in ("mult", "multu"):
        m = signed(x) * signed(y) if name == "mult" else x * y
        return m & M32, m >> 32 & M32
    if name == "divu":
        return (x // y, x % y) if y else (M32, x)
    if not y:
        return (1 if signed(x) < 0 else M32), x
    q = abs(signed(x)) // abs(signed(y)) * (1 if (signed(x) < 0) == (signed(y) < 0) else -1)
    return q & M32, signed(x) - q * signed(y) & M32


def load(name, memory, at, old):
    word = int.from_bytes(memory[at & ~3:(at & ~3) + 4], "little")
    n = 8 * (at & 3)
    return {"lw": word, "lbu": word >> n & 255, "lb": ((word >> n & 255) ^ 128) - 128 & M32, "lhu": word >> n & 0xffff, "lh": ((word >> n & 0xffff) ^ 0x8000) - 0x8000 & M32,
            "lwr": word >> n | old & ~(M32 >> n), "lwl": word << 24 - n & M32 | old & (1 << 24 - n) - 1}[name] & M32


def store(name, memory, at, v):
    base, n = at & ~3, at & 3
    raw = v.to_bytes(4, "little")
    if name == "sw": memory[base:base + 4] = raw
    elif name == "sh": memory[at:at + 2] = raw[:2]
    elif name == "sb": memory[at] = raw[0]
    elif name == "swr": memory[at:base + 4] = raw[:4 - n]
    else: memory[base:at + 1] = raw[3 - n:]


def random_program(seed, count, groups=8):
    """Random instructions on t0-t7, s1-s6 and 64 bytes of memory, with the expected registers in between."""
    rnd = np.random.RandomState(seed)
    pick = lambda v: v[rnd.randint(len(v))]
    names = [f"${n}" for n in "t0 t1 t2 t3 t4 t5 t6 t7 s1 s2 s3 s4 s5 s6 zero".split()]
    text, r = ["    li $s7, 0", "    la $gp, memory"], [0] * 15
    memory = bytearray(rnd.randint(0, 256, 64, "u1").tobytes())
    first = bytes(memory)
    lo = hi = labels = 0
    def value():
        return int(pick((0, 1, 0x7fffffff, 0x80000000, M32, 0xffff8000, 0x8000, *(int(v) for v in rnd.randint(0, 1 << 32, 6, "u8")))))
    for i in range(14):
        r[i] = value()
        text.append(f"    li {names[i]}, {r[i]}")
    text += ["    mthi $zero", "    mtlo $zero"]
    kinds = [*THREE, *IMM, *SHIFT, *SHIFTV, *TWO, "mflo", "mfhi", "lui", *MEM, *MEM, "branch", "branch", "branch", "jump"]
    def one(skip=False):
        """Text of an instruction. Its effect happens unless skip."""
        nonlocal lo, hi, memory
        name = pick(kinds[:-4])
        d, a, b, n = rnd.randint(15), rnd.randint(15), rnd.randint(15), int(rnd.randint(1 << 16))
        if name in SHIFT: n &= 31
        v = None
        if name in THREE: line = f"{name} {names[d]}, {names[a]}, {names[b]}"
        elif name in IMM: line = f"{name} {names[d]}, {names[a]}, {n}"
        elif name in SHIFT: line = f"{name} {names[d]}, {names[b]}, {n}"
        elif name in SHIFTV: line = f"{name} {names[d]}, {names[b]}, {names[a]}"
        elif name in TWO: line = f"{name} {names[a]}, {names[b]}"
        elif name in ("mflo", "mfhi"): line = f"{name} {names[d]}"
        elif name == "lui": line = f"lui {names[d]}, {n}"
        else:
            at = int(rnd.randint(64))
            at &= ~3 if name in ("lw", "sw") else ~1 if name in ("lh", "lhu", "sh") else ~0
            line = f"{name} {names[d]}, {at}($gp)"
            if not skip:
                if name[0] == "s": store(name, memory, at, r[d])
                else: v = load(name, memory, at, r[d])
        if not skip:
            if name in TWO: lo, hi = execute(name, r, a, b, n)
            elif name == "mflo": v = lo
            elif name == "mfhi": v = hi
            elif name == "lui": v = n << 16
            elif name not in MEM: v = execute(name, r, a, b, n)
            if v is not None and d != 14: r[d] = int(v)
        return line
    for k in range(count):
        kind = pick(kinds)
        if kind == "branch":
            # A slot that changes the operands must not change the decision.
            name, a, b = pick(("beq", "bne", *BRANCH)), rnd.randint(15), rnd.randint(15)
            x, y = signed(r[a]), signed(r[b])
            take = {"beq": x == y, "bne": x != y, "blez": x <= 0, "bgtz": x > 0, "bltz": x < 0, "bgez": x >= 0, "bltzal": x < 0, "bgezal": x >= 0}[name]
            labels += 1
            text.append(f"    {name}. {names[a]}, " + (f"{names[b]}, " if name in ("beq", "bne") else "") + f"l{labels}")
            text.append("    " + one())
            for _ in range(rnd.randint(3)):
                text.append("    " + one(take))
            text.append(f"l{labels}:")
        elif kind == "jump":
            labels += 1
            text += [f"    jal. l{labels}", "    " + one(), *("    " + one(True) for _ in range(rnd.randint(2))), f"l{labels}:"]
        else:
            text.append("    " + one())
        if k % (count // groups) == count // groups - 1:
            # Compare all registers
            text += ["    li $s7, 0", f"    li $k0, {k + 1}"]
            text += [f"    li $k1, {r[i]}\n    bne $k1, {names[i]}, report." .replace("bne", "bne.").replace("report.", "bad\n    nop") for i in range(14)]
            word = [int.from_bytes(memory[i:i + 4], "little") for i in range(0, 64, 4)]
            text += [f"    lw $k1, {4 * i}($gp)\n    li $v0, {w}\n    bne $k1, $v0, bad" for i, w in enumerate(word)]
    text += ["    b report", "bad: move $s7, $k0", "    b report", REPORT, "memory: .word " + ", ".join(str(int.from_bytes(first[i:i + 4], "little")) for i in range(0, 64, 4))]
    return "\n".join(text)


def processor():
    for seed in range(4):
        verdict(song(f"processor{seed}.psf", random_program(seed, 1500), "length=1\nfade=0"))
    return "6000 instructions"


# --- Kernel ------------------------------------------------------------------

class Script:
    """Text of a program that makes calls and compares results."""
    def __init__(self):
        self.text, self.count = ["    li $s7, 0"], 0

    def add(self, text):
        self.text.append(text)
        return self

    def call(self, table, number, *args):
        for i, a in enumerate(args):
            self.text.append(f"    li $a{i}, {a}" if not str(a).startswith("$") else f"    move $a{i}, {a}")
        self.text += [f"    li $t1, {number}", f"    li $t2, {table}", "    jalr $t2"]
        return self

    def want(self, value, reg="$v0"):
        self.count += 1
        self.text += [f"    li $k0, {self.count}", f"    li $k1, {value}", f"    bne {reg}, $k1, bad"]
        return self

    def between(self, low, high, reg="$v0"):
        self.count += 1
        self.text += [f"    li $k0, {self.count}", f"    li $k1, {low}", f"    subu $k1, {reg}, $k1", f"    sltiu $k1, $k1, {high - low + 1}", "    beq $k1, $zero, bad"]
        return self

    def load(self, address, size="w"):
        self.text += [f"    li $v0, {address}", f"    l{size} $v0, 0($v0)"]
        return self

    def song(self, name, extra="", tags="length=2\nfade=0", **more):
        return song(name, "\n".join([*self.text, "    b report", "bad: move $s7, $k0", "    b report", extra, REPORT]), tags, **more)


A, B, C = 0xa0, 0xb0, 0xc0


def text(label, value):
    raw = value.encode() + b"\0"
    raw += bytes(-len(raw) % 4)
    return f"{label}: .word " + ", ".join(str(v) for v in struct.unpack(f"<{len(raw) // 4}I", raw)) + "\n"


def calls():
    s = Script()
    s.call(A, 0x1b, "hello").want(5)
    s.call(A, 0x17, "hello", "help").want(M32 - 3)
    s.call(A, 0x18, "hello", "help", 3).want(0)
    s.call(A, 0x19, "buffer", "hello").want("buffer").call(A, 0x15, "buffer", "help").want("buffer").call(A, 0x1b, "buffer").want(9)
    s.call(A, 0x17, "buffer", "both").want(0)
    s.call(A, 0x1e, "hello", 108).want("hello + 2").call(A, 0x1f, "hello", 108).want("hello + 3").call(A, 0x1e, "hello", 120).want(0)
    s.call(A, 0x24, "both", "help").want("both + 5").call(A, 0x24, "hello", "both").want(0)
    s.call(A, 0x10, "number").want(M32 & -1234).call(A, 0x0c, "hexed", 0, 0).want(0x7f3a)
    s.call(A, 0x25, 0x61).want(0x41).call(A, 0x26, 0x5a).want(0x7a).call(A, 0x0e, M32 - 4).want(5)
    s.call(A, 0x2b, "buffer", 0x5a, 7).load("buffer + 4").want(0x5a5a5a | 0x6c << 24)       # "lohe" had an l there
    s.call(A, 0x2a, "buffer + 1", "hello", 5).load("buffer").want(0x6c65685a).call(A, 0x28, "buffer", 16).load("buffer + 12").want(0)
    s.call(A, 0x19, "buffer", "both").call(A, 0x2c, "buffer + 2", "buffer", 8).load("buffer + 4").want(int.from_bytes(b"lloh", "little"))
    s.call(A, 0x23, "commas", "comma").want("commas + 1").call(A, 0x17, "$v0", "one").want(0).call(A, 0x23, 0, "comma").call(A, 0x17, "$v0", "two").want(0).call(A, 0x23, 0, "comma").want(0)
    s.call(A, 0x30, 1).call(A, 0x2f)
    seed = 1 * 0x41c64e6d + 0x3039 & M32
    s.want(seed >> 16 & 0x7fff).call(A, 0x2f).want((seed * 0x41c64e6d + 0x3039 & M32) >> 16 & 0x7fff)
    # Heap
    s.call(A, 0x39, 0x80100000, 0x1000).call(A, 0x33, 100).want(0x80100004).add("    move $s1, $v0")
    s.call(A, 0x33, 100).want(0x80100070).add("    move $s2, $v0")
    s.call(A, 0x33, 0x2000).want(0).call(A, 0x34, "$s1").call(A, 0x33, 40).want(0x80100004)
    s.add("    li $t0, 77\n    sw $t0, 0($s2)")
    s.call(A, 0x38, "$s2", 400).add("    move $s3, $v0\n    lw $v0, 0($v0)")
    s.want(77).call(A, 0x37, 10, 10).add("    lw $v0, 96($v0)")
    s.want(0)
    # Critical sections
    s.add("    li $a0, 1\n    syscall")
    s.want(1).add("    li $a0, 1\n    syscall")
    s.want(0).add("    li $a0, 2\n    syscall\n    li $a0, 1\n    syscall")
    s.want(1).add("    li $a0, 2\n    syscall")
    # setjmp returns twice
    s.add("    li $s5, 3").call(A, 0x13, "jump").add("""
    bne $v0, $zero, again
    li $s5, 11""").call(A, 0x14, "jump", 5).add("again:").want(5).want(3, "$s5")
    # Events
    s.call(B, 0x08, 0xf0000011, 0x20, 0x2000, 0).want(0xf1000000).add("    move $s1, $v0")
    s.call(B, 0x0b, "$s1").want(0).call(B, 0x07, 0xf0000011, 0x20).call(B, 0x0b, "$s1").want(0)      # Not enabled
    s.call(B, 0x0c, "$s1").want(1).call(B, 0x07, 0xf0000011, 0x20).call(B, 0x0b, "$s1").want(1).call(B, 0x0b, "$s1").want(0)
    s.call(B, 0x07, 0xf0000011, 0x20).call(B, 0x20, 0xf0000011, 0x20).call(B, 0x0b, "$s1").want(0)
    s.call(B, 0x08, 0xf0000011, 0x21, 0x1000, "count").want(0xf1000001).add("    move $s2, $v0")
    s.call(B, 0x08, 0xf0000011, 0x21, 0x1000, "count").want(0xf1000002).call(B, 0x0c, "$v0").call(B, 0x0c, "$s2")
    s.call(B, 0x07, 0xf0000011, 0x21).load("counted").want(2).call(B, 0x09, "$s2").want(1).call(B, 0x07, 0xf0000011, 0x21).load("counted").want(3)
    # Threads
    s.call(B, 0x0e, "thread", 0x801f8000, 0x1234).want(0xff000001).add("    move $s3, $v0")
    s.call(B, 0x10, "$s3").want(1).load("counted").want(0x1234 + 3).call(B, 0x0f, "$s3").want(1).call(B, 0x10, "$s3")
    # Functions put into the tables
    s.call(B, 0x57).add("    la $t0, double\n    sw $t0, 0x170($v0)").call(B, 0x5c, 21).want(42)
    return verdict(s.song("calls.psf", text("hello", "hello") + text("help", "help") + text("both", "hellohelp") + text("number", " \t-1234x") + text("hexed", "0x7F3a,")
        + text("commas", ",one,,two") + text("comma", ",") + text("one", "one") + text("two", "two") + """
double: jr. $ra
    addu $v0, $a0, $a0
count: la $t0, counted
    lw $t1, 0($t0)
    addiu $t1, $t1, 1
    jr. $ra
    sw $t1, 0($t0)
thread: la $t0, counted
    lw $t1, 0($t0)
    addu $t1, $t1, $gp
    sw $t1, 0($t0)
    li $a0, 0xff000000
    li $t1, 0x10
    li $t2, 0xb0
    jalr $t2
counted: .word 0
jump: .space 48
buffer: .space 64
"""))


def interrupts():
    """All the ways to an interrupt handler, and what they must leave alone."""
    s = Script()
    # Counter 2 as an event with a function: 1000 times a second
    s.call(B, 0x08, 0xf2000002, 2, 0x1000, "tick").add("    move $a0, $v0").call(B, 0x0c)
    s.call(B, 0x02, 2, 33868, 0x1000).want(1).call(B, 0x04, 2).want(1)
    # Every register keeps its value for a tenth of a second
    s.add("    li $s1, 0x1f801110\n    li $t0, 0x100\n    sh $t0, 4($s1)")
    names = [n for n in NAMES if n not in ("zero", "k0", "k1", "s1", "sp", "v0", "t0")]
    s.add("\n".join(f"    li ${n}, {0x1010101 * i}" for i, n in enumerate(names)) + "\n    li $t0, 0x12345678\n    mtlo $t0\n    li $t0, 0x9abcdef0\n    mthi $t0")
    s.add("q1: lhu $v0, 0($s1)\n    sltiu $v0, $v0, 1573\n    bne $v0, $zero, q1")
    for i, n in enumerate(names):
        s.add(f"    move $v0, ${n}\n    li $t0, {0x1010101 * i}\n    bne $v0, $t0, spoilt" if n not in ("a0",) else "")
    s.add("    li $s7, 0\n    mflo $v0").want(0x12345678).add("    mfhi $v0").want(0x9abcdef0)
    s.load("ticks").between(99, 101)
    s.call(B, 0x05, 2).want(1).load("ticks").add("    move $s3, $v0\n    li $a0, 1000\n    jal pause").load("ticks").add("    subu $v0, $v0, $s3").want(0)
    # A chain element for the vertical blank
    s.call(C, 0x02, 0, "element").add("    li $t0, 0x1f801074\n    lw $t1, 0($t0)\n    ori $t1, $t1, 1\n    sw $t1, 0($t0)")
    s.add("    li $a0, 7354\n    jal pause").load("blanks").between(9, 11).call(C, 0x03, 0, "element").load("blanks").add("    move $s3, $v0\n    li $a0, 1500\n    jal pause")
    s.load("blanks").add("    subu $v0, $v0, $s3").want(0)
    # The blank as an event to wait for. Ten of them take ten pictures.
    s.call(B, 0x08, 0xf2000003, 2, 0x2000, 0).add("    move $s3, $v0").call(B, 0x0c, "$s3").call(C, 0x0a, 3, 1).want(1)
    s.call(B, 0x0a, "$s3").want(1).add("    li $s1, 0x1f801110\n    li $t0, 0x100\n    sh $t0, 4($s1)\n    li $s4, 10\nten:").call(B, 0x0a, "$s3")
    s.add("    addiu $s4, $s4, -1\n    bne $s4, $zero, ten\n    lhu $v0, 0($s1)").between(2629, 2631)
    # A handler that takes everything over
    s.call(C, 0x0a, 3, 0).want(1).call(B, 0x19, "context").add("    li $a0, 7354\n    jal pause").load("hooked").between(9, 11)
    s.call(B, 0x18).load("hooked").add("    li $t0, 0x1f801074\n    sw $zero, 0($t0)")
    # A transfer to the sound chip and its interrupt
    s.add("""
    li $s0, 0x1f801c00
    li $t0, 0xc000
    sh $t0, 0x1aa($s0)
    li $t0, 0x400
    sh $t0, 0x1a6($s0)
    li $t0, 0xc020
    sh $t0, 0x1aa($s0)
    li $s1, 0x1f8010c0
    la $t0, hello
    sw $t0, 0($s1)
    li $t0, 0x00010010
    sw $t0, 4($s1)
    li $t0, 0x000b0000
    li $t1, 0x1f8010f0
    sw $t0, 0($t1)
    li $t0, 0x00900000
    sw $t0, 4($t1)
    li $t0, 0x01000201
    sw $t0, 8($s1)
    lw $v0, 8($s1)""").want(0x01000201).add("    li $a0, 40\n    jal pause\n    lw $v0, 8($s1)").want(0x201)
    s.load(0x1f8010f4).want(0x90900000).load(0x1f801070).add("    andi $v0, $v0, 8").want(8)
    s.add("    li $t0, 0x400\n    sh $t0, 0x1a6($s0)\n    li $t0, 0xc030\n    sh $t0, 0x1aa($s0)\n    la $t0, back\n    sw $t0, 0($s1)\n    li $t0, 0x00010010\n    sw $t0, 4($s1)")
    s.add("    li $t0, 0x01000200\n    sw $t0, 8($s1)\n    li $a0, 40\n    jal pause").load("back + 4").want(0x6f).load("back + 60").want(0x77777777)
    # Counter modes: a target, and the flags
    s.add("    li $s1, 0x1f801120\n    li $t0, 1000\n    sh $t0, 8($s1)\n    li $t0, 0x208\n    sh $t0, 4($s1)\n    li $a0, 100\n    jal pause\n    lhu $v0, 0($s1)").between(9600 % 1000 - 400, 9600 % 1000 + 60)
    s.add("    lhu $v0, 4($s1)").want(0xe08).add("    lhu $v0, 4($s1)").want(0x608)
    verdict(s.song("interrupts.psf", text("hello", "hello") + ".word 0,0,0,0,0,0,0,0,0,0,0,0,0,0x77777777" + """
back: .space 64
spoilt: li $k0, 100
    b bad
tick: la $t0, ticks
    lw $t1, 0($t0)
    addiu $t1, $t1, 1
    sw $t1, 0($t0)
""" + "\n".join(f"    li ${n}, 0xdeadbeef" for n in "at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 t8 t9".split()) + """
    mthi $t0
    mtlo $t0
    jr $ra
look: li $v0, 0x1f801070
    lw $v0, 0($v0)
    jr. $ra
    andi $v0, $v0, 1
blank: li $t0, 0x1f801070
    li $t1, 0xfffffffe
    sw $t1, 0($t0)
    la $t0, blanks
    lw $t1, 0($t0)
    addiu $t1, $t1, 1
    jr. $ra
    sw $t1, 0($t0)
hook: jal blank
    la $t0, hooked
    lw $t1, 0($t0)
    addiu $t1, $t1, 1
    sw $t1, 0($t0)
    li $t1, 0x17
    li $t2, 0xb0
    jr $t2
pause:                          # a0 frames, on counter 0
    li $v1, 0x1f801100
    sh $zero, 4($v1)
    li $t3, 0
    lhu $t4, 0($v1)
    sll $t6, $a0, 9
    sll $a0, $a0, 8
    addu $a0, $a0, $t6
p1: lhu $t5, 0($v1)
    subu $t6, $t5, $t4
    andi $t6, $t6, 0xffff
    addu $t3, $t3, $t6
    sltu $t6, $t3, $a0
    bne. $t6, $zero, p1
    move $t4, $t5
    jr $ra
context: .word hook, 0x801f0000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
element: .word 0, blank, look, 0
ticks: .word 0
blanks: .word 0
hooked: .word 0
"""))


# --- Songs -------------------------------------------------------------------

# A small driver: 20 voices, 4 instruments, reverb, a step every sixth picture.
DRIVER = """
    li $s0, 0x1f801c00
    li $t0, 0xc000
    sh $t0, 0x1aa($s0)
    li $t0, 0x200
    sh $t0, 0x1a6($s0)
    li $t0, 0xc020
    sh $t0, 0x1aa($s0)
    li $s1, 0x1f8010c0          # The samples go by DMA
    la $t0, blocks
    sw $t0, 0($s1)
    la $t1, blocks_end
    subu $t1, $t1, $t0
    addiu $t1, $t1, 63
    srl $t1, $t1, 6
    sll $t1, $t1, 16
    ori $t1, $t1, 16
    sw $t1, 4($s1)
    li $t0, 0x000b0000
    sw $t0, 0x30($s1)
    li $t0, 0x01000201
    sw $t0, 8($s1)
dma:lw $t0, 8($s1)
    srl $t0, $t0, 24
    andi $t0, $t0, 1
    bne $t0, $zero, dma
    la $a0, table
    la $a1, table_end
set:lhu $t0, 0($a0)
    lhu $t1, 2($a0)
    addiu $a0, $a0, 4
    addu $t0, $t0, $s0
    sh $t1, 0($t0)
    bne $a0, $a1, set
    li $a0, 0
    la $a1, element
    li $t1, 2
    li $t2, 0xc0
    jalr $t2
    li $t0, 0x1f801074
    li $t1, 1
    sw $t1, 0($t0)
    la $s2, count
main:                           # Waits like the usual library: count down a timeout
    lw $s3, 0($s2)
    li $s4, 0x78000
m1: addiu $s4, $s4, -1
    sw $s4, 4($s2)
    lw $s4, 4($s2)
    li $t0, -1
    beq $s4, $t0, main
    lw $t0, 0($s2)
    beq $t0, $s3, m1
    b main

look: li $v0, 0x1f801070
    lw $v0, 0($v0)
    jr. $ra
    andi $v0, $v0, 1
blank: addiu $sp, $sp, -32
    sw $ra, 28($sp)
    sw $s0, 24($sp)
    sw $s1, 20($sp)
    sw $s2, 16($sp)
    li $t0, 0x1f801070
    li $t1, -2
    sw $t1, 0($t0)
    la $s2, count
    lw $t0, 0($s2)
    addiu $t0, $t0, 1
    sw $t0, 0($s2)
    li $s0, 0x1f801c00
    # A slow swell of all voices, every picture
    li $s1, 0
v1: sll $t1, $s1, 3
    lw $t0, 0($s2)
    addu $t0, $t0, $t1
    andi $t0, $t0, 63
    addiu $t0, $t0, -32
    bgez $t0, v2
    subu $t0, $zero, $t0
v2: li $t2, 60
    mult $t0, $t2
    mflo $t0
    addiu $t0, $t0, 0x400
    sll $t2, $s1, 4
    addu $t2, $t2, $s0
    sh $t0, 0($t2)
    li $t3, 0x1300
    subu $t0, $t3, $t0
    sh $t0, 2($t2)
    addiu $s1, $s1, 1
    slti $t0, $s1, 20
    bne $t0, $zero, v1
    lw $t0, 0($s2)
    li $t1, 6
    divu $t0, $t1
    mfhi $t1
    bne $t1, $zero, done
    # One more note on the next voice
    mflo $t0
    li $t1, 20
    divu $t0, $t1
    mfhi $s1
    lw $t2, 8($s2)
    li $t3, 1103515245
    multu $t2, $t3
    mflo $t2
    addiu $t2, $t2, 12345
    sw $t2, 8($s2)
    srl $t2, $t2, 16
    andi $t3, $t2, 31
    sll $t3, $t3, 1
    la $t4, scale
    addu $t4, $t4, $t3
    lhu $t4, 0($t4)
    andi $t3, $s1, 3
    sll $t3, $t3, 2
    la $t5, places
    addu $t5, $t5, $t3
    sll $t6, $s1, 4
    addu $t6, $t6, $s0
    lhu $t7, 0($t5)
    sh $t4, 4($t6)
    sh $t7, 6($t6)
    lhu $t7, 2($t5)
    sh $t7, 8($t6)
    li $t7, 0x8fc9
    sh $t7, 10($t6)
    li $t0, 1
    sllv $t0, $t0, $s1
    sh $t0, 0x188($s0)
    srl $t0, $t0, 16
    sh $t0, 0x18a($s0)
done: lw $s2, 16($sp)
    lw $s1, 20($sp)
    lw $s0, 24($sp)
    lw $ra, 28($sp)
    jr. $ra
    addiu $sp, $sp, 32
element: .word 0, blank, look, 0
count: .word 0, 0, 1
"""


def instruments():
    n = np.arange(28 * 16)
    w = lambda k: 2 * np.pi * k * n / len(n)
    x = [12000 * np.sin(w(8)) + 5000 * np.sin(w(16)) + 3000 * np.sin(w(40)), 14000 * np.sin(w(8) + 1.5 * np.sin(w(8))),
         9000 * np.sign(np.sin(w(4) + 0.01)), 12000 * np.sin(w(16)) * np.cos(w(8))]
    return [adpcm(v, 0) for v in x]


SONG_CACHE = {}


def driver_song(name, tags="length=6\nfade=1", room="studio", **more):
    if not SONG_CACHE:
        parts = instruments()
        size, text = ROOMS[room]
        registers = [*MAIN.items(), (0x184, 0x2800), (0x186, 0x2800), *((0x1c0 + 2 * i, int(v, 16)) for i, v in enumerate(text.split())),
                     (0x1a2, 0x80000 - size >> 3), (0x198, 0xffff), (0x19a, 0xf), (0x1aa, 0xc080)]
        places, at = [], 0x1000
        for i, p in enumerate(parts):
            places += [at >> 3, (0x80ff, 0x9ae8, 0x82c6, 0x88f9)[i]]
            at += len(p)
        notes = [int(0x600 * 2 ** ((12 * (i // 7) + (0, 2, 4, 5, 7, 9, 11)[i % 7]) / 12)) for i in range(16)] * 2
        SONG_CACHE["code"] = DRIVER + "scale: .half " + ", ".join(map(str, notes)) + "\nplaces: .half " + ", ".join(map(str, places)) + data(b"".join(parts) + bytes(64), registers)
    return song(name, SONG_CACHE["code"], tags, **more)


def pictures():
    """Speed of the vertical blank: from the region, or from a tag."""
    code = """
    li $s0, 0x1f801c00
    li $t0, 1
    sh $t0, 0x188($s0)
    li $s1, 0x1f801070
    li $s2, 0x2400
p1: lw $t0, 0($s1)
    andi $t0, $t0, 1
    beq $t0, $zero, p1
    sw $zero, 0($s1)
    xori $s2, $s2, 0x1c00
    sh $s2, 0($s0)
    b p1
"""
    source = UPLOAD + code + WAIT + data(DC, [*MAIN.items(), *voice(0)])
    for region, tags, want in (("North America", "", 59.826), ("Japan", "", 59.826), ("Europe", "", 49.76), ("Europe", "\n_refresh=60", 59.826), ("Japan", "\n_refresh=50", 49.76)):
        x = play(song("pictures.psf", source, "length=5\nfade=0" + tags, region=region))[RATE:, 0]
        # The level changes with every blank: two of them are a period.
        f = 2 * pitch(x - x.mean())
        check(abs(f - want) < 0.03, f"{region}{tags}: {f:.3f} Hz")


def libraries():
    folder = WORK / "psfset"
    folder.mkdir(exist_ok=True)
    def put(name, program, tags):
        (folder / name).write_bytes(psf(program, tags))
        return folder / name
    code = assemble("""
    la $t0, first
    lw $s7, 0($t0)
    lw $t1, 4($t0)
    addu $s7, $s7, $t1
    li $t2, 0x801f0000
    beq $sp, $t2, report
    li $s7, 99
""" + REPORT + "\n.space 0x1000\nfirst: .word 50, 0, 0, 0\n")
    first = BASE + len(code) - 16
    tone = lambda path: (pitch(play(path)[-RATE // 2:, 0]) * 28 * 4096 / RATE - 0x800) / 8
    put("deep.psflib", exe(code, sp=0x801f0000), "")
    # Its start and stack count, not those of the other files.
    put("Game.psflib", exe(struct.pack("<II", 7, 0), first, 0x80000000, 0x80002000), "_lib=deep.psflib")
    put("more.psflib", exe(struct.pack("<I", 30), first + 4 & 0x1fffffff, 0, 0), "")
    for value in (20, 90):
        path = put(f"song{value}.minipsf", exe(struct.pack("<I", value), first, 0, 0), "_lib=Game.psflib\nlength=2\nfade=0")
        check(abs(tone(path) - value) < 0.05, f"song {value}: {tone(path)}")
    path = put("two.minipsf", exe(struct.pack("<I", 11), first, 0, 0), "_lib=Game.psflib\n_lib2=more.psflib\nlength=2\nfade=0")
    check(abs(tone(path) - 41) < 0.05, f"second library: {tone(path)}")
    path = put("only.minipsf", None, "_lib=song90.minipsf\nlength=2\nfade=0")
    check(abs(tone(path) - 90) < 0.05, "no program of its own")
    def refused(name, data, text):
        path = folder / name
        path.write_bytes(data)
        for mode in ("info",):
            run = subprocess.run([SAN, mode, str(path)], capture_output=True, text=True)
            check(run.returncode == 2 and text in run.stderr, f"{mode} {name}: {run.returncode} {run.stderr}")
    refused("missing.minipsf", psf(exe(code), "_lib=nowhere.psflib"), "nowhere.psflib")
    refused("two.psf", psf(None, "title=x", version=2), "PSF2 (PlayStation 2) is not supported")
    for name, program, text in (("nothing.psf", None, "No program"), ("other.psf", b"MZ" + bytes(4000), "No PlayStation program"), ("huge.psf", exe(bytes(3 << 20)), "too large")):
        path = folder / name
        path.write_bytes(psf(program))
        run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True)
        check(run.returncode == 2 and text in run.stderr, f"{name}: {run.returncode} {run.stderr}")
    fuzz(folder / "song20.minipsf", 24)


def labels():
    program = exe(assemble("1: b 1".replace("1", "x")))
    def fields(tags, **more):
        path = WORK / "labels.psf"
        path.write_bytes(psf(program, tags))
        f = info(path)
        check(f == {k: v for k, v in info(path, "probe").items() if k != "songs"}, "probe differs")
        for k, v in more.items():
            check(f[k] == str(v), f"{k}: {f[k]} not {v}")
    fields("utf8=1\ntitle=노래 하나\nartist=Ann\ngame=Spiel\ngenre=Pop\nyear=1998\nlength=1:02.5\nfade=3",
           title="노래 하나", artist="Ann", album="Spiel", genre="Pop", frames=int(62.5 * RATE) + 3 * RATE, codec="PSF", rate=RATE, bits=16)
    fields("title=ゲーム音楽\ngame=漢字".encode("shift_jis"), title="ゲーム音楽", album="漢字", frames=(150 + 8) * RATE)


def loudness():
    x = play(driver_song("volume1.psf", "length=3\nfade=1"))
    y = play(driver_song("volume2.psf", "length=3\nfade=1\nvolume=0.5"))
    check(len(x) == 4 * RATE and np.abs(x * .5 - y).max() <= 1, "volume")
    rms = lambda v: np.sqrt(np.mean(v ** 2))
    check(rms(x[RATE:3 * RATE]) > 1000 and np.abs(x).max() < 32767, f"level {rms(x)}, top {np.abs(x).max()}")
    check(np.abs(x[-RATE // 50:]).max() < 40, "fade")


# All of the past decides about the pitch. size: KiB that change all the time.
LONG = """
    la $s2, area
    li $s3, SIZE
    li $t0, 0x5555
l1: addiu $s3, $s3, -4
    addu $t1, $s2, $s3
    sw $t0, 0($t1)
    bgtz $s3, l1
    li $s3, 0
    li $s1, 0x1f801070
    li $s5, SIZE - 4
l2: addu $t1, $s2, $s3
    lw $t0, 0($t1)
    addu $s4, $s4, $t0
    sll $t2, $s4, 3
    addu $s4, $s4, $t2
    addiu $s4, $s4, 1
    sw $s4, 0($t1)
    addiu $s3, $s3, 1028
    and $s3, $s3, $s5
    srl $t0, $s4, 21
    addiu $t0, $t0, 0x800
    sh $t0, 4($s0)
l3: lw $t0, 0($s1)
    andi $t0, $t0, 1
    beq $t0, $zero, l3
    sw $zero, 0($s1)
    b l2
"""


def long_song(size, tags="length=400\nfade=0", name="long"):
    code = UPLOAD + LONG.replace("SIZE", str(size * 1024)) + data(adpcm(sine(2, 2), 0), [*MAIN.items(), *voice(0), (0x188, 1)]) + "\narea: .word 0\n"
    return song(f"{name}{size}.psf", code, tags)


def crowded_song():
    """Changes more of what came from the file than the checkpoints have room for."""
    code = UPLOAD + LONG.replace("SIZE", "0xc0000").replace("sw $t0, 0($t1)\n    bgtz", "lw $t2, 0($t1)\n    xor $t2, $t2, $t0\n    sw $t2, 0($t1)\n    bgtz") + data(adpcm(sine(2, 2), 0), [*MAIN.items(), *voice(0), (0x188, 1)])
    code += "\narea: .word 0\n"
    path = WORK / "crowded.psf"
    path.write_bytes(psf(exe(assemble(code) + np.random.RandomState(2).bytes(0xc0000)), "length=60\nfade=0"))
    return path


def seeking(what):
    if what == "driver":
        # The reverb begins a quarter of a second before the target.
        s, limit = stress(driver_song("seek.psf", "length=20\nfade=1"), 21), 0.1
        check(s["frames"] == 21 * RATE, str(s))
    elif what == "crowded":
        s, limit = stress(crowded_song(), 60), 2e-3
    else:
        size, limit = int(what), 2e-3
        s = stress(long_song(size, "length=300\nfade=0"), 300)
        check(s["frames"] == 300 * RATE, str(s))
        x = play(long_song(size, "length=4\nfade=0", "short"))[RATE:, 0]
        cross = {int((np.diff(np.sign(x[a:a + 4000])) != 0).sum()) for a in range(0, 2 * RATE, 4000)}
        check(np.abs(x).mean() > 1000 and len(cross) > 6, f"{size} KiB: {cross}")
    check(s["moved"] == 0 and s["worst"] < limit, str(s))
    return f"worst {s['worst']:.0e}"


HOSTILE = {
    "busy": "x: addiu $t0, $t0, 1\n b x",
    "fill": "li $t1, 0x80000000\nx: sw $t0, 0($t1)\n addiu $t0, $t0, 0x1234\n b. x\n addiu $t1, $t1, 4",
    "everywhere": "x: li $t3, 0x10204\n addu $t1, $t1, $t3\n xor $t1, $t1, $t2\n addu $t2, $t2, $t1\n sw $t1, 0($t1)\n lw $t2, 1($t1)\n swl $t1, 2($t1)\n sh $t1, 1($t1)\n b x",
    "rewrite": "la $t1, y\n li $t2, 0x25080001\nx: sw $t2, 0($t1)\n jal y\n addiu $t2, $t2, 1\n andi $t3, $t2, 0x7f\n li $t2, 0x25080000\n or $t2, $t2, $t3\n b x\ny: nop\n jr. $ra\n nop",
    "storm": "li $t0, 0x1f801100\n li $t1, 1\n sw $t1, 8($t0)\n sw $t1, 0x18($t0)\n sw $t1, 0x28($t0)\n li $t1, 0x58\n sw $t1, 4($t0)\n sw $t1, 0x14($t0)\n sw $t1, 0x24($t0)\n"
             " li $t1, 0x7ff\n li $t0, 0x1f801074\n sw $t1, 0($t0)\nx: b x",
    "transfer": "li $s1, 0x1f801080\n li $t0, 0xffffffff\n sw $t0, 0x70($s1)\n sw $t0, 0x74($s1)\nx: addiu $t2, $t2, 0x7331\n andi $t1, $t2, 0x7c\n addu $t1, $t1, $s1\n sw $t0, 0($t1)\n sll $t3, $t2, 5\n subu $t0, $t0, $t3\n b x",
    "nowhere": "li $t0, 0xbfc00000\n jr $t0",
    "odd": "li $t0, 0x80010003\n jr $t0",
    "itself": "x: jalr $ra\n b x",
    "sound": "li $s0, 0x1f801c00\nx: sll $t1, $t0, 5\n subu $t0, $t1, $t0\n addiu $t0, $t0, 0x735\n srl $t1, $t0, 13\n andi $t1, $t1, 0x3fe\n addu $t1, $t1, $s0\n sh $t0, 0($t1)\n b x",
    "calls": "li $s1, 0\n li $s2, 0xa0\nx: li $t4, 0x41c64e6d\n multu $s1, $t4\n mflo $s1\n addiu $s1, $s1, 0x3039\n srl $t1, $s1, 9\n andi $t1, $t1, 127\n srl $t3, $s1, 20\n andi $t3, $t3, 0x30\n andi $t4, $t3, 0x10\n srl $t2, $t3, 1\n and $t3, $t3, $t2\n"
             " addu $t2, $s2, $t4\n move $a0, $s1\n sll $a1, $s1, 7\n srl $a2, $s1, 3\n li $t5, 6\n beq $t1, $t5, x\n la $ra, x\n jr $t2",
    "recursion": "x: jal x",
    "exception": "x: syscall\n break\n rfe\n li $t0, 0x401\n mtc0 $t0, 12\n sw $zero, 0x80($zero)\n syscall\n b x",
    "isolated": "li $t0, 0x10000\n mtc0 $t0, 12\n li $t1, 0x80000000\nx: sw $t1, 0($t1)\n b. x\n addiu $t1, $t1, 4",
}


def hostile(name):
    """Programs that try to hang or to leave their memory. Any sound is fine."""
    path = song(f"hostile_{name}.psf", HOSTILE[name], "length=2\nfade=0")
    fuzz(path, 1)
    run = subprocess.run([SAN, "stress", str(path), "2"], capture_output=True, text=True, timeout=50)
    check(run.returncode == 0, run.stderr[-1500:])


def damaged(part):
    """Damaged programs in a sound container."""
    path = driver_song(f"damaged{part}.psf", "length=1\nfade=0")
    program = zlib.decompress(path.read_bytes()[16:].split(b"[TAG]")[0])
    rnd = np.random.RandomState(part)
    for k in range(8):
        bad = bytearray(program)
        if part == 1:
            bad[2048:] = rnd.randint(0, 256, len(bad) - 2048, "u1").tobytes()
        for _ in range(int(rnd.choice((1, 4, 30)))):
            bad[rnd.randint(8 if k & 1 else 2048, 2048 + 900)] = rnd.randint(256)
        path = WORK / f"damaged{part}_{k}.psf"
        path.write_bytes(psf(bytes(bad), "length=1\nfade=0"))
        run = subprocess.run([SAN, "stress", str(path), "1"], capture_output=True, text=True, timeout=50)
        check(run.returncode in (0, 2), f"{path.name}: {run.stderr[-1500:]}")


def container():
    fuzz(song("fuzz.psf", "x: b x", "title=a\nlength=1\nfade=0"), 60, 400)


def cases():
    return [("voices", voices), ("envelopes", envelopes), ("sweeps", sweeps), ("noise", noises), ("modulation", modulation),
            *[(f"reverb {n}", partial(reverb, n)) for n in ROOMS], ("processor", processor), ("calls", calls), ("interrupts", interrupts),
            ("pictures", pictures), ("libraries", libraries), ("tags", labels), ("volume and fade", loudness), ("fuzz", container),
            *[(f"seeking {n}", partial(seeking, n)) for n in ("driver", "32", "1024", "crowded")],
            *[(f"hostile {n}", partial(hostile, n)) for n in HOSTILE], *[(f"damaged {k}", partial(damaged, k)) for k in range(3)]]
