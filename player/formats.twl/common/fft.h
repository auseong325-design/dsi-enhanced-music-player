// The passes of a complex FFT with the exponent +i: decimation in time on input in
// bit-reversed order, radix 4 with a first pass of radix 4 or 8.
#ifndef FFT_H__
#define FFT_H__

#include <stdint.h>
#include "cpx.h"
#include "trig.h"

// The sums of a radix-4 step. b and c arrive swapped from the bit reversal.
#define SUMS(z0, z1, z2, z3, ar, ai, br, bi, cr, ci, dr, di) do { \
    int32_t p_ = ar + br, q_ = ar - br, r_ = cr + dr, s_ = cr - dr; \
    int32_t t_ = ai + bi, u_ = ai - bi, v_ = ci + di, w_ = ci - di; \
    (z0).re = p_ + r_; (z0).im = t_ + v_; (z2).re = p_ - r_; (z2).im = t_ - v_; \
    (z1).re = q_ - w_; (z1).im = u_ + s_; (z3).re = q_ + w_; (z3).im = u_ - s_; } while (0)

static void first4(cpx_t *z, unsigned points)
{
    for (cpx_t *end = z + points; z < end; z += 4)
        SUMS(z[0], z[1], z[2], z[3], z[0].re, z[0].im, z[1].re, z[1].im, z[2].re, z[2].im, z[3].re, z[3].im);
}

static void first8(cpx_t *z, unsigned points)
{
    const int32_t root = 0x5a82799a;                // sqrt(1/2)
    for (cpx_t *end = z + points; z < end; z += 8)
    {
        // Even half: a radix-4 step on 0..3. Odd half: sums of two first.
        SUMS(z[0], z[1], z[2], z[3], z[0].re, z[0].im, z[1].re, z[1].im, z[2].re, z[2].im, z[3].re, z[3].im);
        SUMS(z[4], z[5], z[6], z[7], z[4].re, z[4].im, z[5].re, z[5].im, z[6].re, z[6].im, z[7].re, z[7].im);
        int32_t a, b;
#define HALF(i, wr, wi) do { int32_t x_ = (wr), y_ = (wi); \
        z[(i) + 4].re = z[i].re - x_; z[(i) + 4].im = z[i].im - y_; z[i].re += x_; z[i].im += y_; } while (0)
        HALF(0, z[4].re, z[4].im);
        a = mul31(z[5].re - z[5].im, root) | 1;
        b = mul31(z[5].re + z[5].im, root) | 1;
        HALF(1, a, b);
        HALF(2, -z[6].im, z[6].re);
        a = -(mul31(z[7].re + z[7].im, root) | 1);
        b = mul31(z[7].re - z[7].im, root) | 1;
        HALF(3, a, b);
#undef HALF
    }
}

static void pass(cpx_t *z, unsigned points, unsigned q, const int32_t *twiddle)
{
    for (cpx_t *end = z + points; z < end; z += 3 * q)
    {
        SUMS(z[0], z[q], z[2*q], z[3*q], z[0].re, z[0].im, z[q].re, z[q].im, z[2*q].re, z[2*q].im, z[3*q].re, z[3*q].im);
        const int32_t *w = twiddle + 6;
        z++;
        for (unsigned k = q - 1; k; k--, z++, w += 6)
        {
            CMUL_TEMP;
            int32_t br, bi, cr, ci, dr, di;
            CMUL(br, bi, z[q].re, z[q].im, w[0], w[1]);
            CMUL(cr, ci, z[2*q].re, z[2*q].im, w[2], w[3]);
            CMUL(dr, di, z[3*q].re, z[3*q].im, w[4], w[5]);
            SUMS(z[0], z[q], z[2*q], z[3*q], z[0].re, z[0].im, br, bi, cr, ci, dr, di);
        }
    }
}

// Words that fft_twiddles() writes for this power of two
static inline unsigned fft_words(unsigned power)
{
    unsigned total = 0;
    for (unsigned q = power & 0xaaaaaaaa ? 8 : 4; q < power; q *= 4) total += 6 * q;
    return total;
}

static inline void fft_twiddles(int32_t *w, unsigned power)
{
    for (unsigned q = power & 0xaaaaaaaa ? 8 : 4; q < power; q *= 4)
    {
        uint32_t step = 0x40000000u / q;            // A circle over 4q
        for (unsigned k = 0; k < q; k++, w += 6)
        {
            sincos31(step * k * 2, w + 1, w);
            sincos31(step * k, w + 3, w + 2);
            sincos31(step * k * 3, w + 5, w + 4);
        }
    }
}

// Transforms of this power of two, one after the other in points values
static inline void fft_passes(cpx_t *z, unsigned points, unsigned power, const int32_t *twiddle)
{
    unsigned q;
    if (power & 0xaaaaaaaa) first8(z, points), q = 8;
    else first4(z, points), q = 4;
    for (; q < power; twiddle += 6 * q, q *= 4) pass(z, points, q, twiddle);
}

#endif
