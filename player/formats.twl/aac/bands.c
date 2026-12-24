// What bands_arm.s computes, to the last bit
#if !defined(__arm__) || defined(QMF_REFERENCE)
#include "bands.h"

#define LO(a, w) ((int32_t)((int64_t)(a) * (int16_t)(w) >> 16))
#define HI(a, w) ((int32_t)((int64_t)(a) * ((int32_t)(w) >> 16) >> 16))

void bands_predict(cpx_t *y, const cpx_t *x, const uint32_t (*f)[2], unsigned count)
{
    for (; count; count--, x++, f++, y++)
    {
        const cpx_t *a = x - BANDS_LOW, *b = a - BANDS_LOW;
        uint32_t v = f[0][0], w = f[0][1];
        int32_t re = LO(a->re, v) + LO(b->re, w) - (HI(a->im, v) + HI(b->im, w));
        int32_t im = LO(a->im, v) + HI(a->re, v) + LO(b->im, w) + HI(b->re, w);
        y->re = x->re + 8 * re;
        y->im = x->im + 8 * im;
    }
}

void bands_energy(uint64_t *sum, const cpx_t *x, unsigned count)
{
    for (; count; count--, x++) *sum++ += (uint64_t)((int64_t)x->re * x->re) + (uint64_t)((int64_t)x->im * x->im);
}

void bands_level(cpx_t *y, const cpx_t *x, const int32_t *gain, const int32_t *hiss, const int16_t (*noise)[2], unsigned count)
{
    for (; count; count--, x++, y++, noise++)
    {
        int32_t g = *gain++, h = *hiss++, re = HI(x->re, g), im = HI(x->im, g);
        unsigned up = g & 255;
        y->re = ((uint32_t)re << up) + LO(h, noise[0][0]);
        y->im = ((uint32_t)im << up) + LO(h, noise[0][1]);
    }
}
#endif
