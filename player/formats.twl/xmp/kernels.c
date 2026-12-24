#include "kernels.h"
#include "interp_tables.h"

#ifndef __arm__
static int32_t scaled(int32_t v, uint32_t volume, int right)
{
    return (int32_t)((int64_t)v * (int16_t)(volume >> (right ? 16 : 0)) >> 16);
}

// s: distance from the position, up: 1 or 256
#define LINEAR(up) \
    int32_t a = p[0] * up; \
    int32_t b = p[1] * up; \
    int32_t v = a * (1 << 14) + (int32_t)((int64_t)((b - a) * (1 << 15)) * (int32_t)(frac >> 17) >> 16)

#define SPLINE(up) \
    const int16_t *c = run->table + (frac >> 25) * 4; \
    int32_t v = (p[-1] * c[0] + p[0] * c[1] + p[1] * c[2] + p[2] * c[3]) * up

// Two neighbouring phases, linear in between.
#define SINC(up) \
    const int16_t *c = run->table + (frac >> 26) * 8; \
    int32_t a = 0; \
    int32_t b = 0; \
    for (int k = 0; k < 8; k++) \
    { \
        a += p[k - 3] * c[k]; \
        b += p[k - 3] * c[k + 8]; \
    } \
    a *= up; \
    b *= up; \
    int32_t v = a + (int32_t)((int64_t)((b - a) * 2) * (int32_t)(frac << 6 >> 17) >> 16)

#define RUN(type, value, use, low) \
    const type *p = data; \
    uint32_t frac = run->frac & ~(uint32_t)(low), step_frac = run->step_frac & ~(uint32_t)(low); \
    int32_t last = 0; \
    for (int i = 0; i < n; i++) \
    { \
        value; \
        use; \
        last = v; \
        uint32_t next = frac + step_frac; \
        p += run->step + (next < frac); \
        frac = next; \
    }

// The low bits of the position are the frame counter in the ARM version.
#define LOW 511
#define FETCH(name, type, value, low) \
void name(int32_t *out, const void *data, const mix_run_t *run, int n) \
{ \
    RUN(type, value, out[i] = v, low) \
    (void)last; \
}
#define DIRECT(name, type, value) \
int32_t name(int32_t *out, const void *data, const mix_run_t *run, int n, uint32_t volume) \
{ \
    RUN(type, value, out[i * 2] += scaled(v, volume, 0); out[i * 2 + 1] += scaled(v, volume, 1), LOW) \
    return last; \
}

FETCH(xmp_linear8, int8_t, LINEAR(256), LOW)
FETCH(xmp_linear16, int16_t, LINEAR(1), LOW)
FETCH(xmp_spline8, int8_t, SPLINE(256), LOW)
FETCH(xmp_spline16, int16_t, SPLINE(1), LOW)
FETCH(xmp_sinc8, int8_t, SINC(256), 0)
FETCH(xmp_sinc16, int16_t, SINC(1), 0)
DIRECT(xmp_linear8_mix, int8_t, LINEAR(256))
DIRECT(xmp_linear16_mix, int16_t, LINEAR(1))
DIRECT(xmp_spline8_mix, int8_t, SPLINE(256))
DIRECT(xmp_spline16_mix, int16_t, SPLINE(1))

static int32_t saturate(int64_t v)
{
    return v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (int32_t)v;
}

// The state has twice the scale of the samples and stops at twice full scale.
static int32_t filtered(mix_filter_t *f, int32_t x)
{
    int32_t y1 = f->y[0];
    int64_t sum = (int64_t)saturate((int64_t)y1 - saturate((int64_t)x * 2)) * f->a0;
    sum += (int64_t)saturate((int64_t)y1 - f->y[1]) * f->b1;
    f->y[1] = y1;
    f->y[0] = saturate((int64_t)y1 + saturate((sum >> 32) * 2));
    return f->y[0] >> 1;
}

void xmp_filter(int32_t *buf, int n, mix_filter_t *f)
{
    for (int i = 0; i < n; i++) buf[i] = filtered(f, buf[i]);
}

int32_t xmp_filter_mix(int32_t *out, const int32_t *in, int n, uint32_t volume, mix_filter_t *f)
{
    int32_t v = 0;
    for (int i = 0; i < n; i++)
    {
        v = filtered(f, in[i]);
        out[i * 2] += scaled(v, volume, 0);
        out[i * 2 + 1] += scaled(v, volume, 1);
    }
    return v;
}

void xmp_mix(int32_t *out, const int32_t *in, int n, uint32_t volume)
{
    for (int i = 0; i < n; i++)
    {
        out[i * 2] += scaled(in[i], volume, 0);
        out[i * 2 + 1] += scaled(in[i], volume, 1);
    }
}

void xmp_mix_ramp(int32_t *out, const int32_t *in, int n, mix_ramp_t *v)
{
    int32_t l = v->l, r = v->r;
    for (int i = 0; i < n; i++)
    {
        out[i * 2] += (int32_t)((int64_t)in[i] * (l >> 16) >> 16);
        out[i * 2 + 1] += (int32_t)((int64_t)in[i] * (r >> 16) >> 16);
        l += v->inc_l;
        r += v->inc_r;
    }
    v->l = l;
    v->r = r;
}
#endif
