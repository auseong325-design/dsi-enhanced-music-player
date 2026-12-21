// Ten-band graphic equalizer. See eq.h and tools/gen_eq_tables.py.

#include <string.h>

#include "eq.h"

#define PRE_ONE (1 << 30)
#define FADE_BITS 11
#define FADE_FRAMES (1 << FADE_BITS)  // 43 ms, including filter warmup

const char *const eq_band_label[EQ_BANDS] = {
    "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k",
};

// Gentle curves in whole dB, at most +6 dB.
const eq_preset_t eq_presets[] = {
    { "기본",       {  0,  0,  0,  0,  0,  0,  0,  0,  0,  0 } },
    { "록",         {  4,  3,  2,  0, -1, -1,  0,  2,  3,  4 } },
    { "팝",         { -1,  0,  2,  3,  3,  1,  0, -1,  0,  1 } },
    { "재즈",       {  3,  2,  1,  2, -1, -1,  0,  1,  2,  3 } },
    { "클래식",     {  3,  2,  1,  0,  0,  0,  0,  1,  2,  3 } },
    { "댄스",       {  5,  4,  2,  0, -1, -2, -1,  0,  2,  3 } },
    { "힙합",       {  5,  4,  2,  1, -1, -1,  1,  0,  1,  2 } },
    { "어쿠스틱",   {  2,  2,  1,  1,  0,  1,  2,  2,  2,  1 } },
    { "보컬",       { -2, -2, -1,  1,  3,  3,  3,  2,  0, -1 } },
    { "저음 강조",  {  6,  5,  4,  2,  0,  0,  0,  0,  0,  0 } },
    { "고음 강조",  {  0,  0,  0,  0,  0,  1,  2,  4,  5,  6 } },
    { "라우드니스", {  4,  3,  1,  0, -1,  0,  0,  1,  3,  4 } },
};
const int eq_preset_count = sizeof(eq_presets) / sizeof(eq_presets[0]);

static bool enabled(const int8_t *g)
{
    for (int b = 0; b < EQ_BANDS; b++)
        if (g[b]) return true;
    return false;
}

static void prepare(eq_bank_t *dst, const eq_t *eq)
{
    memcpy(dst->gain, eq->gain, sizeof(dst->gain));
    memset(dst->st, 0, sizeof(dst->st));
    dst->pre = eq->pre_target;
}

void eq_init(eq_t *eq)
{
    memset(eq, 0, sizeof(*eq));
    eq->bank[0].pre = eq->pre_target = PRE_ONE;
}

bool eq_active(const eq_t *eq)
{
    return eq->pending || eq->fade || enabled(eq->gain);
}

void eq_reset(eq_t *eq)
{
    eq->current = eq->fade = 0;
    eq->pending = false;
    prepare(&eq->bank[0], eq);
}

void eq_set(eq_t *eq, const int8_t gain[EQ_BANDS])
{
    int8_t next[EQ_BANDS];
    for (int b = 0; b < EQ_BANDS; b++)
        next[b] = gain[b] < EQ_MIN_DB ? EQ_MIN_DB : gain[b] > EQ_MAX_DB ? EQ_MAX_DB : gain[b];
    if (!memcmp(next, eq->gain, sizeof(next)))
        return;
    memcpy(eq->gain, next, sizeof(next));
    unsigned peak = 0;
    for (int i = 0; i < EQ_INTERVALS; i++)
    {
        unsigned sum = 0;
        for (int b = 0; b < EQ_BANDS; b++)
            if (next[b] > 0)
                sum += eq_envelope[b][next[b] - 1][i];
        if (sum > peak)
            peak = sum;
    }
    eq->pre_target = (int32_t)eq_preamp_q15[peak > 480 ? 480 : peak] << 15;
    eq->pending = memcmp(eq->bank[eq->current ^ (eq->fade != 0)].gain, next, sizeof(next)) != 0;
}

#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
// eq_arm.s
void eq_biquad(int32_t *x, int n, const int32_t *c, int32_t *s);
#define biquad eq_biquad
#else
// One biquad over one channel of interleaved stereo frames. Reference for
// eq_biquad in eq_arm.s. Peaking filters have b1 = a1 (c[1] = -c[3]), so
// b1*x1 - a1*y1 is computed as -a1 * (y1 - x1).
static void biquad(int32_t *x, int n, const int32_t *c, int32_t *s)
{
    const int32_t b0 = c[0], b2 = c[2], a1 = c[3], a2 = c[4];
    int32_t x1 = s[0], x2 = s[1], y1 = s[2], y2 = s[3];
    uint32_t e = (uint32_t)s[4];
    for (int i = 0; i < n; i++, x += 2)
    {
        int32_t in = *x;
        int64_t d = (int64_t)y1 - x1;
        int64_t acc = (int64_t)e + (int64_t)b2 * x2 + (int64_t)a1 * d + (int64_t)a2 * y2 +
                      (int64_t)b0 * in;
        int32_t hi = (int32_t)(acc >> 32);
        int32_t y;
        if ((hi >> 27) == (hi >> 31))
        {
            y = (int32_t)(acc >> 28);
            e = (uint32_t)acc & ((1u << 28) - 1);
        }
        else
        {
            y = hi < 0 ? INT32_MIN : INT32_MAX;
            e = 0;
        }
        x2 = x1;
        x1 = in;
        y2 = y1;
        y1 = y;
        *x = y;
    }
    s[0] = x1;
    s[1] = x2;
    s[2] = y1;
    s[3] = y2;
    s[4] = (int32_t)e;
}
#endif

static void process(eq_bank_t *bank, int32_t *buf, int frames, int channels)
{
    if (bank->pre != PRE_ONE)
        for (int ch = 0; ch < channels; ch++)
            for (int i = ch; i < 2 * frames; i += 2)
                buf[i] = (int32_t)(((int64_t)buf[i] * bank->pre) >> 30);
    for (int b = 0; b < EQ_BANDS; b++)
        if (bank->gain[b])
            for (int ch = 0; ch < channels; ch++)
                biquad(buf + ch, frames, eq_coef[b][bank->gain[b] - EQ_MIN_DB], bank->st[b][ch]);
}

void eq_process(eq_t *eq, int32_t *buf, int frames, int channels)
{
    while (frames > 0)
    {
        if (eq->pending && !eq->fade)
        {
            prepare(&eq->bank[eq->current ^ 1], eq);
            eq->pending = false;
            eq->fade = FADE_FRAMES;
        }
        int max = eq->fade ? EQ_BLOCK : 256;
        int n = frames < max ? frames : max;
        if (eq->fade)
        {
            if ((unsigned)n > eq->fade) n = eq->fade;
            memcpy(eq->mix, buf, 2 * n * sizeof(*buf));
            process(&eq->bank[eq->current ^ 1], eq->mix, n, channels);
        }
        process(&eq->bank[eq->current], buf, n, channels);
        if (eq->fade)
        {
            for (int i = 0; i < n; i++)
            {
                int w = FADE_FRAMES - eq->fade-- + 1;
                for (int ch = 0; ch < channels; ch++)
                {
                    int k = i * 2 + ch;
                    int64_t diff = (int64_t)eq->mix[k] - buf[k];
                    buf[k] = (int32_t)(buf[k] + ((diff * w) >> FADE_BITS));
                }
            }
            if (!eq->fade)
                eq->current ^= 1;
        }
        buf += 2 * n;
        frames -= n;
    }
}
