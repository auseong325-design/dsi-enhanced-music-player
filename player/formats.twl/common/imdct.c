// The middle half of an inverse MDCT through a complex FFT of n/4 points:
// rotate, transform, rotate. Decimation in time, so the first rotation writes in
// bit-reversed order and all passes work in place. Radix 4 with a first pass of
// radix 4 or 8. 15 times a power of two: the prime factor algorithm, with passes of
// radix 5 and 3 that need no twiddles, in a work area as its output is permuted.
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "fft.h"
#include "imdct.h"

struct imdct {
    unsigned points;            // n / 4
    unsigned power;             // Its power of two
    uint16_t *order;
    int32_t *twiddle;           // For the passes after the first
    int32_t *work;              // With the factor 15
    int32_t rotate[];           // cos, sin of 2 pi (k + 1/8) / n
};

imdct_t *imdct_open(unsigned n)
{
    unsigned points = n / 4, power = points % 15 ? points : points / 15, odd = points / power;
    unsigned bits = 0, total = fft_words(power);
    while (1u << bits < power) bits++;
    imdct_t *t = malloc(sizeof(*t) + (2 * points * (odd > 1 ? 2 : 1) + total) * sizeof(int32_t) +
                        points * (odd > 1 ? 2 : 1) * sizeof(uint16_t));
    if (!t) return NULL;
    t->points = points;
    t->power = power;
    t->twiddle = t->rotate + 2 * points;
    t->work = t->twiddle + total;
    t->order = (uint16_t *)(t->work + (odd > 1 ? 2 * points : 0));
    uint32_t turn = 0xffffffffu / n + !(0xffffffffu % n + 1 - n);       // One n-th of a circle
    uint32_t rest = 0u - turn * n;
    for (unsigned k = 0; k < points; k++)
    {
        sincos31(turn * k + turn / 8 + (uint32_t)((uint64_t)rest * k / n), &t->rotate[2*k+1], &t->rotate[2*k]);
        unsigned r = 0;
        for (unsigned b = 0; b < bits; b++) r |= (k >> b & 1) << (bits - 1 - b);
        if (odd > 1)
        {
            unsigned five = k / power % 5, three = k / power / 5;
            r = (k % 3 * 5 + k % 5) * power + r % power;
            // Where output number ... comes to lie
            t->order[points + (power * (5 * three + 3 * five) + 15 * (k % power)) % points] = k;
        }
        t->order[k] = r;
    }
    fft_twiddles(t->twiddle, power);
    return t;
}

unsigned imdct_move(imdct_t *t, void *to, unsigned bytes)
{
    bool odd = t->points != t->power;
    unsigned size = odd ? 2 * t->points * sizeof(int32_t) : fft_words(t->power) * sizeof(int32_t);
    if (size > bytes) return 0;
    if (odd) t->work = to;
    else t->twiddle = memcpy(to, t->twiddle, size);
    return size;
}

// a * x + b * y without the doubling
static inline int32_t dot(int32_t a, int32_t x, int32_t b, int32_t y)
{
    return (int32_t)(((int64_t)a * x + (int64_t)b * y) >> 32);
}

static void pass5(cpx_t *z, unsigned q)
{
    const int32_t root = 0x478dde6e, s1 = 0x79bc384d, s2 = 0x4b3c8c12;      // sqrt(5)/4, sin 72, sin 36 degrees
    for (cpx_t *end = z + q; z < end; z++)
    {
#define FIVE(part, t1, t2, d1, d2) \
        int32_t d1 = z[q].part - z[4*q].part, d2 = z[2*q].part - z[3*q].part, t1, t2; \
        { \
            int32_t a = z[q].part + z[4*q].part, b = z[2*q].part + z[3*q].part, x = z->part, s = a + b; \
            int32_t w = (int32_t)((int64_t)(a - b) * root >> 32); \
            z->part = x + s; \
            x -= s >> 2; \
            t1 = x + w * 2; \
            t2 = x - w * 2; \
        }
        FIVE(re, ar, br, dr, er)
        FIVE(im, ai, bi, di, ei)
#undef FIVE
        int32_t u = dot(di, s1, ei, s2), v = dot(dr, s1, er, s2);
        z[q].re = ar - u * 2;
        z[4*q].re = ar + u * 2;
        z[q].im = ai + v * 2;
        z[4*q].im = ai - v * 2;
        u = dot(di, s2, ei, -s1);
        v = dot(dr, s2, er, -s1);
        z[2*q].re = br - u * 2;
        z[3*q].re = br + u * 2;
        z[2*q].im = bi + v * 2;
        z[3*q].im = bi - v * 2;
    }
}

static void pass3(cpx_t *z, unsigned q)
{
    const int32_t root = 0x6ed9eba1;                // sin 60 degrees
    for (cpx_t *end = z + q; z < end; z++)
    {
        int32_t br = z[q].re, bi = z[q].im, cr = z[2*q].re, ci = z[2*q].im;
        int32_t u = (int32_t)((int64_t)(bi - ci) * root >> 32), v = (int32_t)((int64_t)(br - cr) * root >> 32);
        br += cr;
        bi += ci;
        int32_t r = z->re - (br >> 1), i = z->im - (bi >> 1);
        z->re += br;
        z->im += bi;
        z[q].re = r - u * 2;
        z[q].im = i + v * 2;
        z[2*q].re = r + u * 2;
        z[2*q].im = i - v * 2;
    }
}

void imdct_part(imdct_t *t, const int32_t *in, unsigned stride, unsigned shift, int32_t *out)
{
    unsigned points = t->points, power = t->power;
    cpx_t *z = (cpx_t *)t->work;
    const int32_t *w = t->rotate, *last = in + (2 * points - 1) * stride;
    const uint16_t *order = t->order;
    for (unsigned k = points; k; k--, in += 2 * stride, last -= 2 * stride, w += 2)
    {
        CMUL_TEMP;
        cpx_t *p = z + *order++;
        CMUL(p->re, p->im, *last << shift, *in << shift, w[0], w[1]);
    }
    fft_passes(z, t->points, t->power, t->twiddle);
    for (unsigned i = 0; i < 3; i++) pass5(z + 5 * power * i, power);
    pass3(z, 5 * power);
    const int32_t *a = t->rotate, *b = a + 2 * points - 2;
    const uint16_t *back = order + points;
    int32_t *top = out + 2 * points;
    for (unsigned k = points / 2; k; k--, a += 2, b -= 2)
    {
        CMUL_TEMP;
        int32_t r, i;
        const cpx_t *p = z + *order++;
        CMUL(r, i, p->re, p->im, a[0], a[1]);
        *out++ = r >> shift;
        *--top = -i >> shift;
        p = z + *--back;
        CMUL(r, i, p->re, p->im, b[0], b[1]);
        *out++ = -i >> shift;
        *--top = r >> shift;
    }
}

void imdct(imdct_t *t, const int32_t *in, int32_t *out)
{
    unsigned points = t->points;
    if (points != t->power)
    {
        imdct_part(t, in, 1, 0, out);
        return;
    }
    cpx_t *z = (cpx_t *)out;
    const int32_t *w = t->rotate, *last = in + 2 * points - 1;
    const uint16_t *order = t->order;
    for (unsigned k = points; k; k--, in += 2, last -= 2, w += 2)
    {
        CMUL_TEMP;
        cpx_t *p = z + *order++;
        CMUL(p->re, p->im, *last, *in, w[0], w[1]);
    }
    fft_passes(z, t->points, t->power, t->twiddle);
    // Rotate both ends towards the middle and exchange the imaginary parts.
    const int32_t *a = t->rotate, *b = a + 2 * points - 2;
    cpx_t *lo = z, *hi = z + points - 1;
    for (; lo < hi; lo++, hi--, a += 2, b -= 2)
    {
        CMUL_TEMP;
        int32_t r, i, s, j;
        CMUL(r, i, lo->re, lo->im, a[0], a[1]);
        CMUL(s, j, hi->re, hi->im, b[0], b[1]);
        lo->re = r;
        lo->im = -j;
        hi->re = s;
        hi->im = -i;
    }
}
