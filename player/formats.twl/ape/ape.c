// Monkey's Audio, versions 3.93 and later. Own implementation of the format as
// documented by the author's SDK, see README.md.
// Every frame starts from a clean state, so a seek needs the seek table and
// at most one frame (up to 26 s for Insane) of decoding.
#include <stdlib.h>
#include <string.h>
#include "tags.h"
#include "ape.h"
#include "../alac/mix.h"

enum { INPUT = 4096 };      // Bytes of input held, with room for zeros behind
enum { PAD = 64 };

typedef struct {
    ape_filter_t fast;
    // The plain form, for 32 bit files and weights beyond the range of the fast one
    bool plain;
    uint32_t at;
    int32_t *w, *x, *d;
    int64_t average;
} filter_t;

typedef struct {
    ape_range_t range;
    uint32_t sum[MIX_MAX];
    uint8_t k[MIX_MAX];         // Coder state before version 3.99
    ape_stage_t stage[MIX_MAX];
    filter_t filter[MIX_MAX][3];
    uint32_t input[(INPUT + PAD) / 4];
    union { int16_t s[APE_CHUNK * 2]; int32_t w[APE_CHUNK * 2]; } pcm;
    mix_t mix;
    uint32_t crc_table[256];
    uint32_t inverse[513];
    int32_t *v;                 // APE_CHUNK values per channel
    uint32_t *at;               // File offset of every frame, and the end
    void *memory;               // Of the filters
    uint32_t count, length, total;  // Frames in the file, samples per frame and in the file
    uint32_t frame, done, size; // Current frame, samples decoded of it and its length
    uint32_t held, taken;       // Samples in pcm, and how many of them were given out
    uint32_t left;              // Bytes of the frame that are not in the buffer yet
    uint32_t valid;             // Bytes in the buffer
    uint32_t carry;             // The last bit of the input so far
    uint32_t crc, stored;
    uint32_t codes;             // Silence and equal channels
    uint16_t version, level;
    uint8_t channels, filters;
    uint8_t width;              // Bytes per sample
    uint8_t wide;               // Sums of a 24 bit file: 1 cut to 32 bits, 2 whole, 0 cut and 3 whole as a guess
    bool proven;                // A frame was right with it
    bool real;                  // Floating point
    bool dead;                  // The rest of this frame is damaged
    bool ready;                 // frame is set up
} ape_t;

// --- Range decoder -----------------------------------------------------------

static inline void normalize(ape_range_t *r)
{
    while (r->range <= 1u << 23)
    {
        r->low = r->low << 8 | *r->p++;
        r->range <<= 8;
    }
}

// Frequencies of the number of times the expected size fits in a value.
static const uint16_t width_990[21] = {19578, 16582, 12257, 7906, 4576, 2366, 1170, 536, 261, 119, 65, 31, 19, 10, 6, 3, 3, 2, 1, 1, 1};
static const uint16_t width_old[21] = {14824, 13400, 11124, 8507, 6139, 4177, 2755, 1756, 1104, 677, 415, 248, 150, 89, 54, 31, 19, 11, 7, 4, 2};

static uint32_t symbol(ape_range_t *r, const uint16_t *width)
{
    normalize(r);
    r->range >>= 16;
    uint32_t i = 0, w;
    // All further symbols have width 1.
    for (; w = i < 21 ? width[i] : 1, r->low >= w * r->range; i++)
    {
        r->low -= w * r->range;
        if (i == 63) return r->range = 0;
    }
    r->range *= w;
    return i;
}

// A number below 2^bits, or below limit.
static uint32_t bits(ape_range_t *r, unsigned bits)
{
    normalize(r);
    r->range >>= bits;
    uint32_t v = r->low / r->range;
    r->low -= v * r->range;
    return v;
}

static uint32_t below(ape_range_t *r, uint32_t limit)
{
    normalize(r);
    r->range /= limit;
    uint32_t v = r->low / r->range;
    r->low -= v * r->range;
    return v;
}

static inline int64_t unfold(uint64_t v) { return v & 1 ? (int64_t)(v >> 1) + 1 : -(int64_t)(v >> 1); }

// Version 3.99 and later
static int64_t value(ape_range_t *r, uint32_t *sum)
{
    uint32_t size = *sum >> 5, over = symbol(r, width_990);
    if (!size) size = 1;
    if (over == 63)
    {
        over = bits(r, 16) << 16;
        over |= bits(r, 16);
        if (over == 1)          // The size is too small for this value
        {
            size = 32768;
            over = symbol(r, width_990);
            if (over == 63)
            {
                over = bits(r, 16) << 16;
                over |= bits(r, 16);
            }
        }
    }
    if (!r->range) return 0;
    uint32_t base;
    if (size < 65536) base = below(r, size);
    else
    {
        unsigned low = 16 - __builtin_clz(size);
        base = below(r, (size >> low) + 1) << low;
        base += bits(r, low);
    }
    uint64_t v = base + (uint64_t)over * size;
    *sum += (uint32_t)((v + 1) >> 1) - ((*sum + 16) >> 5);
    return unfold(v);
}

static int64_t value_old(ape_range_t *r, uint32_t *sum, uint8_t *k)
{
    uint32_t over = symbol(r, width_old);
    if (!r->range) return 0;
    unsigned n = *k ? *k - 1 : 0;
    if (over == 63)
    {
        n = bits(r, 5);
        over = 0;
    }
    uint32_t base = bits(r, n < 16 ? n : 16);
    if (n > 16) base |= bits(r, n - 16) << 16;
    uint64_t v = base + ((uint64_t)over << n);
    *sum += (uint32_t)((v + 1) >> 1) - ((*sum + 16) >> 5);
    if (*k && *sum < 16u << *k) --*k;
    else if (*k < 27 && *sum >= 32u << *k) ++*k;
    return unfold(v);
}

#ifdef __arm__
// For the values that ape_values leaves out.
int32_t ape_value(ape_range_t *r, uint32_t *sum) { return (int32_t)value(r, sum); }
#else
int ape_values(ape_range_t *r, uint32_t *sum, int32_t *out0, int32_t *out1, int n)
{
    for (int i = 0; i < n; i++)
    {
        if (r->p > r->stop || !r->range) return i;
        if (out1) out1[i] = (int32_t)value(r, &sum[1]);
        if (!r->range) return i;
        out0[i] = (int32_t)value(r, &sum[0]);
    }
    return r->range ? n : n - 1;
}
#endif

// --- Adaptive filters --------------------------------------------------------

static const uint8_t lane[4] = {0, 2, 1, 3};

static inline int32_t clip16(int64_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (int32_t)v; }
// The original takes the sign of past values from bit 31, also where they have more bits.
static inline int sign64(int64_t v) { return v ? (v >> 31 & 1 ? -1 : 1) : 0; }

// Signed step size after the output v.
static inline int step_size(ape_filter_t *f, int32_t v)
{
    if (f->old) return (v > 0) - (v < 0);
    uint32_t a = v < 0 ? -(uint32_t)v : v;
    int s = !a ? 0 : a > f->average * 3 ? 4 : a * 3 > f->average * 4 ? 2 : 1;
    f->average += (int32_t)(a - f->average) / 16;
    return v < 0 ? -s : s;
}

#ifndef __arm__
// Adds the products of groups of four weights at four distances, then changes
// the weights by up or down times a row.
static void pass(int32_t *acc, int16_t *w, const int16_t *x, const uint32_t *row, int step, int groups, int sign)
{
    for (; groups > 0; groups--, w += 4, x += 4, row += step)
        for (int i = 0; i < 4; i++)
        {
            for (int k = 0; k < 4; k++) acc[k] += w[i] * x[lane[i] + k];
            w[i] += sign * (int)(*row >> (8 * lane[i]) & 255);
        }
}

void ape_filter4(ape_filter_t *f, int32_t *v, int n)
{
    static const uint8_t weight[2][4] = {{2, 2, 4, 8}, {4, 4, 4, 4}};
    const uint32_t size = f->order;
    const uint8_t *a = weight[f->old];
    int32_t round = 1 << (f->shift - 1);
    for (; n > 0; n -= 4, v += 4)
    {
        uint32_t pos = f->pos, young = pos + size - 8, last = pos + size - 4, place = f->ring ? pos : pos + size;
        if (f->ring && young >= size) young -= size;
        if (f->ring && last >= size) last -= size;
        const int16_t *xo = f->x + pos, *fo = f->f + pos, *xy = f->x + young, *fy = f->f + young;
        int s[4];
        for (int i = 0; i < 4; i++) s[i] = (v[i] > 0) - (v[i] < 0);
        // The row for these signs, c = 1 where a sign differs from the first.
        const uint32_t *row = f->rows;
        int step = 8, sign = s[0];
        if (s[0] && s[1] && s[2] && s[3]) row += (s[1] != sign) * 4 + (s[2] != sign) * 2 + (s[3] != sign);
        else
        {
            // Half the sum of the rows with the zeros up and with the zeros down.
            int up[4], down[4];
            for (int i = 0; i < 4; i++) up[i] = s[i] ? s[i] : 1, down[i] = s[i] ? s[i] : -1;
            const uint32_t from = f->ring ? 0 : pos / 4;
            row += from * 8;
            const uint32_t *r1 = row + (up[1] != up[0]) * 4 + (up[2] != up[0]) * 2 + (up[3] != up[0]);
            const uint32_t *r2 = row + (down[1] != down[0]) * 4 + (down[2] != down[0]) * 2 + (down[3] != down[0]);
            for (uint32_t g = from; g < from + size / 4; g++, r1 += 8, r2 += 8)
                f->mixed[g] = (up[0] < 0 ? 0x40404040 - *r1 - *r2 : down[0] < 0 ? 0x20202020 + *r1 - *r2 : *r1 + *r2) >> 1;
            row = f->mixed;
            step = sign = 1;
        }
        // Sums of f * x, and how they change over the next samples.
        int32_t k[3], late[3];
        for (int m = 1; m < 4; m++)
        {
            int32_t g = 0, l = 0;
            for (int i = 0; i < 4; i++) g += fy[i] * xy[i + m], l += fo[i] * xo[i + m];
            k[m-1] = f->kept[m-1] + 2 * g;
            f->kept[m-1] = k[m-1] - g - l;
        }
        late[0] = k[0] + 2 * fy[4] * xy[5] - fy[0] * xy[1] - fo[0] * xo[1];
        late[1] = late[0] + 2 * fy[5] * xy[6] - fy[1] * xy[2] - fo[1] * xo[2];
        late[2] = k[1] + 2 * fy[4] * xy[6] - fy[0] * xy[2] - fo[0] * xo[2];
        int32_t acc[4] = {0, 0, 0, 0};
        pass(acc, f->w, xy, row + young / 4 * step, step, 1, sign);
        for (int i = 0; i < 4; i++) acc[i] *= 2;
        uint32_t groups = size / 4 - 2, first = (size - pos) / 4;
        if (first > groups || !f->ring) first = groups;
        pass(acc, f->w + 4, xo, row + pos / 4 * step, step, first, sign);
        pass(acc, f->w + 4 + first * 4, f->x, row, step, groups - first, sign);
        for (int i = 0; i < 4; i++)
        {
            acc[i] -= (int32_t)f->bias * f->sum;
            f->sum += 2 * xy[4 + i] - xy[i] - xo[i];
        }
        f->bias += 16 * sign;
        acc[1] += s[0] * k[0];
        acc[2] += s[0] * k[1] + s[1] * late[0];
        acc[3] += s[0] * k[2] + s[1] * late[2] + s[2] * late[1];
        // The four youngest taps, sample by sample.
        int x[8], e[8];
        for (int i = 0; i < 4; i++) x[i] = xy[4 + i], e[i] = fy[4 + i];
        uint32_t bytes = 0;
        for (int i = 0; i < 4; i++)
        {
            int32_t sum = acc[i];
            for (int j = 0; j < 4; j++)
            {
                sum += f->head[j] * x[i + j];
                f->head[j] += s[i] * a[j] * e[i + j];
            }
            if (__builtin_add_overflow(sum, round, &sum)) v[i] += f->carry;
            v[i] += sum >> f->shift;
            x[4 + i] = clip16(v[i]);
            e[4 + i] = step_size(f, v[i]);
            f->x[place + i] = x[4 + i];
            f->f[place + i] = e[4 + i];
            bytes |= (uint32_t)(e[4 + i] + 4) << (8 * i);
        }
        if (f->ring && !pos) memcpy(f->x + size, f->x, 8), memcpy(f->f + size, f->f, 8);
        // The rows of the four samples before these.
        uint32_t f0 = f->bytes, f1 = f0 >> 8 | bytes << 24, f2 = f0 >> 16 | bytes << 16, f3 = f0 >> 24 | bytes << 8;
        uint32_t p = f0 + f1, q = f0 - f1 + 0x08080808, t = f2 + f3, u = f2 - f3 + 0x08080808, *to = f->rows + last * 2;
        to[0] = p + t;
        to[1] = p + u;
        to[2] = p - u + 0x10101010;
        to[3] = p - t + 0x10101010;
        to[4] = q + t;
        to[5] = q + u;
        to[6] = q - u + 0x10101010;
        to[7] = q - t + 0x10101010;
        f->bytes = bytes;
        f->pos = f->ring && pos + 4 == size ? 0 : pos + 4;
    }
}
#endif

static void reset_filter(filter_t *t, bool plain)
{
    ape_filter_t *f = &t->fast;
    uint32_t n = f->order;
    t->plain = plain;
    t->average = 0;
    if (plain)
    {
        t->at = n;
        memset(t->w, 0, n * 4);
        memset(t->x, 0, n * 4);
        memset(t->d, 0, n * 4);
        return;
    }
    f->pos = 0;
    f->bias = APE_BIAS;
    for (uint32_t i = 0; i < n - 4; i++) f->w[i] = APE_BIAS;
    memset(f->x, 0, (n + 4) * 2);
    memset(f->f, 0, (n + 4) * 2);
    memset(f->rows, 16, n * 8);
    memset(f->head, 0, sizeof(f->head));
    memset(f->kept, 0, sizeof(f->kept));
    f->sum = 0;
    f->average = 0;
    f->bytes = 0x04040404;
}

// Brings the bias back to its start. False if a weight could leave its range
// within a chunk: it moves by up to 4 per sample, and the bias by 4 as well.
#ifndef APE_WIDE
#define APE_WIDE 0              // Tests can start with another guess
#endif
#ifndef APE_ROOM
#define APE_ROOM (8 * APE_CHUNK)
#endif
static bool settle(ape_filter_t *f)
{
    uint32_t *w = (uint32_t *)f->w, bad = 0, off = (f->bias - APE_BIAS) * 0x10001;
    for (uint32_t *end = w + (f->order - 4) / 2; w < end; w++)
    {
        uint32_t v = *w -= off;
        bad |= (v + APE_ROOM * 0x10001) | (v - APE_ROOM * 0x10001);
    }
    f->bias = APE_BIAS;
    for (int i = 0; i < 4; i++) bad |= (uint32_t)(f->head[i] + 28672) >= 57344 ? 0x8000 : 0;
    return !(bad & 0x80008000);
}

// Up to 64 taps. The working copies are on the stack, which is faster memory.
enum { SHORT = 64, LONG = 256 };
static __attribute__((noinline)) void run_short(ape_filter_t *home, int32_t *v, int n)
{
    int16_t x[SHORT + APE_CHUNK] __attribute__((aligned(4))), y[SHORT + APE_CHUNK] __attribute__((aligned(4)));
    int16_t w[SHORT - 4] __attribute__((aligned(4)));
    ape_filter_t f = *home;
    uint32_t size = f.order * 2;
    f.w = memcpy(w, home->w, size - 8);
    f.x = memcpy(x, home->x, size);
    f.f = memcpy(y, home->f, size);
    f.pos = 0;
    ape_filter4(&f, v, n);
    f.w = memcpy(home->w, w, size - 8);
    f.x = memcpy(home->x, x + n, size);
    f.f = memcpy(home->f, y + n, size);
    f.pos = 0;
    memmove(f.rows, f.rows + n * 2, size * 4);
    *home = f;
}

static __attribute__((noinline)) void run_long_inner(ape_filter_t *f, int32_t *v, int n)
{
    int16_t w[LONG - 4] __attribute__((aligned(4))), *home = f->w;
    f->w = memcpy(w, home, sizeof(w));
    ape_filter4(f, v, n);
    f->w = memcpy(home, w, sizeof(w));
}

static __attribute__((noinline)) void run_long(ape_filter_t *home, int32_t *v, int n)
{
    int16_t x[LONG + 4] __attribute__((aligned(4)));
    ape_filter_t f = *home;
    f.x = memcpy(x, home->x, sizeof(x));
    run_long_inner(&f, v, n);
    f.x = memcpy(home->x, x, sizeof(x));
    *home = f;
}

static void make_plain(filter_t *t)
{
    ape_filter_t *f = &t->fast;
    int n = f->order;
    for (int i = 0; i < n; i++)
    {
        int age = n - i, slot = (f->pos + i) % n;
        int a = age > 8 ? 1 : age > 4 ? 2 : f->old ? 4 : age > 2 ? 2 : age > 1 ? 4 : 8;
        t->x[i] = f->x[slot];
        t->d[i] = a * f->f[slot];
        t->w[i] = age > 8 ? f->w[4 + (i & ~3) + lane[i & 3]] - APE_BIAS :
                  age > 4 ? 2 * (f->w[lane[i & 3]] - APE_BIAS) : f->head[i & 3];
    }
    t->at = n;
    t->average = f->average;
    t->plain = true;
}

// One sample, as the original does it. wide: 32 bit files, sums of 64 bits.
static inline int64_t plain(filter_t *t, int64_t in, bool wide)
{
    const ape_filter_t *f = &t->fast;
    uint32_t n = f->order;
    if (t->at == n + APE_CHUNK)
    {
        memmove(t->x, t->x + APE_CHUNK, n * 4);
        memmove(t->d, t->d + APE_CHUNK, n * 4);
        t->at = n;
    }
    int32_t *w = t->w, *x = t->x + t->at, *d = t->d + t->at;
    int64_t sum = 0;
    int32_t cut = 0;
    int sign = (in > 0) - (in < 0);
    const int32_t *xx = x - n, *dd = d - n;
    if (wide) for (uint32_t i = 0; i < n; i++) sum += w[i] * xx[i];
    else for (uint32_t i = 0; i < n; i++) cut += w[i] * xx[i];
    if (sign && wide) for (uint32_t i = 0; i < n; i++) w[i] += sign * dd[i];
    else if (sign) for (uint32_t i = 0; i < n; i++) w[i] = (int16_t)(w[i] + sign * dd[i]);
    int32_t round = 1 << (f->shift - 1);
    if (!wide && __builtin_add_overflow(cut, round, &cut)) in += f->carry;
    int64_t out = wide ? in + ((sum + round) >> f->shift) : (int32_t)(in + (cut >> f->shift));
    if (f->old)
    {
        d[0] = 4 * ((out > 0) - (out < 0));
        d[-4] /= 2;
        d[-8] /= 2;
    }
    else
    {
        int64_t a = out < 0 ? -out : out;
        int s = !a ? 0 : a > t->average * 3 ? 32 : a * 3 > t->average * 4 ? 16 : 8;
        t->average += (a - t->average) / 16;
        d[0] = sign64(out) * s;
        d[-1] /= 2;
        d[-2] /= 2;
        d[-8] /= 2;
    }
    x[0] = clip16(out);
    t->at++;
    return out;
}

// All filters of one channel, the shortest first.
static void filters(ape_t *t, unsigned c, int32_t *v, int n)
{
    for (int i = 0; i < t->filters; i++)
    {
        filter_t *slow = &t->filter[c][i];
        ape_filter_t *f = &slow->fast;
        f->carry = t->wide >= 2 ? 1u << (32 - f->shift) : 0;
        if (!slow->plain && !settle(f)) make_plain(slow);
        if (slow->plain) for (int k = 0; k < n; k++) v[k] = (int32_t)plain(slow, v[k], false);
        else
        {
            // Only the end of a frame is no multiple of 4.
            for (int k = n; k & 3; k++) v[k] = 0;
            (f->order <= SHORT ? run_short : f->order == LONG ? run_long : ape_filter4)(f, v, (n + 3) & ~3);
        }
    }
}

// --- Predictor ---------------------------------------------------------------

static inline int sign(int32_t v) { return (v > 0) - (v < 0); }

// 24 bit: the sums can need more than 32 bits. Most encoders cut them, those
// from 5.01 to 8.51 did not. Where it matters one of the two is a bad
// prediction, off by 2^21 or more. That tells which it is, unless the signal is
// hard to predict. Then the checksum at the end of the frame decides, see finish.
int32_t ape_choose(ape_stage_t *s, int32_t in, int32_t cut, int32_t whole)
{
    uint8_t *wide = s->wide;
    if ((*wide == 0 || *wide == 3) && s->level < 1 << 18) *wide = in > 1 << 20 || in < -(1 << 20) ? 1 : 2;
    return *wide >= 2 ? whole : cut;
}

#ifndef __arm__
static inline int32_t predict(ape_stage_t *s, int32_t in, int32_t other, bool wide)
{
    // Newest first
    int32_t a[4] = {s->a[3], s->a[3] - s->a[2], s->a[1], s->a[0]}, b[5];
    b[0] = other - ((s->b[4] * 31) >> 5);
    b[1] = b[0] - s->b[3];
    b[2] = s->b[2];
    b[3] = s->b[1];
    b[4] = s->b[0];
    int64_t sum_a = 0, sum_b = 0;
    for (int i = 0; i < 4; i++) sum_a += (int64_t)a[i] * s->ma[i];
    for (int i = 0; i < 5; i++) sum_b += (int64_t)b[i] * s->mb[i];
    int32_t sum = ((int32_t)sum_a + ((int32_t)sum_b >> 1)) >> 10, whole = (int32_t)((sum_a + (sum_b >> 1)) >> 10);
    if (wide && sum != whole) sum = ape_choose(s, in, sum, whole);
    int d = sign(in);
    for (int i = 0; i < 4; i++) s->ma[i] += d * sign(a[i]);
    for (int i = 0; i < 5; i++) s->mb[i] += d * sign(b[i]);
    for (int i = 0; i < 3; i++) s->a[i] = a[2-i];
    for (int i = 0; i < 4; i++) s->b[i] = b[3-i];
    s->a[3] = in + sum;
    s->b[4] = other;
    return s->out = s->a[3] + ((s->out * 31) >> 5);
}

void ape_stages(ape_stage_t *s, int32_t *v, int n, int kind)
{
    int32_t *y = v + APE_CHUNK;
    for (int i = 0; i < n; i++)
    {
        if (kind & 1) y[i] = predict(&s[1], y[i], s[0].out, kind & 2);
        v[i] = predict(&s[0], v[i], kind & 1 ? y[i] : 0, kind & 2);
    }
}
#endif

// Before version 3.95: no other channel, and zero counts as positive.
static inline int32_t predict_old(ape_stage_t *s, int32_t in)
{
    int32_t *a = s->a;      // The last four values
    int32_t d[4] = {a[0], a[0] - a[1], a[1] - a[2], a[2] - a[3]}, sum = 0;
    for (int i = 0; i < 4; i++) sum += d[i] * s->ma[i];
    a[3] = a[2];
    a[2] = a[1];
    a[1] = a[0];
    a[0] = in + (sum >> 9);
    if (in) for (int i = 0; i < 4; i++) s->ma[i] += (d[i] < 0) == (in < 0) ? 1 : -1;
    return s->out = a[0] + ((s->out * 31) >> 5);
}

// 32 bit files: 64 bit arithmetic throughout.
typedef struct { int64_t a[4], b[5], last; } stage64_t;

static int32_t predict64(stage64_t *h, ape_stage_t *s, int64_t in, int32_t other)
{
    h->a[3] = h->a[2];
    h->a[2] = h->a[1];
    h->a[1] = h->last - h->a[0];
    h->a[0] = h->last;
    int64_t v = other - (((int64_t)s->b[4] * 31) >> 5), a = 0, b = 0;
    s->b[4] = other;
    h->b[4] = h->b[3];
    h->b[3] = h->b[2];
    h->b[2] = h->b[1];
    h->b[1] = v - h->b[0];
    h->b[0] = v;
    for (int i = 0; i < 4; i++) a += h->a[i] * s->ma[i];
    for (int i = 0; i < 5; i++) b += h->b[i] * s->mb[i];
    h->last = in + ((a + (b >> 1)) >> 10);
    int d = (in > 0) - (in < 0);
    for (int i = 0; i < 4; i++) s->ma[i] += d * sign64(h->a[i]);
    for (int i = 0; i < 5; i++) s->mb[i] += d * sign64(h->b[i]);
    return s->out = (int32_t)(h->last + (((int64_t)s->out * 31) >> 5));
}

// --- Input -------------------------------------------------------------------

// The file has the bytes of every 32 bit word in reverse. Moves the unread
// input to the front, reads more, puts the bytes in order and all bits one
// place later. False on a card error.
static bool refill(decoder_t *d, ape_t *t)
{
    uint32_t at = (t->range.p - (const uint8_t *)t->input) & ~3u;
    if (at > t->valid) at = t->valid;
    uint32_t keep = t->valid - at;
    memmove(t->input, (uint8_t *)t->input + at, keep);
    t->range.p -= at;
    uint32_t room = INPUT - keep, n = t->left < room ? t->left : room;
    uint32_t *w = t->input + keep / 4;
    if (n && dio_read(d, w, n) != n) return false;
    memset((uint8_t *)w + n, 0, PAD);
    t->left -= n;
    t->valid = keep + n;
    uint32_t carry = t->carry;
    for (uint32_t i = (n + 3) / 4; i; i--)
    {
        uint32_t v = *w;
        *w++ = __builtin_bswap32(v >> 1 | carry << 31);
        carry = v & 1;
    }
    t->carry = carry;
    // Two values take at most 48 bytes.
    t->range.stop = (const uint8_t *)t->input + (t->left ? t->valid - 48 : t->valid);
    return true;
}

static uint32_t word(ape_t *t)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++, t->range.p++) v = v << 8 | (uint8_t)(t->range.p[0] << 1 | t->range.p[1] >> 7);
    return v;
}

static bool begin(decoder_t *d, ape_t *t, uint32_t frame)
{
    if (frame >= t->count) return false;
    // Words are counted from the start of the first frame.
    uint32_t skip = (t->at[frame] - t->at[0]) & 3, start = t->at[frame] - skip;
    if (dio_seek(d, start, SEEK_SET)) return false;
    // The decoder looks a little further than the frame goes.
    t->left = ((t->at[frame + 1] - start + 3) & ~3u) + 8;
    if (t->left > (uint32_t)d->file_size - start) t->left = d->file_size - start;
    t->frame = frame;
    t->done = t->held = t->taken = 0;
    t->size = frame + 1 < t->count ? t->length : t->total - frame * t->length;
    t->valid = t->carry = 0;
    t->dead = false;
    t->range.p = (const uint8_t *)t->input;
    if (!refill(d, t)) return false;
    t->range.p += skip;
    t->stored = word(t);
    t->codes = t->stored >> 31 ? word(t) : 0;
    t->stored &= 0x7fffffff;
    t->range.low = t->range.p[1] & 127;
    t->range.p += 2;
    t->range.range = 128;
    t->crc = 0xffffffffu;
    memset(t->stage, 0, sizeof(t->stage));
    if (t->width == 4) memset(t->v, 0, t->channels * sizeof(stage64_t));
    for (unsigned c = 0; c < t->channels; c++)
    {
        static const int32_t start[4] = {360, 317, -109, 98};
        memcpy(t->stage[c].ma, start, sizeof(start));
        t->sum[c] = 16384;
        t->k[c] = 10;
        t->stage[c].wide = &t->wide;
        t->stage[c].level = 0xffffffffu;
        for (int i = 0; i < t->filters; i++) reset_filter(&t->filter[c][i], t->width == 4);
    }
    t->ready = true;
    return true;
}

static void finish(ape_t *t)
{
    t->ready = false;
    if (!t->dead && (t->crc ^ 0xffffffffu) >> 1 == t->stored)
    {
        t->proven |= t->wide == 1 || t->wide == 2;
        return;
    }
    decoder_bad_frames++;
    if (t->width == 3 && !t->proven) t->wide ^= 3;
}

static inline uint32_t add_byte(const uint32_t *table, uint32_t crc, uint32_t b) { return crc >> 8 ^ table[(crc ^ b) & 255]; }

// --- Decoding ----------------------------------------------------------------

// Makes sure that a frame of values can be read. False if there is none.
static bool more(decoder_t *d, ape_t *t)
{
    return t->range.p <= t->range.stop || (t->left && refill(d, t) && t->range.p <= t->range.stop);
}

// The values of n frames. One channel only for equal ones.
static bool values(decoder_t *d, ape_t *t, int n)
{
    int ch = t->codes & 4 && t->channels == 2 ? 1 : t->channels;
    ape_range_t *r = &t->range;
    if (t->version >= 3990 && ch <= 2)
        for (int i = 0; i < n;)
        {
            if (!more(d, t)) return false;
            i += ape_values(r, t->sum, t->v + i, ch == 2 ? t->v + APE_CHUNK + i : NULL, n - i);
            if (!r->range) return false;
        }
    else if (t->version >= 3990)
        // Two channels at a time. The states are kept in reverse, as the second of two comes first there.
        for (int i = 0; i < n; i++)
            for (int c = 0, two; c < ch; c += two + 1)
            {
                int32_t *v = t->v + c * APE_CHUNK + i;
                two = c + 1 < ch;
                if (!more(d, t)) return false;
                if (!ape_values(r, &t->sum[ch - 1 - c - two], v + two * APE_CHUNK, two ? v : NULL, 1) || !r->range) return false;
            }
    else
        for (int i = 0; i < n; i++)
            for (int k = 0; k < ch; k++)
            {
                // The second of two channels comes first from version 3.95 on.
                int c = ch == 2 && t->version >= 3950 ? 1 - k : k;
                if (!more(d, t)) return false;
                int64_t v = value_old(r, &t->sum[c], &t->k[c]);
                if (!r->range) return false;
                t->v[c * APE_CHUNK + i] = (int32_t)v;
            }
    return true;
}

// Channels that are stored as middle and difference with the next one.
static inline bool paired(int channels, int c)
{
    return (c == 0 && channels != 3 && channels != 5) || (channels == 4 && c == 2) || (channels >= 6 && (c == 4 || (c == 6 && channels >= 8)));
}

static inline uint32_t add_bytes(const uint32_t *table, uint32_t crc, int32_t v, int n)
{
    for (; n > 0; n--, v >>= 8) crc = add_byte(table, crc, v);
    return crc;
}

static uint32_t add_sample(const ape_t *t, uint32_t crc, int32_t v)
{
    return add_bytes(t->crc_table, crc, t->width == 1 ? v + 128 : v, t->width);
}

#ifndef __arm__
uint64_t ape_store16(const int32_t *v, int16_t *out, int n, uint32_t crc, const uint32_t *table)
{
    uint32_t bad = 0;
    for (int i = 0; i < n; i++)
    {
        int32_t y = v[APE_CHUNK + i], a = v[i] - y / 2, b = a + y;
        bad |= (a + 32768) | (b + 32768);
        *out++ = a;
        *out++ = b;
        crc = add_bytes(table, add_bytes(table, crc, a, 2), b, 2);
    }
    return crc | (uint64_t)(bad >> 16) << 32;
}

uint32_t ape_store24(const int32_t *v, int32_t *out, int n, uint32_t crc, const uint32_t *table)
{
    for (int i = 0; i < n; i++)
    {
        int32_t y = v[APE_CHUNK + i], a = v[i] - y / 2, b = a + y;
        *out++ = (int32_t)((uint32_t)a << 8);
        *out++ = (int32_t)((uint32_t)b << 8);
        crc = add_bytes(table, add_bytes(table, crc, a, 3), b, 3);
    }
    return crc;
}
#endif

// A sample of a floating point file as Q31.
static int32_t from_real(uint32_t v)
{
    v = v >> 31 ? ~(v ^ 0x3c000000) | 0x80000000 : v ^ 0x3c000000;
    int e = v >> 23 & 255;
    uint32_t m = (v & 0x7fffff) | 0x800000;
    int32_t q;
    if (e >= 127) q = 0x7fffffff;
    else if (e >= 119) q = m << (e - 119);
    else q = e > 94 ? (m + (1u << (118 - e))) >> (119 - e) : 0;
    return v >> 31 ? (e >= 127 ? INT32_MIN : -q) : q;
}

// 32 bit samples, one by one.
static bool chunk_wide(decoder_t *d, ape_t *t, int n)
{
    int ch = t->codes & 4 && t->channels == 2 ? 1 : t->channels, real_ch = t->channels;
    stage64_t *h = (stage64_t *)t->v;
    for (int i = 0; i < n; i++)
    {
        int64_t in[MIX_MAX];
        int32_t v[MIX_MAX] = {0};
        for (int k = 0; k < ch; k++)
        {
            int c = ch == 2 ? 1 - k : k;
            if (!more(d, t)) return false;
            in[c] = value(&t->range, &t->sum[c]);
            if (!t->range.range) return false;
            for (int m = 0; m < t->filters; m++) in[c] = plain(&t->filter[c][m], in[c], true);
        }
        if (ch == 2)
        {
            v[1] = predict64(&h[1], &t->stage[1], in[1], t->stage[0].out);
            v[0] = predict64(&h[0], &t->stage[0], in[0], v[1]);
        }
        else for (int c = 0; c < ch; c++) v[c] = predict64(&h[c], &t->stage[c], in[c], 0);
        if (real_ch == 2)
        {
            if (ch == 1) v[1] = 0;
            v[0] -= v[1] / 2;
            v[1] += v[0];
        }
        for (int c = 0; c < real_ch; c++)
        {
            t->crc = add_sample(t, t->crc, v[c]);
            if (t->real) v[c] = from_real(v[c]);
        }
        if (real_ch > 2) mix_frame(&t->mix, v, real_ch, t->pcm.w + i * 2);
        else memcpy(t->pcm.w + i * real_ch, v, real_ch * 4);
    }
    return true;
}

// Up to 24 bits.
static bool chunk_narrow(decoder_t *d, ape_t *t, int n)
{
    int ch = t->channels;
    if (!values(d, t, n)) return false;
    bool two = ch == 2 && !(t->codes & 4);
    for (int c = 0; c < (two ? 2 : ch == 2 ? 1 : ch); c++) filters(t, c, t->v + c * APE_CHUNK, n);
    // Undo the prediction.
    ape_stage_t *s = t->stage;
    int used = ch == 2 && !two ? 1 : ch;
    if (t->version < 3950)
    {
        for (int c = 0; c < used; c++) for (int i = 0; i < n; i++) t->v[c * APE_CHUNK + i] = predict_old(&s[c], t->v[c * APE_CHUNK + i]);
    }
    else
    {
        bool open = t->width == 3 && !(t->wide == 1 || t->wide == 2);
        uint32_t level[MIX_MAX] = {0};
        if (open) for (int c = 0; c < used; c++) for (int i = 0; i < n; i++) level[c] += abs(t->v[c * APE_CHUNK + i]) / APE_CHUNK;
        int kind = t->width == 3 && t->wide != 1 ? 2 : 0;
        if (two) ape_stages(s, t->v, n, kind + 1);
        else for (int c = 0; c < used; c++) ape_stages(&s[c], t->v + c * APE_CHUNK, n, kind);
        for (int c = 0; c < used; c++) s[c].level = level[c];
    }
    if (used < ch) memset(t->v + APE_CHUNK, 0, n * 4);
    // Samples, their checksum and the output format.
    uint32_t crc = t->crc;
    if (ch == 2 && t->width == 2)
    {
        uint64_t got = ape_store16(t->v, t->pcm.s, n, crc, t->crc_table);
        if (got >> 32) return false;
        crc = (uint32_t)got;
    }
    else if (ch == 2 && t->width == 3) crc = ape_store24(t->v, t->pcm.w, n, crc, t->crc_table);
    else
    {
        for (int c = 0; c + 1 < ch && (t->width > 1 || ch == 2); c++)
        {
            if (!paired(ch, c)) continue;
            for (int32_t *a = t->v + c * APE_CHUNK, *b = a + APE_CHUNK, *end = a + n; a < end; a++, b++)
            {
                *a -= *b / 2;
                *b += *a;
            }
        }
        for (int i = 0; i < n; i++)
        {
            int32_t v[MIX_MAX];
            for (int c = 0; c < ch; c++) v[c] = t->v[c * APE_CHUNK + i];
            if (ch == 1 && t->width == 2 && v[0] != (int16_t)v[0]) return false;
            for (int c = 0; c < ch; c++) crc = add_sample(t, crc, v[c]);
            unsigned up = 32 - t->width * 8;
            for (int c = 0; c < ch; c++) v[c] = (int32_t)((uint32_t)v[c] << up);
            if (ch > 2) mix_frame(&t->mix, v, ch, t->pcm.w + i * 2);
            else for (int c = 0; c < ch; c++)
                if (t->width <= 2) t->pcm.s[i * ch + c] = v[c] >> 16;
                else t->pcm.w[i * ch + c] = v[c];
        }
    }
    t->crc = crc;
    return true;
}

static bool is_narrow(const ape_t *t) { return t->channels <= 2 && t->width <= 2; }

// The next chunk of the current frame.
static bool chunk(decoder_t *d, ape_t *t)
{
    uint32_t left = t->size - t->done;
    int n = left < APE_CHUNK ? left : APE_CHUNK, ch = t->channels > 2 ? 2 : t->channels;
    bool silent = (ch == 1 && t->codes & 1) || (t->channels == 2 && (t->codes & 3) == 3);
    if (!silent && !t->dead && !(t->width == 4 ? chunk_wide : chunk_narrow)(d, t, n)) t->dead = true;
    if (d->io_failed) return false;
    if (silent || t->dead) memset(&t->pcm, 0, n * ch * (is_narrow(t) ? 2 : 4));
    if (silent) for (int i = n * t->channels * t->width; i; i--) t->crc = add_byte(t->crc_table, t->crc, t->width == 1 ? 128 : 0);
    t->done += n;
    t->held = n;
    t->taken = 0;
    if (t->done == t->size) finish(t);
    return true;
}

// Samples ready to copy, 0 at the end.
static uint32_t ready(decoder_t *d, ape_t *t)
{
    if (t->taken < t->held) return t->held - t->taken;
    if (!t->ready)
    {
        // held stays set until a frame was played, 0 before the first one.
        uint32_t next = t->frame + (t->held != 0);
        if (next >= t->count || !begin(d, t, next)) return 0;
    }
    return chunk(d, t) ? t->held : 0;
}

static int read_any(decoder_t *d, void *out, int max, unsigned size)
{
    ape_t *t = d->priv;
    int done = 0;
    size *= t->channels > 1 ? 2 : 1;
    for (uint32_t n; done < max && (n = ready(d, t)); done += n, t->taken += n)
    {
        if (n > (uint32_t)(max - done)) n = max - done;
        memcpy((uint8_t *)out + done * size, (const uint8_t *)&t->pcm + t->taken * size, n * size);
    }
    return done;
}

static int read_narrow(decoder_t *d, int16_t *out, int max) { return read_any(d, out, max, 2); }
static int read_wide(decoder_t *d, int32_t *out, int max) { return read_any(d, out, max, 4); }

static uint32_t position(const ape_t *t) { return t->frame * t->length + t->done - t->held + t->taken; }

static uint64_t seek(decoder_t *d, uint64_t want)
{
    ape_t *t = d->priv;
    if (want >= t->total)
    {
        t->frame = t->count - 1;
        t->done = t->total - t->frame * t->length;
        t->held = t->taken = 1;
        t->ready = false;
        return t->total;
    }
    uint32_t to = (uint32_t)want, frame = to / t->length;
    if ((t->frame != frame || position(t) > to || !(t->ready || t->held)) && !begin(d, t, frame)) return 0;
    for (int i = 0; position(t) < to; i++)
    {
        uint32_t n = ready(d, t), left = to - position(t);
        if (!n) break;
        t->taken += n < left ? n : left;
        if (!(i & 7) && !decoder_continue()) break;
    }
    return position(t);
}

static void close_ape(decoder_t *d)
{
    ape_t *t = d->priv;
    free(t->at);
    free(t->v);
    free(t->memory);
    free(t);
    d->priv = NULL;
}

// --- Header ------------------------------------------------------------------

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

typedef struct {
    uint32_t start, table, seeks, audio, end;   // File offsets, and entries of the seek table
    uint32_t length, count, last, total, rate;
    uint16_t version, level, channels, bits, flags;
} header_t;

static bool header(decoder_t *d, track_info_t *info, header_t *h)
{
    uint8_t p[76];
    long end = d->file_size, start = format_tags(d, info, &end);
    // Other data may stand in front.
    for (long limit = start + 65536;; start++)
    {
        if (start > limit || end - start < 40 || dio_seek(d, start, SEEK_SET) || dio_read(d, p, 6) != 6)
            return fail(d, "Not a Monkey's Audio file");
        if (!memcmp(p, "MAC", 3) && (p[3] == ' ' || p[3] == 'F') && le16(p + 4) >= 3000 && le16(p + 4) < 5000) break;
    }
    h->version = le16(p + 4);
    uint32_t extra, tail = 0;
    if (h->version >= 3980)
    {
        if (dio_read(d, p + 6, 46) != 46) return fail(d, "Damaged APE header");
        uint32_t first = le32(p + 8), second = le32(p + 12), size = end - start;
        h->seeks = le32(p + 16) / 4;
        extra = le32(p + 20);
        if (first < 52 || second < 24 || first > size || second > size - first || dio_seek(d, start + first, SEEK_SET) || dio_read(d, p, 24) != 24)
            return fail(d, "Damaged APE header");
        h->level = le16(p);
        h->flags = le16(p + 2);
        h->length = le32(p + 4);
        h->last = le32(p + 8);
        h->count = le32(p + 12);
        h->bits = le16(p + 16);
        h->channels = le16(p + 18);
        h->rate = le32(p + 20);
        h->table = start + first + second;
    }
    else
    {
        if (dio_read(d, p + 6, 26) != 26) return fail(d, "Damaged APE header");
        h->level = le16(p + 6);
        h->flags = le16(p + 8);
        h->channels = le16(p + 10);
        h->rate = le32(p + 12);
        extra = le32(p + 16);
        tail = le32(p + 20);
        h->count = le32(p + 24);
        h->last = le32(p + 28);
        h->seeks = h->count;
        if (h->flags & 4) dio_seek(d, 4, SEEK_CUR);     // Peak level
        if (h->flags & 16)
        {
            if (dio_read(d, p, 4) != 4) return fail(d, "Damaged APE header");
            h->seeks = le32(p);
        }
        if (h->flags & 32) extra = 0;
        h->table = dio_tell(d) + extra;
        extra = 0;
        h->length = h->version >= 3950 ? 294912 : 73728;
        h->bits = h->flags & 1 ? 8 : h->flags & 8 ? 24 : 16;
    }
    uint32_t size = end - start;
    if (tail < size) end -= tail;
    h->start = start;
    h->end = end;
    if (h->version < 3930) return fail(d, "This APE version is too old");
    if (!h->count || !h->last || !h->length || h->last > h->length || h->length > 10000000 || h->rate < 1000 || h->rate > 400000 ||
        h->table > (uint32_t)end || h->seeks > size / 4 || h->count > h->seeks || h->count > size / 8 ||
        (uint64_t)h->count * h->length > 0x7fffffff) return fail(d, "Damaged APE header");
    if (!h->channels || h->channels > MIX_MAX) return fail(d, "Too many channels");
    if (h->bits != 8 && h->bits != 16 && h->bits != 24 && (h->bits != 32 || h->version < 3990)) return fail(d, "Unsupported sample size");
    if (h->level < 1000 || h->level > 5000 || h->level % 1000) return fail(d, "Unknown APE compression level");
    h->audio = h->table + h->seeks * 4 + extra;
    h->total = (h->count - 1) * h->length + h->last;
    memcpy(info->codec, "APE", 4);
    info->rate = h->rate;
    info->channels = h->channels > 2 ? 2 : h->channels;
    info->bits = h->channels > 2 && h->bits <= 16 ? 24 : h->bits;
    info->total_frames = h->total;
    info->gapless = true;
    return true;
}

static bool probe(decoder_t *d, track_info_t *info)
{
    header_t h;
    return header(d, info, &h);
}

// Memory of all filters.
// Taps and shifts of the filters of the five levels.
static const uint16_t kind[5][3][2] = { {{0}}, {{16, 11}}, {{64, 11}}, {{32, 10}, {256, 13}}, {{16, 11}, {256, 13}, {1280, 15}} };

static bool set_up_filters(ape_t *t)
{
    uint8_t *base = NULL;
    for (int pass = 0; pass < 2; pass++)
    {
        size_t used = 0;
        for (unsigned c = 0; c < t->channels; c++)
            for (int i = 0; i < 3 && kind[t->level / 1000 - 1][i][0]; i++)
            {
                filter_t *slow = &t->filter[c][i];
                ape_filter_t *f = &slow->fast;
                uint32_t n = f->order = kind[t->level / 1000 - 1][i][0];
                f->shift = kind[t->level / 1000 - 1][i][1];
                f->old = t->version < 3980;
                f->ring = n > SHORT;
                t->filters = i + 1;
                // Rows and weights first, they are used most and fill whole cache lines.
                uint8_t *at = base ? base + used : NULL;
                size_t all = f->ring ? n : n + APE_CHUNK;
                size_t sizes[8] = {all * 8, n * 2 - 8, n * 2 + 8, n * 2 + 8, all, n * 4, (n + APE_CHUNK) * 4, (n + APE_CHUNK) * 4};
                uint8_t *part[8];
                size_t sum = 0;
                for (int k = 0; k < 8; k++)
                {
                    part[k] = at ? at + sum : NULL;
                    sum += (sizes[k] + 7) & ~(size_t)7;
                }
                f->rows = (uint32_t *)part[0];
                f->w = (int16_t *)part[1];
                f->x = (int16_t *)part[2];
                f->f = (int16_t *)part[3];
                f->mixed = (uint32_t *)part[4];
                slow->w = (int32_t *)part[5];
                slow->x = (int32_t *)part[6];
                slow->d = (int32_t *)part[7];
                used += (sum + 31) & ~(size_t)31;
            }
        if (!pass && used)
        {
            if (!(t->memory = calloc(1, used + 32))) return false;
            base = (uint8_t *)(((uintptr_t)t->memory + 31) & ~(uintptr_t)31);
        }
    }
    return true;
}

#ifdef __NDS__
// Too much for 134 MHz? The cycles were measured in an emulator that counts
// about half as many again as the console should need.
static bool heavy(const header_t *h)
{
    uint32_t cost = h->bits == 32 ? 1800 : h->bits == 24 ? 420 : 300;
    if (h->version < 3990) cost += 210;
    if (h->channels > 2) cost += 70;
    for (int i = 0; i < 3; i++)
    {
        uint32_t n = kind[h->level / 1000 - 1][i][0];
        if (n) cost += h->bits == 32 ? 230 + n * 33 : 150 + n * 5 / 2 + (n > LONG ? n / 2 : 0);
    }
#ifdef MUSIC_NTR
    return (uint64_t)cost * h->channels * h->rate > 56000000;       // At 67 MHz, beside the filter's 19 %
#else
    return (uint64_t)cost * h->channels * h->rate > 141000000;
#endif
}
#endif

static const decoder_ops_t narrow_ops, wide_ops;

static bool open_ape(decoder_t *d, track_info_t *info)
{
    header_t h;
    if (!header(d, info, &h)) return false;
#ifdef __NDS__
    if (heavy(&h)) return fail(d, h.level == 5000 ? "APE Insane is too heavy" : "This APE file is too heavy");
#endif
    ape_t *t = d->priv = calloc(1, sizeof(*t));
    if (!t) return fail(d, "Out of memory");
    t->channels = h.channels;
    t->width = h.bits / 8;
    t->wide = APE_WIDE;
    t->version = h.version;
    t->level = h.level;
    t->real = h.flags & 0x1000 && h.bits == 32;
    t->length = h.length;
    t->count = h.count;
    t->total = h.total;
    d->ops = is_narrow(t) ? &narrow_ops : &wide_ops;
    t->at = malloc((h.count + 1) * 4);
    t->v = calloc(h.channels, t->width == 4 ? sizeof(stage64_t) : APE_CHUNK * 4);
    if (!t->at || !t->v || !set_up_filters(t)) return fail(d, "Out of memory");
    for (uint32_t i = 0; i < 256; i++)
    {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xedb88320u : c >> 1;
        t->crc_table[i] = c;
    }
    for (uint32_t i = 2; i <= 512; i++) t->inverse[i] = 0xffffffffu / i + 1;
    t->range.inverse = t->inverse;
    if (h.channels > 2) mix_setup(&t->mix, h.channels, 0);
    // The seek table counts from the start of the Monkey's Audio data.
    if (dio_seek(d, h.table, SEEK_SET)) return fail(d, "Damaged APE file");
    uint32_t known = 0;
    for (; known < h.count; known++)
    {
        uint8_t p[4];
        if (dio_read(d, p, 4) != 4) break;
        uint32_t at = le32(p) + h.start;
        if (at < (known ? t->at[known-1] + 4 : h.audio) || at + 4 > h.end) break;
        t->at[known] = at;
    }
    if (!known) return fail(d, "Damaged APE file");
    // A file that was cut off keeps the frames that are there.
    t->at[known] = h.end;
    if (known < h.count)
    {
        t->count = known;
        info->total_frames = t->total = known * t->length;
    }
    if (!begin(d, t, 0)) return fail(d, "Damaged APE file");
    return true;
}

static const decoder_ops_t narrow_ops = {.open = open_ape, .seek = seek, .close = close_ape, .read16 = read_narrow, .probe = probe};
static const decoder_ops_t wide_ops = {.open = open_ape, .read = read_wide, .seek = seek, .close = close_ape, .probe = probe};
const decoder_ops_t ape_ops = {.open = open_ape, .seek = seek, .close = close_ape, .read16 = read_narrow, .probe = probe};
