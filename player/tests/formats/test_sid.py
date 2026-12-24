"""PSID and RSID. The chip runs against a slow model that does every clock, the
processor against a plain model in Python, and small programs of our own play
through the whole decoder."""
import fcntl
import os
import random
import struct
import subprocess
from functools import partial
from pathlib import Path

import numpy as np

import test_stream
from common import HERE, SAMPLES, WORK, check, decode, fuzz, info, stress
from test_gme import SCALE, asm, fails, pitch, play, program, save, scale, song

RATE = 47605
PAL, NTSC = 985248, 1022727
SOURCES = HERE.resolve().parents[1] / "formats.twl"


def build(name, text, *more):
    """A C program around files of the decoder, made once."""
    out, main = WORK / f"sid_{name}", WORK / f"sid_{name}.c"
    with open(WORK / f"sid_{name}.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        watch = [*(SOURCES / "sid").iterdir(), Path(__file__).resolve()]
        if not out.exists() or any(p.stat().st_mtime > out.stat().st_mtime for p in watch):
            main.write_text(text)
            run = subprocess.run(["gcc", "-O2", "-g", "-w", "-fwrapv", "-fsanitize=undefined,address", f"-I{SOURCES}/sid", f"-I{SOURCES}/common",
                                  f"-I{SOURCES.parent}/engine", str(main), *(str(SOURCES / "sid" / m) for m in more), "-lm", "-o", str(out)],
                                 capture_output=True, text=True)
            check(run.returncode == 0, run.stderr[:1500])
    return out


# --- The chip against a slow one --------------------------------------------------------

# usage: LOG 6581|8580 SECONDS [OUT]. LOG has lines of "clock register value". Compares the
# accumulators, noise registers and envelopes at random clocks. OUT.ref gets the voices of the
# slow chip at every clock, OUT.bus those of chip.c at every frame: past the filter, into it.
CHIP = r"""
#include <stdio.h>
#include <stdlib.h>
#include "chip.c"

enum { RATE = 47605, CLOCK = 985248 };
typedef struct {
    uint32_t acc, lfsr, freq, pw, rate, test;
    int control, ad, sr, env, state, expo, period, frozen, left;
    double held;
} slow_t;
static slow_t v[3];
static int into, off;
static const int rates[16] = {9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251};
static model_t model;

static int noise8(uint32_t r)
{
    static const int tap[8] = {20, 18, 14, 11, 9, 5, 2, 0};
    int n = 0;
    for (int i = 0; i < 8; i++) n = n << 1 | (r >> tap[i] & 1);
    return n;
}

static double code(int c) { return level_of(model.tri_shift == 31, c); }

static double wave_of(int i)
{
    slow_t *s = v + i, *from = v + (i + 2) % 3;
    int w = s->control >> 4, acc = s->acc >> 12, up = s->control & 8 || acc >= s->pw;
    int turn = (s->control & 4) && !(w & 2) && from->acc >> 23, sign = (acc ^ (turn ? 0x800 : 0)) & 0x800;
    // The triangle keeps one more bit of the accumulator.
    int fold = s->acc >> 11 & 1, tri = ((sign ? ~acc << 1 : acc << 1) & 0xffe) | (sign ? !fold : fold);
    switch (w)
    {
    case 0: return s->left > 0 ? s->held : model.low;
    case 1: return code(tri);
    case 2: return code(acc);
    case 4: return up ? model.high : model.low;
    case 8: return code(noise8(s->lfsr) << 4);
    case 3: return model.mixed[0][acc] * 65536.0;
    case 5: return up ? model.mixed[1][acc ^ (turn ? 0x800 : 0)] * 65536.0 : model.low;
    case 6: return up ? model.mixed[2][acc] * 65536.0 : model.low;
    case 7: return up ? model.mixed[0][acc] * 65536.0 : model.low;
    }
    return model.low;
}

static void slow_write(int reg, int val)
{
    if (reg == 23) into = val & 7;
    if (reg == 24) off = val >> 7;
    if (reg > 20) return;
    slow_t *s = v + reg / 7;
    switch (reg % 7)
    {
    case 0: s->freq = (s->freq & 0xff00) | val; break;
    case 1: s->freq = (s->freq & 255) | val << 8; break;
    case 2: s->pw = (s->pw & 0xf00) | val; break;
    case 3: s->pw = (s->pw & 255) | (val & 15) << 8; break;
    case 4:
    {
        double was = wave_of(reg / 7);
        int change = s->control ^ val;
        if (change & 1) { s->state = val & 1 ? 0 : 2; if (val & 1) s->frozen = 0; }
        if (change & val & 8) s->test = 0;
        if (change & s->control & 8)
        {
            if (s->test > 0x8000) s->lfsr = 0x7fffff;
            s->lfsr = (s->lfsr << 1 | (~s->lfsr >> 17 & 1)) & 0x7fffff;
        }
        if (s->control >> 4 && !(val >> 4)) s->held = was, s->left = model.tri_shift == 31 ? 1000000 : 50000;
        if (change & 8) s->acc = 0;
        s->control = val;
        break;
    }
    case 5: s->ad = val; break;
    case 6: s->sr = val; break;
    }
}

static void slow_envelope(slow_t *s)
{
    if (s->state && ++s->expo != s->period) return;
    s->expo = 0;
    if (s->frozen) return;
    if (!s->state) { s->env = (s->env + 1) & 255; if (s->env == 255) s->state = 1; }
    else if (s->state == 2 || s->env != (s->sr >> 4) * 17) s->env = (s->env - 1) & 255;
    switch (s->env)
    {
    case 255: s->period = 1; break;
    case 93: s->period = 2; break;
    case 54: s->period = 4; break;
    case 26: s->period = 8; break;
    case 14: s->period = 16; break;
    case 6: s->period = 30; break;
    case 0: s->period = 1; s->frozen = 1; break;
    }
}

static void slow_clock(void)
{
    int rise[3];
    for (int i = 0; i < 3; i++)
    {
        slow_t *s = v + i;
        uint32_t was = s->acc;
        s->acc = s->control & 8 ? 0 : (s->acc + s->freq) & 0xffffff;
        s->test++;
        rise[i] = !(was >> 23) && s->acc >> 23;
        if (!(was >> 19 & 1) && s->acc >> 19 & 1)
        {
            s->lfsr = (s->lfsr << 1 | ((s->lfsr >> 22 ^ s->lfsr >> 17) & 1)) & 0x7fffff;
            if (s->control >> 4 > 8) s->lfsr &= ~TAPS;
        }
        if (s->left) s->left--;
        // The counter meets its period only by being equal: that is the delay bug.
        if (++s->rate == rates[s->state == 0 ? s->ad >> 4 : s->state == 1 ? s->ad & 15 : s->sr & 15]) s->rate = 0, slow_envelope(s);
        else if (s->rate == 0x7fff) s->rate = 0;
    }
    for (int i = 0; i < 3; i++) if (v[i].control & 2 && rise[(i + 2) % 3]) v[i].acc = 0;
}

int main(int argc, char **argv)
{
    bool newer = argv[2][0] == '8';
    int seconds = atoi(argv[3]), bad = 0, looks = 0;
    static int16_t tables[MODEL_TABLES] __attribute__((aligned(4)));
    model_init(&model, newer, RATE, tables);
    static chip_t chip;
    static analog_t analog;
    static beat_t beat;
    sid_t sid = {&chip, &analog, &model, &beat};
    sid_reset(&chip, newer);
    sid_clear(&sid);
    beat.scale = ((uint64_t)RATE << 36) / CLOCK, beat.clocks = ((uint64_t)CLOCK << 24) / RATE, beat.sound = true;
    for (int i = 0; i < 3; i++) v[i] = (slow_t){.lfsr = 0x7fffff, .state = 2, .frozen = 1, .period = 1};
    static struct { uint32_t t; int reg, val; } w[1 << 20];
    int n = 0, at = 0;
    FILE *f = fopen(argv[1], "r"), *slow = NULL, *fast = NULL;
    while (n < 1 << 20 && fscanf(f, "%u %d %d", &w[n].t, &w[n].reg, &w[n].val) == 3) n++;
    fclose(f);
    char name[512];
    if (argc > 4)
    {
        snprintf(name, 512, "%s.ref", argv[4]), slow = fopen(name, "wb");
        snprintf(name, 512, "%s.bus", argv[4]), fast = fopen(name, "wb");
    }
    uint32_t now = 0, base = 0, rest = 0, tail = 0, end = seconds * CLOCK, seed = 1, look = 100;
    for (int block = 0; base < end; block++)
    {
        // Blocks as sid.c makes them, with a program that stops up to 11 clocks late.
        beat.start = now;
        beat.offset = ((uint64_t)(now - base + 1) * beat.scale >> 16) - rest * (beat.scale >> 16) / RATE;
        if (block && first(beat.offset) != first(tail)) beat.offset = tail;
        uint32_t total = rest + BLOCK * CLOCK;
        base += total / RATE, rest = total % RATE;
        for (uint32_t stop = base + (seed >> 20) % 12; now < stop; now++)
        {
            for (; at < n && w[at].t <= now; at++) sid_write(&sid, now, w[at].reg, w[at].val), slow_write(w[at].reg, w[at].val);
            if (now == look)
            {
                seed = seed * 1664525 + 1013904223, looks++;
                look = now + 1 + (seed >> 16) % 3000;
                run_all(&sid, now);
                for (int i = 0; i < 3; i++)
                {
                    voice_t *q = chip.voice + i;
                    if (q->phase == v[i].acc << 8 && q->lfsr == v[i].lfsr && q->env == v[i].env) continue;
                    if (bad++ < 3) printf("voice %d clock %u: %06x %06x %d, not %06x %06x %d\n", i, now, q->phase >> 8, q->lfsr, q->env,
                                          v[i].acc, v[i].lfsr, v[i].env);
                }
            }
            if (slow)
            {
                float out[2] = {0, 0};
                for (int i = 0; i < 3; i++)
                {
                    float level = wave_of(i) / 65536 * model.gain[v[i].env];
                    if (into >> i & 1) out[1] += level;
                    else if (i < 2 || !off) out[0] += level;
                }
                fwrite(out, 4, 2, slow);
            }
            slow_clock();
        }
        sid_run(&sid, now);
        tail = frames(&beat, now) - (BLOCK << TIME);
        if (fast) for (int i = 0; i < BLOCK; i++) { float out[2] = {analog.bus[0][i], analog.bus[1][i]}; fwrite(out, 4, 2, fast); }
        static int32_t out[BLOCK];
        sid_output(&sid, out);
        seed = seed * 1664525 + 1013904223;
    }
    if (slow) fclose(slow), fclose(fast);
    printf("looks=%d bad=%d\n", looks, bad);
    return bad != 0;
}
"""


def voice_ratio(out, seconds):
    """How far the difference lies below the sound, up to 14 kHz, for both ways through the chip."""
    slow = np.fromfile(f"{out}.ref", "<f4").reshape(-1, 2)[:seconds * PAL]
    fast = np.fromfile(f"{out}.bus", "<f4").reshape(-1, 2)[8:8 + seconds * RATE]       # 8 frames late
    n, best = 14000 * seconds, []
    f = np.arange(n) / seconds

    def spectrum(x):
        x = np.pad(x.astype("f8"), (0, max(0, seconds * RATE - len(x))))
        t = np.arange(len(x)) / len(x)
        return np.fft.rfft(x * np.minimum(1, np.minimum(t, t[::-1]) / 0.02))[:n] / len(x)
    for k in range(2):
        # Every value holds for a clock, and is drawn one late.
        x = spectrum(slow[:, k]) * np.exp(-3j * np.pi * f / PAL) * np.sinc(f / PAL)
        power = np.sum(abs(x) ** 2)
        if power > 1 / PAL:
            best.append(10 * np.log10(power / np.sum(abs(x - spectrum(fast[:, k])) ** 2)))
    return min(best) if best else None


def against(name, writes, least=None, seconds=1):
    """Both models: the state is the same at every look, and the sound within least dB."""
    slow, lows = build("chip", CHIP, "tables.c"), []
    log = WORK / f"sid-{name}.log"
    log.write_text("".join("%d %d %d\n" % w for w in sorted(writes, key=lambda w: w[0])))
    for kind in ("6581", "8580"):
        out = WORK / f"sid-{name}-{kind}"
        run = subprocess.run([str(slow), str(log), kind, str(seconds), *([str(out)] if least else [])], capture_output=True, text=True)
        check(run.returncode == 0 and "bad=0" in run.stdout, f"{name} {kind}: {run.stdout[-500:]} {run.stderr[-500:]}")
        if least:
            got = voice_ratio(out, seconds)
            for k in ("ref", "bus"):
                Path(f"{out}.{k}").unlink()
            check(got is not None and got > least, f"{name} {kind}: {got} dB, expected {least}")
            lows.append(got)
    return min(lows) if lows else 0


def tone(voice, freq, control, pw=2048, ad=0, sr=0xf0, at=0):
    f = round(freq * 2 ** 24 / PAL)
    return [(at, voice * 7 + r, v & 255) for r, v in ((0, f), (1, f >> 8), (2, pw), (3, pw >> 8), (5, ad), (6, sr), (4, control))]


def chip_waves():
    low = min(against(name, tone(0, freq, control, pw), least) for name, freq, control, pw, least in (
        ("tri", 440, 17, 0, 33), ("saw", 440, 33, 0, 33), ("sawhigh", 3000, 33, 0, 33), ("pulse", 440, 65, 2048, 33),
        ("thin", 1234, 65, 100, 33), ("noise", 440, 129, 0, 33), ("noisehigh", 3848, 129, 0, 31)))
    mixed = min(against(name, tone(0, 440, control), 17) for name, control in (("trisaw", 49), ("pultri", 81), ("pulsaw", 97), ("allthree", 113)))
    return f"single {low:.0f} dB, combined {mixed:.0f} dB"


def chip_links():
    third = tone(2, 200, 0)
    low = min(against("sync", tone(0, 700, 35) + third, 34), against("ring", tone(0, 700, 21) + third, 34),
              against("syncring", tone(0, 700, 23) + tone(2, 290, 17), 34), against("syncpulse", tone(1, 1500, 67) + tone(0, 330, 17), 34),
              against("route", tone(0, 440, 65) + tone(1, 550, 33) + tone(2, 660, 17) + [(k * 50000, 23, k & 7) for k in range(1, 19)], 34))
    return f"{low:.0f} dB"


def chip_envelopes():
    against("adsr", tone(0, 440, 65, ad=0x22, sr=0x84) + [(300000, 4, 64)], 34)
    writes = []
    # Slow release, then a fast attack: the counter has to go all the way round.
    for k in range(12):
        writes += [(k * 80000 + 500, 5, 0x00), (k * 80000 + 500, 6, 0xff), (k * 80000 + 501, 4, 65), (k * 80000 + 40000, 4, 64),
                   (k * 80000 + 40000 + 137 * k, 6, 0xf0 | k)]
    against("delay", tone(1, 300, 17, ad=0x59, sr=0x5a) + writes)
    for k in range(16):
        against(f"rate{k}", tone(0, 440, 65, ad=k * 17, sr=0x50 | k) + tone(1, 330, 33, ad=k << 4 | 15 - k, sr=0xa0 | k) +
                [(700000 + 1000 * k, 4, 64), (800000, 11, 32)], seconds=2 if k < 12 else 3)
    return "ok"


def noise_log(seed, seconds, wild):
    """Writes without any sense. wild: also at any distance and with any value."""
    r, out, t = random.Random(seed), [], 0
    while t < seconds * PAL:
        t += r.choice((3, 8, 40, 700, 5000, 19656, 60000)) if wild else r.choice((8, 700, 19656, 60000))
        reg, value = r.randrange(25), r.randrange(256)
        if reg % 7 == 4 and not wild:
            value = r.choice((16, 17, 32, 33, 64, 65, 128, 129, 21, 19, 35, 67, 8, 9))
        out.append((t, reg, value))
    return out


def chip_random(first):
    low = min(against(f"rnd{i}", noise_log(i, 1, False), 25) for i in range(first, first + 4))
    for i in range(first, first + 6):
        against(f"wild{i}", noise_log(100 + i, 3, True), seconds=3)
    return f"{low:.0f} dB"


# --- The processor ------------------------------------------------------------------------

# usage: VECTORS OUT. In: 64 KiB of memory, then vectors of pc, a, x, y, s, p, clocks. All of the
# memory is RAM. Out: the registers after them, clocks, and up to 12 changed cells.
CPU = r"""
#include <stdio.h>
#include "c64.c"
void sid_write(const sid_t *s, uint32_t t, unsigned r, unsigned v) {}
unsigned sid_read(const sid_t *s, uint32_t t, unsigned r) { return 0; }
static uint8_t room[sizeof(c64_t) + 256], clean[0x10000];
typedef struct { uint16_t pc; uint8_t a, x, y, s, p, clocks; } regs_t;
int main(int argc, char **argv)
{
    c64_t *m = c64_place(room);
    FILE *f = fopen(argv[1], "rb"), *o = fopen(argv[2], "wb");
    if (fread(clean, 1, sizeof(clean), f) != sizeof(clean)) return 1;
    m->port_dir = 7;
    banks(m, 0);
    memcpy(m->ram, clean, sizeof(clean));
    for (regs_t r; fread(&r, 8, 1, f) == 1;)
    {
        m->pc = r.pc, m->a = r.a, m->x = r.x, m->y = r.y, m->s = r.s, m->p = r.p;
        m->now = 1000, m->limit = 1000 + r.clocks, m->jam = m->idle = false, m->loop_pc = 0;
        cpu(m);
        struct { regs_t r; uint32_t cell[12]; } out = {{m->pc, m->a, m->x, m->y, m->s, m->p, m->now - 1000}};
        int n = 0;
        for (int i = 0; i < 0x10000; i += 256)
        {
            if (!memcmp(m->ram + i, clean + i, 256)) continue;
            for (int k = i; k < i + 256; k++) if (m->ram[k] != clean[k])
            {
                if (n < 12) out.cell[n++] = k << 8 | m->ram[k];
                m->ram[k] = clean[k];
            }
        }
        fwrite(&out, sizeof(out), 1, o);
    }
    return fclose(o);
}
"""

NAMES = """BRK ORA JAM SLO NOP ORA ASL SLO PHP ORA ASL ANC NOP ORA ASL SLO BPL ORA JAM SLO NOP ORA ASL SLO CLC ORA NOP SLO NOP ORA ASL SLO
JSR AND JAM RLA BIT AND ROL RLA PLP AND ROL ANC BIT AND ROL RLA BMI AND JAM RLA NOP AND ROL RLA SEC AND NOP RLA NOP AND ROL RLA
RTI EOR JAM SRE NOP EOR LSR SRE PHA EOR LSR ALR JMP EOR LSR SRE BVC EOR JAM SRE NOP EOR LSR SRE CLI EOR NOP SRE NOP EOR LSR SRE
RTS ADC JAM RRA NOP ADC ROR RRA PLA ADC ROR ARR JMP ADC ROR RRA BVS ADC JAM RRA NOP ADC ROR RRA SEI ADC NOP RRA NOP ADC ROR RRA
NOP STA NOP SAX STY STA STX SAX DEY NOP TXA ANE STY STA STX SAX BCC STA JAM SHA STY STA STX SAX TYA STA TXS TAS SHY STA SHX SHA
LDY LDA LDX LAX LDY LDA LDX LAX TAY LDA TAX LXA LDY LDA LDX LAX BCS LDA JAM LAX LDY LDA LDX LAX CLV LDA TSX LAS LDY LDA LDX LAX
CPY CMP NOP DCP CPY CMP DEC DCP INY CMP DEX SBX CPY CMP DEC DCP BNE CMP JAM DCP NOP CMP DEC DCP CLD CMP NOP DCP NOP CMP DEC DCP
CPX SBC NOP ISC CPX SBC INC ISC INX SBC NOP SBC CPX SBC INC ISC BEQ SBC JAM ISC NOP SBC INC ISC SED SBC NOP ISC NOP SBC INC ISC""".split()
MODES = ["imp", "izx", "imm", "izx", "zp", "zp", "zp", "zp", "imp", "imm", "imp", "imm", "abs", "abs", "abs", "abs",
         "rel", "izy", "imp", "izy", "zpx", "zpx", "zpx", "zpx", "imp", "aby", "imp", "aby", "abx", "abx", "abx", "abx"]
CHANGES = {"ASL", "ROL", "LSR", "ROR", "INC", "DEC", "SLO", "RLA", "SRE", "RRA", "ISC", "DCP"}
STORES = {"STA", "STX", "STY", "SAX", "SHA", "SHX", "SHY", "TAS"}


class Skip(Exception):
    """The vector does something that is not in the model: a jam, or the port at 0 and 1."""


class Model:
    """A 6510 as its descriptions have it, one instruction at a time."""

    def __init__(self, memory, pc, a, x, y, s, p):
        self.memory, self.cells = memory, {}
        self.pc, self.a, self.x, self.y, self.s, self.p, self.clocks = pc, a, x, y, s, p, 0

    def read(self, at):
        if at < 2 or at > 0xffff:
            raise Skip
        return self.cells.get(at, self.memory[at])

    def write(self, at, value):
        if at < 2:
            raise Skip
        self.cells[at] = value & 255

    def flag(self, bit, on):
        self.p = self.p | bit if on else self.p & ~bit

    def nz(self, value):
        self.flag(128, value & 128)
        self.flag(2, not value & 255)
        return value & 255

    def push(self, value):
        self.write(0x100 | self.s, value)
        self.s = self.s - 1 & 255

    def pull(self):
        self.s = self.s + 1 & 255
        return self.read(0x100 | self.s)

    def compare(self, r, m):
        self.flag(1, r >= m)
        self.nz(r - m)

    def adc(self, m):
        c, a = self.p & 1, self.a
        if not self.p & 8:
            r = a + m + c
            self.flag(64, ~(a ^ m) & (a ^ r) & 128)
            self.flag(1, r > 255)
            self.a = self.nz(r)
            return
        lo = (a & 15) + (m & 15) + c
        if lo > 9:
            lo = (lo + 6 & 15) + 16
        r = (a & 0xf0) + (m & 0xf0) + lo
        self.flag(2, not a + m + c & 255)
        self.flag(128, r & 128)
        self.flag(64, ~(a ^ m) & (a ^ r) & 128)
        if r > 0x9f:
            r += 0x60
        self.flag(1, r > 255)
        self.a = r & 255

    def sbc(self, m):
        c, a = self.p & 1, self.a
        r = a - m - 1 + c
        self.flag(64, (a ^ m) & (a ^ r) & 128)
        self.flag(1, r >= 0)
        self.nz(r)
        if self.p & 8:
            lo, hi = (a & 15) - (m & 15) - 1 + c, (a >> 4) - (m >> 4)
            if lo < 0:
                lo, hi = lo - 6, hi - 1
            if hi < 0:
                hi -= 6
            r = (hi & 15) << 4 | lo & 15
        self.a = r & 255

    def shift(self, name, m):
        c = self.p & 1
        self.flag(1, m & (128 if name in ("ASL", "ROL") else 1))
        return self.nz({"ASL": m << 1, "ROL": m << 1 | c, "LSR": m >> 1, "ROR": m >> 1 | c << 7}[name])

    def step(self):
        op = self.read(self.pc)
        name, mode = NAMES[op], MODES[op & 31]
        if name == "JAM":
            raise Skip
        if op in (0x96, 0x97, 0xb6, 0xb7):
            mode = "zpy"
        elif op in (0x9e, 0x9f, 0xbe, 0xbf):
            mode = "aby"
        elif op in (0x80, 0xa0, 0xc0, 0xe0):
            mode = "imm"
        elif name in ("BRK", "JSR", "RTI", "RTS"):
            mode = "imp"
        self.pc += 1
        size = {"imp": 0, "abs": 2, "abx": 2, "aby": 2}.get(mode, 1)
        word = sum(self.read(self.pc + i) << 8 * i for i in range(size))
        self.pc += size
        at, high, crossed = word, word >> 8, False

        def pointer(z):
            return self.read(z & 255) | self.read(z + 1 & 255) << 8
        if mode == "imm":
            at = self.pc - 1
        elif mode in ("zpx", "zpy"):
            at = word + (self.x if mode == "zpx" else self.y) & 255
        elif mode == "izx":
            at = pointer(word + self.x)
        elif mode in ("izy", "abx", "aby"):
            base = pointer(word) if mode == "izy" else word
            at = base + (self.x if mode == "abx" else self.y)
            high, crossed = base >> 8, at >> 8 != base >> 8
            at &= 0xffff
        clocks = {"imp": 2, "imm": 2, "rel": 2, "zp": 3, "izx": 6, "izy": 5}.get(mode, 4)
        indexed = mode in ("izy", "abx", "aby")
        if name in CHANGES and mode != "imp":
            clocks += 2 + indexed
        else:
            clocks += 1 if indexed and name in STORES else crossed
        self.clocks += clocks
        self.work(op, name, mode, at, high, crossed)

    def work(self, op, name, mode, at, high, crossed):
        def jump(to):
            self.pc = to
        if name in STORES:
            value = {"STA": self.a, "STX": self.x, "STY": self.y, "SHX": self.x, "SHY": self.y}.get(name, self.a & self.x)
            if name == "TAS":
                self.s = value
            if name in ("SHA", "SHX", "SHY", "TAS"):
                value &= high + 1
                if crossed:
                    at = at & 255 | value << 8
            self.write(at, value)
        elif name in CHANGES and mode != "imp":
            m = self.read(at)
            first = {"SLO": "ASL", "RLA": "ROL", "SRE": "LSR", "RRA": "ROR", "ISC": "INC", "DCP": "DEC"}.get(name, name)
            m = self.nz(m + 1) if first == "INC" else self.nz(m - 1) if first == "DEC" else self.shift(first, m)
            self.write(at, m)
            if name == "SLO":
                self.a = self.nz(self.a | m)
            elif name == "RLA":
                self.a = self.nz(self.a & m)
            elif name == "SRE":
                self.a = self.nz(self.a ^ m)
            elif name == "RRA":
                self.adc(m)
            elif name == "ISC":
                self.sbc(m)
            elif name == "DCP":
                self.compare(self.a, m)
        elif name in CHANGES:
            self.a = self.shift(name, self.a)
        elif mode == "rel":
            bit = (128, 64, 1, 2)[op >> 6]
            if bool(self.p & bit) == bool(op & 32):
                to = self.pc + (at ^ 128) - 128 & 0xffff
                self.clocks += 1 + (to >> 8 != self.pc >> 8)
                self.pc = to
        elif name == "NOP":
            if mode != "imp":
                self.read(at)
        elif mode != "imp" and name != "JMP":
            m = self.read(at)
            if name in ("LDA", "LDX", "LDY", "LAX"):
                self.nz(m)
                if name in ("LDA", "LAX"):
                    self.a = m
                if name in ("LDX", "LAX"):
                    self.x = m
                if name == "LDY":
                    self.y = m
            elif name in ("ORA", "AND", "EOR"):
                self.a = self.nz({"ORA": self.a | m, "AND": self.a & m, "EOR": self.a ^ m}[name])
            elif name == "ADC":
                self.adc(m)
            elif name == "SBC":
                self.sbc(m)
            elif name in ("CMP", "CPX", "CPY"):
                self.compare({"CMP": self.a, "CPX": self.x, "CPY": self.y}[name], m)
            elif name == "BIT":
                self.p = self.p & 0x3d | m & 0xc0 | (0 if self.a & m else 2)
            elif name == "ANC":
                self.a = self.nz(self.a & m)
                self.flag(1, self.a & 128)
            elif name == "ALR":
                self.a = self.shift("LSR", self.a & m)
            elif name == "ARR":
                m &= self.a
                r = m >> 1 | (self.p & 1) << 7
                self.nz(r)
                self.flag(64, (r ^ r << 1) & 64)
                if self.p & 8:
                    if (m & 15) + (m & 1) > 5:
                        r = r & 0xf0 | r + 6 & 15
                    self.flag(1, (m & 0xf0) + (m & 0x10) > 0x50)
                    if self.p & 1:
                        r = r + 0x60 & 255
                else:
                    self.flag(1, r & 64)
                self.a = r
            elif name == "ANE":
                self.a = self.nz((self.a | 0xee) & self.x & m)
            elif name == "LXA":
                self.a = self.x = self.nz((self.a | 0xee) & m)
            elif name == "LAS":
                self.a = self.x = self.s = self.nz(m & self.s)
            elif name == "SBX":
                r = self.a & self.x
                self.compare(r, m)
                self.x = r - m & 255
        elif name == "JMP":
            jump(at if op == 0x4c else self.read(at) | self.read(at & 0xff00 | at + 1 & 255) << 8)
            self.clocks += -1 if op == 0x4c else 1
        elif name == "JSR":
            low = self.read(self.pc)
            self.push(self.pc + 1 >> 8)
            self.push(self.pc + 1)
            jump(low | self.read(self.pc + 1) << 8)
            self.clocks += 4
        elif name == "RTS":
            jump((self.pull() | self.pull() << 8) + 1 & 0xffff)
            self.clocks += 4
        elif name == "RTI":
            self.p = self.pull()
            jump(self.pull() | self.pull() << 8)
            self.clocks += 4
        elif name == "BRK":
            self.push(self.pc + 1 >> 8)
            self.push(self.pc + 1)
            self.push(self.p | 0x30)
            self.p |= 4
            jump(self.read(0xfffe) | self.read(0xffff) << 8)
            self.clocks += 5
        elif name in ("PHA", "PHP"):
            self.push(self.a if name == "PHA" else self.p | 0x30)
            self.clocks += 1
        elif name == "PLA":
            self.a = self.nz(self.pull())
            self.clocks += 2
        elif name == "PLP":
            self.p = self.pull()
            self.clocks += 2
        elif name in ("TAX", "TAY", "TXA", "TYA", "TSX", "TXS"):
            value = getattr(self, name[1].lower())
            setattr(self, name[2].lower(), value if name == "TXS" else self.nz(value))
        elif name in ("INX", "INY", "DEX", "DEY"):
            r = name[2].lower()
            setattr(self, r, self.nz(getattr(self, r) + (1 if name[0] == "I" else -1)))
        else:
            bit = {"CLC": 1, "SEC": 1, "CLI": 4, "SEI": 4, "CLD": 8, "SED": 8, "CLV": 64}[name]
            self.flag(bit, name[0] == "S")


def cpu_vectors(clocks, count, seed):
    """Every opcode in random memory for one instruction, or random code for as many as fit the clocks."""
    rnd = random.Random(seed)
    memory = bytearray(rnd.randbytes(0x10000))
    if clocks > 1:
        # The common instructions more often, and no jams
        memory = bytearray(b if NAMES[b] not in ("JAM", "BRK") and (NAMES[b] in ("LDA", "STA") or rnd.random() < 0.9) else 0xa5 for b in memory)
    places = {op: [i for i in range(0x200, 0xff00) if memory[i] == op] for op in range(256)}
    tests, wants, skipped = [], [], 0
    for i in range(count):
        where = places[i & 255] if clocks == 1 else range(0x200, 0xff00)
        if not where:
            continue
        start = (rnd.choice(where), *(rnd.choice((0, 1, 127, 128, 255, rnd.randrange(256))) for _ in range(4)), rnd.randrange(256))
        m = Model(memory, *start)
        try:
            while m.clocks < clocks:
                m.step()
        except Skip:
            skipped += 1
            continue
        tests.append(struct.pack("<H6B", *start, clocks))
        wants.append((m, start))
    name = WORK / f"sid-cpu-{clocks}-{seed}"
    name.write_bytes(bytes(memory) + b"".join(tests))
    run = subprocess.run([str(build("cpu", CPU)), str(name), f"{name}.out"], capture_output=True, text=True)
    check(run.returncode == 0, run.stderr[-800:])
    out = Path(f"{name}.out").read_bytes()
    check(len(out) == 56 * len(wants), "output")
    for k, (m, start) in enumerate(wants):
        got = struct.unpack_from("<H6B12I", out, 56 * k)
        cells = sorted(a << 8 | v for a, v in m.cells.items() if memory[a] != v)[:12]
        want = (m.pc, m.a, m.x, m.y, m.s, m.p & 0xcf, m.clocks & 255, *cells, *[0] * (12 - len(cells)))
        got = (*got[:5], got[5] & 0xcf, *got[6:])
        check(got == want, f"{NAMES[memory[start[0]]]} {memory[start[0]:start[0] + 3].hex()} from {start}: {got}, expected {want}")
    check(skipped < count / 3, f"{skipped} of {count} skipped")
    return f"{len(wants)} vectors, {skipped} skipped"


# --- Files --------------------------------------------------------------------------------

def player(t):
    """init takes the song in A, play makes the writes of one frame. Uses $FB to $FE."""
    return [":init", 0x0a, 0xaa, 0xbd, t & 255, t >> 8, 0x85, 0xfb, 0xbd, t + 1 & 255, t + 1 >> 8, 0x85, 0xfc, 0x60,
            ":play", 0xa0, 0, 0xb1, 0xfb, 0xc9, 255, 0xf0, "~done", 0xaa, 0xe6, 0xfb, 0xd0, "~loop", 0xe6, 0xfc,
            ":loop", 0xe0, 0, 0xf0, "~done",
            0xa0, 0, 0xb1, 0xfb, 0x85, 0xfd, 0xc8, 0xb1, 0xfb, 0x85, 0xfe, 0xc8, 0xb1, 0xfb, 0xa0, 0, 0x91, 0xfd,
            0x18, 0xa5, 0xfb, 0x69, 3, 0x85, 0xfb, 0xa5, 0xfc, 0x69, 0, 0x85, 0xfc, 0xca, 0x4c, "loop", ":done", 0x60]


def code_with(org, songs, *start):
    """start and the player in front of the songs."""
    def code(t):
        return asm(org, *start, *player(t))
    size, place = program(code, songs)
    data, labels = code(org + size)
    return data + place(org), labels


def text(s):
    return s.encode("cp1252")[:32].ljust(32, b"\0")


def header(kind, version, data, load, init, play_at, songs=1, first=1, speed=0, tags=("Tune", "Somebody", "2025 Nobody"), flags=0, chips=()):
    """flags: 1 player data, 2 PlaySID or BASIC, 4 PAL, 8 NTSC, then two bits for each chip."""
    at = 0x76 if version == 1 else 0x7c
    head = struct.pack(">4sHHHHHHHI", kind, version, at, load, init, play_at, songs, first, speed) + b"".join(map(text, tags))
    if version > 1:
        head += struct.pack(">HBB", flags, 0, 0) + bytes(chips).ljust(2, b"\0")
    return head + data


OLD, NEW = 0x10, 0x20                                           # Models in the flags


def psid(songs, version=2, flags=4 | NEW, org=0x1000, embed=False, setup=(), **more):
    """setup: code that runs before the player's init with A saved."""
    data, labels = code_with(org, songs, ":start", 0x48, *setup, 0x68, 0x4c, "init")
    if embed:
        data = struct.pack("<H", org) + data
    return header(b"PSID", version, data, 0 if embed else org, labels["start"], labels["play"], len(songs), flags=flags, **more)


def rsid(songs, *start, org=0x1000, flags=4 | NEW, **more):
    data, labels = code_with(org, songs, *start)
    return header(b"RSID", 2, struct.pack("<H", org) + data, 0, labels.get("start", org), 0, len(songs), flags=flags, **more)


def poke(address, value):
    return [0xa9, value, 0x8d, address & 255, address >> 8]     # LDA #; STA


def vector(address, label):
    return [0xa9, f"<{label}", 0x8d, address & 255, address >> 8, 0xa9, f">{label}", 0x8d, address + 1 & 255, address + 1 >> 8]


def note(hz, voice=0, control=0x21, pw=2048, clock=PAL, base=0xd400, ad=0, sr=0xf0, volume=15):
    f, at = round(hz * 2 ** 24 / clock), base + 7 * voice
    return [(base + 24, volume), (at, f & 255), (at + 1, f >> 8), (at + 2, pw & 255), (at + 3, pw >> 8), (at + 5, ad), (at + 6, sr), (at + 4, control)]


def scale_at(pcm, fps=PAL / 19656, clock=PAL, step=20, side=0, wrong=0.0004):
    """Checks the notes of scale() and returns their levels."""
    levels = []
    for i, hz in enumerate(SCALE):
        part = pcm[int((1 + i * step + 4) / fps * RATE):int((1 + i * step + step - 2) / fps * RATE), side]
        got = pitch(part)
        check(abs(got / hz - 1) < wrong, f"note {i}: {got:.2f} Hz, expected {hz:.2f}")
        levels.append(float(np.std(part)))
    return levels


def loud(pcm, start, stop):
    return float(np.std(pcm[int(start * RATE):int(stop * RATE), 0]))


def part_of(x, hz):
    """Amplitude of one frequency."""
    t, window = np.arange(len(x)) / RATE, np.hanning(len(x))
    return 2 * abs(np.sum(x * window * np.exp(-2j * np.pi * hz * t))) / np.sum(window)


# --- Music ----------------------------------------------------------------------------------

def pitches():
    lines = []
    for name, control in (("tri", 0x11), ("saw", 0x21), ("pulse", 0x41)):
        for flags, clock, fps in ((4 | NEW, PAL, PAL / 19656), (8 | OLD, NTSC, NTSC / 17095)):
            path = save(f"{name}-{flags}.sid", psid([scale(partial(note, control=control, clock=clock))], flags=flags), "sid")
            levels = scale_at(play(path)[0], fps, clock)
            check(max(levels) < 1.06 * min(levels), f"{name}: levels {min(levels):.0f} to {max(levels):.0f}")
            lines.append(f"{name} {np.mean(levels):.0f}")
    return ", ".join(lines)


def aliases():
    """The steps of a wave are drawn at their true time: little is between the harmonics. The clock of
    the chip itself is as coarse as that."""
    worst = {}
    for control, least in ((0x21, -47), (0x41, -47), (0x17, -39)):
        for hz in (2637, 3520, 3729):
            path = save(f"high-{control}-{hz}.sid", psid([song(200, (1, note(hz, control=control, pw=1000) + note(1000, 2, 0)))]), "sid")
            x = play(path)[0][RATE:RATE + 131072, 0]
            power = np.abs(np.fft.rfft(x * np.blackman(len(x)))) ** 2
            # Sync gives harmonics of the other voice.
            f = round((1000 if control == 0x17 else hz) * 2 ** 24 / PAL) * PAL / 2 ** 24
            rest = power.copy()
            for k in range(int(24000 / f) + 1):
                at = round(k * f * len(x) / RATE)
                rest[max(0, at - 6):at + 7] = 0
            got = 10 * np.log10(np.sum(rest[:16000 * len(x) // RATE]) / np.sum(power))
            check(got < least, f"control {control:#x}, {hz} Hz: {got:.0f} dB")
            worst[control] = max(worst.get(control, -200), got)
    return "saw {:.0f}, pulse {:.0f}, sync {:.0f} dB below 16 kHz".format(*worst.values())


ATTACK = [9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251]


def envelopes():
    """Times until half of an attack and to two levels of the decay, from the clocks of the counter."""
    songs = []
    for k in range(16):
        songs.append(song(2 + ATTACK[k] * 770 // 19656 * 2 + 60, (2, note(3800, control=0x41, ad=k * 17, sr=0x00))))
    path = save("envelope.sid", psid(songs), "sid")
    for k in range(4, 14):
        x = play(path, k + 1)[0][:, 0]
        hop = max(16, ATTACK[k] * 64 * RATE // PAL // 16)
        level = np.sqrt(np.mean(x[:len(x) // hop * hop].reshape(-1, hop) ** 2, 1))
        top = int(np.argmax(level))

        def cross(at, going):
            """In periods of the counter since the start."""
            i = next(i for i in going if (level[i] - at) * (level[i + 1] - at) <= 0)
            return (i + 0.5 + (level[i] - at) / (level[i] - level[i + 1])) * hop / RATE * PAL / ATTACK[k]
        full = level[top] * 255 / 253
        up, down, low = cross(full / 2, range(top)), cross(full * 93 / 255, range(top, len(level) - 1)), cross(full * 26 / 255, range(top, len(level) - 1))
        for got, want in ((down - up, 127.5 + 162), (low - down, 78 + 112)):
            check(abs(got / want - 1) < 0.03, f"rate {k}: {got:.0f} periods, expected {want:.0f}")
    return "times of 10 rates"


def filters():
    """Noise through the filter against noise past it."""
    def curve(kind, cutoff, mode, res=0):
        start = note(3800, control=0x81)
        both = [start + [(0xd417, 0), (0xd418, 15)], start + [(0xd415, cutoff & 7), (0xd416, cutoff >> 3), (0xd417, res << 4 | 1), (0xd418, mode << 4 | 15)]]
        path = save(f"filter-{kind}-{cutoff}-{mode}-{res}.sid", psid([song(500, (1, w)) for w in both], flags=4 | kind), "sid")
        out = []
        for k in range(2):
            x = play(path, k + 1)[0][RATE:RATE + 131072 * 3, 0]
            out.append(sum(np.abs(np.fft.rfft(x[i:i + 4096] * np.hanning(4096))) ** 2 for i in range(0, len(x) - 4096, 2048)))
        return 10 * np.log10(out[1] / out[0])
    f = np.arange(2049) * RATE / 4096

    def at(c, hz):
        return float(np.mean(c[abs(f / hz - 1) < 0.08]))

    def slope(hz, a, b):
        """dB between two frequencies of the low-pass, whose steps in time bend them a little."""
        gain = [1 + (np.tan(np.pi * x / RATE) / np.tan(np.pi * hz / RATE)) ** 4 for x in (a, b)]
        return 10 * np.log10(gain[1] / gain[0])
    said = []
    for cutoff in (200, 500, 1000):
        hz = 30 + cutoff * 12500 / 2048
        low, high, band = curve(NEW, cutoff, 1), curve(NEW, cutoff, 4), curve(NEW, cutoff, 2, 15)
        for name, got, want in (("low", at(low, hz / 4) - at(low, hz), 3), ("high", at(high, min(hz * 4, 15000)) - at(high, hz), 3),
                                ("low slope", at(low, hz * 1.5) - at(low, hz * 2.5), slope(hz, hz * 1.5, hz * 2.5)), ("high slope", at(high, hz / 2) - at(high, hz / 4), 11.5)):
            check(abs(got - want) < 1.8, f"8580 {cutoff}: {name} {got:.1f} dB, expected {want}")
        peak = f[4 + np.argmax(np.convolve(band, np.ones(5) / 5, "same")[4:1400])]
        check(abs(peak / hz - 1) < 0.08, f"8580 {cutoff}: band at {peak:.0f} Hz, expected {hz:.0f}")
        said.append(f"{peak:.0f}")
    last = 0
    for cutoff in (300, 900, 1200, 1500, 1900):                 # The older chip: slow at first, then steep
        band = curve(OLD, cutoff, 2, 15)
        peak = f[4 + np.argmax(np.convolve(band, np.ones(5) / 5, "same")[4:1400])]
        check(peak > last or cutoff == 300, f"6581 {cutoff}: band at {peak:.0f} Hz after {last:.0f}")
        last = peak
        said.append(f"{peak:.0f}")
    return " ".join(said) + " Hz"


def digis():
    """A sine of 32 samples through the volume register, then through the width of a pulse, by the NMI."""
    clocks = 124
    said = []
    for kind in (OLD, NEW):
        org, wave = 0x1000, [round(7.5 + 7.5 * np.sin(2 * np.pi * i / 32)) for i in range(256)]
        start = [":start", 0x78, *poke(1, 0x35), *vector(0xfffa, "nmi"), *poke(0xd405, 0), *poke(0xd406, 0xf0), *poke(0xd404, 0x49),
                 *poke(0xdd0d, 0x7f), *poke(0xdd04, clocks - 1), *poke(0xdd05, 0), *poke(0xdd0d, 0x81), *poke(0xdd0e, 0x11), ":wait", 0x4c, "wait",
                 ":nmi", 0x48, 0x8a, 0x48, 0xa6, 0xfa, 0xe6, 0xfa]                     # PHA; TXA; PHA; LDX $FA; INC $FA
        ends = [0xad, 0x0d, 0xdd, 0x68, 0xaa, 0x68, 0x40]                              # LDA $DD0D; PLA; TAX; PLA; RTI
        for way in ("volume", "width"):
            body = [0xbd, 0, 0x20, 0x8d, 0x18, 0xd4] if way == "volume" else \
                [0xbd, 0, 0x20, 0x8d, 0x02, 0xd4, 0xbd, 0, 0x21, 0x8d, 0x03, 0xd4, 0xa9, 0x49, 0x8d, 0x04, 0xd4, 0xa9, 0x41, 0x8d, 0x04, 0xd4]
            table = bytes(wave) if way == "volume" else bytes(v * 100 + 200 & 255 for v in wave) + bytes(v * 100 + 200 >> 8 for v in wave)
            extra = [] if way == "volume" else [*poke(0xd400, 255), *poke(0xd401, 255), *poke(0xd418, 15)]
            code = asm(org, start[0], *extra, *start[1:], *body, *ends)[0].ljust(0x1000, b"\0") + table
            path = save(f"digi-{way}-{kind}.sid", header(b"RSID", 2, struct.pack("<H", org) + code, 0, org, 0, flags=4 | kind), "sid")
            x = play(path)[0][RATE:3 * RATE, 0]
            hz = PAL / clocks / 32
            check(abs(pitch(x) / hz - 1) < 0.0005, f"{way} {kind}: {pitch(x):.2f} Hz, expected {hz:.2f}")
            level, rest = part_of(x, hz), max(part_of(x, k * hz) for k in range(2, 12))
            check(level > (4 if kind == OLD or way == "width" else 0.4) * 256 and rest < 0.12 * level, f"{way} {kind}: level {level:.0f}, harmonic {rest:.0f}")
            said.append(f"{way} {level:.0f}")
    return ", ".join(said)


# --- Calls and interrupts ----------------------------------------------------------------------

def ticks(count=1200):
    """Every call turns the level of a standing pulse over: half of the rate of the calls can be heard."""
    return song(count, (0, note(100, control=0x49)), *((i, [(0xd418, 15 if i & 1 else 5)]) for i in range(1, count)))


def rate_of(path, number=0):
    x = play(path, number)[0][RATE:RATE * 4, 0]
    n = 1 << 20
    power = np.abs(np.fft.rfft((x - x.mean()) * np.hanning(len(x)), n))
    power[:8 * n // RATE] = 0
    return 2 * np.argmax(power[:n // 8]) * RATE / n


def speeds():
    timer = [*poke(0xdc04, 9851 & 255), *poke(0xdc05, 9851 >> 8)]
    raster = [":start", 0x78, *vector(0x314, "irq"), *poke(0xdc0d, 0x7f), *poke(0xd01a, 1), *poke(0xd012, 100), *poke(0xd011, 0x1b),
              0xa9, 0, 0x20, "init", 0x58, 0x60, ":irq", 0xee, 0x19, 0xd0, 0x20, "play", 0x4c, 0x81, 0xea]     # INC $D019; JSR play; JMP $EA81
    kernal = [":start", 0x78, *vector(0x314, "irq"), 0xa9, 0, 0x20, "init", 0x58, 0x60, ":irq", 0x20, "play", 0x4c, 0x31, 0xea]
    hard = [":start", 0x78, *poke(1, 0x35), *vector(0xfffe, "irq"), *poke(0xdc0d, 0x7f), *poke(0xdc04, 9851 & 255), *poke(0xdc05, 9851 >> 8),
            *poke(0xdc0d, 0x81), *poke(0xdc0e, 0x11), 0xa9, 0, 0x20, "init", 0x58, ":wait", 0x4c, "wait",
            ":irq", 0x48, 0x8a, 0x48, 0x98, 0x48, 0x20, "play", 0xad, 0x0d, 0xdc, 0x68, 0xa8, 0x68, 0xaa, 0x68, 0x40]
    nmi = [":start", 0x78, *vector(0x318, "nmi"), *poke(0xdd0d, 0x7f), *poke(0xdd04, 9851 & 255), *poke(0xdd05, 9851 >> 8), 0xa9, 0, 0x20, "init",
           *poke(0xdd0d, 0x81), *poke(0xdd0e, 0x11), 0x60, ":nmi", 0x48, 0x8a, 0x48, 0x98, 0x48, 0xad, 0x0d, 0xdd, 0x20, "play", 0x4c, 0xbc, 0xfe]
    waits = [":start", 0x78, 0xa9, 0, 0x20, "init", ":wait", 0xad, 0x12, 0xd0, 0xc9, 60, 0xd0, "~wait", 0x20, "play",  # Watches the beam itself
             ":same", 0xad, 0x12, 0xd0, 0xc9, 60, 0xf0, "~same", 0x4c, "wait"]
    frame, slow = PAL / 19656, NTSC / 17095
    for name, data, want in (
            ("vbi-pal", psid([ticks()]), frame), ("vbi-ntsc", psid([ticks()], flags=8 | NEW), slow),
            ("cia-pal", psid([ticks()], speed=1), PAL / 16422), ("cia-ntsc", psid([ticks()], speed=1, flags=8 | NEW), NTSC / 17046),
            ("cia-set", psid([ticks()], speed=1, setup=timer), PAL / 9852), ("raster", rsid([ticks()], *raster), frame),
            ("raster-ntsc", rsid([ticks()], *raster, flags=8 | NEW), slow), ("kernal", rsid([ticks()], *kernal), PAL / 16422),
            ("hard", rsid([ticks()], *hard), PAL / 9852), ("nmi", rsid([ticks()], *nmi), PAL / 9852), ("waits", rsid([ticks()], *waits), frame)):
        got = rate_of(save(f"speed-{name}.sid", data, "sid"))
        check(abs(got / want - 1) < 0.001, f"{name}: {got:.2f} calls a second, expected {want:.2f}")
    # A PSID program may set up its own interrupt: no address of play. One bit for each song, the last for all others.
    data, labels = code_with(0x1000, [ticks()], *raster)
    got = rate_of(save("speed-own.sid", header(b"PSID", 2, data, 0x1000, labels["start"], 0, flags=4), "sid"))
    check(abs(got / frame - 1) < 0.001, f"own interrupt: {got:.2f}")
    path = save("speed-many.sid", psid([ticks(250)] * 34, speed=0x80000002), "sid")
    for number, want in ((1, frame), (2, PAL / 16422), (3, frame), (32, PAL / 16422), (34, PAL / 16422)):
        got = rate_of(path, number)
        check(abs(got / want - 1) < 0.001, f"song {number}: {got:.2f} calls a second, expected {want:.2f}")
    return "17 ways"


# --- Header and length -------------------------------------------------------------------------

def headers():
    songs = [scale(partial(note, control=0x11, clock=c)) for c in (PAL, PAL)] + [song(150, (1, note(987.77)))]
    for version in (1, 2, 3, 4):
        for embed in (False, True):
            path = save(f"v{version}{embed}.sid", psid(songs, version, embed=embed, first=3), "sid")
            pcm, fields = play(path)
            check(abs(pitch(pcm[RATE // 2:RATE * 2, 0]) / 987.77 - 1) < 0.001, f"version {version}: not the first song")
            check((fields["title"], fields["artist"], fields["album"]) == ("Tune", "Somebody", "2025 Nobody"), str(fields))
            check(fields["codec"] == "SID" and fields["channels"] == "1" and int(fields["rate"]) == RATE, str(fields))
            check(int(info(path, "probe")["songs"]) == 3 and int(fields["track"]) == 3, str(fields))
            check(info(path, "probe") == {**info(path), **info(path, "probe")}, "probe differs")
            scale_at(play(path, 2)[0])
            fails(path, "No such song", 4)
    many = save("cp1252.sid", psid(songs[:1], tags=("Caf\xe9 \u2013 \u20ac5", "J\xfcrgen \u0160", "<?>")), "sid")
    fields = info(many)
    check(fields["title"] == "Caf\xe9 \u2013 \u20ac5" and fields["artist"] == "J\xfcrgen \u0160" and not fields.get("album"), str(fields))
    full = save("full.sid", psid(songs[:1], tags=("T" * 32, "A" * 32, "")), "sid")
    check(info(full)["title"] == "T" * 32 and info(full)["artist"] == "A" * 32, "32 letters")
    good = psid(songs[:1])
    for name, data, why in (
            ("magic", b"PSIX" + good[4:], "Unknown music format"), ("short", good[:100], "Unknown music format"),
            ("offset", good[:6] + b"\x00\x20" + good[8:], "Damaged SID file"), ("far", good[:6] + b"\xff\xf0" + good[8:], "Damaged SID file"),
            ("mus", psid(songs[:1], flags=5), "Unsupported Sidplayer data"),
            ("basic", header(b"RSID", 2, struct.pack("<H", 0x801) + bytes(20), 0, 0, 0, flags=2), "Unsupported BASIC program")):
        fails(save(f"bad-{name}.sid", data, "sid"), why)
    return "versions 1 to 4"


def places():
    """Programs under the ROMs, up to the last byte, and at the lowest address."""
    for org in (0x0400, 0x9000, 0xa000, 0xcc00, 0xe000, 0xf400):
        scale_at(play(save(f"at{org:x}.sid", psid([scale(partial(note, control=0x11))], org=org), "sid"))[0])
    return "ok"


def chips():
    """Two and three chips: which is where, and what one of them does to the others."""
    def tones(*bases):
        return song(300, *((1, note(hz, control=0x11, base=b)) for b, hz in zip(bases, (440, 660, 880))))
    for name, bases, places_, version in (("two", (0xd400, 0xd420), (0x42,), 3), ("far", (0xd400, 0xde00), (0xe0,), 3),
                                          ("three", (0xd400, 0xd500, 0xdf00), (0x50, 0xf0), 4)):
        path = save(f"{name}.sid", psid([tones(*bases)], version, chips=places_, flags=4 | NEW | 0x280), "sid")
        x, fields = play(path)
        check(fields["codec"] == f"{len(bases)}SID" and fields["channels"] == "2", str(fields))
        x = x[RATE:RATE * 3]
        level = [[part_of(x[:, side], hz) for side in (0, 1)] for hz in (440, 660, 880)]
        check(level[0][0] > 1.8 * level[0][1] > 0 and level[1][1] > 1.8 * level[1][0] > 0, f"{name}: {level}")
        if len(bases) == 3:
            check(abs(level[2][0] / level[2][1] - 1) < 0.01 and level[2][0] > 500, f"{name}: {level}")
        else:
            check(max(level[2]) < 5, f"{name}: {level}")
    # Without the second chip in the header, its address leads to the first.
    x = play(save("mirror.sid", psid([tones(0xd420)]), "sid"))[0][RATE:RATE * 3, 0]
    check(part_of(x, 440) > 1000, "mirror")
    return "2SID and 3SID"


def lengths():
    path = save("ends.sid", psid([song(250, (1, note(440)), (200, [(0xd404, 0x20)])), song(400, (100, note(440))), song(100),
                                  song(900, (1, note(440)), (50, [(0xd404, 0x20)]), (250, note(440)), (300, [(0xd404, 0x20)]))]), "sid")
    pcm, fields = play(path, 1)
    check(3.9 < len(pcm) / RATE < 7.5, f"ends after {len(pcm) / RATE:.1f} s")
    pcm, fields = play(path, 2)
    check(int(fields["frames"]) == len(pcm) == 158 * RATE, f"{len(pcm)} frames of endless music")
    check(np.argmax(np.abs(pcm[:, 0]) > 300) < 0.02 * RATE, "silence before the song")
    check(loud(pcm, 157.5, 158) < 0.02 * loud(pcm, 149, 150), "no fade")
    pcm, fields = play(path, 3)
    check(0 < len(pcm) <= RATE and not pcm.any(), f"empty song: {len(pcm)} frames")
    pcm, fields = play(path, 4)
    check(5.5 < len(pcm) / RATE < 9.5, f"a rest of 4 s ends the song after {len(pcm) / RATE:.1f} s")
    return "ok"


# --- All of it ------------------------------------------------------------------------------------

def band(frames=1500, seed=5, bases=(0xd400,)):
    """All voices with chords, drums, sweeps of width and filter, as a song of a game has them."""
    r, events = random.Random(seed), []
    for base in bases:
        events += [(0, [(base + 23, 0xf3), (base + 24, 0x1f)])]
        for i in range(1, frames):
            writes = [(base + 2, i * 24 & 255), (base + 3, i * 24 >> 8 & 15), (base + 22, 40 + abs(i % 160 - 80))]
            if i % 6 == 0:
                hz = 110 * 2 ** (r.choice((0, 3, 7, 10, 12, 15)) / 12)
                writes += note(hz, 0, 0x41, i * 24 & 4095, ad=0x09, sr=0x6a, base=base, volume=0x1f)
            if i % 6 == 4:
                writes += [(base + 4, 0x40)]
            if i % 12 == 0:
                writes += note(440 * 2 ** (r.randrange(24) / 12), 1, r.choice((0x11, 0x21, 0x51, 0x23, 0x15)), 1000, ad=0x2a, sr=0x49, base=base, volume=0x1f)
            if i % 12 == 8:
                writes += [(base + 11, 0x20)]
            if i % 24 in (0, 1, 2, 3):
                writes += note((3000, 200, 150, 100)[i % 24], 2, (0x81, 0x41, 0x41, 0x40)[i % 24], 2048, ad=0, sr=0xa8, base=base, volume=0x1f)
            events += [(i, writes)]
    return song(frames, *events)


def mixed():
    """name: file of a whole song"""
    raster = [":start", 0x78, *vector(0x314, "irq"), *poke(0xdc0d, 0x7f), *poke(0xd01a, 1), *poke(0xd012, 100), *poke(0xd011, 0x1b),
              0xa9, 0, 0x20, "init", 0x58, 0x60, ":irq", 0xee, 0x19, 0xd0, 0x20, "play", 0x4c, 0x81, 0xea]
    return {"band-old.sid": psid([band()], flags=4 | OLD), "band-new.sid": psid([band()], flags=8 | NEW, speed=1),
            "band-two.sid": psid([band(bases=(0xd400, 0xd420))], 3, chips=(0x42,), flags=4 | OLD | 0x80),
            "band-three.sid": psid([band(900, bases=(0xd400, 0xd420, 0xd440))], 4, chips=(0x42, 0x44), flags=4 | NEW), "band-rsid.sid": rsid([band()], *raster)}


def seeks():
    worst = 0
    for name, data in mixed().items():
        path = save(f"seek-{name}", data, "sid")
        got = stress(path, 24)
        check(got["moved"] == 0 and got["ratio"] < 1e-7 and got["worst"] < 0.001, f"{name}: {got}")
        worst = max(worst, got["worst"])
    return f"worst {worst:.5f} of full scale"


def damaged(name):
    path = save(f"fuzz-{name}", mixed()[name], "sid")
    fuzz(path, 48, 700)
    return "48 files"


def nonsense(first):
    """Programs of random bytes behind a good header."""
    r = random.Random(first)
    for i in range(24):
        body = bytes(r.choice((r.randrange(256), 0xd4, 0xdc, 0xdd, 0xd0, 0x8d, 0xa9, 0x20, 0x4c)) for _ in range(r.randrange(3, 3000)))
        kind = r.choice((b"PSID", b"RSID"))
        data = header(kind, r.randrange(1, 5), body, 0x1000 if kind == b"PSID" else 0, 0 if i & 1 else 0x1000 + r.randrange(100),
                      r.choice((0, 0x1003)), r.randrange(1, 9), 1, r.randrange(1 << 32), flags=r.randrange(1 << 10) & ~3, chips=(0x42, 0x44)[:r.randrange(3)])
        fuzz(save(f"nonsense-{first}-{i}.sid", data, "sid"), 1, 8)
    return "24 programs"


def on_arm():
    # What a register variable of the ARM build cannot give: the file, in one piece.
    load = """#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
uint8_t *dio_load(decoder_t *d, uint32_t most, uint32_t *size)
{
    uint8_t *out = d->file_size <= most ? malloc(d->file_size + 4) : NULL;
    if (out) *size = dio_read(d, out, d->file_size);
    return out;
}
"""
    arm = test_stream.arm_program("sid", "sid_ops", ["sid"], load)
    if not arm:
        return "no qemu-arm or ARM compiler, skipped"
    total = 0
    for name, data in mixed().items():
        total += test_stream.arm_equal(arm, save(f"arm-{name}", data, "sid"))
    return f"{total} samples equal"


def samples():
    files = sorted((SAMPLES / "sid").glob("*.sid"))
    for path in files:
        pcm, fields = decode(path)
        check(len(pcm) > RATE and np.abs(pcm).max() > 1 << 27, f"{path.name}: silent")
        got = stress(path, 20)
        check(got["moved"] == 0 and got["ratio"] < 1e-4, f"{path.name}: {got}")
    return f"{len(files)} files" if files else f"no files in {SAMPLES}/sid, skipped"


def cases():
    return [("chip: waveforms", chip_waves), ("chip: sync, ring and routes", chip_links), ("chip: envelopes", chip_envelopes),
            *((f"chip: random writes {i}", partial(chip_random, i)) for i in range(0, 24, 6)),
            *((f"processor: single instructions {i}", partial(cpu_vectors, 1, 256 * 60, i)) for i in (1, 2)),
            *((f"processor: programs of {n} clocks", partial(cpu_vectors, n, 6000, n)) for n in (30, 200)),
            ("pitch", pitches), ("aliases", aliases), ("envelope times", envelopes), ("filter", filters), ("digis", digis), ("speeds and interrupts", speeds),
            ("header", headers), ("addresses", places), ("two and three chips", chips), ("lengths", lengths), ("seek", seeks),
            *((f"damaged {n}", partial(damaged, n)) for n in ("band-old.sid", "band-three.sid", "band-rsid.sid")),
            *((f"random programs {i}", partial(nonsense, i)) for i in range(3)), ("ARM", on_arm), ("real files", samples)]
