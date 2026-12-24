#include <string.h>
#include "chip.h"
#include "tables.h"
#include "decoder.h"

enum { ATTACK, DECAY, RELEASE };
enum { WRAP = 0x7fff };             // Turn of the 15-bit register that times the envelope
#define TAPS 0x144a25u              // Bits of the noise register that the converter gets
#define HALF 0x80000000u

// Clocks for a step of the envelope: the register runs from all ones to the value that the chip
// compares with, plus one clock (K. Horton and J. Gevaryahu, from the die of a 6581).
static const uint16_t periods[16] = {9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251};

static inline int32_t since(uint32_t now, uint32_t then) { return (int32_t)(now - then); }
static inline int32_t high(int32_t a, int32_t b) { return (int64_t)a * b >> 32; }

// --- Sums, in chip_arm.s for the console. delta, gain and levels >> 16: 16 bits ----------------------------------

void sid_kernel(int32_t *out, const int16_t *row, int32_t delta);
int32_t sid_ramp(int32_t *out, int n, int32_t level, int32_t slope, int32_t gain);
void sid_flat(int32_t *out, int n, int32_t value);
typedef struct { int32_t *out; const int16_t *table; uint32_t phase, inc; int32_t bits, gain, n; } walk_t;
void sid_walk(walk_t *w);

#ifndef __arm__
void sid_kernel(int32_t *out, const int16_t *row, int32_t delta)
{
    for (int k = 0; k < KERNEL; k++) out[k] += row[k] * delta;
}

int32_t sid_ramp(int32_t *out, int n, int32_t level, int32_t slope, int32_t gain)
{
    for (int i = 0; i < n; i++, level += slope) out[i] += (level >> 16) * gain;
    return level;
}

void sid_flat(int32_t *out, int n, int32_t value)
{
    for (int i = 0; i < n; i++) out[i] += value;
}

void sid_walk(walk_t *w)
{
    uint32_t phase = w->phase;
    for (int i = 0; i < w->n; i++, phase += w->inc)
    {
        const int16_t *at = w->table + (phase >> (32 - w->bits));
        int32_t part = phase << w->bits >> 17;          // 15 bits
        w->out[i] += (at[0] + ((at[1] - at[0]) * part >> 15)) * w->gain;
    }
    w->phase = phase;
}
#endif

// --- Models ---------------------------------------------------------------------------------------------------

// Several waveforms on the same lines pull each other up or down. After jsSID by Mihaly Horvath (README.md):
// a line is up if the sum of all lines reaches a level, each weighted with a power of its distance.
// sums: 12 * 128 words of room.
static void share(int32_t *sums, const uint16_t *pull)
{
    for (int j = 0; j < 12; j++) for (int half = 0; half < 2; half++) for (int code = 0; code < 64; code++)
    {
        int32_t sum = 0;
        for (int k = 0; k < 6; k++)
        {
            int far = k + 6 * half - j, part = pull[far < 0 ? -far : far];
            sum += code >> k & 1 ? part : -part;
        }
        sums[j * 128 + half * 64 + code] = sum;
    }
}

static unsigned shared(const int32_t *sums, unsigned lines, int least)
{
    unsigned out = 0;
    for (int j = 0; j < 12; j++, sums += 128) if (sums[lines & 63] + sums[64 + (lines >> 6)] >= least) out |= 1 << j;
    return out;
}

static int32_t converted(unsigned code, const uint16_t *ladder, int bits)
{
    int32_t sum = 0;
    for (int i = 0; i < bits; i++) if (code >> i & 1) sum += ladder[i];
    return sum;                         // Of 65536
}

// Level of a 12-bit code. The middle of the 6581 is below that of the converter.
static int32_t level_of(bool mos8580, unsigned code)
{
    if (mos8580) return (int32_t)(code << 19) + (code >> 5) - (1 << 30);
    return (int32_t)((uint32_t)converted(code, sid_ladder12, 12) * 32767u) - (1 << 29);
}

static uint32_t tangent(uint32_t hz, uint32_t rate)
{
    // Parts of 128 of half the rate, 16 fraction bits
    uint32_t at = ((uint64_t)hz << 24) / rate, i = at >> 16;
    if (i >= 115) return sid_tan[115];                  // With 1 / Q below 8
    return sid_tan[i] + ((uint64_t)(sid_tan[i + 1] - sid_tan[i]) * (at & 0xffff) >> 16);
}

// Half as many samples: only harmonics below a quarter of the new number stay.
static void halve(int16_t *out, const int16_t *in, int n)
{
    static const int16_t taps[11] = {8128, 7298, 5146, 2546, 429, -734, -968, -604, -127, 173, 212};
    enum { ALL = 34870 };
    for (int i = 0; i < n / 2; i++)
    {
        int32_t v = in[2 * i] * taps[0];
        for (int k = 1; k < 11; k++) v += (in[(2 * i + k) & (n - 1)] + in[(2 * i - k) & (n - 1)]) * taps[k];
        v = (int64_t)v * (int32_t)((1ll << 45) / ALL) >> 45;
        out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    out[n / 2] = out[0];
}

void model_init(model_t *m, bool mos8580, uint32_t rate, int16_t *tables)
{
    memset(m, 0, sizeof(*m));
    m->low = level_of(mos8580, 0);
    m->high = level_of(mos8580, 4095);
    // The steps of the converter show where the upper bits change. In between it is close to straight.
    m->saw_shift = mos8580 ? 31 : 29;
    m->tri_shift = mos8580 ? 31 : 28;
    for (int kind = 0; kind < 2; kind++)
    {
        int bits = 32 - (kind ? m->tri_shift : m->saw_shift), n = 1 << bits;
        for (int i = 0; i < n; i++)
        {
            unsigned from = i << (12 - bits), to = from + (1 << (12 - bits)) - 1;
            if (kind) from = from & 2048 ? (~from * 2 + 1) & 4095 : (from * 2) & 4095, to = to & 2048 ? (~to * 2) & 4095 : (to * 2 + 1) & 4095;
            int32_t start = level_of(mos8580, from), end = level_of(mos8580, to);
            // From the first code of the piece to the last, whose number is one less than their count.
            int32_t slope = (int32_t)(((int64_t)end - start) * (1 << 30) >> (32 - bits));
            if (mos8580) slope = kind ? i ? -(1 << 30) : 1 << 30 : 1 << 29, start = i ? kind ? (1 << 30) - 1 : 0 : -(1 << 30);
            if (kind) m->tri[i].at = start, m->tri[i].slope = slope;
            else m->saw[i].at = start, m->saw[i].slope = slope;
        }
        for (int i = 0; i < n && !(mos8580 && (kind || i)); i++)
        {
            int last = (i + n - 1) & (n - 1);
            int32_t at = kind ? m->tri[last].at : m->saw[last].at, slope = kind ? m->tri[last].slope : m->saw[last].slope;
            int32_t end = at + (int32_t)(((int64_t)slope << (32 - bits)) >> 30);
            // The fall of a new saw is all of the range and too much for the type.
            if (mos8580) end = (1 << 30) - 1, slope = 1 << 29;
            if (kind) m->tri[i].jump = m->tri[i].at - end, m->tri[i].bend = m->tri[i].slope - slope;
            else m->saw[i].jump = m->saw[i].at - end, m->saw[i].bend = m->saw[i].slope - slope;
        }
    }
    for (int i = 0; i < 256; i++)
    {
        m->noise[i] = level_of(mos8580, i << 4) >> 16;
        m->gain[i] = mos8580 ? i * 64 : converted(i, sid_ladder8, 8) >> 2;
    }
    // One is 32768.
    static const uint16_t pulls[2][12] = {
        {13107, 5461, 2276, 948, 395, 165, 69, 29, 12, 5, 2, 1},                // 0.8 / 2.4^n / 2
        {22938, 12072, 6354, 3344, 1760, 926, 488, 257, 135, 71, 37, 20}};      // 1.4 / 1.9^n / 2
    static const uint16_t least[2] = {20972, 22282};
    for (int kind = 0; kind < 3; kind++)
    {
        int16_t *table = m->mixed[kind] = tables + kind * (MODEL_TABLES / 3);
        int32_t *sums = (int32_t *)(table + 4100);
        share(sums, pulls[kind > 0]);
        for (unsigned i = 0; i < 4096; i++)
        {
            unsigned lines = kind == 1 ? (i & 2048 ? ~i : i) << 1 & 4095 : mos8580 ? i : i & 2047;
            table[i] = level_of(mos8580, shared(sums, lines, least[kind > 0])) >> 16;
        }
        table[4096] = table[0];
        for (int n = 4096; n > 32; table += n + 1, n >>= 1) halve(table + n + 1, table, n);
    }
    if (mos8580) m->tri[0].bend = INT32_MAX, m->tri[1].bend = -INT32_MAX;
    m->dc = mos8580 ? 1 << 23 : 5 << 24;
    uint64_t pole = (uint64_t)tangent(16000, rate) << 31;
    m->pole = pole / ((1 << 24) + (pole >> 31));
    for (int i = 0; i < 2048; i++)
    {
        uint32_t hz = 30 + i * 12500 / 2048;
        if (!mos8580)
        {
            uint32_t at = converted(i, sid_ladder11, 11) * 64u, k = at >> 16;
            hz = sid_curve[k] + ((sid_curve[k + 1] - sid_curve[k]) * (at & 0xffff) >> 16);
        }
        m->cutoff[i] = tangent(hz, rate) << 4;          // 28 fraction bits
    }
    // 1 / Q: 2^((4 - n) / 8) for the 8580, 8 / n up to the root of 2 for the 6581
    static const uint16_t eighths[16] = {23170, 21247, 19484, 17867, 16384, 15024, 13777, 12634, 11585, 10624, 9742, 8933, 8192, 7512, 6889, 6317};
    for (int i = 0; i < 16; i++) m->damp[i] = mos8580 ? eighths[i] << 14 : i < 6 ? 23170 << 14 : (8u << 28) / i;
}

// --- Voices ---------------------------------------------------------------------------------------------------

static inline unsigned wave(const voice_t *v) { return v->control >> 4; }

static unsigned noise_code(uint32_t r)
{
    return (r >> 13 & 128) | (r >> 12 & 64) | (r >> 9 & 32) | (r >> 7 & 16) | (r >> 6 & 8) | (r >> 3 & 4) | (r >> 1 & 2) | (r & 1);
}

static inline bool pulse_high(const voice_t *v) { return v->control & TEST || v->phase >= v->pw; }

static int octave(uint32_t inc)
{
    int k = 0;
    while (inc >> (20 + k) >= 2 && k < 7) k++;
    return k;
}

static inline const int16_t *mixed_table(const model_t *m, unsigned kind, int k)
{
    return m->mixed[kind] + 8192 - (8192 >> k) + k;
}

static int32_t mixed_level(const model_t *m, const voice_t *v, unsigned kind, uint32_t phase)
{
    int k = octave(v->inc);
    return mixed_table(m, kind, k)[phase >> (20 + k)] * 65536;
}

// The table for waveforms 3, 5, 6 and 7
static inline unsigned mix_kind(unsigned w) { return w == 5 ? 1 : w == 6 ? 2 : 0; }

static int32_t level(const model_t *m, const voice_t *v)
{
    unsigned w = wave(v);
    uint32_t p = v->phase, q = p ^ (uint32_t)v->flip << 31;
    switch (w)
    {
    case 0: return v->held;
    case 1: return m->tri[q >> m->tri_shift].at + (int32_t)((int64_t)(q & ((1u << m->tri_shift) - 1)) * m->tri[q >> m->tri_shift].slope >> 30);
    case 2: return m->saw[p >> m->saw_shift].at + (int32_t)((int64_t)(p & ((1u << m->saw_shift) - 1)) * m->saw[p >> m->saw_shift].slope >> 30);
    case 4: return pulse_high(v) ? m->high : m->low;
    case 8: return m->noise[noise_code(v->lfsr)] * 65536;
    case 5: case 6: case 7: if (!pulse_high(v)) return m->low; // fall through
    case 3: return mixed_level(m, v, mix_kind(w), w == 5 ? q : p);
    }
    return m->low;
}

static void tune(const beat_t *b, chip_t *c, voice_t *v)
{
    const uint8_t *r = c->regs + (v - c->voice) * 7;
    v->step = v->control & TEST ? 0 : (r[0] | r[1] << 8) << 8;
    v->inc = (uint64_t)v->step * b->clocks >> 24;
    if (!v->inc) return;
    int lead = __builtin_clz(v->inc);
    uint32_t top = v->inc << lead, x = 0xffffffffu / (top >> 15);
    x = x > 0xffff ? 0xffffffff : x << 16;
    int64_t rest = (int64_t)((1ull << 63) - (uint64_t)top * x);
    x += (int32_t)((int64_t)(int32_t)(rest >> 32) * (x >> 1) >> 30);
    v->inverse = x;
    v->shift = 43 - lead;
}

// --- Envelope -------------------------------------------------------------------------------------------------

static uint8_t sustain(const voice_t *v) { return (v->sr >> 4) * 17; }

static uint16_t period_of(const voice_t *v)
{
    return periods[v->state == ATTACK ? v->ad >> 4 : v->state == DECAY ? v->ad & 15 : v->sr & 15];
}

static void envelope_rest(voice_t *v)
{
    v->still = v->frozen || (v->state == DECAY && v->env == sustain(v));
}

// The turn of the timer that counts, at v->due.
static void envelope_step(voice_t *v)
{
    v->due += v->period;
    v->expo = 0;
    if (v->state == ATTACK)
    {
        if (++v->env == 255)
        {
            v->due -= v->period;
            v->state = DECAY;
            v->period = period_of(v);
            v->due += v->period;
        }
    }
    else if (v->state == RELEASE || v->env != sustain(v)) v->env--;
    switch (v->env)
    {
    case 255: v->expo_period = 1; break;
    case 93: v->expo_period = 2; break;
    case 54: v->expo_period = 4; break;
    case 26: v->expo_period = 8; break;
    case 14: v->expo_period = 16; break;
    case 6: v->expo_period = 30; break;
    case 0: v->expo_period = 1; v->frozen = true; break;
    }
    envelope_rest(v);
}

// Clock of the next step. The timer has to go around several times in the lower part of a decay.
static inline uint32_t envelope_next(const voice_t *v)
{
    return v->state == ATTACK ? v->due : v->due + (v->expo_period - 1u - v->expo) * v->period;
}

// Brings the counters to the clock t, which no step is before.
static void envelope_catch(voice_t *v, uint32_t t)
{
    int32_t behind = since(t, v->due);
    if (behind < 0) return;
    uint32_t n = 1;
    if (behind >= v->period) n += (uint32_t)behind / v->period;
    v->due += n * v->period;
    if (v->state == ATTACK) v->expo = 0;
    else if ((n += v->expo) >= v->expo_period) v->expo = v->expo_period == 1 ? 0 : n % v->expo_period;
    else v->expo = n;
}

// After a change of the registers or the state at the clock t. The timer goes on from where it is: if that
// is past the new period, it has to go around first.
static void envelope_set(voice_t *v, uint32_t t)
{
    envelope_catch(v, t);
    uint32_t left = v->due - t, at = left <= v->period ? v->period - left : WRAP + v->period - left;
    v->period = period_of(v);
    v->due = t + (at < v->period ? v->period - at : WRAP + v->period - at);
    envelope_rest(v);
}

// --- Drawing ----------------------------------------------------------------------------------------------------

typedef struct { const sid_t *s; int32_t *bus; int gain, change, next; } pen_t;

static inline uint32_t frames(const beat_t *b, uint32_t t) { return ((uint64_t)(t - b->start) * b->scale >> 16) + b->offset; }
uint32_t sid_time(const beat_t *b, uint32_t t) { return frames(b, t); }
static inline int first(uint32_t time) { return (time + (1 << TIME) - 1) >> TIME; }

static void pen_next(pen_t *p, int at)
{
    while (p->next <= at) p->gain = p->s->beat->env[p->change].gain, p->next = p->s->beat->env[++p->change].at;
}

static void draw_line(pen_t *p, int from, int to, int32_t level, int32_t slope)
{
    while (from < to)
    {
        if (p->next <= from) pen_next(p, from);
        int end = to < p->next ? to : p->next;
        if (!p->gain) level += slope * (end - from);
        else if (!slope) sid_flat(p->bus + from + DELAY, end - from, (level >> 16) * p->gain);
        else level = sid_ramp(p->bus + from + DELAY, end - from, level, slope, p->gain);
        from = end;
    }
}

// Tables keep the parts below 1 / 64 frame.
static inline void draw_jump(pen_t *p, uint32_t time, int32_t jump)
{
    int at = first(time);
    if (p->next <= at) pen_next(p, at);
    int32_t delta = (jump >> 16) * p->gain >> 14;
    if (delta) sid_kernel(p->bus + at, sid_step[((at << TIME) - time) >> (TIME - 6)], delta);
}

static inline void draw_bend(pen_t *p, uint32_t time, int32_t bend)
{
    int at = first(time);
    int32_t delta = (bend >> 16) * p->gain >> 17;
    if (delta) sid_kernel(p->bus + at, sid_bend[((at << TIME) - time) >> (TIME - 6)], delta);
}

// A jump at a register write, with the envelope as it is.
static void draw_now(const sid_t *s, const voice_t *v, uint32_t t, int bus, int32_t jump)
{
    if (!s->beat->sound || !jump || bus > 1) return;
    pen_t p = {s, s->analog->bus[bus], s->model->gain[v->env], 0, 1 << 30};
    draw_jump(&p, frames(s->beat, t), jump);
}

static inline uint32_t duration(const voice_t *v, uint32_t distance) { return (uint64_t)distance * v->inverse >> v->shift; }

static void draw_pieces(pen_t *pen, const voice_t *v, const piece_t *piece, int shift, uint32_t p, uint64_t left, uint32_t time, uint32_t end)
{
    uint32_t span = 1u << shift;
    for (;;)
    {
        uint32_t off = p & (span - 1), distance = span - off, stop = end;
        const piece_t *now = piece + (p >> shift);
        bool last = distance > left;
        if (!last && (stop = time + duration(v, distance)) > end) stop = end;
        int from = first(time), to = first(stop);
        if (to > from)
        {
            int32_t slope = (int64_t)v->inc * now->slope >> 30;
            draw_line(pen, from, to, now->at + (int32_t)((int64_t)off * now->slope >> 30) + (int32_t)((int64_t)slope * ((from << TIME) - time) >> TIME), slope);
        }
        if (last) return;
        left -= distance;
        p += distance;
        time = stop;
        now = piece + (p >> shift);
        if (now->jump) draw_jump(pen, time, now->jump);
        else pen_next(pen, first(time));
        if (now->bend) draw_bend(pen, time, (int64_t)v->inc * now->bend >> 30);
    }
}

// A pulse, or what a pulse lets through of a table.
static void draw_pulse(pen_t *pen, const model_t *m, const voice_t *v, int kind, uint32_t turn, uint64_t left, uint32_t time, uint32_t end)
{
    uint32_t p = v->phase;
    bool up = kind == 0 || pulse_high(v);
    int k = octave(v->inc);
    const int16_t *table = kind < 0 ? NULL : mixed_table(m, kind, k);
    for (;;)
    {
        // Without a pulse the table goes on and on.
        uint32_t distance = up ? -p : v->pw - p, stop = end;
        bool last = kind == 0 || (up && !v->pw) || distance > left;
        if (!last && (stop = time + duration(v, distance)) > end) stop = end;
        int from = first(time), to = first(stop);
        if (!up || !table) draw_line(pen, from, to, up ? m->high : m->low, 0);
        else
        {
            walk_t w = {.table = table, .phase = (p ^ turn) + (uint32_t)((uint64_t)v->inc * ((from << TIME) - time) >> TIME), .inc = v->inc, .bits = 12 - k};
            while (from < to)
            {
                pen_next(pen, from);
                int until = to < pen->next ? to : pen->next;
                w.out = pen->bus + from + DELAY;
                w.n = until - from;
                w.gain = pen->gain;
                if (w.gain) sid_walk(&w);
                else w.phase += w.inc * w.n;
                from = until;
            }
        }
        if (last) return;
        left -= distance;
        p += distance;
        time = stop;
        up = !up;
        int32_t top = table ? table[((up ? p : p - 1) ^ turn) >> (20 + k)] * 65536 : m->high;
        if (v->pw) draw_jump(pen, time, up ? top - m->low : m->low - top);
    }
}

static inline uint32_t shifted(uint32_t r, unsigned n)
{
    return (r << n | (((r >> (23 - n)) ^ (r >> (18 - n))) & ((1u << n) - 1))) & 0x7fffff;
}

static void draw_noise(pen_t *pen, const model_t *m, voice_t *v, uint64_t left, uint32_t time, uint32_t end)
{
    // The register moves when bit 19 of the accumulator rises.
    uint32_t distance = 0x10000000 - ((v->phase - 0x08000000) & 0x0fffffff), r = v->lfsr;
    int32_t now = m->noise[noise_code(r)];
    for (;; distance = 0x10000000)
    {
        bool last = distance > left;
        uint32_t stop = end;
        if (!last && (stop = time + duration(v, distance)) > end) stop = end;
        draw_line(pen, first(time), first(stop), now * 65536, 0);
        if (last) break;
        left -= distance;
        time = stop;
        r = shifted(r, 1);
        int32_t next = m->noise[noise_code(r)];
        draw_jump(pen, time, (next - now) * 65536);
        now = next;
    }
}

// Clocks the noise register for a way of the accumulator.
static void noise_run(voice_t *v, uint64_t way)
{
    uint32_t n = (((v->phase - 0x08000000) & 0x0fffffff) + way) >> 28;
    if (wave(v) > 8)
    {
        // Other waveforms write zeros into the register, and soon nothing else is in it.
        for (int i = n < 32 ? n : 32; i; i--) v->lfsr = shifted(v->lfsr, 1) & ~TAPS;
        return;
    }
    for (; n > 16; n -= 16) v->lfsr = shifted(v->lfsr, 16);
    if (n) v->lfsr = shifted(v->lfsr, n);
}

static void voice_run(const sid_t *s, voice_t *v, uint32_t t)
{
    int32_t clocks = since(t, v->at);
    if (clocks <= 0) return;
    beat_t *b = s->beat;
    const model_t *m = s->model;
    uint64_t way = (uint64_t)v->step * clocks;
    uint32_t due = v->still ? t + 1 : envelope_next(v);
    if (!b->sound) while (since(t, due) >= 0) v->due = due, envelope_step(v), due = v->still ? t + 1 : envelope_next(v);
    else
    {
        // The steps of the envelope, the last of each frame
        int n = 0;
        pen_t pen = {.s = s, .gain = m->gain[v->env]};
        for (; since(t, due) >= 0; due = v->still ? t + 1 : envelope_next(v))
        {
            int at = first(frames(b, due));
            v->due = due;
            envelope_step(v);
            if (n && b->env[n - 1].at == at) n--;
            b->env[n].at = at;
            b->env[n++].gain = m->gain[v->env];
        }
        b->env[n].at = 0xffff;
        pen.next = b->env[0].at;
        if (v->route < 2 && (pen.gain || n))
        {
            pen.bus = s->analog->bus[v->route];
            uint32_t from = frames(b, v->at), to = frames(b, t), turn = (uint32_t)v->flip << 31;
            unsigned w = wave(v);
            if (w == 0 && since(t, v->held_until) >= 0 && v->held != m->low)
            {
                uint32_t mid = since(v->held_until, v->at) > 0 ? frames(b, v->held_until) : from;
                draw_line(&pen, first(from), first(mid), v->held, 0);
                draw_jump(&pen, mid, m->low - v->held);
                draw_line(&pen, first(mid), first(to), m->low, 0);
            }
            else if (!v->step || w == 0 || w > 8) draw_line(&pen, first(from), first(to), level(m, v), 0);
            else if (w == 1) draw_pieces(&pen, v, m->tri, m->tri_shift, v->phase ^ turn, way, from, to);
            else if (w == 2) draw_pieces(&pen, v, m->saw, m->saw_shift, v->phase, way, from, to);
            else if (w == 8) draw_noise(&pen, m, v, way, from, to);
            else draw_pulse(&pen, m, v, w == 4 ? -1 : (int)mix_kind(w), w == 5 ? turn : 0, way, from, to);
        }
    }
    if (wave(v) == 0 && since(t, v->held_until) >= 0) v->held = m->low, v->held_until = t + (1u << 30);
    noise_run(v, way);
    if (since(t, v->due) > 1 << 24) envelope_catch(v, t);           // Before it is too long ago to tell
    v->phase += (uint32_t)way;
    v->at = t;
}

// --- Voices that depend on each other -----------------------------------------------------------------------------

static inline int source(int i) { return i ? i - 1 : 2; }
static inline bool rings(const voice_t *v) { return (v->control & (RING | TRI | SAW)) == (RING | TRI); }

static inline uint32_t phase_at(const voice_t *v, uint32_t t) { return v->phase + v->step * (t - v->at); }

static void run_all(const sid_t *s, uint32_t t)
{
    chip_t *c = s->chip;
    if (c->linked && since(t, c->voice[0].at) > 0)
    {
        uint32_t now = c->voice[0].at;
        for (;;)
        {
            // The next clock at which the top bit of a source changes
            uint32_t next = t + 1, wait[3];
            for (int i = 0; i < 3; i++)
            {
                const voice_t *v = c->voice + i, *from = c->voice + source(i);
                wait[i] = ~0u;
                if (!from->step || !(v->control & SYNC || rings(v))) continue;
                uint32_t p = phase_at(from, now), way = HALF - (p & (HALF - 1));
                uint64_t whole = !rings(v) && p >= HALF ? (uint64_t)way + HALF : way;       // Only up counts for sync
                wait[i] = ((uint32_t)(whole >> 8) + (from->step >> 8) - 1) / (from->step >> 8);
                if (wait[i] < next - now) next = now + wait[i];
            }
            if (since(next, t) > 0) break;
            bool rise[3], turn[3];
            for (int i = 0; i < 3; i++)
            {
                turn[i] = wait[i] == next - now;
                rise[i] = turn[i] && phase_at(c->voice + source(i), next) >= HALF;
            }
            bool fell = false;
            for (int i = 0; i < 3; i++)
            {
                voice_t *v = c->voice + i;
                if (!turn[i]) continue;
                voice_run(s, v, next);
                int32_t was = level(s->model, v);
                if (rise[i] && v->control & SYNC) fell |= v->phase >= HALF, v->phase = 0;
                if (rings(v)) v->flip = rise[i];
                draw_now(s, v, next, v->route, level(s->model, v) - was);
            }
            // A voice that starts again may turn over the next one.
            for (int i = 0; i < 3 && fell; i++)
            {
                voice_t *v = c->voice + i;
                if (!v->flip || phase_at(c->voice + source(i), next) >= HALF) continue;
                voice_run(s, v, next);
                int32_t was = level(s->model, v);
                v->flip = false;
                draw_now(s, v, next, v->route, level(s->model, v) - was);
            }
            now = next;
        }
    }
    for (int i = 0; i < 3; i++) voice_run(s, c->voice + i, t);
}

static void link(chip_t *c, uint32_t t)
{
    c->linked = false;
    for (int i = 0; i < 3; i++)
    {
        voice_t *v = c->voice + i;
        c->linked |= v->control & SYNC || rings(v);
        v->flip = rings(v) && phase_at(c->voice + source(i), t) >= HALF;
    }
}

// --- Registers ------------------------------------------------------------------------------------------------------

// Filter and volume as the registers have them
static change_t present(const chip_t *c)
{
    const uint8_t *r = c->regs;
    return (change_t){.volume = r[24] & 15, .mode = r[24] >> 4 & 7, .route = r[23] >> 4, .cutoff = (r[21] & 7) | r[22] << 3};
}

static void note(const sid_t *s, uint32_t t)
{
    analog_t *a = s->analog;
    if (!s->beat->sound) return;
    change_t now = present(s->chip);
    now.at = first(frames(s->beat, t)) + DELAY;
    if (now.at > BLOCK + DELAY + 1) now.at = BLOCK + DELAY + 1;
    if (a->changes && a->list[a->changes - 1].at >= now.at) a->changes--;
    a->list[a->changes++] = now;
}

static void route(const sid_t *s, uint32_t t)
{
    chip_t *c = s->chip;
    for (int i = 0; i < 3; i++)
    {
        voice_t *v = c->voice + i;
        unsigned to = c->regs[23] >> i & 1 ? 1 : i == 2 && c->regs[24] & 128 ? 2 : 0;
        if (to == v->route) continue;
        int32_t now = level(s->model, v);
        draw_now(s, v, t, v->route, -now);
        draw_now(s, v, t, to, now);
        v->route = to;
    }
}

static void control(const sid_t *s, voice_t *v, uint32_t t, unsigned value)
{
    chip_t *c = s->chip;
    unsigned was = v->control;
    int32_t before = level(s->model, v);
    v->control = value;
    if ((was ^ value) & GATE)
    {
        envelope_catch(v, t);
        v->state = value & GATE ? ATTACK : RELEASE;
        if (value & GATE) v->frozen = false;
        envelope_set(v, t);
    }
    if ((was ^ value) & TEST)
    {
        if (value & TEST) v->test_at = t;
        else
        {
            // Held long enough, the register is full of ones. Letting go moves it once.
            if (t - v->test_at > 0x8000) v->lfsr = 0x7fffff;
            v->lfsr = (v->lfsr << 1 | (~v->lfsr >> 17 & 1)) & 0x7fffff;
        }
        v->phase = 0;
        tune(s->beat, c, v);
    }
    if (was >> 4 && !(value >> 4)) v->held = before, v->held_until = t + (c->mos8580 ? 1000000 : 50000);
    if (!v->flip && !((was | value) & (SYNC | RING)) && !c->linked)
    {
        draw_now(s, v, t, v->route, level(s->model, v) - before);
        return;
    }
    // This may turn over the voice itself and the next one, which are both at the clock t.
    voice_t *other = c->voice + (v - c->voice + 1) % 3;
    int32_t others = level(s->model, other);
    link(c, t);
    draw_now(s, v, t, v->route, level(s->model, v) - before);
    draw_now(s, other, t, other->route, level(s->model, other) - others);
}

// The part of the output that does not change by itself
static int32_t standing(const sid_t *s)
{
    int32_t sum = s->model->dc;
    for (int i = 0; i < 3; i++)
    {
        const voice_t *v = s->chip->voice + i;
        if (v->route == 0 && (!v->step || !wave(v))) sum += (level(s->model, v) >> 16) * s->model->gain[v->env] >> 3;
    }
    return sum;
}

void sid_write(const sid_t *s, uint32_t t, unsigned reg, unsigned value)
{
    chip_t *c = s->chip;
    if (reg > 24) return;
    unsigned was = c->regs[reg];
    if (was == value) return;
    if (reg >= 21)
    {
        if (reg >= 23) run_all(s, t);
        c->regs[reg] = value;
        if (reg == 24 && s->beat->sound && (was ^ value) & 15)
        {
            // The volume moves everything that stands still.
            uint32_t time = frames(s->beat, t);
            int at = first(time);
            int32_t delta = (standing(s) >> 14) * ((int)(value & 15) - (int)(was & 15)) / 15;
            sid_kernel(s->analog->bus[2] + at, sid_step[((at << TIME) - time) >> (TIME - 6)], delta);
        }
        if (reg >= 23) route(s, t);
        note(s, t);
        return;
    }
    voice_t *v = c->voice + reg / 7;
    if (c->linked || (reg % 7 == 4 && (value & (SYNC | RING)))) run_all(s, t);
    else voice_run(s, v, t);
    c->regs[reg] = value;
    switch (reg % 7)
    {
    case 0: case 1: tune(s->beat, c, v); break;
    case 2: case 3:
    {
        int32_t old = level(s->model, v);
        const uint8_t *r = c->regs + reg / 7 * 7;
        v->pw = (uint32_t)(r[2] | (r[3] & 15) << 8) << 20;
        draw_now(s, v, t, v->route, level(s->model, v) - old);
        break;
    }
    case 4: control(s, v, t, value); break;
    case 5: v->ad = value; envelope_set(v, t); break;
    case 6: v->sr = value; envelope_set(v, t); break;
    }
}

unsigned sid_read(const sid_t *s, uint32_t t, unsigned reg)
{
    chip_t *c = s->chip;
    if (reg == 25 || reg == 26) return 255;
    run_all(s, t);
    const voice_t *v = c->voice + 2;
    if (reg == 28) return v->env;
    uint32_t p = v->phase ^ (uint32_t)v->flip << 31;
    switch (wave(v))
    {
    case 1: return (p >> 31 ? ~p : p) >> 23;
    case 2: return v->phase >> 24;
    case 4: return pulse_high(v) ? 255 : 0;
    case 8: return noise_code(v->lfsr);
    }
    int32_t out = ((int64_t)level(s->model, v) - s->model->low) >> 23;
    return out < 0 ? 0 : out > 255 ? 255 : out;
}

void sid_run(const sid_t *s, uint32_t t) { run_all(s, t); }

void sid_reset(chip_t *c, bool mos8580)
{
    memset(c, 0, sizeof(*c));
    c->mos8580 = mos8580;
    for (int i = 0; i < 3; i++)
    {
        voice_t *v = c->voice + i;
        v->lfsr = 0x7fffff;
        v->state = RELEASE;
        v->frozen = v->still = true;
        v->expo_period = 1;
        v->period = v->due = periods[0];
        v->held = level_of(mos8580, 0);
    }
}

bool sid_silent(const chip_t *c)
{
    for (int i = 0; i < 3; i++) if (c->voice[i].env || !c->voice[i].frozen) return false;
    return true;
}

unsigned sid_levels(const chip_t *c, const model_t *m, uint8_t *out)
{
    for (int i = 0; i < 3; i++)
    {
        const voice_t *v = c->voice + i;
        bool heard = v->route < 2 && wave(v) && !(v->control & TEST) && c->regs[24] & 15;
        out[i] = heard ? decoder_level((uint32_t)m->gain[v->env] * (c->regs[24] & 15), 14 + 4 + 2) : 0;
    }
    return 3;
}

// --- Filter, volume and what is behind them ------------------------------------------------------------------------

static inline int32_t volume_of(const change_t *c) { return c->volume * (INT32_MAX / 15); }

void sid_clear(const sid_t *s)
{
    analog_t *a = s->analog;
    memset(a, 0, sizeof(*a));
    a->now = present(s->chip);
    a->with_cutoff = 0xffff;
    a->pole = a->mean = high(standing(s), volume_of(&a->now));
}

static void filter_set(analog_t *a, const model_t *m)
{
    if (a->with_cutoff == a->now.cutoff && a->with_damp == a->now.route) return;
    a->with_cutoff = a->now.cutoff;
    a->with_damp = a->now.route;
    a->g = m->cutoff[a->now.cutoff];
    a->k = m->damp[a->now.route];
    // 1 / (1 + g (g + k)), 31 fraction bits: the sum has 24 of them and is below 64.
    uint32_t whole = (1u << 24) + ((uint64_t)a->g * (uint32_t)(a->g + a->k) >> 32);
    a->inverse = (1ull << 55) / whole - 1;
}

// A state variable filter with trapezoidal integrators.
static void filter_part(analog_t *a, int32_t *past, const int32_t *into, int n)
{
    int32_t low_on = -(a->now.mode & 1), band_on = -(a->now.mode >> 1 & 1), high_on = -(a->now.mode >> 2 & 1);
    int32_t g = a->g, kg = a->g + a->k, d = a->inverse, s1 = a->band, s2 = a->low;
    for (int i = 0; i < n; i++)
    {
        int32_t hp = high(d, (into[i] >> 3) - (high(kg, s1) << 4) - s2) << 1;
        int32_t gh = high(g, hp) << 4, bp = gh + s1, gb = high(g, bp) << 4, lp = gb + s2;
        s1 = gh + bp;
        s2 = gb + lp;
        // The stages turn the signal over.
        past[i] += ((bp & band_on) - (lp & low_on) - (hp & high_on)) << 3;
    }
    a->band = s1;
    a->low = s2;
}

static void output_part(const sid_t *s, int32_t *out, int from, int to)
{
    analog_t *a = s->analog;
    int32_t *past = a->bus[0], *jumps = a->bus[2];
    if (a->fed)
    {
        filter_set(a, s->model);
        filter_part(a, past + from, a->bus[1] + from, to - from);
    }
    int32_t volume = volume_of(&a->now), dc = s->model->dc, turn = s->model->pole, pole = a->pole, mean = a->mean;
    for (int i = from; i < to; i++)
    {
        int32_t v = high((past[i] >> 3) + dc, volume) + (jumps[i] >> 1), step = high(v - pole, turn) << 1;
        v = pole + step;
        pole = v + step;
        out[i] += v - mean;
        mean += (v - mean) >> 9;
    }
    a->pole = pole;
    a->mean = mean;
}

void sid_output(const sid_t *s, int32_t *out)
{
    analog_t *a = s->analog;
    int at = 0, i = 0, left = 0;
    a->fed = a->band > 64 || a->band < -64 || a->low > 64 || a->low < -64;
    for (int k = 0; k < BLOCK && !a->fed; k++) a->fed = a->bus[1][k];
    if (!a->fed) a->band = a->low = 0;
    for (; i < a->changes && a->list[i].at < BLOCK; i++)
    {
        if (a->list[i].at > at) output_part(s, out, at, a->list[i].at), at = a->list[i].at;
        a->now = a->list[i];
    }
    output_part(s, out, at, BLOCK);
    for (; i < a->changes; i++, left++) a->list[left] = a->list[i], a->list[left].at -= BLOCK;
    a->changes = left;
    for (int k = 0; k < 3; k++)
    {
        memcpy(a->bus[k], a->bus[k] + BLOCK, (BUS - BLOCK) * 4);
        memset(a->bus[k] + BUS - BLOCK, 0, BLOCK * 4);
    }
}
