#include <stdlib.h>
#include <string.h>
#include "mdct.h"

// The routines below are also in mdct_arm.s and give the same bits.
void wma_rotate_in(const int32_t *in, int32_t *out, const int32_t *w, const uint16_t *rev, uint32_t n, uint32_t shift);
void wma_fft4(int32_t *z, uint32_t n);
void wma_fft8(int32_t *z, uint32_t n);
void wma_fft_pass(int32_t *z, const int32_t *w, uint32_t quarter, uint32_t groups);
void wma_rotate_out(int32_t *z, const int32_t *w, uint32_t n);
void wma_window(int32_t *at, const int32_t *w, uint32_t n);

#ifndef __arm__
// (a c + b s) / 2 and (a c - b s) / 2 for c, s in Q31
static inline int32_t sum(int32_t a, int32_t c, int32_t b, int32_t s) { return ((int64_t)a * c + (int64_t)b * s) >> 32; }
static inline int32_t dif(int32_t a, int32_t c, int32_t b, int32_t s) { return ((int64_t)a * c - (int64_t)b * s) >> 32; }

// Packs the input into n / 2 complex numbers, rotates them and stores them in
// bit reversed order.
void wma_rotate_in(const int32_t *in, int32_t *out, const int32_t *w, const uint16_t *rev, uint32_t n, uint32_t shift)
{
    const int32_t *top = in + n;
    for (uint32_t m = n / 4; m; m--, w += 4)
    {
        uint32_t r = *rev++ >> shift;
        int32_t a = *in++, d = *in++, b = *--top, c = *--top;
        int32_t *z = out + 2 * r;
        z[0] = sum(a, w[0], b, w[1]);
        z[1] = dif(b, w[0], a, w[1]);
        z = out + n - 2 - 2 * r;
        z[0] = sum(c, w[3], d, w[2]);
        z[1] = dif(d, w[3], c, w[2]);
    }
}

// First passes, on n complex numbers in bit reversed order.
void wma_fft4(int32_t *z, uint32_t n)
{
    for (; n; n -= 4, z += 8)
    {
        int32_t ar = z[0] + z[2], ai = z[1] + z[3], br = z[0] - z[2], bi = z[1] - z[3];
        int32_t cr = z[4] + z[6], ci = z[5] + z[7], dr = z[4] - z[6], di = z[5] - z[7];
        z[0] = ar + cr; z[1] = ai + ci;
        z[2] = br + di; z[3] = bi - dr;
        z[4] = ar - cr; z[5] = ai - ci;
        z[6] = br - di; z[7] = bi + dr;
    }
}

void wma_fft8(int32_t *z, uint32_t n)
{
    enum { HALF = 0x5a827999 };     // sqrt(1/2)
    wma_fft4(z, n);
    for (; n; n -= 8, z += 16)
    {
        int32_t a, b, r, i;
        r = z[8]; i = z[9];
        a = z[0]; b = z[1];
        z[0] = a + r; z[1] = b + i; z[8] = a - r; z[9] = b - i;
        r = (int64_t)(z[10] + z[11]) * HALF >> 32;
        i = (int64_t)(z[11] - z[10]) * HALF >> 32;
        a = z[2]; b = z[3];
        z[2] = a + r * 2; z[3] = b + i * 2; z[10] = a - r * 2; z[11] = b - i * 2;
        r = z[13]; i = z[12];
        a = z[4]; b = z[5];
        z[4] = a + r; z[5] = b - i; z[12] = a - r; z[13] = b + i;
        r = (int64_t)(z[15] - z[14]) * HALF >> 32;
        i = (int64_t)(z[14] + z[15]) * HALF >> 32;
        a = z[6]; b = z[7];
        z[6] = a + r * 2; z[7] = b - i * 2; z[14] = a - r * 2; z[15] = b + i * 2;
    }
}

// Radix-4 pass: groups of 4 * quarter complex numbers. w holds the factors of
// the fourth, third and second quarter.
void wma_fft_pass(int32_t *z, const int32_t *w, uint32_t quarter, uint32_t groups)
{
    uint32_t q = quarter * 2;
    for (; groups; groups--, z += q * 3)
    {
        const int32_t *t = w;
        for (uint32_t j = quarter; j; j--, z += 2, t += 6)
        {
            int32_t dr = sum(z[q * 3], t[0], z[q * 3 + 1], t[1]), di = dif(z[q * 3 + 1], t[0], z[q * 3], t[1]);
            int32_t cr = sum(z[q * 2], t[2], z[q * 2 + 1], t[3]), ci = dif(z[q * 2 + 1], t[2], z[q * 2], t[3]);
            int32_t br = sum(z[q], t[4], z[q + 1], t[5]), bi = dif(z[q + 1], t[4], z[q], t[5]);
            int32_t sr = cr + dr, si = ci + di;
            dr = cr - dr;
            di = ci - di;
            int32_t ar = z[0] + br * 2, ai = z[1] + bi * 2;
            br = z[0] - br * 2;
            bi = z[1] - bi * 2;
            z[0] = ar + sr * 2;         z[1] = ai + si * 2;
            z[q] = br + di * 2;         z[q + 1] = bi - dr * 2;
            z[q * 2] = ar - sr * 2;     z[q * 2 + 1] = ai - si * 2;
            z[q * 3] = br - di * 2;     z[q * 3 + 1] = bi + dr * 2;
        }
    }
}

// Rotates n / 2 complex numbers in place and unpacks them from both ends.
void wma_rotate_out(int32_t *z, const int32_t *w, uint32_t n)
{
    int32_t *top = z + n - 2;
    for (uint32_t m = n / 4; m; m--, z += 2, top -= 2, w += 4)
    {
        int32_t a = z[0], b = z[1], c = top[0], d = top[1];
        z[0] = dif(b, w[0], a, w[1]);
        top[1] = -sum(a, w[0], b, w[1]);
        top[0] = dif(d, w[3], c, w[2]);
        z[1] = -sum(c, w[3], d, w[2]);
    }
}

void wma_window(int32_t *at, const int32_t *w, uint32_t n)
{
    int32_t *top = at + n;
    for (n /= 2; n; n--, w += 2)
    {
        int32_t a = *at, b = *--top;
        *at++ = dif(a, w[0], b, w[1]) * 2;
        *top = sum(a, w[1], b, w[0]) * 2;
    }
}

static inline int32_t full(int32_t v)
{
    int32_t r = (int32_t)((uint32_t)v << MDCT_SHIFT);
    return r >> MDCT_SHIFT == v ? r : 0x7fffffff ^ v >> 31;
}

void mdct_store1(int32_t *out, const int32_t *a, int n)
{
    while (n-- > 0) *out++ = full(*a++);
}

void wma_pack16(int16_t *out, const int32_t *a, const int32_t *b, int n)
{
    for (; n > 0; n--)
    {
        *out++ = *a++;
        *out++ = *b++;
    }
}

void mdct_store2(int32_t *out, const int32_t *a, const int32_t *b, int n)
{
    for (; n > 0; n--, out += 2)
    {
        out[0] = full(*a++);
        out[1] = full(*b++);
    }
}
#endif

// Sine and cosine in Q31. A full turn is 2^32.
void mdct_turn(uint32_t angle, int32_t *cosine, int32_t *sine)
{
    static const int32_t quarter[65] = {    // Q30
        0, 26350943, 52686014, 78989349, 105245103, 131437462, 157550647, 183568930, 209476638, 235258165,
        260897982, 286380643, 311690799, 336813204, 361732726, 386434353, 410903207, 435124548, 459083786,
        482766489, 506158392, 529245404, 552013618, 574449320, 596538995, 618269338, 639627258, 660599890,
        681174602, 701339000, 721080937, 740388522, 759250125, 777654384, 795590213, 813046808, 830013654,
        846480531, 862437520, 877875009, 892783698, 907154608, 920979082, 934248793, 946955747, 959092290,
        970651112, 981625251, 992008094, 1001793390, 1010975242, 1019548121, 1027506862, 1034846671, 1041563127,
        1047652185, 1053110176, 1057933813, 1062120190, 1065666786, 1068571464, 1070832474, 1072448455,
        1073418433, 1073741824
    };
    uint32_t part = angle & 0x3fffffff, k = (part + (1u << 23)) >> 24;
    int64_t s = quarter[k], c = quarter[64 - k];
    // The rest is at most pi / 256: two terms of each series are enough.
    int64_t r = ((int64_t)(int32_t)(part - (k << 24)) * 1686629713) >> 28;          // Radians in Q32, 2 pi in Q28
    int64_t r2 = r * r >> 32;                                                       // Q32
    int64_t sr = r - (r * r2 >> 32) / 6, cr = (1LL << 32) - r2 / 2 + (r2 * r2 >> 32) / 24;
    int64_t y = (s * cr + c * sr + (1LL << 30)) >> 31, x = (c * cr - s * sr + (1LL << 30)) >> 31;
    if (y > 0x7fffffff) y = 0x7fffffff;
    if (x > 0x7fffffff) x = 0x7fffffff;
    switch (angle >> 30)
    {
        case 0: *cosine = x; *sine = y; break;
        case 1: *cosine = -y; *sine = x; break;
        case 2: *cosine = -x; *sine = -y; break;
        default: *cosine = y; *sine = -x; break;
    }
}

bool mdct_open(mdct_t *m, int low, int high)
{
    memset(m, 0, sizeof(*m));
    int top = high - 1;     // log2 of the largest FFT
    uint32_t words = 0;
    for (int b = low; b <= high; b++) words += 2u << b;
    for (int first = 2; first <= 3; first++)
        for (int b = first; b + 2 <= top; b += 2) words += 6u << b;
    int32_t *p = m->memory = malloc(words * 4 + (2u << (top - 1)));
    if (!p) return false;
    for (int b = low; b <= high; b++)
    {
        m->window[b] = p;
        for (uint32_t i = 0; i < 1u << (b - 1); i++, p += 2) mdct_turn((2 * i + 1) << (29 - b), p, p + 1);
        m->rotate[b] = p;
        for (uint32_t i = 0; i < 1u << (b - 2); i++, p += 4)
        {
            mdct_turn((8 * i + 1) << (28 - b), p, p + 1);
            mdct_turn((8 * i + 7) << (28 - b), p + 2, p + 3);
        }
    }
    for (int first = 2; first <= 3; first++)
    {
        m->twiddle[first - 2] = p;
        for (int b = first; b + 2 <= top; b += 2)
            for (uint32_t j = 0; j < 1u << b; j++, p += 6)
            {
                uint32_t step = j << (30 - b);
                mdct_turn(step * 3, p, p + 1);
                mdct_turn(step, p + 2, p + 3);
                mdct_turn(step * 2, p + 4, p + 5);
            }
    }
    m->reverse = (uint16_t *)p;
    m->reverse_bits = top;
    for (uint32_t i = 0; i < 1u << (top - 1); i++)
    {
        uint32_t r = 0;
        for (int b = 0; b < top; b++) r |= (i >> b & 1) << (top - 1 - b);
        m->reverse[i] = r;
    }
    return true;
}

void mdct_close(mdct_t *m)
{
    free(m->memory);
    m->memory = NULL;
}

void mdct_half(const mdct_t *m, int bits, const int32_t *in, int32_t *out)
{
    uint32_t n = 1u << bits;
    int size = bits - 1, odd = size & 1, chunk = size;
    wma_rotate_in(in, out, m->rotate[bits], m->reverse, n, m->reverse_bits - size);
    // The early passes work on parts that fit into the data cache.
    while (chunk > 8) chunk -= 2;
    const int32_t *w = m->twiddle[odd];
    int b = 2 + odd;
    for (uint32_t at = 0; at < n; at += 2u << chunk)
    {
        (odd ? wma_fft8 : wma_fft4)(out + at, 1u << chunk);
        w = m->twiddle[odd];
        for (b = 2 + odd; b < chunk; w += 6u << b, b += 2) wma_fft_pass(out + at, w, 1u << b, 1u << (chunk - b - 2));
    }
    for (; b < size; w += 6u << b, b += 2) wma_fft_pass(out, w, 1u << b, 1u << (size - b - 2));
    wma_rotate_out(out, m->rotate[bits], n);
}

void mdct_window(const mdct_t *m, int bits, int32_t *at)
{
    wma_window(at, m->window[bits], 1u << bits);
}
