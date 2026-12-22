// Sound modes. See tone.h.
#include <string.h>

#include "tone.h"

#define ONE (1 << 29)
#define LIMIT ((1 << 30) - 1)
// One-pole coefficient 1 - exp(-2 pi f / 47605) in Q31.
#define K_90HZ    25358455
#define K_140HZ   39316869
#define K_330HZ   91526639
#define K_3400HZ  776477414
#define K_5000HZ  1037475202
#define K_10KHZ   1573733645

static inline int32_t limit(int32_t x)
{
    return x > LIMIT ? LIMIT : x < -LIMIT ? -LIMIT : x;
}

static inline int32_t pole(int32_t *y, int32_t x, int32_t k)
{
    return *y += (int32_t)(((int64_t)(x - *y) * k) >> 31);
}

// 1.5 x - 0.5 x^3: loud peaks bend over instead of breaking.
static inline int32_t soft(int32_t x)
{
    if (x >= ONE) return ONE;
    if (x <= -ONE) return -ONE;
    int32_t square = (int32_t)(((int64_t)x * x) >> 29);
    return (int32_t)(((int64_t)x * (ONE + (ONE - square) / 2)) >> 29);
}

static inline int32_t hiss(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return (int32_t)*seed >> 11;    // -54 dB peak
}

static void radio(tone_t *t, int32_t *x, int n, int channels)
{
    int32_t *s = t->st[0], *lp = t->st[1];
    for (; n--; x += 2)
    {
        int32_t v = limit(x[0]);
        if (channels > 1) v = v / 2 + limit(x[1]) / 2;
        v -= pole(&s[0], v, K_330HZ);
        v = limit(v);
        v -= pole(&s[1], v, K_330HZ);
        v = pole(&lp[0], limit(v), K_3400HZ);
        v = pole(&lp[1], v, K_3400HZ);
        x[0] = x[1] = soft(v + v / 4) + hiss(&t->noise);
    }
}

static void tape(tone_t *t, int32_t *x, int n, int channels)
{
    for (; n--; x += 2)
    {
        int32_t v[2] = { 0, 0 };
        for (int ch = 0; ch < channels; ch++)
        {
            int32_t *s = t->st[ch];
            int32_t y = pole(&s[1], pole(&s[0], limit(x[ch]), K_10KHZ), K_10KHZ);
            v[ch] = y / 2 + y / 8 + pole(&s[2], y, K_90HZ) / 4;
        }
        if (channels > 1)
        {
            // The channels of a small deck leak into each other.
            int32_t side = (v[0] - v[1]) / 8;
            v[0] -= side;
            v[1] += side;
        }
        int32_t noise = hiss(&t->noise) / 2;
        x[0] = soft(v[0]) + noise;
        if (channels > 1) x[1] = soft(v[1]) + noise;
    }
}

// Every fourth sample, 64 levels.
static void game(tone_t *t, int32_t *x, int n, int channels)
{
    for (; n--; x += 2)
    {
        bool next = !(t->hold++ & 3);
        for (int ch = 0; ch < channels; ch++)
        {
            int32_t v = pole(&t->st[ch][0], limit(x[ch]), K_5000HZ);
            if (next) t->held[ch] = (int32_t)(((uint32_t)v + (1u << 23)) & ~((1u << 24) - 1));
            x[ch] = t->held[ch];
        }
    }
}

// What both channels share, mostly the voice, goes. The bass stays.
static void karaoke(tone_t *t, int32_t *x, int n)
{
    int32_t *s = t->st[0];
    for (; n--; x += 2)
    {
        int32_t l = limit(x[0]) / 2, r = limit(x[1]) / 2;
        int32_t bass = pole(&s[1], pole(&s[0], l + r, K_140HZ), K_140HZ);
        x[0] = x[1] = soft(limit((l - r) + bass / 2));
    }
}

static void clear(tone_t *t)
{
    memset(t->st, 0, sizeof(t->st));
    t->held[0] = t->held[1] = 0;
    t->hold = 0;
}

void tone_init(tone_t *t)
{
    memset(t, 0, sizeof(*t));
}

void tone_set(tone_t *t, unsigned mode)
{
    t->want = mode < TONE_COUNT ? mode : TONE_OFF;
}

bool tone_active(const tone_t *t)
{
    return t->want != TONE_OFF || t->mode != TONE_OFF;
}

void tone_reset(tone_t *t)
{
    clear(t);
    t->mode = t->want;
    t->wet = t->mode == TONE_OFF ? 0 : TONE_FADE;
}

void tone_process(tone_t *t, int32_t *buf, int frames, int channels)
{
    while (frames > 0)
    {
        if (t->want != t->mode && !t->wet)
        {
            t->mode = t->want;
            clear(t);
        }
        if (t->mode == TONE_OFF) return;
        int n = frames < TONE_BLOCK ? frames : TONE_BLOCK;
        bool leaving = t->want != t->mode, fade = leaving || t->wet < TONE_FADE;
        if (fade) memcpy(t->mix, buf, 2 * n * sizeof(*buf));
        switch (t->mode)
        {
        case TONE_RADIO: radio(t, buf, n, channels); break;
        case TONE_TAPE: tape(t, buf, n, channels); break;
        case TONE_GAME: game(t, buf, n, channels); break;
        // Nothing to take apart in a mono track.
        case TONE_KARAOKE: if (channels > 1) karaoke(t, buf, n); break;
        default: break;
        }
        for (int i = 0; fade && i < n; i++)
        {
            for (int ch = 0; ch < channels; ch++)
            {
                int64_t dry = t->mix[2 * i + ch];
                buf[2 * i + ch] = (int32_t)(dry + (((buf[2 * i + ch] - dry) * t->wet) >> 9));
            }
            if (leaving) t->wet -= t->wet > 0;
            else t->wet += t->wet < TONE_FADE;
        }
        buf += 2 * n;
        frames -= n;
    }
}
