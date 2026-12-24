#include "../common/trig.h"
#include "qmf.h"
#include "sbr_tables.h"

// Both transforms have 64 real values on one side, in bands at odd multiples of a half.
// The even bands and the mirrored conjugates of the odd ones are the values of one
// complex transform, whose other side holds two real values each.

static uint32_t pair(int32_t a, int32_t b)          // Q31
{
    int x = ((a >> 15) + 1) >> 1, y = ((b >> 15) + 1) >> 1;
    return (uint16_t)(x > 32767 ? 32767 : x) | (uint32_t)(y > 32767 ? 32767 : y) << 16;
}

static uint32_t turned(uint32_t angle)              // Of e^(i angle), negated
{
    int32_t s, c;
    sincos31(angle, &s, &c);
    return pair(-c, -s);
}

static void make_pass(uint32_t (*w)[3], unsigned q)
{
    uint32_t step = 0x40000000u / q;                // A circle over 4q
    for (unsigned k = 0; k < q; k++) w[k][0] = turned(step * k * 2), w[k][1] = turned(step * k), w[k][2] = turned(step * k * 3);
}

void qmf_open(qmf_t *q)
{
    const uint32_t part = 1u << 23;                 // pi / 256
    for (unsigned m = 0; m < 64; m++)
    {
        const int32_t *c = sbr_window[m];
        for (unsigned i = 0; i < 5; i++) q->window[m][i] = pair(c[2 * i], c[2 * i + 1]);
        q->turn[m] = turned(part * 2 * m);
    }
    for (unsigned m = 0; m < 32; m++)
    {
        const int32_t *c = sbr_window[2 * m];
        for (unsigned i = 0; i < 5; i++) q->fold[m][i] = pair(-c[2 * i], -c[2 * i + 1]);
        q->fold[m][5] = turned(part * 4 * m);
        // The upper half is for the odd bands, which want it negated.
        int32_t cosine, sine;
        sincos31(part * (4 * m + 1), &sine, &cosine);
        q->leave[m] = m < 16 ? pair(cosine, -sine) : pair(-cosine, sine);
    }
    for (unsigned b = 0; b < 16; b++)
    {
        unsigned k = (b & 1) << 3 | (b & 2) << 1 | (b & 4) >> 1 | b >> 3;
        q->enter[b][0] = 16 * k;
        for (unsigned i = 0; i < 4; i++) q->enter[b][i + 1] = turned(part * (4 * (k + 16 * ((i & 1) << 1 | i >> 1)) + 1));
    }
    q->enter[16][0] = ~0u;
    make_pass(q->pass4, 4);
    make_pass(q->pass16, 16);
    make_pass(q->pass8, 8);
}

#if !defined(__arm__) || defined(QMF_REFERENCE)
// What qmf_arm.s computes, to the last bit

#define LO(a, w) ((int32_t)((int64_t)(a) * (int16_t)(w) >> 16))
#define HI(a, w) ((int32_t)((int64_t)(a) * ((int32_t)(w) >> 16) >> 16))

// Half of the product, or minus that with the negated factors
#define TURN(re_, im_, a_, b_, w_) do { int32_t x_ = (a_), y_ = (b_); uint32_t v_ = (w_); \
    (re_) = LO(x_, v_) - HI(y_, v_); (im_) = LO(y_, v_) + HI(x_, v_); } while (0)

// b, c, d: minus half of the values
static void step(cpx_t *z, unsigned q, cpx_t b, cpx_t c, cpx_t d)
{
    int32_t p = z->re - 2 * b.re, n = z->re + 2 * b.re, t = z->im - 2 * b.im, u = z->im + 2 * b.im;
    int32_t r = c.re + d.re, s = c.re - d.re, v = c.im + d.im, w = c.im - d.im;
    z[0] = (cpx_t){p - 2 * r, t - 2 * v};
    z[2 * q] = (cpx_t){p + 2 * r, t + 2 * v};
    z[q] = (cpx_t){n + 2 * w, u - 2 * s};
    z[3 * q] = (cpx_t){n - 2 * w, u + 2 * s};
}

static void pass(cpx_t *z, unsigned points, unsigned q, const uint32_t (*twiddle)[3])
{
    for (cpx_t *end = z + points; z < end; z += 3 * q)
        for (unsigned k = 0; k < q; k++, z++)
        {
            const uint32_t *w = twiddle[k];
            cpx_t b, c, d;
            TURN(b.re, b.im, z[q].re, z[q].im, w[0]);
            TURN(c.re, c.im, z[2 * q].re, z[2 * q].im, w[1]);
            TURN(d.re, d.im, z[3 * q].re, z[3 * q].im, w[2]);
            step(z, q, b, c, d);
        }
}

// Four values without rotations, as they come from the start of a transform
static void first(cpx_t *z, cpx_t a, cpx_t b, cpx_t c, cpx_t d)
{
    int32_t p = a.re + b.re, n = a.re - b.re, t = a.im + b.im, u = a.im - b.im;
    int32_t r = c.re + d.re, s = c.re - d.re, v = c.im + d.im, w = c.im - d.im;
    z[0] = (cpx_t){p + r, t + v};
    z[2] = (cpx_t){p - r, t - v};
    z[1] = (cpx_t){n - w, u + s};
    z[3] = (cpx_t){n + w, u - s};
}

void qmf_analyse(const qmf_t *q, const int32_t *t, cpx_t *w)
{
    cpx_t y[32], z[32];
    t += QMF_PAST + 31;
    for (unsigned n = 0; n < 32; n++, t--)
    {
        const uint32_t *c = q->fold[n];
        int32_t a = 0, b = 0;
        for (unsigned i = 0; i < 5; i++) a += LO(t[-64 * (int)i], c[i]), b += HI(t[-64 * (int)i - 32], c[i]);
        TURN(y[n].re, y[n].im, a, b, c[5]);
    }
    for (unsigned i = 0; i < 4; i++)
    {
        const cpx_t *x = y + ((i & 1) << 1 | i >> 1);
        cpx_t *o = z + 8 * i;
        first(o, x[0], x[16], x[8], x[24]);
        first(o + 4, x[4], x[20], x[12], x[28]);
        const uint32_t root = 0x5a82;               // sqrt(1/2)
        int32_t a, b;
#define HALF(k, wr, wi) do { int32_t x_ = (wr), y_ = (wi); \
        o[(k) + 4].re = o[k].re - x_; o[(k) + 4].im = o[k].im - y_; o[k].re += x_; o[k].im += y_; } while (0)
        HALF(0, o[4].re, o[4].im);
        a = LO(o[5].re - o[5].im, root);
        b = LO(o[5].re + o[5].im, root);
        HALF(1, 2 * a, 2 * b);
        HALF(2, -o[6].im, o[6].re);
        a = LO(o[7].re + o[7].im, root);
        b = LO(o[7].re - o[7].im, root);
        HALF(3, -2 * a, 2 * b);
#undef HALF
    }
    pass(z, 32, 8, q->pass8);
    for (unsigned m = 0; m < 16; m++)
    {
        int32_t re, im;
        TURN(re, im, z[m].re, z[m].im, q->leave[m]);
        w[2 * m] = (cpx_t){re >> 2, im >> 2};
        // -i times the conjugate
        TURN(re, im, z[31 - m].re, z[31 - m].im, q->leave[31 - m]);
        w[2 * m + 1] = (cpx_t){im >> 2, re >> 2};
    }
}

void qmf_transform(const qmf_t *q, const cpx_t *x, cpx_t *row)
{
    cpx_t z[64];
    for (unsigned i = 0; i < 16; i++)
    {
        const uint32_t *e = q->enter[i];
        unsigned k = e[0] / 8;
        cpx_t a, b, c, d;
        TURN(a.re, a.im, x[k].re, x[k].im, e[1]);
        TURN(b.im, b.re, x[63 - k].im, x[63 - k].re, e[2]);
        TURN(c.re, c.im, x[k + 32].re, x[k + 32].im, e[3]);
        TURN(d.im, d.re, x[31 - k].im, x[31 - k].re, e[4]);
        // With the real part negated: (-x + i y)(c + i s) = -(x c + y s) + i (y c - x s)
        b.re = -b.re;
        d.re = -d.re;
        first(z + 4 * i, a, b, c, d);
    }
    pass(z, 64, 4, q->pass4);
    pass(z, 64, 16, q->pass16);
    for (unsigned m = 0; m < 64; m++)
    {
        int32_t re, im;
        TURN(re, im, z[m].re, z[m].im, q->turn[m]);
        row[m] = (cpx_t){-re, im};
    }
}

void qmf_window(const qmf_t *q, const cpx_t *row, unsigned count, int32_t *out, unsigned stride)
{
    enum { W = QMF_WIDTH };
    for (unsigned k = 0; k < 64; k++, row++)
    {
        const uint32_t *c = q->window[k];
        int32_t *o = out + k * stride;
        const cpx_t *y = row;
        for (unsigned n = count; n; n--, y += W, o += 64 * stride)
        {
            int32_t a = 0;
            for (unsigned i = 0; i < 5; i++) a += LO(y[(9 - 2 * i) * W].re, c[i]) + HI(y[(8 - 2 * i) * W].im, c[i]);
            int32_t v = (uint32_t)a << 8;
            *o = v >> 8 == a ? v : a < 0 ? INT32_MIN : INT32_MAX;
        }
    }
}
#endif
