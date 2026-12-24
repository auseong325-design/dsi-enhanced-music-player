// The loops of spu_mix.s in C, for hosts and as their description.
#include "spu.h"

#ifndef __arm__
#define LOW(w) ((int32_t)(int16_t)(w))
#define HIGH(w) ((int32_t)(w) >> 16)

static int32_t sat(int64_t v) { return v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (int32_t)v; }
static int32_t twice(int32_t v) { return sat(2 * (int64_t)v); }
static int32_t add2(int32_t a, int32_t b) { return sat((int64_t)a + twice(b)); }
static int32_t sub2(int32_t a, int32_t b) { return sat((int64_t)a - twice(b)); }

void spu_adpcm(uint32_t *buf, const uint8_t *in, uint32_t predict, uint32_t scale)
{
    uint32_t *odd = buf + 16;
    int32_t b = LOW(odd[14]), a = HIGH(odd[14]);
    buf[0] = buf[14];
    odd[0] = odd[14];
    for (int i = 0; i < 28; i++)
    {
        int32_t x = (int32_t)((uint32_t)(in[2 + i / 2] >> 4 * (i & 1)) << 28) >> 28;
        int32_t v = twice(twice(a * LOW(predict) + b * HIGH(predict) + 0x2000 + x * (int32_t)(scale << 12))) >> 16;
        b = a;
        a = v;
        if (i & 1) odd[1 + i / 2] = (uint16_t)b | (uint32_t)a << 16;
    }
    for (int i = 1; i < 15; i++) buf[i] = odd[i-1] >> 16 | odd[i] << 16;
    buf[15] = odd[14] >> 16;
}

void spu_voice(int32_t *out, const uint32_t *buf, uint32_t pos, uint32_t step, int n, const spu_gain_t *g)
{
    for (int i = 0; i < n; i++, pos += step, out += 2)
    {
        const int16_t *k = g->weights[pos >> 4 & 255];
        const uint32_t *x = buf + (pos >> 13) + (pos >> 12 & 1) * 16;
        int32_t v = LOW(x[0]) * k[0] + HIGH(x[0]) * k[1] + LOW(x[1]) * k[2] + HIGH(x[1]) * k[3];
        v = (int32_t)((int64_t)v * ((g->level + g->change * (i & ~1)) >> 16) >> 16);
        out[0] += (int32_t)((int64_t)v * g->left >> 16);
        out[1] += (int32_t)((int64_t)v * g->right >> 16);
    }
}

void spu_fir(int32_t *out, const uint32_t *x, const uint32_t *middle, int n, int32_t volume)
{
    static const int16_t k[10] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246};
    const int16_t *y = (const int16_t *)x, *m = (const int16_t *)middle;
    for (int i = 0; i < n; i++)
    {
        int32_t sum = m[i] * 0x4000;
        for (int j = 0; j < 20; j++) sum += y[i + j] * k[j < 10 ? j : 19 - j];
        out[i] = (int32_t)((int64_t)sum * (int16_t)volume >> 16);
    }
}

void spu_reflect(const uint32_t *in, const uint32_t *from, uint32_t *to, int n, uint32_t walls, int32_t old)
{
    for (int i = 0; i < n / 2; i++)
    {
        uint32_t d = from[i], out = 0;
        for (int k = 0; k < 2; k++)
        {
            // The lower half of the second one goes in as a fraction.
            int32_t x = add2(k ? (int32_t)in[i] : (int32_t)(in[i] << 16), (k ? HIGH(d) : LOW(d)) * LOW(walls));
            x = sat((int64_t)x - old);
            old = add2(old, (x >> 16) * HIGH(walls));
            out |= (uint32_t)(old >> 16 & 0xffff) << 16 * k;
        }
        to[i] = out;
    }
}

void spu_comb(int32_t *out, const uint32_t *const from[4], int n, const uint32_t volumes[2])
{
    for (int i = 0; i < n; i++)
    {
        uint32_t sum = 0;
        for (int k = 0; k < 4; k++)
        {
            uint32_t w = from[k][i / 2], v = volumes[k / 2];
            sum += (uint32_t)((i & 1 ? HIGH(w) : LOW(w)) * (k & 1 ? HIGH(v) : LOW(v)));
        }
        out[i] = twice(twice((int32_t)sum));
    }
}

static int32_t sample(int32_t v) { return twice(twice(twice(twice(twice(v))))) >> 16; }

void spu_split(const int32_t *wet, int32_t *dry, int n, uint32_t *const to[4])
{
    int16_t *a = (int16_t *)to[0] + 1, *b = (int16_t *)to[1], *c = (int16_t *)to[2] + 1, *d = (int16_t *)to[3] + 1;
    for (int i = 0; i < 2 * n; i++) dry[i] += wet[i];
    for (int i = 0; i < n / 2; i++, wet += 4)
    {
        a[i] = sample(wet[0]);
        c[i] = sample(wet[1]);
        b[i] = sample(wet[2]);
        d[i] = sample(wet[3]);
    }
}

void spu_pack(uint32_t *out, const int32_t *v, int n)
{
    for (int i = 0; i < n; i++) ((int16_t *)out)[i] = twice(twice(v[i])) >> 16;
}

int32_t spu_pack_odd(uint32_t *out, const int32_t *v, int n)
{
    int32_t bits = 0;
    for (int i = 0; i < n; i++)
    {
        ((int16_t *)out)[1 + i] = v[i] >> 16;
        bits |= v[i] ^ v[i] >> 31;
    }
    return bits >> 16;
}

void spu_echo(int32_t *dry, const spu_echo_t *e, int n)
{
    const int16_t *left = (const int16_t *)e->left_back, *right = (const int16_t *)e->right_back + 1;
    for (int i = 0; i < n; i++, dry += 4)
    {
        dry[0] += e->left[i] >> 2;
        dry[1] += right[i] * HIGH(e->volumes) >> 4;
        dry[2] += left[i] * LOW(e->volumes) >> 4;
        dry[3] += e->right[i] >> 2;
    }
}

void spu_output(int16_t *out, int32_t *dry, int n, const int32_t level[2], const int32_t step[2])
{
    for (unsigned k = 0; k < 2; k++)
    {
        int32_t volume = level[k];
        for (int i = 0; i < n; i++, volume += step[k])
        {
            out[2*i + k] = (int16_t)(sample(dry[2*i + k]) * HIGH(volume) >> 15);
            dry[2*i + k] = 0;
        }
    }
}

void spu_allpass(int32_t *v, const uint32_t *from, uint32_t *to, int n, int32_t gain)
{
    for (int i = 0; i < n / 2; i++)
    {
        uint32_t d = from[i], out = 0;
        for (int k = 0; k < 2; k++, v++)
        {
            int32_t x = sub2(*v, (k ? HIGH(d) : LOW(d)) * (int16_t)gain);
            out |= (uint32_t)(x >> 16 & 0xffff) << 16 * k;
            *v = add2(k ? (int32_t)d : (int32_t)(d << 16), (x >> 16) * (int16_t)gain);
        }
        to[i] = out;
    }
}
#endif
