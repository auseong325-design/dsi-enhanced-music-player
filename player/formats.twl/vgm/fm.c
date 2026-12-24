// Yamaha FM synthesis. Behaviour after ymfm by Aaron Giles, see README.md.
#include <string.h>
#include "fm.h"
#include "fm_kernel.h"
#include "fm_tables.h"

// The instruction cache has 8 KB: what a song does not need stays out of its loops.
#define APART __attribute__((noinline))

enum { ATTACK, DECAY, SUSTAIN, RELEASE, DEPRESS };
enum { HOLD = 1 << 15 };        // In a segment: each sample restarts the wave
enum { QUIET = 0x340 };         // No output from this attenuation on
enum { MAX_ENV = FM_WORK - FM_CHUNK - 1 };     // Samples in one chunk
enum { MAX_LFO = MAX_ENV / 4 + 4 };    // Changes of the LFO there
enum { KEY = 1, KEY_RHYTHM = 2, KEYS = 3, FRESH = 4 };     // FRESH: the attack rate was not looked at yet
enum { NEVER = 0xffffffff, ALL_OPS = 15, CHANNEL = 16, PITCH = 32 };

// One line of the cache.
typedef struct {
    uint32_t phase, step;
    uint32_t until;             // Envelope clock of the next step, 0 if not known
    uint16_t att, total, freq;
    uint8_t rate[5], state;
    uint8_t keys, ssg, inverted, wave;
    uint8_t mult;               // dt2 of the OPM << 6
    uint8_t lfo;                // Depth of tremolo, and of vibrato << 4
    uint8_t sustain;            // Level >> 5, that of the OPLL >> 3
    int8_t detune;
} op_t;

typedef struct {
    int32_t last, prev;         // Output of the first operator
    uint8_t algorithm, feedback, bus;
    uint8_t dirty, idle;        // dirty: a bit for each operator, CHANNEL and PITCH
    uint8_t carriers, route[4]; // As in the tables below
    uint8_t wait;               // Without sound: where its operators are, against fm_t.passed
    uint32_t done, tick;
} ch_t;

typedef struct { uint8_t n, am; int16_t pm; } lfo_t;

struct fm {
    uint8_t kind, opll, delay, channels, slots, divider, rhythm, dirty;
    uint8_t noise, noise_wait, noise_high;
    uint16_t quiet, top, full;  // Attenuation limits, lowest rate of an instant attack
    uint32_t muted;
    uint32_t tick, end;         // Envelope clock, and that after this chunk
    int wait;                   // Samples before the next tick
    uint32_t passed;            // Samples without sound, for channels to catch up with
    uint32_t lfsr, counter;     // counter: LFO phase
    uint16_t pm_counter, lfo_low;
    int runs;
    lfo_t lfo[MAX_LFO];
    ch_t ch[18];
    op_t op[36];
    uint8_t reg[0x200];
    const int16_t *sine;            // Samples of a quarter of the first waveform
    const int16_t (*tone)[1024];    // Samples of the others
    const uint16_t (*wave)[1024];   // Attenuation << 1 | sign of the others
};

// Order, inputs and outputs of the operators for each algorithm. OPL3 adds 8
// to 11, two-operator channels use 12 and 13.
enum { IN = 4, MOD = 8, ADD = 16, SET = MOD, SUM = MOD | ADD };
static const uint8_t routes[14][4] = {
    {0 | SET, 1 | IN | SET, 2 | IN | SET, 3 | IN},
    {0 | SET, 1 | SUM, 2 | IN | SET, 3 | IN},
    {1 | SET, 2 | IN | SET, 0 | SUM, 3 | IN},
    {0 | SET, 1 | IN | SET, 2 | SUM, 3 | IN},
    {0 | SET, 1 | IN, 2 | SET, 3 | IN},
    {0 | SET, 1 | IN, 2 | IN, 3 | IN},
    {0 | SET, 1 | IN, 2, 3},
    {0, 1, 2, 3},
    {0 | SET, 1 | IN | SET, 2 | IN | SET, 3 | IN},
    {0, 1 | SET, 2 | IN | SET, 3 | IN},
    {0 | SET, 1 | IN, 2 | SET, 3 | IN},
    {0, 1 | SET, 2 | IN, 3},
    {0 | SET, 1 | IN},
    {0, 1},
};
static const uint8_t carriers[14] = {8, 8, 8, 8, 10, 14, 14, 15, 8, 9, 10, 13, 2, 3};

static fm_kernel_t *const kernels[2][3][2] = {
    {{fm_sine_plain_set, fm_sine_plain_add}, {fm_sine_mod_set, fm_sine_mod_add}, {fm_sine_fb_set, fm_sine_fb_add}},
    {{fm_wave_plain_set, fm_wave_plain_add}, {fm_wave_mod_set, fm_wave_mod_add}, {fm_wave_fb_set, fm_wave_fb_add}},
};

static inline unsigned min_u(unsigned a, unsigned b) { return a < b ? a : b; }
static inline unsigned bits(uint32_t v, int at, int n) { return v >> at & ((1u << n) - 1); }

static inline int32_t volume(unsigned att)
{
    return fm_power[att & 255] >> (att >> 8);
}

#ifndef __arm__
// Index into a quarter of the sine.
static inline unsigned quarter(uint32_t x) { return (x >> 30 & 1 ? ~x : x) >> 22 & 255; }

__attribute__((always_inline)) static inline void kernel(fm_run_t *r, bool wave, int mod, bool add)
{
    const uint16_t *power = r->power;
    for (; *r->seg; r->seg++)
    {
        unsigned env = *r->seg >> 16 << 2;
        for (int n = *r->seg & 255; n; n--)
        {
            r->phase += r->step;
            uint32_t x = r->phase;
            if (mod == 1) x += (uint32_t)(*r->in++ >> 1) << 22;
            if (mod == 2) x += (uint32_t)((r->last * (FM_THIN ? 3 : 1) + r->prev) >> r->shift) << 22;
            unsigned w = wave ? r->wave[x >> 22] : r->wave[quarter(x)] | x >> 31;
            unsigned a = (w >> 1) + env;
            int32_t v = power[a & 255] >> (a >> 8);
            if (w & 1) v = -v;
            if (mod == 2) r->prev = r->last, r->last = v;
            *r->out = add ? *r->out + v : v;
            r->out++;
        }
    }
    r->seg++;
}
#define KERNELS(name, wave) \
    void fm_##name##_plain_set(fm_run_t *r) { kernel(r, wave, 0, false); } \
    void fm_##name##_plain_add(fm_run_t *r) { kernel(r, wave, 0, true); } \
    void fm_##name##_mod_set(fm_run_t *r) { kernel(r, wave, 1, false); } \
    void fm_##name##_mod_add(fm_run_t *r) { kernel(r, wave, 1, true); } \
    void fm_##name##_fb_set(fm_run_t *r) { kernel(r, wave, 2, false); } \
    void fm_##name##_fb_add(fm_run_t *r) { kernel(r, wave, 2, true); }
KERNELS(sine, false)
KERNELS(wave, true)

__attribute__((always_inline)) static inline void tone(fm_run_t *r, bool mod, bool full)
{
    const int16_t *wave = (const int16_t *)r->wave;
    const uint32_t *power = r->power;
    for (; *r->seg; r->seg++)
    {
        unsigned env = *r->seg >> 16;
        int32_t gain = env < 0x380 ? power[env & 63] >> (env >> 6) : 0;
        for (int n = *r->seg & 255; n; n--)
        {
            uint32_t x = r->phase += r->step;
            if (mod) x += (uint32_t)(*r->in++ >> 1) << 22;
            int v = full ? wave[x >> 22] : x >> 31 ? -wave[quarter(x)] : wave[quarter(x)];
            *r->out++ += (int32_t)((int64_t)gain * v >> 16);
        }
    }
    r->seg++;
}
void fm_tone_plain(fm_run_t *r) { tone(r, false, false); }
void fm_tone_mod(fm_run_t *r) { tone(r, true, false); }
void fm_full_plain(fm_run_t *r) { tone(r, false, true); }
void fm_full_mod(fm_run_t *r) { tone(r, true, true); }
#endif

// Phase per frame. pm is the LFO value the channel sees.
static uint32_t phase_step(const fm_t *f, const op_t *o, int pm)
{
    unsigned step, depth = o->lfo >> 4;
    if (f->kind == FM_OPM)
    {
        // Fractions of 1/64 semitone. The key code skips every fourth note.
        static const uint16_t dt2[4] = {0, 384, 500, 608};
        int delta = dt2[o->mult >> 6];
        if (depth) delta += depth < 6 ? pm >> (6 - depth) : pm * (1 << (depth - 5));
        int block = o->freq >> 10 & 7, note = (o->freq >> 6 & 15) - (o->freq >> 8 & 3);
        int code = note * 64 + (o->freq & 63) + delta;
        if (code < 0) code += 768, block--;
        else if (code >= 768)
        {
            code -= 768, block++;
            if (code >= 768) code -= 768, block++;
        }
        if (block < 0) step = fm_opm_step[0] * 32 >> 7;
        else if (block > 7) step = fm_opm_step[767] * 32;
        else step = fm_opm_step[code] * 32 >> (7 - block);
        step += o->detune;
    }
    else if (f->kind <= FM_OPN2)
    {
        unsigned fnum = (o->freq & 0x7ff) << 1;
        if (depth && pm)
        {
            unsigned high = o->freq >> 4 & 127, shifts = fm_opn_pm[depth][(pm < 0 ? -pm : pm) & 7];
            int adjust = (high >> (shifts & 15)) + (high >> (shifts >> 4));
            if (depth > 5) adjust <<= depth - 5;
            adjust >>= 2;
            fnum = (fnum + (pm < 0 ? -adjust : adjust)) & 0xfff;
        }
        step = (((fnum << (o->freq >> 11 & 7)) >> 2) + o->detune) & 0x1ffff;
    }
    else
    {
        unsigned fnum = (o->freq & 0x3ff) << 2;
        if (depth) fnum = (fnum + (pm * (int)(o->freq >> 7 & 7) >> 1)) & 0xfff;
        step = (fnum << (o->freq >> 10 & 7)) >> 2;
    }
    return (step * (o->mult & 63) >> 1) * (FM_THIN ? 0x1800 : 0x1000);
}

static void attack(const fm_t *f, op_t *o, bool restart)
{
    if (o->state == ATTACK) return;
    o->state = ATTACK;
    if (!restart)
    {
        o->inverted = o->ssg >> 2 & 1;
        o->phase = 0;
    }
    if (o->rate[ATTACK] >= f->full) o->att = 0;
}

static unsigned rate(unsigned raw, unsigned scale)
{
    return raw ? min_u(raw + scale, 63) : 0;
}

static unsigned key_scale(unsigned block, unsigned fnum)
{
    static const uint8_t table[16] = {0, 24, 32, 37, 40, 43, 45, 47, 48, 50, 51, 52, 53, 54, 55, 56};
    int att = table[fnum] - 8 * (int)(7 - block);
    return att > 0 ? att : 0;
}

// Block and frequency number, or key code and fraction, of an operator.
static unsigned pitch(const fm_t *f, int c, int s)
{
    const uint8_t *g = f->reg;
    if (f->kind == FM_OPM) return (g[0x28 + c] & 127) << 6 | g[0x30 + c] >> 2;
    if (f->kind <= FM_OPN2)
    {
        static const uint8_t multi[3] = {1, 2, 0};
        const uint8_t *high = g + (c >= 3 ? 0x100 : 0) + 0xa4 + c % 3;
        if (c == 2 && s < 3 && g[0x27] >> 6) high = g + 0xac + multi[s];
        return (high[0] & 63) << 8 | high[-4];
    }
    if (f->opll) return ((g[0x20 + c] & 15) << 8 | g[0x10 + c]) << 1;
    // Four-operator channels take the pitch of their first half.
    const uint8_t *port = g + (c >= 9 ? 0x100 : 0) + (f->ch[c].bus & 8 ? c - 3 : c) % 9;
    return (port[0xb0] & 31) << 8 | port[0xa0];
}

static void refresh_op(fm_t *f, int c, int s, op_t *o)
{
    static const uint8_t opl_slot[9] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
    const uint8_t *g = f->reg;
    unsigned keycode, scale, tremolo, vibrato;
    o->ssg = 0;
    o->until = 0;
    o->freq = pitch(f, c, s);
    if (f->kind <= FM_OPM)
    {
        // Same fields in both families, at different places.
        unsigned mul, tl, ar, dr, sr, rr, dt2 = 0;
        if (f->kind == FM_OPM)
        {
            static const uint8_t slot[4] = {0, 16, 8, 24};
            const uint8_t *r = g + c + slot[s];
            mul = r[0x40], tl = r[0x60], ar = r[0x80], dr = r[0xa0], sr = r[0xc0], rr = r[0xe0];
            keycode = o->freq >> 8 & 31;
            dt2 = sr >> 6;
            vibrato = g[0x1a] & 127 ? g[0x38 + c] >> 4 & 7 : 0;
            tremolo = dr & 128 ? g[0x38 + c] & 3 : 0;
        }
        else
        {
            static const uint8_t slot[4] = {0, 8, 4, 12};
            const uint8_t *port = g + (c >= 3 ? 0x100 : 0), *r = port + c % 3 + slot[s];
            mul = r[0x30], tl = r[0x40], ar = r[0x50], dr = r[0x60], sr = r[0x70], rr = r[0x80];
            keycode = o->freq >> 10 << 1 & 30;
            keycode |= 0xfe80 >> (o->freq >> 7 & 15) & 1;
            unsigned sens = f->kind == FM_OPN ? 0 : port[0xb4 + c % 3];
            vibrato = g[0x22] & 8 ? sens & 7 : 0;
            tremolo = dr & 128 ? sens >> 4 & 3 : 0;
            if (r[0x90] & 8) o->ssg = r[0x90] & 15;
        }
        int detune = fm_detune[keycode][mul >> 4 & 3];
        o->detune = mul & 64 ? -detune : detune;
        o->mult = (mul & 15 ? (mul & 15) * 2 : 1) | dt2 << 6;
        o->total = (tl & 127) << 3;
        o->sustain = rr >> 4;
        scale = keycode >> (3 - (ar >> 6));
        o->rate[ATTACK] = rate((ar & 31) * 2, scale);
        o->rate[DECAY] = rate((dr & 31) * 2, scale);
        o->rate[SUSTAIN] = rate((sr & 31) * 2, scale);
        o->rate[RELEASE] = rate((rr & 15) * 4 + 2, scale);
    }
    else
    {
        unsigned am, tl, ar, sr, ksl;
        if (f->opll)
        {
            const uint8_t *patches = f->kind == FM_VRC7 ? fm_vrc7_patch[0] : fm_opll_patch[0];
            unsigned number = g[0x30 + c] >> 4;
            bool drum = f->rhythm && c >= 6;
            const uint8_t *p = drum ? patches + 8 * (15 + c - 6) : number ? patches + 8 * (number - 1) : g;
            am = p[s], ar = p[4 + s], sr = p[6 + s];
            ksl = p[2 + s] >> 6;
            tl = s || (f->rhythm && c >= 7) ? (g[0x30 + c] >> (s ? 0 : 4) & 15) * 4 : p[2] & 63;
            o->wave = p[3] >> (3 + s) & 1;
            o->sustain = sr >> 4;
            keycode = o->freq >> 9;
            scale = keycode >> (am & 16 ? 0 : 2);
            o->rate[DEPRESS] = rate(12 * 4, scale);
            bool held = am & 32, slow = g[0x20 + c] & 32;
            unsigned release = slow ? 5 : held ? sr & 15 : 7;
            // Modulators keep ringing. The drums have none.
            if (!s) release = !(f->rhythm && c >= 7) ? 0 : !held && !slow ? sr & 15 : release;
            o->rate[SUSTAIN] = rate(held ? 0 : (sr & 15) * 4, scale);
            o->rate[RELEASE] = rate(release * 4, scale);
        }
        else
        {
            const uint8_t *port = g + (c >= 9 ? 0x100 : 0), *r = port + opl_slot[c % 9] + 3 * s;
            am = r[0x20], tl = r[0x40] & 63, ar = r[0x60], sr = r[0x80];
            ksl = r[0x40] >> 7 | (r[0x40] >> 5 & 2);
            unsigned waves = f->kind == FM_OPL3 ? (g[0x105] & 1 ? 7 : 3) : f->kind == FM_OPL2 && g[1] & 32 ? 3 : 0;
            o->wave = r[0xe0] & waves;
            o->sustain = sr >> 4;
            keycode = (o->freq >> 10 & 7) << 1 | (o->freq >> (g[8] & 64 ? 8 : 9) & 1);
            scale = keycode >> (am & 16 ? 0 : 2);
            o->rate[RELEASE] = rate((sr & 15) * 4, scale);
            o->rate[SUSTAIN] = am & 32 ? 0 : o->rate[RELEASE];
        }
        o->rate[ATTACK] = rate((ar >> 4) * 4, scale);
        o->rate[DECAY] = rate((ar & 15) * 4, scale);
        unsigned mult = (am & 14) | (0xc2aa >> (am & 15) & 1);
        o->mult = mult ? mult * 2 : 1;
        o->total = tl << 3;
        if (ksl) o->total += key_scale(o->freq >> 10 & 7, o->freq >> 6 & 15) << ksl;
        tremolo = am >> 7;
        vibrato = am >> 6 & 1;
    }
    if (!f->opll) o->sustain |= (o->sustain + 1) & 16;
    o->lfo = tremolo | vibrato << 4;
    o->step = phase_step(f, o, 0);
    if (o->keys & FRESH)
    {
        if (o->rate[ATTACK] >= f->full) o->att = 0;
        o->inverted = o->ssg >> 2 & 1;
        o->keys &= ~FRESH;
    }
}

static void refresh(fm_t *f, int c)
{
    static const uint8_t pan[4] = {3, 1, 2, 0};     // bit 0: left, bit 1: right
    ch_t *h = &f->ch[c];
    const uint8_t *g = f->reg;
    unsigned dirty = h->dirty;
    h->dirty = 0;
    if (!(dirty & CHANNEL)) goto operators;
    if (f->opll)
    {
        unsigned number = g[0x30 + c] >> 4;
        const uint8_t *patches = f->kind == FM_VRC7 ? fm_vrc7_patch[0] : fm_opll_patch[0];
        const uint8_t *p = f->rhythm && c >= 6 ? patches + 8 * (15 + c - 6) : number ? patches + 8 * (number - 1) : g;
        h->feedback = p[3] & 7;
        h->algorithm = 12;
        h->bus = 0;
    }
    else if (f->kind == FM_OPM)
    {
        h->feedback = g[0x20 + c] >> 3 & 7;
        h->algorithm = g[0x20 + c] & 7;
        h->bus = pan[g[0x20 + c] >> 6];
    }
    else if (f->kind <= FM_OPN2)
    {
        const uint8_t *port = g + (c >= 3 ? 0x100 : 0) + c % 3;
        h->feedback = port[0xb0] >> 3 & 7;
        h->algorithm = port[0xb0] & 7;
        // Left is the high bit here.
        h->bus = f->kind == FM_OPN ? 0 : pan[port[0xb4] >> 7 | (port[0xb4] >> 5 & 2)];
    }
    else
    {
        const uint8_t *port = g + (c >= 9 ? 0x100 : 0) + c % 9;
        h->feedback = port[0xc0] >> 1 & 7;
        h->algorithm = 12 + (port[0xc0] & 1);
        h->bus = 0;
        if (f->kind == FM_OPL3)
        {
            if (g[0x105] & 1) h->bus = pan[port[0xc0] >> 4 & 3];
            int pair = c % 9 < 6 ? c % 9 % 3 + (c >= 9 ? 3 : 0) : 8;
            if (g[0x104] >> pair & 1)
            {
                if (c % 9 >= 3) h->bus = 8;         // Second half, silent by itself
                else h->algorithm = 8 + (port[0xc0] & 1) + (port[0xc3] & 1) * 2, h->bus |= 4;
            }
        }
    }
    h->carriers = carriers[h->algorithm];
    memcpy(h->route, routes[h->algorithm], 4);
operators:
    // These bits of the pitch are part of the rates and levels.
    int fixed = f->kind == FM_OPM ? 8 : f->kind <= FM_OPN2 ? 7 : 6;
    for (int s = 0; s < f->slots; s++)
    {
        op_t *o = &f->op[c * f->slots + s];
        unsigned now;
        if (dirty >> s & 1 || o->keys & FRESH) refresh_op(f, c, s, o);
        else if (!(dirty & PITCH) || (now = pitch(f, c, s)) == o->freq) continue;
        else if ((now ^ o->freq) >> fixed) refresh_op(f, c, s, o);
        else o->freq = now, o->step = phase_step(f, o, 0);
    }
}

static void catch_up(fm_t *f, int c);

static void key(fm_t *f, int c, int s, unsigned bit, bool on)
{
    op_t *o = &f->op[c * f->slots + s];
    unsigned old = o->keys & KEYS, keys = on ? old | bit : old & ~bit;
    o->keys = (o->keys & FRESH) | keys;
    if (!keys == !old) return;
    catch_up(f, c);
    o->until = 0;
    f->ch[c].idle = 0;
    if (f->ch[c].dirty) refresh(f, c);
    if (keys)
    {
        // The OPLL first brings the level down.
        if (f->opll && o->att < 0x1f0) o->state = DEPRESS;
        else attack(f, o, false), o->keys |= FRESH;
        f->ch[c].dirty |= 1 << s;
        f->dirty = 1;
    }
    else if (o->state != RELEASE)
    {
        o->state = RELEASE;
        if (o->inverted) o->att = (0x200 - o->att) & 0x3ff;
        o->inverted = 0;
    }
}

static void touch_ops(fm_t *f, int c, unsigned what)
{
    catch_up(f, c);
    f->dirty = 1;
    f->ch[c].dirty |= what;
}

static void touch(fm_t *f, int first, int last)
{
    for (int c = first; c <= last; c++) touch_ops(f, c, CHANNEL | ALL_OPS);
}

APART static void drums(fm_t *f, unsigned data)
{
    bool on = data & 32;
    if (f->rhythm != on)
    {
        f->rhythm = on;
        touch(f, 6, 8);
        for (int c = 6; c < 9; c++) refresh(f, c), f->ch[c].idle = 0;
    }
    if (!on) data = 0;
    key(f, 6, 0, KEY_RHYTHM, data & 16);
    key(f, 6, 1, KEY_RHYTHM, data & 16);
    key(f, 7, 0, KEY_RHYTHM, data & 1);
    key(f, 7, 1, KEY_RHYTHM, data & 8);
    key(f, 8, 0, KEY_RHYTHM, data & 4);
    key(f, 8, 1, KEY_RHYTHM, data & 2);
}

// The registers of OPN and OPM have the second and third operator the other way round.
static const uint8_t order[4] = {0, 2, 1, 3};

static APART void write_opll(fm_t *f, unsigned reg, unsigned data)
{
    uint8_t *g = f->reg;
    if (reg >= 0x39) return;
    unsigned c = reg & 15, old = g[reg];
    g[reg] = data;
    if (reg < 8)
    {
        for (int i = 0; i < f->channels; i++)
            if (!(g[0x30 + i] >> 4)) touch(f, i, i);
    }
    else if (reg == 0x0e)
    {
        if (f->channels > 6) drums(f, data);
    }
    else if (reg >= 0x10 && c < f->channels)
    {
        if (old != data) touch(f, c, c);
        if (reg >> 4 == 2) key(f, c, 0, KEY, data & 16), key(f, c, 1, KEY, data & 16);
    }
}

static APART void write_opm(fm_t *f, unsigned reg, unsigned data)
{
    uint8_t *g = f->reg;
    if (reg > 0xff) return;
    if (reg == 0x19)
    {
        // Two depths behind one address. Vibrato of no depth takes a shorter path.
        g[data & 128 ? 0x1a : 0x19] = data;
        touch(f, 0, 7);
        return;
    }
    if (reg == 0x1a) return;
    unsigned old = g[reg];
    g[reg] = data;
    if (reg == 0x08)
        for (int s = 0; s < 4; s++) key(f, data & 7, s, KEY, data >> (3 + s) & 1);
    else if (reg == 0x0f) catch_up(f, 7), f->noise = data >> 7, f->ch[7].idle = 0;
    else if (reg >= 0x40 && old != data) touch_ops(f, reg & 7, 1 << order[reg >> 3 & 3]);
    else if (reg >= 0x28 && reg < 0x38 && old != data) touch_ops(f, reg & 7, PITCH);
    else if (reg >= 0x20 && old != data) touch(f, reg & 7, reg & 7);
}

static APART void write_opn(fm_t *f, unsigned reg, unsigned data)
{
    uint8_t *g = f->reg;
    if (reg > (f->kind == FM_OPN ? 0xffu : 0x1ffu)) return;
    unsigned low = reg & 0xff, c = (reg & 3) + (reg >> 8) * 3;
    if (low >= 0xa0 && low < 0xb0)
    {
        // The high byte waits for the low one.
        if ((low & 3) == 3) return;
        uint8_t *latch = &g[(reg & 0x100) | 0xb8 | (reg >> 3 & 1)];
        if (reg & 4) { *latch = data & 63; return; }
        if (g[reg] == data && g[reg | 4] == *latch) return;
        g[reg] = data;
        g[reg | 4] = *latch;
        touch_ops(f, reg & 8 ? 2 : c, PITCH);
        return;
    }
    if ((low & 0xf8) == 0xb8) return;
    unsigned old = g[reg];
    g[reg] = data;
    if (reg == 0x28)
    {
        c = data & 3;
        if (c == 3) return;
        if (data & 4) c += 3;
        if (c >= f->channels) return;
        for (int s = 0; s < 4; s++) key(f, c, s, KEY, data >> (4 + s) & 1);
    }
    else if (reg == 0x22) touch(f, 0, f->channels - 1);
    else if (reg == 0x27) touch(f, 2, 2);
    else if (low < 0x30 || (low & 3) == 3 || old == data) return;
    else if (low < 0xa0) touch_ops(f, c, 1 << order[low >> 2 & 3]);
    else touch(f, c, c);
}

static APART void write_opl(fm_t *f, unsigned reg, unsigned data)
{
    uint8_t *g = f->reg;
    if (reg > (f->kind == FM_OPL3 ? 0x1ffu : 0xffu)) return;
    unsigned low = reg & 0xff, port = reg >> 8, old = g[reg];
    g[reg] = data;
    if (reg == 0xbd) drums(f, data);
    else if (reg == 1 || reg == 8 || reg == 0x104 || reg == 0x105)
    {
        if (old == data) return;
        touch(f, 0, f->channels - 1);
        for (int c = 0; c < f->channels; c++) f->ch[c].idle = 0;
    }
    else if (low >= 0x20 && low < 0xa0 ? true : low >= 0xe0)
    {
        unsigned slot = low & 31;
        if (slot >= 22 || (slot & 7) >= 6 || old == data) return;
        unsigned c = slot / 8 * 3 + (slot & 7) % 3 + port * 9;
        touch(f, c, c);
    }
    else if (low >= 0xa0 && (low & 15) < 9)
    {
        unsigned c = (low & 15) + port * 9;
        if (old != data)
        {
            touch(f, c, c);
            // The pitch also belongs to the second half of four operators.
            if ((low & 15) < 3) touch(f, c + 3, c + 3);
            else if (low >= 0xc0 && (low & 15) < 6) touch(f, c - 3, c - 3);
        }
        if (low >> 4 == 11)
        {
            int pair = (low & 15) < 6 ? (low & 15) % 3 + port * 3 : 8;
            bool four = f->kind == FM_OPL3 && g[0x104] >> pair & 1, on = data & 32;
            if (four && (low & 15) >= 3) return;
            for (int s = 0; s < 2; s++) key(f, c, s, KEY, on);
            if (four) for (int s = 0; s < 2; s++) key(f, c + 3, s, KEY, on);
        }
    }
}

void fm_write(fm_t *f, unsigned reg, unsigned data)
{
    data &= 255;
    if (f->kind <= FM_OPN2) write_opn(f, reg, data);
    else if (f->kind == FM_OPM) write_opm(f, reg, data);
    else if (f->opll) write_opll(f, reg, data);
    else write_opl(f, reg, data);
}

static const uint8_t lfo_period[8] = {108, 77, 71, 67, 62, 44, 8, 5};

static inline void noise_step(fm_t *f)
{
    f->lfsr = f->lfsr << 1 | ((f->lfsr >> 16 ^ f->lfsr >> 13 ^ 1) & 1);
}

// Lists the values the LFO takes in the next n samples, then in frames.
APART static void lfo(fm_t *f, int n)
{
    lfo_t *r = f->lfo;
    const uint8_t *g = f->reg;
    if (f->kind == FM_OPN) *r++ = (lfo_t){n, 0, 0};
    else if (f->kind <= FM_OPN2)
    {
        if (!(g[0x22] & 8))
        {
            // The tremolo rests at its deepest point.
            f->counter = f->lfo_low = 0;
            *r++ = (lfo_t){n, 63, 0};
        }
        else
        {
            unsigned length = lfo_period[g[0x22] & 7] + 1;
            while (n)
            {
                if (f->lfo_low >= length) f->counter++, f->lfo_low = 1;
                int k = min_u(n, length - f->lfo_low), pm = f->counter >> 2 & 7;
                if (f->counter & 32) pm ^= 7;
                *r++ = (lfo_t){k, (f->counter & 63) ^ (f->counter & 64 ? 0 : 63), f->counter & 64 ? -pm : pm};
                f->lfo_low += k;
                n -= k;
            }
        }
    }
    else if (f->kind == FM_OPM)
    {
        uint32_t step = (16 | (g[0x18] & 15)) << (g[0x18] >> 4);
        unsigned am_depth = g[0x19] & 127, pm_depth = g[0x1a] & 127;
        if (g[1] & 2) f->counter = 0, step = 0;
        if ((!am_depth && !pm_depth) || !step)
        {
            f->counter += step * n;
            step = 0;
        }
        while (n)
        {
            f->counter += step;
            unsigned at = f->counter >> 22 & 255;
            int k = step ? min_u(n, ((0x3fffff - (f->counter & 0x3fffff)) / step) + 1) : (unsigned)n;
            unsigned am;
            int pm;
            switch (g[0x1b] & 3)
            {
            case 0: am = at ^ 255; pm = (int8_t)at; break;
            case 1: am = at & 128 ? 0 : 255; pm = am ? 127 : -128; break;
            case 2:
                am = (at & 128 ? at << 1 : (at ^ 255) << 1) & 255;
                pm = (int8_t)(at & 64 ? am : ~am);
                break;
            default:
                for (int i = 0; i < 16 && !f->noise; i++) noise_step(f);
                am = f->lfsr >> 17 & 255;
                pm = (int8_t)am;
                break;
            }
            *r++ = (lfo_t){k, am * am_depth >> 7, pm * (int)pm_depth >> 7};
            f->counter += step * (k - 1);
            n -= k;
        }
    }
    else
    {
        static const int8_t shape[8] = {8, 4, 0, -4, -8, -4, 0, 4};
        unsigned am_shift = f->opll || g[0xbd] & 128 ? 7 : 9, pm_shift = f->opll || g[0xbd] & 64 ? 0 : 1;
        while (n)
        {
            bool rise = f->counter < 105 * 64;
            unsigned v = rise ? f->counter : 210 * 64 + 63 - f->counter, mask = (1 << am_shift) - 1;
            unsigned k = rise ? min_u(mask + 1 - (v & mask), 105 * 64 - f->counter)
                              : min_u((v & mask) + 1, 210 * 64 - f->counter);
            k = min_u(min_u(k, n), 1024 - (f->pm_counter & 1023));
            *r++ = (lfo_t){k, v >> am_shift, shape[f->pm_counter >> 10 & 7] >> pm_shift};
            f->counter += k;
            if (f->counter >= 210 * 64) f->counter = 0;
            f->pm_counter += k;
            n -= k;
        }
    }
    f->runs = r - f->lfo;
    if (!FM_THIN) return;
    unsigned at = 0, past = 0;
    r = f->lfo;
    for (int i = 0; i < f->runs; i++)
    {
        lfo_t now = f->lfo[i];
        at += now.n;
        unsigned to = at / 3 * 2;
        if (to == past) continue;
        now.n = to - past;
        past = to;
        *r++ = now;
    }
    f->runs = r - f->lfo;
}

static inline unsigned tremolo(const fm_t *f, const op_t *o, const lfo_t *r)
{
    unsigned depth = o->lfo & 15;
    if (!depth) return 0;
    if (f->kind <= FM_OPN2) return r->am << 1 >> ((1 << (depth ^ 3)) - 1);
    return f->kind == FM_OPM ? r->am << (depth - 1) : r->am;
}

// Audible attenuation. The OPLL is silent only at its last step.
static inline unsigned level(const fm_t *f, unsigned att, unsigned base)
{
    return att > f->quiet ? 0x3ff : min_u(att + base, f->top);
}

static uint32_t *emit(uint32_t *seg, unsigned level, int n)
{
    if (n > 0) *seg++ = level << 16 | n;
    return seg;
}

// Envelope of the next n samples as a list of segments, see fm_kernel.h. t is
// the sample of the next tick. Returns the lowest attenuation. Without a list
// n has no limit.
APART static unsigned envelope_opll(const fm_t *f, op_t *o, unsigned base, uint32_t *seg, uint32_t n, uint32_t tick)
{
    uint32_t at = 0, i = 0;
    unsigned shown = level(f, o->att, base), low = shown;
    while (i < n)
    {
        if (o->att >= 0x1f0 && o->state != ATTACK) o->att = 0x1fc;
        unsigned now = o->att >> 2;
        if (o->state == ATTACK && !now) o->state = DECAY;
        if (o->state == DECAY && now >> 3 == o->sustain) o->state = SUSTAIN;
        unsigned r = o->rate[o->state], whole = r < 48 ? 13 : 11, burst = 1;
        if (o->state == ATTACK) burst = r < 48 ? 4 : 1;
        else if (r >= 48) r -= 8;
        if (!fm_increment[r] || (o->state != ATTACK && now == 127)) { tick = NEVER; break; }
        unsigned shift = r >> 2, mask = shift < whole ? (1u << (whole - shift)) - 1 : 0;
        if ((tick & mask) >= burst)
        {
            uint32_t rest = mask + 1 - (tick & mask);
            i += rest, tick += rest;
            continue;
        }
        unsigned step = fm_increment[r] >> (shift < whole ? tick >> (whole - shift) & 7 : tick & 7) * 4 & 15;
        if (o->state != ATTACK) now = min_u(now + step, 127);
        else if (r < f->full) now += (int)(~now * step) >> 4;
        o->att = now << 2;
        bool hold = o->state == DEPRESS && now >= 0x7c;
        if (hold)
        {
            // play() restarts the wave with the segment.
            attack(f, o, true);
            if (!seg) o->phase = -(o->step * fm_frames(i));
        }
        now = level(f, o->att, base);
        if (seg && (now != shown || hold))
        {
            seg = emit(seg, shown, i - at);
            at = i;
            if (hold) *seg++ = now << 16 | HOLD | 1, at++;
        }
        shown = now;
        low = min_u(low, shown);
        i++, tick++;
    }
    o->until = tick;
    if (seg)
    {
        shown = level(f, o->att, base);
        seg = emit(seg, shown, n - at);
        *seg = 0;
    }
    return min_u(low, shown);
}

static void tick_ssg(const fm_t *f, op_t *o, uint32_t tick)
{
    if (o->state == ATTACK && !o->att) o->state = DECAY;
    if (o->state == DECAY && o->att >= o->sustain << 5) o->state = SUSTAIN;
    unsigned r = o->rate[o->state], shift = r >> 2;
    if (shift < 11)
    {
        if (tick & ((1 << (11 - shift)) - 1)) return;
        tick >>= 11 - shift;
    }
    unsigned step = fm_increment[r] >> (tick & 7) * 4 & 15;
    if (o->state != ATTACK)
    {
        if (o->att < 0x200) o->att += 4 * step;
    }
    else if (r < f->full) o->att += (int)(~o->att * step) >> 4;
}

// The looped envelopes of the OPN work on single samples.
APART static unsigned envelope_ssg(const fm_t *f, op_t *o, unsigned base, uint32_t *seg, uint32_t n, uint32_t tick, uint32_t t)
{
    uint32_t at = 0, i = 0;
    unsigned shown = 0x3ff, low = 0x3ff, held = 0;
    for (; i < n; i++)
    {
        unsigned hold = 0;
        if (o->att & 0x200)
        {
            if (o->ssg & 1)
            {
                o->inverted = (o->ssg >> 2 ^ o->ssg >> 1) & 1;
                if (o->state != ATTACK) o->att = o->inverted ? 0x200 : 0x3ff;
            }
            else
            {
                o->inverted ^= o->ssg >> 1 & 1;
                if (o->state == DECAY || o->state == SUSTAIN) attack(f, o, true);
                if (!(o->ssg & 2)) hold = HOLD;
            }
            if (o->state == RELEASE) o->att = 0x3ff;
        }
        if (i == t) tick_ssg(f, o, tick++), t += f->divider;
        unsigned att = o->inverted ? (0x200 - o->att) & 0x3ff : o->att;
        unsigned next = o->att > f->quiet ? 0x3ff : level(f, att, base);
        if (seg && (next != shown || hold != held))
        {
            if (i > at) *seg++ = shown << 16 | held | (i - at);
            at = i;
        }
        shown = next, held = hold;
        low = min_u(low, next);
    }
    if (seg)
    {
        if (n > at) *seg++ = shown << 16 | held | (n - at);
        *seg = 0;
    }
    return low;
}

// The same list in frames. A restart of the wave always has one.
static void thin(uint32_t *seg)
{
    const uint32_t *p = seg;
    unsigned at = 0, past = 0;
    for (; *p; p++)
    {
        unsigned hold = *p & HOLD;
        at += *p & 0x1ff;
        unsigned to = at * 2 / 3;
        if (hold && to <= past) to = past + 1;
        if (to <= past) continue;
        *seg++ = (*p & 0xffff0000) | hold | (to - past);
        past = to;
    }
    *seg = 0;
}

static inline uint32_t turned(uint32_t v, unsigned bits) { return v >> bits | v << (32 - bits); }

static unsigned envelope(const fm_t *f, op_t *o, unsigned base, uint32_t *seg, uint32_t n, uint32_t tick, uint32_t t)
{
    if (f->opll) return envelope_opll(f, o, base, seg, n, tick);
    if (o->ssg) return envelope_ssg(f, o, base, seg, n, tick, t);
    o->inverted = 0;
    const unsigned divider = f->divider, quiet = f->quiet, top = f->top;
    uint32_t at = 0;
    unsigned att = o->att, shown = level(f, att, base), low = shown, state = o->state;
    while (t < n)
    {
        if (state == ATTACK && !att) state = DECAY;
        if (state == DECAY && att >= o->sustain << 5) state = SUSTAIN;
        unsigned r = o->rate[state], shift = r >> 2;
        uint32_t steps = fm_increment[r];
        if (!steps || (state != ATTACK && att == 0x3ff)) { tick = NEVER; break; }
        // Samples from one step to the next.
        uint32_t step = tick, period = divider;
        const unsigned target = state == DECAY ? o->sustain << 5 : 0x3ff;
        if (shift < 11)
        {
            uint32_t rest = -tick & ((1u << (11 - shift)) - 1);
            tick += rest;
            t += rest * divider;
            if (t >= n) break;
            step = tick >> (11 - shift);
            period <<= 11 - shift;
            if (!seg && state != ATTACK && !(step & 7) && n - t > 8 * period)
            {
                // Whole rounds of eight steps.
                unsigned sum = 0;
                for (uint32_t v = steps; v; v >>= 4) sum += v & 15;
                uint32_t k = min_u((target - att - 1) / sum, (n - 1 - t) / period / 8);
                att += k * sum;
                tick += k * 8 << (11 - shift);
                t += k * 8 * period;
                if (k) continue;
            }
        }
        // Until the state changes. The next step is always in the low bits.
        const uint32_t from = t;
        if (step & 7) steps = turned(steps, (step & 7) * 4);
        if (state != ATTACK)
        {
            if (!seg)
                do att += steps & 15, steps = turned(steps, 4), t += period; while (t < n && att < target);
            else
                do
                {
                    unsigned add = steps & 15;
                    steps = turned(steps, 4);
                    if (add)
                    {
                        att += add;
                        unsigned now = att > quiet ? 0x3ff : min_u(att + base, top);
                        if (now != shown)
                        {
                            if (t > at) *seg++ = shown << 16 | (t - at);
                            at = t;
                            shown = now;
                        }
                    }
                    t += period;
                }
                while (t < n && att < target);
            // The next state looks at the very next tick.
            if (att >= target) t -= period - divider;
            if (att > 0x3ff) att = 0x3ff;
        }
        else if (r >= f->full)
        {
            // It stays there until a key does something.
            tick = NEVER;
            break;
        }
        else
        {
            do
            {
                att += (int)(~att * (steps & 15)) >> 4;
                steps = turned(steps, 4);
                unsigned now = att > quiet ? 0x3ff : min_u(att + base, top);
                if (now != shown)
                {
                    if (seg && t > at) *seg++ = shown << 16 | (t - at);
                    at = t;
                    shown = now;
                }
                t += period;
            }
            while (t < n && att);
            if (!att) t -= period - divider;
            low = min_u(low, shown);
        }
        // The divider is 1 or 3.
        tick += divider == 3 ? (uint64_t)(t - from) * 0xaaaaaaab >> 33 : t - from;
    }
    o->until = tick;
    o->att = att;
    o->state = state;
    if (seg)
    {
        seg = emit(seg, shown, n - at);
        *seg = 0;
    }
    return low;
}

static void run_list(fm_run_t *run, fm_kernel_t *kernel, uint32_t *seg, int *fill, uint32_t step)
{
    if (!*fill) return;
    seg[*fill] = 0;
    *fill = 0;
    run->seg = seg;
    run->step = step;
    kernel(run);
}

// Plays the envelope segments of one operator over n samples, or only moves
// its phase without a kernel. This is the way for the LFO, and envelopes that
// restart the wave.
static __attribute__((noinline)) void play_moving(const fm_t *f, op_t *o, fm_run_t *run, const uint32_t *raw, int n, fm_kernel_t *kernel)
{
    const lfo_t *r = f->lfo;
    bool moving = f->runs > 1 && o->lfo, vibrato = o->lfo >> 4;
    int pm = r->pm;
    uint32_t step = vibrato ? phase_step(f, o, pm) : o->step;
    run->phase = o->phase;
    uint32_t seg[28];
    int fill = 0, left = 255;
    unsigned am = 0;
    if (moving) am = tremolo(f, o, r), left = r->n;
    for (; *raw; raw++)
    {
        unsigned att = *raw >> 16;
        bool hold = *raw & HOLD;
        if (hold)
        {
            run_list(run, kernel, seg, &fill, step);
            run->phase = step;
        }
        for (n = *raw & 255; n;)
        {
            if (!left)
            {
                r++;
                left = r->n;
                am = tremolo(f, o, r);
                if (vibrato && r->pm != pm)
                {
                    run_list(run, kernel, seg, &fill, step);
                    pm = r->pm;
                    step = phase_step(f, o, pm);
                    if (hold) run->phase = step;
                }
            }
            int k = n < left ? n : left;
            if (kernel)
            {
                seg[fill++] = (att == 0x3ff ? att : min_u(att + am, f->top)) << 16 | k;
                if (hold || fill == 27) run_list(run, kernel, seg, &fill, hold ? 0 : step);
            }
            else if (!hold) run->phase += step * k;
            n -= k;
            if (moving) left -= k;
        }
    }
    run_list(run, kernel, seg, &fill, step);
    o->phase = run->phase;
}

static inline bool restarts(const uint32_t *raw)
{
    uint32_t any = 0;
    while (*raw) any |= *raw++;
    return any & HOLD;
}

static inline void play(const fm_t *f, op_t *o, fm_run_t *run, const uint32_t *raw, int n, fm_kernel_t *kernel)
{
    if ((o->lfo && (f->runs > 1 || o->lfo >> 4)) || ((o->ssg || f->opll) && restarts(raw)))
    {
        play_moving(f, o, run, raw, n, kernel);
        return;
    }
    if (!kernel) { o->phase += o->step * n; return; }
    run->phase = o->phase;
    run->step = o->step;
    run->seg = raw;
    kernel(run);
    o->phase = run->phase;
}

// The last operator of the OPM can be noise.
APART static void noise(fm_t *f, const uint32_t *raw, const op_t *o, int32_t *out)
{
    unsigned am = tremolo(f, o, f->lfo), length = (f->reg[0x0f] & 31) ^ 31;
    for (; *raw; raw++)
    {
        int32_t v = (min_u((*raw >> 16) + am, 0x3ff) ^ 0x3ff) << 1;
        for (int n = *raw & 255; n; n--)
        {
            for (int k = 0; k < (FM_THIN ? 3 : 2); k++)
            {
                noise_step(f);
                if (f->noise_wait++ >= length) f->noise_wait = 0, f->noise_high = f->lfsr >> 17 & 1;
            }
            *out++ += f->noise_high ? -v : v;
        }
    }
}

// Audible in the next samples as far as the current level tells.
static bool sounds(const fm_t *f, const op_t *o)
{
    return o->state == ATTACK || o->state == DEPRESS || o->ssg || level(f, o->att, o->total) < QUIET;
}

static unsigned channel(fm_t *f, int c, int32_t *const *bus, int32_t *work, int n)
{
    ch_t *h = &f->ch[c];
    if (h->idle || h->bus & 8) return 0;
    // Four operators of the OPL3: the second half is three channels on.
    op_t *first = &f->op[c * f->slots], *second = h->bus & 4 ? first + 4 : first;
    int count = h->bus & 4 ? 4 : f->slots, pan = h->bus & 3;
    bool drum = f->rhythm && c == 6, noisy = f->noise && c == 7, sound = false, settled = true, clip = false;
    if (pan == 3 || f->muted >> c & 1) pan = 0;
    else
    {
        // One carrier does not clip.
        bool many = f->kind == FM_OPN2 && h->carriers & (h->carriers - 1);
        int32_t peak = 0;
        for (unsigned s = 0, m = h->carriers; m; s++, m >>= 1)
        {
            const op_t *p = (s > 1 ? second : first) + s;
            if (!(m & 1) || !sounds(f, p)) continue;
            sound = true;
            if (many) peak += volume(min_u((p->state == ATTACK || p->ssg ? 0 : p->att) + p->total, 0x3ff) << 2);
        }
        clip = peak > 8191;
        if (noisy && second[3].att + second[3].total < 0x3ff) sound = true;
    }

    int32_t mod[FM_CHUNK + 2], *mix = work + MAX_ENV + 1, *out = bus[pan];
    uint32_t *raw = (uint32_t *)work;
    bool have = false, used = false;
    if (clip) memset(mix, 0, n * sizeof(*mix)), out = mix;
    fm_run_t run;
    for (int i = 0; i < count; i++)
    {
        unsigned how = h->route[i], s = how & 3;
        op_t *p = (s > 1 ? second : first) + s;
        if (drum) how = s ? 1 | (h->algorithm == 12 ? IN : 0) : SET;
        unsigned base = p->total + (p->lfo && f->runs == 1 ? tremolo(f, p, f->lfo) : 0), low = 0x3ff;
        if (p->state == RELEASE && p->att >= f->top) raw[0] = 0x3ff0000 | n, raw[1] = 0;
        else if (p->until >= f->end && !(noisy && s == 3)) low = level(f, p->att, base), raw[0] = low << 16 | n, raw[1] = 0, settled = false;
        else
        {
            // Noise is linear in the attenuation and has no cutoff.
            if (noisy && s == 3) f->quiet = 0x3ff;
            low = envelope(f, p, base, raw, fm_samples(n), f->tick, f->wait), settled = false;
            if (FM_THIN) thin(raw);
            if (noisy && s == 3) f->quiet = 0x380;
        }
        if (noisy && s == 3)
        {
            if (sound) noise(f, raw, p, out), used = true;
            continue;
        }
#ifndef FM_EXACT
#define FM_EXACT 0
#endif
        if ((!sound && !(FM_EXACT && !s && low < QUIET)) || low >= QUIET)
        {
            play(f, p, &run, raw, n, NULL);
            if (!s) h->last = h->prev = 0;
            if ((how & SUM) == SET) have = false;
            continue;
        }
        int kind = how & IN && have ? 1 : 0, add = 1;
        run.in = mod;
        run.out = out;
        if (!s && h->feedback) kind = 2, run.shift = 10 + FM_THIN - h->feedback, run.last = h->last, run.prev = h->prev;
        if (how & MOD)
        {
            add = (how & ADD) && have;
            run.out = mod;
            // The older OPLs modulate with the sample before.
            if (f->delay && !drum) *run.out++ = h->last;
            have = true;
        }
        else if (drum) run.out = mod, add = 0;
        if (kind < 2 && !(how & MOD) && !drum && !FM_EXACT)
        {
            run.wave = (const uint16_t *)(p->wave ? f->tone[p->wave - 1] : f->sine);
            run.power = fm_gain;
            play(f, p, &run, raw, n, p->wave ? kind ? fm_full_mod : fm_full_plain : kind ? fm_tone_mod : fm_tone_plain);
        }
        else
        {
            run.wave = p->wave ? f->wave[p->wave - 1] : fm_sine;
            run.power = fm_power;
            play(f, p, &run, raw, n, kernels[p->wave != 0][kind][add]);
        }
        if (!s) h->prev = kind == 2 ? run.prev : 0, h->last = kind == 2 ? run.last : add ? 0 : run.out[-1];
        if (how & MOD) continue;
        used = true;
        if (drum)
            for (int k = 0; k < n; k++) out[k] += 2 * mod[k];
    }
    h->idle = settled;
    if (!used) return 0;
    if (clip)
        for (int i = 0; i < n; i++)
        {
            int32_t v = mix[i];
            bus[pan][i] += v > 8191 ? 8191 : v < -8192 ? -8192 : v;
        }
    return 1u << pan;
}

// Attenuation << 1 | sign of a wave at a 10-bit phase.
static unsigned wave_at(const fm_t *f, const op_t *o, unsigned phase)
{
    return o->wave ? f->wave[o->wave - 1][phase & 1023] : fm_sine[(phase & 256 ? ~phase : phase) & 255] | (phase >> 9 & 1);
}

static inline int32_t drum_level(unsigned wave, unsigned env)
{
    int32_t v = 2 * volume((wave >> 1) + env * 4);
    return wave & 1 ? -v : v;
}

// Channels 7 and 8 of the OPLs as hi-hat, snare drum, tom-tom and cymbal. Two
// phases and noise make the waves.
APART static unsigned drum_kit(fm_t *f, int32_t *const *bus, uint32_t *raw, int n)
{
    enum { PART = 32, HAT = 0, SNARE = 1, TOM = 2, RIDE = 3 };
    unsigned pan[2] = {f->ch[7].bus & 3, f->ch[8].bus & 3}, used = 0;
    uint32_t tick = f->tick;
    uint16_t env[4][PART], phase[4][PART];
    const lfo_t *r = f->lfo;
    int left = r->n;
    for (int at = 0, k; at < n; at += k, left -= k)
    {
        if (!left) r++, left = r->n;
        k = min_u(min_u(n - at, PART), left);
        uint32_t end = tick + fm_samples(k), noise = 0, pick = 0;
        for (int i = 0; i < k; i++)
        {
            uint32_t v = f->lfsr << 1;
            f->lfsr = v |= (v >> 23 ^ v >> 9 ^ v >> 8 ^ v >> 1) & 1;
            noise |= (v >> 23 & 1) << i;
        }
        unsigned on = 0;
        for (int s = 0; s < 4; s++)
        {
            op_t *o = &f->op[14 + s];
            unsigned base = o->total + tremolo(f, o, r), low = level(f, o->att, base);
            if (o->until >= end) raw[0] = low << 16 | k, raw[1] = 0;
            else
            {
                low = envelope(f, o, base, raw, end - tick, tick, 0);
                if (FM_THIN) thin(raw);
            }
            if (low < QUIET) on |= 1 << s;
            uint32_t step = o->lfo >> 4 ? phase_step(f, o, r->pm) : o->step, x = o->phase;
            uint16_t *e = env[s], *p = phase[s];
            for (const uint32_t *seg = raw; *seg; seg++)
            {
                unsigned now = *seg >> 16, hold = *seg & HOLD;
                for (int left = *seg & 255; left; left--)
                {
                    x = hold ? step : x + step;
                    *e++ = now;
                    *p++ = x >> 22;
                }
            }
            o->phase = x;
        }
        tick = end;
        if (pan[0] == 3) on &= ~(1 << HAT | 1 << SNARE);
        if (pan[1] == 3) on &= ~(1 << TOM | 1 << RIDE);
        if (!on) continue;
        // Hi-hat, snare drum and cymbal only take a few places of the wave.
        if (on & (1 << HAT | 1 << RIDE))
            for (int i = 0; i < k; i++)
            {
                unsigned hat = phase[HAT][i], ride = phase[RIDE][i];
                pick |= (((hat >> 2 ^ hat >> 7) | hat >> 3 | (ride >> 5 ^ ride >> 3)) & 1) << i;
            }
        for (int s = 0; s < 4; s++)
        {
            if (!(on >> s & 1)) continue;
            const op_t *o = &f->op[14 + s];
            const uint16_t *e = env[s];
            int32_t *out = bus[pan[s >> 1]] + at;
            used |= 1u << pan[s >> 1];
            unsigned w[4];
            for (unsigned i = 0; i < 4; i++)
            {
                // Bit 1: pick, or the phase of the hi-hat. Bit 0: noise.
                static const uint16_t places[3][4] = {{0xd0, 0x34, 0x234, 0x2d0}, {0x100, 0, 0x200, 0x300}, {0x100, 0x100, 0x300, 0x300}};
                w[i] = wave_at(f, o, places[s == HAT ? 0 : s == SNARE ? 1 : 2][i]);
            }
            for (int i = 0; i < k; i++)
            {
                if (e[i] >= QUIET) continue;
                unsigned high = noise >> i & 1, wave;
                if (s == TOM) wave = wave_at(f, o, phase[TOM][i]);
                else wave = w[(s == SNARE ? phase[HAT][i] >> 7 & 2 : (pick >> i & 1) << 1) | high];
                out[i] += drum_level(wave, e[i]);
            }
        }
    }
    return used;
}

// The envelope clock after n samples.
static void look(fm_t *f, uint32_t n)
{
    uint32_t t = f->wait;
    f->end = f->tick + (n > t ? (n - 1 - t) / f->divider + 1 : 0);
}

static void advance(fm_t *f, uint32_t n)
{
    f->wait += (f->end - f->tick) * f->divider - n;
    f->tick = f->end;
}

static void refresh_all(fm_t *f)
{
    f->dirty = 0;
    for (int c = 0; c < f->channels; c++)
        if (f->ch[c].dirty) refresh(f, c);
}

static void pass(fm_t *f, int c, uint32_t frames, uint32_t tick, uint32_t wait)
{
    ch_t *h = &f->ch[c];
    const uint32_t n = fm_samples(frames);
    for (int s = 0; s < f->slots; s++)
    {
        op_t *o = &f->op[c * f->slots + s];
        uint32_t from = 0;
        if (o->ssg && n > 2048)
        {
            // Loops repeat: the last part is close enough.
            from = (n - 2048) / f->divider;
            tick += from;
            from *= f->divider;
        }
        // The next step may be far away.
        if ((o->state != RELEASE || o->att < f->top) && (o->until <= tick || o->until - tick < n))
            envelope(f, o, o->total, NULL, n - from, tick, wait);
        o->phase += o->step * frames;
        if (from) tick -= from / f->divider;
    }
    h->last = h->prev = 0;
}

// Without sound time passes for a channel only when something happens to it.
static void catch_up(fm_t *f, int c)
{
    ch_t *h = &f->ch[c];
    uint32_t n = f->passed - h->done;
    if (!n) return;
    h->done = f->passed;
    if (!h->idle) pass(f, c, n, h->tick, h->wait);
    h->tick = f->tick;
    h->wait = f->wait;
}

unsigned fm_render(fm_t *f, int32_t *const *bus, int32_t *work, int n)
{
    unsigned used = 0;
    if (f->passed)
    {
        for (int c = 0; c < f->channels; c++) catch_up(f, c), f->ch[c].done = 0;
        f->passed = 0;
    }
    if (f->dirty) refresh_all(f);
    lfo(f, fm_samples(n));
    look(f, fm_samples(n));
    int channels = f->rhythm ? 7 : f->channels;
    for (int c = 0; c < channels; c++) used |= channel(f, c, bus, work, n);
    if (f->rhythm)
    {
        used |= drum_kit(f, bus, (uint32_t *)work, n);
        for (int c = 9; c < f->channels; c++) used |= channel(f, c, bus, work, n);
    }
    advance(f, fm_samples(n));
    return used;
}

void fm_skip(fm_t *f, uint32_t n)
{
    if (!n) return;
    if (f->dirty) refresh_all(f);
    if (!f->passed)
        for (int c = 0; c < f->channels; c++) f->ch[c].tick = f->tick, f->ch[c].wait = f->wait;
    f->passed += n;
    n = fm_samples(n);
    look(f, n);
    advance(f, n);
    if (f->kind == FM_OPM) f->counter += ((16 | (f->reg[0x18] & 15)) << (f->reg[0x18] >> 4)) * n;
    else if (f->kind > FM_OPM)
    {
        f->counter = (f->counter + n) % (210 * 64);
        f->pm_counter += n;
    }
    else if (f->kind != FM_OPN && f->reg[0x22] & 8)
    {
        uint32_t length = lfo_period[f->reg[0x22] & 7], left = f->lfo_low <= length ? length + 1 - f->lfo_low : 0;
        if (n <= left) f->lfo_low += n;
        else
        {
            f->counter += (n - left - 1) / length + 1;
            f->lfo_low = 2 + (n - left - 1) % length;
        }
    }
}

void fm_mute(fm_t *f, uint32_t channels)
{
    f->muted = channels;
}

static int waves(fm_kind_t kind)
{
    return kind == FM_OPL2 ? 3 : kind == FM_OPL3 ? 7 : kind >= FM_OPLL ? 1 : 0;
}

size_t fm_size(fm_kind_t kind)
{
    (void)kind;
    return sizeof(fm_t);
}

size_t fm_waves_size(fm_kind_t kind)
{
    return 512 + 2 * waves(kind) * 2048;
}

static unsigned half_sine(unsigned i) { return fm_sine[(i & 256 ? ~i : i) & 255]; }

void fm_waves_init(void *mem, fm_kind_t kind)
{
    int16_t *first = mem, (*tone)[1024] = (void *)(first + 256);
    uint16_t (*wave)[1024] = (void *)(tone + waves(kind));
    for (int i = 0; i < 256; i++) first[i] = volume(fm_sine[i] >> 1);
    for (int w = 1; w <= waves(kind); w++)
        for (int i = 0; i < 1024; i++)
        {
            unsigned half = i >> 9, sine = half_sine(i), zero = fm_sine[0], v = 0;
            switch (w)
            {
            case 1: v = half ? zero : sine; break;
            case 2: v = sine; break;
            case 3: v = i & 256 ? zero : sine; break;
            case 4: v = half ? zero : half_sine(i * 2) | (i >> 8 & 1); break;
            case 5: v = half ? zero : half_sine(i * 2); break;
            case 6: v = half; break;
            case 7: v = (half ? 1023 - i : i) << 4 | half; break;
            }
            wave[w - 1][i] = v;
            tone[w - 1][i] = v & 1 ? -volume(v >> 1) : volume(v >> 1);
        }
}

fm_t *fm_init(void *mem, fm_kind_t kind, const void *tables)
{
    static const uint8_t channels[] = {3, 6, 6, 8, 9, 9, 18, 9, 6};
    fm_t *f = mem;
    memset(f, 0, sizeof(*f));
    f->sine = tables;
    f->tone = (const int16_t (*)[1024])(f->sine + 256);
    f->wave = (const uint16_t (*)[1024])(f->tone + waves(kind));
    f->kind = kind;
    f->opll = kind >= FM_OPLL;
    f->delay = f->opll || kind == FM_OPL || kind == FM_OPL2;
    f->channels = channels[kind];
    f->slots = kind <= FM_OPM ? 4 : 2;
    f->divider = kind <= FM_OPM ? 3 : 1;
    f->quiet = f->opll ? 0x1fb : 0x380;
    f->top = f->opll ? 0x1fc : 0x3ff;
    f->full = f->opll ? 60 : 62;
    f->wait = f->divider - 1;
    f->tick = 1;
    f->lfsr = 1;
    for (int i = 0; i < 36; i++) f->op[i].att = f->top, f->op[i].state = RELEASE;
    // Both sides are on from the start.
    if (kind == FM_OPM) memset(f->reg + 0x20, 0xc0, 8);
    if (kind == FM_OPNA || kind == FM_OPN2) memset(f->reg + 0xb4, 0xc0, 3), memset(f->reg + 0x1b4, 0xc0, 3);
    touch(f, 0, f->channels - 1);
    return f;
}

unsigned fm_levels(const fm_t *f, uint8_t *out)
{
    for (int c = 0; c < f->channels; c++)
    {
        const ch_t *h = &f->ch[c];
        const op_t *o = &f->op[c * f->slots];
        unsigned low = 508, count = h->bus & 4 ? 4 : f->slots;
        bool on = !h->idle && !(h->bus & 8) && (h->bus & 3) != 3 && !(f->muted >> c & 1);
        for (unsigned i = 0; i < count && on; i++)
        {
            const op_t *p = h->bus & 4 && i > 1 ? o + 4 + i : o + i;
            if (carriers[h->algorithm] >> i & 1) low = min_u(low, p->att + p->total);
        }
        out[c] = 127 - low / 4;
    }
    return f->channels;
}
