// Inner loops in C, for the host. mix_arm.s has the same arithmetic.
#include "msynth.h"

#ifndef __arm__

static inline int32_t low16(int32_t x, uint32_t y) { return (int64_t)x * (int16_t)y >> 16; }
static inline int32_t high16(int32_t x, uint32_t y) { return (int64_t)x * (int16_t)(y >> 16) >> 16; }

static inline int32_t four(const int16_t *at, uint32_t part, const uint32_t *taps)
{
    unsigned k = part >> 25;
    uint32_t a = taps[k], b = taps[127 - k];
    return at[-1] * (int16_t)a + at[0] * (int16_t)(a >> 16) + at[1] * (int16_t)(b >> 16) + at[2] * (int16_t)b;
}

static inline int32_t eight(const int16_t *at, uint32_t part, const uint32_t *taps)
{
    unsigned k = (part - (part >> 4)) >> 25;                // 0..119
    const uint32_t *a = taps + 2 * k, *b = taps + 2 * (119 - k);
    return at[-3] * (int16_t)a[0] + at[-2] * (int16_t)(a[0] >> 16) + at[-1] * (int16_t)a[1] + at[0] * (int16_t)(a[1] >> 16) +
           at[1] * (int16_t)(b[1] >> 16) + at[2] * (int16_t)b[1] + at[3] * (int16_t)(b[0] >> 16) + at[4] * (int16_t)b[0];
}

static inline void run(voice_t *v, int32_t *bus, unsigned frames, const uint32_t *taps, bool long_kernel, bool filter)
{
    const int16_t *at = v->at;
    uint32_t part = v->part;
    // The low byte counts the groups of four in the assembly.
    int32_t gain = v->gain & ~255, slope = v->slope & ~255, low = v->low, band = v->band;
    for (unsigned i = 1; i <= frames; i++)
    {
        int32_t x = long_kernel ? eight(at, part, taps) : four(at, part, taps);
        if (filter)
        {
            low += band * 2;
            int32_t high = (x >> 2) - low;
            band += (low16(band, v->coef) + high16(high, v->coef)) << 2;
            *bus++ += high16(low, gain) << 2;
        }
        else *bus++ += high16(x, gain);
        if (!(i & 3)) gain += slope;
        uint32_t next = part + v->step;
        at += (v->skip >> 1) + (next < part);
        part = next;
    }
    v->at = at;
    v->part = part;
    v->gain = gain;
    v->low = low;
    v->band = band;
}

void midi_mix4(voice_t *v, int32_t *bus, unsigned frames, const uint32_t *taps) { run(v, bus, frames, taps, false, false); }
void midi_mix4f(voice_t *v, int32_t *bus, unsigned frames, const uint32_t *taps) { run(v, bus, frames, taps, false, true); }
void midi_mix8(voice_t *v, int32_t *bus, unsigned frames, const uint32_t *taps) { run(v, bus, frames, taps, true, false); }
void midi_mix8f(voice_t *v, int32_t *bus, unsigned frames, const uint32_t *taps) { run(v, bus, frames, taps, true, true); }

void midi_pan(const int32_t *bus, int32_t *sum, unsigned frames, const int32_t gain[4])
{
    int32_t left = gain[0], right = gain[1];
    for (unsigned i = 1; i <= frames; i++, bus++, sum += 2)
    {
        sum[0] += high16(*bus, left);
        sum[1] += high16(*bus, right);
        if (!(i & 3)) { left += gain[2]; right += gain[3]; }
    }
}

void midi_send2(const int32_t *bus, int32_t *out, unsigned frames, int gain)
{
    for (; frames; frames -= 2, bus += 2) *out++ += low16((bus[0] >> 1) + (bus[1] >> 1), gain);
}

void midi_send1(const int32_t *bus, int32_t *out, unsigned frames, int gain)
{
    for (; frames; frames--) *out++ += low16(*bus++, gain);
}

void midi_double(const int32_t *x, int32_t *sum, unsigned frames)
{
    for (; frames; frames -= 2, x += 2, sum += 4)
        for (int c = 0; c < 2; c++)
        {
            const int32_t *p = x + c - 12;              // Six frames back
            int32_t mid = 0;
            for (int k = 0; k < 6; k++) mid += low16(p[-2 * k] + p[2 * k + 2], midi_half[k]);
            sum[c] += *p;
            sum[2 + c] += mid << 1;
        }
}

static inline int32_t sat(int64_t v) { return v == (int32_t)v ? v : v < 0 ? INT32_MIN : INT32_MAX; }
static inline int32_t qadd(int32_t a, int32_t b) { return sat((int64_t)a + b); }
static inline int32_t qsub(int32_t a, int32_t b) { return sat((int64_t)a - b); }

enum { PASS = 20480 };      // 5/8

void midi_diffuse(int16_t *line, int32_t *x, unsigned frames)
{
    for (; frames; frames--, line++, x++)
    {
        int32_t old = *line, in = qsub(*x, sat(2ll * old * PASS));
        *line = in >> 16;
        *x = qadd(old << 16, sat(2ll * low16(in, PASS)));
    }
}

void midi_side(const int16_t *line, int32_t *side, unsigned frames, int sign)
{
    for (; frames; frames--, side += 2) *side += *line++ * sign;
}

void midi_wet(const int32_t *side, int32_t *sum, int32_t *mid, unsigned frames)
{
    for (; frames; frames--, side += 2, sum += 2)
    {
        *mid++ = (side[0] + side[1]) << 13;
        sum[0] += side[0] << VOLUME;
        sum[1] += side[1] << VOLUME;
    }
}

static inline int32_t feed(int16_t *line, const int32_t *mid, const int32_t *x, unsigned frames, int32_t state, uint32_t coef, bool minus)
{
    for (; frames; frames--, line++)
    {
        int32_t v = *line << 16, common = sat(2ll * *mid++);
        v = minus ? qadd(v, common) : qsub(v, common);
        state += low16(qsub(v, sat(2ll * state)), coef);
        v = high16(state, coef);
        v = qadd(v, v);
        *line = qadd(*x++, sat(2ll * v)) >> 16;
    }
    return state;
}
int32_t midi_feed(int16_t *line, const int32_t *mid, const int32_t *x, unsigned frames, int32_t state, uint32_t coef)
{
    return feed(line, mid, x, frames, state, coef, false);
}
int32_t midi_feed_minus(int16_t *line, const int32_t *mid, const int32_t *x, unsigned frames, int32_t state, uint32_t coef)
{
    return feed(line, mid, x, frames, state, coef, true);
}

#endif
