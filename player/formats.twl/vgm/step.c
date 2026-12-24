#include <string.h>
#include "step.h"

typedef struct {
    int32_t *out;               // Pairs
    const int16_t *in, *rows;
    int32_t taps, n, phase, up, whole, part;
} fir_t;

// Without steps, with those of both sides, and with all.
typedef void sum_t(int32_t *sum, const int32_t *bus, const int32_t (*lr)[2], int16_t *out, int n);
sum_t mix_sum_none, mix_sum_both, mix_sum_all;
int fir_stereo(fir_t *f);
int fir_mono(fir_t *f);

#ifndef __arm__
void step_add(int32_t *out, const int16_t *kernel, int32_t delta)
{
    for (int k = 0; k < STEP_TAPS; k++) out[k] += kernel[k] * delta;
}

__attribute__((always_inline)) static inline void sum_up(int32_t *sum, const int32_t *bus, const int32_t (*lr)[2], int16_t *out, int n, int buses)
{
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 2; k++)
        {
            if (buses > 0) sum[k] += bus[i];
            if (buses > 1) sum[k] += bus[(1 + k) * MIX_STRIDE + i];
            int32_t v = sum[k] + lr[i][k] - sum[2 + k];
            sum[2 + k] += v >> 11;
            v >>= STEP_GAIN;
            out[i * 2 + k] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
}
void mix_sum_none(int32_t *sum, const int32_t *bus, const int32_t (*lr)[2], int16_t *out, int n) { sum_up(sum, bus, lr, out, n, 0); }
void mix_sum_both(int32_t *sum, const int32_t *bus, const int32_t (*lr)[2], int16_t *out, int n) { sum_up(sum, bus, lr, out, n, 1); }
void mix_sum_all(int32_t *sum, const int32_t *bus, const int32_t (*lr)[2], int16_t *out, int n) { sum_up(sum, bus, lr, out, n, 3); }

// taps is a multiple of 4. Returns the input samples used up.
int fir_stereo(fir_t *f)
{
    const int16_t *in = f->in;
    for (int n = f->n; n; n--, f->out += 2)
    {
        const int16_t *row = f->rows + f->phase * f->taps;
        int32_t l = 0, r = 0;
        for (int k = 0; k < f->taps; k++) l += row[k] * in[k * 2], r += row[k] * in[k * 2 + 1];
        f->out[0] += l;
        f->out[1] += r;
        in += f->whole * 2;
        f->phase += f->part;
        if (f->phase >= f->up) f->phase -= f->up, in += 2;
    }
    return (in - f->in) / 2;
}

int fir_mono(fir_t *f)
{
    const int16_t *in = f->in;
    for (int n = f->n; n; n--, f->out += 2)
    {
        const int16_t *row = f->rows + f->phase * f->taps;
        int32_t v = 0;
        for (int k = 0; k < f->taps; k++) v += row[k] * in[k];
        f->out[0] += v;
        f->out[1] += v;
        in += f->whole;
        f->phase += f->part;
        if (f->phase >= f->up) f->phase -= f->up, in++;
    }
    return in - f->in;
}

void pcm_mix(int32_t *left, int32_t *right, const int16_t *in, int32_t l, int32_t r, int n)
{
    for (int i = 0; i < n; i++)
    {
        left[i] += (int32_t)((int64_t)in[i] * l >> 16);
        right[i] += (int32_t)((int64_t)in[i] * r >> 16);
    }
}

void pcm_fetch(int16_t *out, const uint8_t *in, uint32_t at, uint32_t step, unsigned flip, int n)
{
    for (int i = 0; i < n; i++, at += step) out[i] = (in[at >> 16] ^ flip) << 8;
}
#endif

static inline int32_t clip(int32_t v) { return v >> 15 != v >> 31 ? 0x7fff ^ v >> 31 : v; }

static void put_middle(uint32_t *out, const int32_t *in, int lift, int shift, int n)
{
    for (int i = 0; i < n; i++)
    {
        int32_t v = clip(in[i] << lift >> shift);
        out[i] = (v & 0xffff) | v << 16;
    }
}

static void put_mono(int16_t *out, const int32_t *in, int lift, int shift, int n)
{
    for (int i = 0; i < n; i++) out[i] = clip(in[i] << lift >> shift);
}

// Whole words: each write to main memory is slow. The same goes for a bus that has nothing.
__attribute__((always_inline)) static inline void put_sides(uint32_t *out, int32_t *const *bus, int lift, int shift, int n, bool b, bool l, bool r)
{
    const int32_t *both = bus[0], *left = bus[1], *right = bus[2];
    for (int i = 0; i < n; i++)
    {
        int32_t v = b ? both[i] : 0, w = v;
        if (l) v += left[i];
        if (r) w += right[i];
        out[i] = (clip(v << lift >> shift) & 0xffff) | clip(w << lift >> shift) << 16;
    }
}

void mix_sum(mix_t *m, const int32_t (*lr)[2], int16_t *out, int at, int n)
{
    unsigned use = m->used | m->tail;
    (use & 2 ? mix_sum_all : use ? mix_sum_both : mix_sum_none)(m->sum, m->bus[0] + at, lr, out, n);
}

void mix_next(mix_t *m, int n)
{
    // The steps reach into the next block.
    unsigned use = m->used | m->tail;
    for (int k = 0; k < 3; k++)
    {
        if (!(use >> (k > 0) & 1)) continue;
        memmove(m->bus[k], m->bus[k] + n, STEP_TAPS * 4);
        memset(m->bus[k] + STEP_TAPS, 0, n * 4);
    }
    m->tail = m->used;
    m->used = 0;
}

static void ratio(uint32_t rate, uint32_t out_rate, unsigned *up, unsigned *down)
{
    uint32_t best = ~0u;
    for (unsigned u = 1; u <= STREAM_UP; u++)
    {
        uint64_t scaled = (uint64_t)rate * u;
        uint32_t d = (scaled + out_rate / 2) / out_rate;
        if (!d) continue;
        int64_t diff = (int64_t)scaled - (int64_t)d * out_rate;
        uint32_t error = ((diff < 0 ? -diff : diff) << 24) / scaled;
        if (error >= best) continue;
        best = error, *up = u, *down = d;
        if (error < 1u << 13) break;        // 0.8 cents
    }
}

// Rates up to a little above the output keep the kernel in their own time.
// What folds back then is beyond hearing. Higher ones widen it.
static bool near(unsigned up, unsigned down)
{
    return down * 5 <= up * 6;
}

static unsigned tap_count(unsigned up, unsigned down)
{
    if (near(up, down)) return STEP_TAPS;
    unsigned taps = (STEP_TAPS * down + up - 1) / up;
    taps = (taps + 3) & ~3u;
    return taps > STREAM_TAPS ? STREAM_TAPS : taps;
}

#ifdef MUSIC_NTR
enum { MAX_GRID = 32 };
#else
enum { MAX_GRID = 16 };
#endif

static size_t room(unsigned up, unsigned down, unsigned taps)
{
    return ((MIX_FRAMES + 1) * down + up - 1) / up + taps + 4 + MAX_GRID;
}

size_t stream_size(uint32_t rate, uint32_t out_rate, bool stereo)
{
    unsigned up = 1, down = 1;
    ratio(rate, out_rate, &up, &down);
    unsigned taps = tap_count(up, down);
    return (sizeof(stream_t) + up * taps * 2 + room(up, down, taps) * (stereo ? 4 : 2) + 7) & ~3u;
}

// The step kernel at any distance from its centre, 16 fraction bits.
static int32_t kernel_at(int32_t x)
{
    int32_t at = x + 7 * 65536;
    int k = (at + 65535) >> 16;                     // First tap at or after it
    if (k < 0 || k >= STEP_TAPS) return 0;
    uint32_t f = (uint32_t)(k * 65536 - at), p = f >> 9, part = f & 511;
    int32_t a = step_kernel[p][k];
    int32_t b = p < STEP_PHASES - 1 ? step_kernel[p + 1][k] : k ? step_kernel[0][k - 1] : 0;
    return a * 512 + (b - a) * (int32_t)part;       // 23 fraction bits
}

void stream_init(stream_t *s, uint32_t rate, uint32_t out_rate, bool stereo, uint32_t gain)
{
    unsigned up = 1, down = 1;
    ratio(rate, out_rate, &up, &down);
    unsigned taps = tap_count(up, down);
    memset(s, 0, sizeof(*s));
    s->up = up;
    s->down = down;
    s->taps = taps;
    s->stereo = stereo;
    // Filters with a gain of 1 to 2 use all bits of the coefficients.
    while (gain > 2 << 16 && s->lift < 8) gain >>= 1, s->lift++;
    while (gain && gain <= 1 << 16 && s->shift < 8) gain <<= 1, s->shift++;
    s->step = ((down << 16) + up / 2) / up;
    s->unit = 65536 / up;
    s->rows = sizeof(*s);
    s->in = (s->rows + up * taps * 2 + 3) & ~3u;
    s->room = room(up, down, taps);
    s->have = taps;
#ifdef MUSIC_NTR
    s->grid = (rate > 20000 ? MAX_GRID : rate > 10000 ? MAX_GRID / 4 : 1) - 1;
#else
    s->grid = (rate > 40000 ? MAX_GRID : rate > 20000 ? MAX_GRID / 2 : rate > 10000 ? MAX_GRID / 4 : 1) - 1;
#endif
    memset((char *)s + s->in, 0, s->room * (stereo ? 4 : 2));
    int16_t *row = (int16_t *)(s + 1);
    uint32_t scale = near(up, down) ? 65536 : (up << 16) / down;
    for (unsigned p = 0; p < up; p++, row += taps)
    {
        int32_t v[STREAM_TAPS], sum = 0;
        for (unsigned k = 0; k < taps; k++)
        {
            int32_t x = ((int32_t)(k - (taps / 2 - 1)) << 16) - (int32_t)((p << 16) / up);
            v[k] = kernel_at((int64_t)x * scale >> 16) >> 4;
            sum += v[k];
        }
        int32_t total = 0, goal = gain >> (16 - STEP_GAIN), top = 0;
        for (unsigned k = 0; k < taps; k++)
        {
            int32_t c = (int64_t)v[k] * goal / sum;
            row[k] = c > 32767 ? 32767 : c;
            total += row[k];
            if (row[k] > row[top]) top = k;
        }
        // Rounding must not depend on the phase.
        if (goal - total < 64 && total - goal < 64 && row[top] + goal - total <= 32767) row[top] += goal - total;
    }
}

// The end of n samples, on the grid.
static inline int on_grid(const stream_t *s, int n)
{
    return n < 0 ? 0 : n + (-(s->made + n) & s->grid);
}

int stream_until(const stream_t *s, uint32_t t)
{
    uint32_t start = s->phase * s->unit;            // 16 fraction bits
    int n = (int)((((uint64_t)t * s->step >> STEP_TIME) + start) >> 16) + s->taps - s->have;
    int free = s->room - s->have;
    n = on_grid(s, n);
    return n > free ? free & ~(s->grid & 1) : n;
}

int stream_need(const stream_t *s, int n)
{
    int count = (s->phase + (n - 1) * s->down) / s->up + s->taps - s->have;
    return count <= 0 ? 0 : count + ((s->made + count) & s->grid & 1);      // Chips work in pairs
}

void stream_put(stream_t *s, int32_t *const *bus, unsigned used, int n)
{
    int16_t *in = (int16_t *)((char *)s + s->in) + (s->stereo ? s->have * 2 : s->have);
    s->have += n;
    s->made += n;
    if (!used) memset(in, 0, n * (s->stereo ? 4 : 2));
    else if (s->stereo)
    {
        uint32_t *out = (uint32_t *)in;
        if (used == 1) put_middle(out, bus[0], s->lift, s->shift, n);
        else if (!(used & 1)) put_sides(out, bus, s->lift, s->shift, n, false, true, true);
        else if (!(used & 4)) put_sides(out, bus, s->lift, s->shift, n, true, true, false);
        else if (!(used & 2)) put_sides(out, bus, s->lift, s->shift, n, true, false, true);
        else put_sides(out, bus, s->lift, s->shift, n, true, true, true);
    }
    else put_mono(in, bus[0], s->lift, s->shift, n);
    if (used) s->live = s->have;
}

void stream_mix(stream_t *s, int32_t (*lr)[2], int n)
{
    if (s->live <= s->from)
    {
        unsigned to = s->phase + n * s->down;
        s->from += to / s->up;
        s->phase = to % s->up;
        return;
    }
    const int16_t *in = (const int16_t *)((char *)s + s->in) + (s->stereo ? s->from * 2 : s->from);
    // The filter reads each sample many times: from fast memory if it fits.
    int32_t fast[190];
    int need = (s->phase + (n - 1) * s->down) / s->up + s->taps, odd = (uintptr_t)in >> 1 & 1;
    int bytes = s->stereo ? need * 4 : (need + odd) * 2;
    if (bytes <= (int)sizeof(fast))
    {
        memcpy(fast, in - odd, bytes);
        in = (const int16_t *)fast + odd;
    }
    fir_t f = {lr[0], in, (const int16_t *)((const char *)s + s->rows), s->taps, n, s->phase, s->up, s->down / s->up, s->down % s->up};
    s->from += s->stereo ? fir_stereo(&f) : fir_mono(&f);
    s->phase = f.phase;
}

void stream_end(stream_t *s)
{
    int size = s->stereo ? 4 : 2;
    char *in = (char *)s + s->in;
    s->have -= s->from;
    s->live = s->live > s->from ? s->live - s->from : 0;
    memmove(in, in + s->from * size, s->have * size);
    s->from = 0;
}

int stream_skip(stream_t *s, uint32_t t)
{
    int n = (int)((((uint64_t)t * s->step >> STEP_TIME) + s->phase * s->unit) >> 16) + s->taps - s->have;
    n = on_grid(s, n);
    s->have += n;
    s->made += n;
    return n;
}

void stream_pass(stream_t *s, int n)
{
    unsigned to = s->phase + n * s->down;
    s->have -= to / s->up;
    s->phase = to % s->up;
}

void stream_clear(stream_t *s)
{
    memset((char *)s + s->in, 0, s->room * (s->stereo ? 4 : 2));
    s->live = 0;
}

void stream_seek(stream_t *s, uint64_t frame, unsigned have)
{
    uint64_t at = frame * s->down;
    s->phase = at % s->up;
    s->have = have;
    s->made = at / s->up + have - s->taps;
}
