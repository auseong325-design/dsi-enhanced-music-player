// Apple Lossless, after Apple's published reference decoder (Apache License
// 2.0, github.com/macosforge/alac). Own implementation.
#include <stdlib.h>
#include <string.h>
#include "alac.h"
#include "mix.h"

struct alac {
    uint32_t length;            // Frames per packet
    uint32_t mb, pb, kb;        // Rice parameters
    uint8_t bits, channels;
    mix_t mix;
    int32_t *pcm[MIX_MAX];
};

static inline uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// --- Hot loops in C ----------------------------------------------------------

#ifndef __arm__
typedef struct { const uint8_t *p, *limit; uint32_t cur, next, s; } window_t;

static inline uint32_t word(window_t *w)
{
    uint32_t v = w->p <= w->limit ? be32(w->p) : 0;
    w->p += 4;
    return v;
}
static inline uint32_t window(const window_t *w) { return w->s ? w->cur << w->s | w->next >> (32 - w->s) : w->cur; }
static inline void skip(window_t *w, unsigned n)
{
    w->s += n;
    if (w->s < 32) return;
    w->s -= 32;
    w->cur = w->next;
    w->next = word(w);
}

int alac_rice(alac_bits_t *b, int32_t *out, int count, const alac_rice_t *r)
{
    const int32_t *end = out + count;
    window_t w = { .p = b->data + (b->pos >> 3), .limit = b->data + ((b->end + 7) >> 3) + 4, .s = b->pos & 7 };
    w.cur = word(&w);
    w.next = word(&w);
    uint32_t mb = r->mb, zero = 0;
    while (out < end)
    {
        uint32_t k = 31 - __builtin_clz((mb >> 9) + 3), n;
        if (k > r->kb) k = r->kb;
        uint32_t v = window(&w);
        unsigned ones = ~v ? __builtin_clz(~v) : 32;
        if (ones >= 9)
        {
            skip(&w, 9);
            n = window(&w) >> (32 - r->width);
            skip(&w, r->width);
        }
        else
        {
            v = v << ones << 1 >> (32 - k);
            n = (ones << k) - ones;
            if (v >= 2) n += v - 1;
            skip(&w, ones + k + (v >= 2));
        }
        uint32_t u = n + zero;
        *out++ = (int32_t)(u >> 1) ^ -(int32_t)(u & 1);
        mb = r->pb * u + mb - (r->pb * mb >> 9);
        if (n > 0xffff) mb = 0xffff;
        zero = 0;
        if (mb >= 128 || out == end) continue;
        // Quiet: a run of zeros.
        k = (mb ? __builtin_clz(mb) : 32) - 24 + ((mb + 16) >> 6);
        uint32_t m = ((1u << k) - 1) & ((1u << r->kb) - 1);
        v = window(&w);
        ones = ~v ? __builtin_clz(~v) : 32;
        if (ones >= 9)
        {
            n = v << 9 >> 16;
            skip(&w, 25);
        }
        else
        {
            v = v << ones << 1 >> (32 - k);
            n = ones * m;
            if (v >= 2) n += v - 1;
            skip(&w, ones + k + (v >= 2));
        }
        if (n > (uint32_t)(end - out)) return -1;
        memset(out, 0, n * 4);
        out += n;
        zero = n < 65535;
        mb = 0;
    }
    b->pos = (uint32_t)(w.p - 8 - b->data) * 8 + w.s;
    return 0;
}
#endif

// wrap: the reference keeps the weights in 16 bits.
static inline void lpc(int32_t *x, const int32_t *end, int32_t *coef, int order, int up, int shift, int wrap)
{
    int32_t half = shift ? 1 << (shift - 1) : 0, round = (1 << shift) - 1;
    for (int32_t *p = x + order + 1; p < end; x++, p++)
    {
        int32_t top = x[0], sum = half, r = *p;
        for (int i = 0; i < order; i++) sum += coef[i] * (x[i + 1] - top);
        *p = (int32_t)((uint32_t)(r + top + (sum >> shift)) << up) >> up;
        if (!r) continue;
        int32_t left = r < 0 ? -r : r;
        for (int i = 0; i < order && left > 0; i++)
        {
            int32_t d = r < 0 ? x[i + 1] - top : top - x[i + 1], sign = (d > 0) - (d < 0);
            coef[i] = wrap ? (int16_t)(coef[i] - sign) : coef[i] - sign;
            left -= (i + 1) * (int32_t)((uint32_t)((d < 0 ? -d : d) + (r < 0 ? round : 0)) >> shift);
        }
    }
}

#ifndef __arm__
void alac_lpc(int32_t *x, const int32_t *end, int32_t *coef, int order, int up, int shift) { lpc(x, end, coef, order, up, shift, 0); }
#endif

// --- Packets -----------------------------------------------------------------

// Up to 32 bits. Zeros behind the end.
static uint32_t take(alac_bits_t *b, unsigned n)
{
    uint32_t v = 0;
    if (b->pos + n <= b->end && n)
    {
        const uint8_t *p = b->data + (b->pos >> 3);
        unsigned s = b->pos & 7;
        v = be32(p) << s | p[4] >> (8 - s);
        v >>= 32 - n;
    }
    b->pos += n;
    return v;
}

typedef struct { uint8_t mode, shift, factor, order; int32_t coef[32]; } channel_t;

static void take_channel(alac_bits_t *b, channel_t *c)
{
    unsigned v = take(b, 16);
    c->mode = v >> 12;
    c->shift = v >> 8 & 15;
    c->factor = v >> 5 & 7;
    c->order = v & 31;
    for (int i = c->order - 1; i >= 0; i--) c->coef[i] = (int16_t)take(b, 16);
}

static void delta(int32_t *x, uint32_t from, uint32_t to, int up)
{
    int32_t last = x[from - 1];
    for (uint32_t i = from; i < to; i++) x[i] = last = (int32_t)((uint32_t)(x[i] + last) << up) >> up;
}

// The residuals of one channel, then its samples in the same place.
static int channel(const alac_t *a, alac_bits_t *b, channel_t *c, int32_t *x, uint32_t n, unsigned width)
{
    const alac_rice_t r = { a->mb, a->pb * c->factor / 4, a->kb, width };
    if (b->pos >= b->end || alac_rice(b, x, n, &r) || b->pos > b->end) return -1;
    int up = 32 - width;
    unsigned order = c->order;
    if (c->mode) delta(x, 1, n, up);
    if (order == 31 || order + 1 >= n) delta(x, 1, order ? n : 0, up);
    else if (order)
    {
        delta(x, 1, order + 1, up);
        // A weight moves by one per sample at most. Short of 16 bits it never wraps.
        int fast = order >= 4 && order <= 8;
        for (unsigned i = 0; i < order; i++) if ((uint32_t)abs(c->coef[i]) + n > 32767) fast = 0;
        if (fast) alac_lpc(x, x + n, c->coef, order, up, c->shift);
        else lpc(x, x + n, c->coef, order, up, c->shift, 1);
    }
    return 0;
}

// One element, one or two channels, to Q31. Returns its frames.
static int element(const alac_t *a, alac_bits_t *b, int32_t **pcm, unsigned pair, uint32_t n)
{
    take(b, 4);
    if (take(b, 12)) return -1;
    unsigned flags = take(b, 4), extra = (flags >> 1 & 3) * 8, up = 32 - a->bits;
    if (extra == 24 || extra >= a->bits) return -1;
    if (flags & 8) n = take(b, 32);
    if (!n || n > a->length) return -1;
    int32_t *u = pcm[0], *v = pair ? pcm[1] : NULL;
    if (flags & 1)      // Not compressed
    {
        if ((uint64_t)b->pos + (uint64_t)n * a->bits * (pair + 1) > b->end) return -1;
        for (uint32_t i = 0; i < n; i++)
        {
            u[i] = (int32_t)(take(b, a->bits) << up);
            if (pair) v[i] = (int32_t)(take(b, a->bits) << up);
        }
        return n;
    }
    unsigned width = a->bits - extra + pair;
    if (width > 32 || !a->kb) return -1;
    unsigned m = take(b, 16), down = m >> 8 & 31;
    int32_t weight = (int8_t)m;
    channel_t c[2];
    take_channel(b, &c[0]);
    if (pair) take_channel(b, &c[1]);
    // The low bytes of all samples come first, as they are.
    uint32_t low = b->pos;
    if ((uint64_t)low + (uint64_t)n * extra * (pair + 1) > b->end) return -1;
    b->pos += n * extra * (pair + 1);
    if (channel(a, b, &c[0], u, n, width) < 0 || (pair && channel(a, b, &c[1], v, n, width) < 0)) return -1;
    if (pair && weight)
        for (uint32_t i = 0; i < n; i++)
        {
            int32_t d = v[i], l = u[i] + d - ((weight * d) >> down);
            u[i] = l;
            v[i] = l - d;
        }
    if (!extra)
    {
        if (up) for (unsigned k = 0; k <= pair; k++) for (uint32_t i = 0; i < n; i++) pcm[k][i] = (int32_t)((uint32_t)pcm[k][i] << up);
        return n;
    }
    // 8 or 16 bits at any bit position, from three bytes.
    const uint8_t *p = b->data + (low >> 3);
    unsigned left = 8 + (low & 7), right = 32 - extra, bytes = extra / 8;
    for (uint32_t i = 0; i < n; i++)
        for (unsigned k = 0; k <= pair; k++, p += bytes)
        {
            uint32_t e = (uint32_t)(p[0] << 16 | p[1] << 8 | p[2]) << left >> right;
            pcm[k][i] = (int32_t)(((uint32_t)pcm[k][i] << extra | e) << up);
        }
    return n;
}

// Where each channel of a file goes in WAVE order: C, L R, C L R, C L R Cs ...
static const uint8_t place[MIX_MAX][MIX_MAX] = {
    {0}, {0, 1}, {2, 0, 1}, {2, 0, 1, 3}, {2, 0, 1, 3, 4}, {2, 0, 1, 4, 5, 3}, {2, 0, 1, 4, 5, 6, 3}, {2, 6, 7, 0, 1, 4, 5, 3} };
static const uint16_t speakers[MIX_MAX] = {0x4, 0x3, 0x7, 0x107, 0x37, 0x3f, 0x13f, 0xff};

int alac_decode(alac_t *a, const uint8_t *packet, uint32_t bytes, int32_t *out)
{
    if (bytes > 1u << 24) return -1;
    alac_bits_t b = { packet, 0, bytes * 8 };
    uint32_t n = a->length;
    unsigned done = 0, channels = a->channels;
    while (done < channels)
    {
        unsigned tag = take(&b, 3);
        if (b.pos > b.end) return -1;
        if (tag <= 1 || tag == 3)       // One channel, a pair, LFE
        {
            unsigned pair = tag == 1;
            if (done + pair >= channels) break;
            int got = element(a, &b, a->pcm + done, pair, n);
            if (got < 0 || (done && (uint32_t)got != n)) return -1;
            n = got;
            done += pair + 1;
        }
        else if (tag == 4)              // Data
        {
            take(&b, 4);
            unsigned align = take(&b, 1), skip = take(&b, 8);
            if (skip == 255) skip += take(&b, 8);
            if (align) b.pos = (b.pos + 7) & ~7u;
            b.pos += skip * 8;
        }
        else if (tag == 6)              // Fill
        {
            unsigned skip = take(&b, 4);
            if (skip == 15) skip += take(&b, 8) - 1;
            b.pos += skip * 8;
        }
        else if (tag == 7) break;
        else return -1;
    }
    if (!done) return -1;
    for (; done < channels; done++) memset(a->pcm[done], 0, n * 4);
    if (channels == 1) memcpy(out, a->pcm[0], n * 4);
    else if (channels == 2)
        for (const int32_t *l = a->pcm[0], *r = a->pcm[1], *end = l + n; l < end;) *out++ = *l++, *out++ = *r++;
    else
        for (uint32_t i = 0; i < n; i++, out += 2)
        {
            int32_t frame[MIX_MAX];
            for (unsigned k = 0; k < channels; k++) frame[place[channels - 1][k]] = a->pcm[k][i];
            mix_frame(&a->mix, frame, channels, out);
        }
    return n;
}

alac_t *alac_open(const uint8_t *cookie, uint32_t bytes, uint32_t *rate, unsigned *channels, unsigned *bits, unsigned *frame_length)
{
    while (bytes >= 36 && (!memcmp(cookie + 4, "frma", 4) || !memcmp(cookie + 4, "alac", 4))) cookie += 12, bytes -= 12;
    if (bytes < 24) return NULL;
    uint32_t length = be32(cookie), depth = cookie[5], kb = cookie[8], count = cookie[9];
    if (cookie[4] || !length || length > 65536 || (depth != 16 && depth != 20 && depth != 24 && depth != 32)
        || kb > 23 || !count || count > MIX_MAX) return NULL;
    alac_t *a = malloc(sizeof(*a) + length * count * 4);
    if (!a) return NULL;
    a->length = length;
    a->bits = depth;
    a->pb = cookie[6];
    a->mb = cookie[7];
    a->kb = kb;
    a->channels = count;
    for (unsigned i = 0; i < count; i++) a->pcm[i] = (int32_t *)(a + 1) + i * length;
    if (count > 2) mix_setup(&a->mix, count, speakers[count - 1]);
    *rate = be32(cookie + 20);
    *channels = count > 2 ? 2 : count;
    *bits = count > 2 && depth < 24 ? 24 : depth;
    *frame_length = length;
    return a;
}

void alac_close(alac_t *a) { free(a); }
