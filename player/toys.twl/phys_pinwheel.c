#include <math.h>
#include "phys_pinwheel.h"

#define PI 3.14159265f
static float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static int clampi(int v, int m) { return v > m ? m : v < -m ? -m : v; }
static float around(float d) { return d > PI ? d - 2 * PI : d < -PI ? d + 2 * PI : d; }

// A quarter sheet (75 mm square, 0.42 g) folded up: 2.6 g cm2 round its pin,
// the push of the wind 4.2 cm out on 40 cm2 of paper.
#define ARM .042f
#define PUSH 110.f                      // radians/s2 for 1 m/s on resting vanes
#define PITCH .9f                       // speed of the vanes in proportion to the wind, without friction
#define HEAVY 11.f                      // the corners are never cut quite alike
#define RUB 2.0f                        // paper on its pin

// Root mean squares at the gain BLOW_GAIN: rumbling, anything, and what is wind however loud the place is.
#define BLOW_SOFT 350.f
#define BLOW_LOUD 1400.f
#define BLOW_SURE 6000.f
#define TONE_NONE .42f
#define TONE_SURE .62f

void wheel_touch(wheel_t *s, float angle)
{
    s->held = true;
    s->caught = false;
    s->finger = s->last = angle;
    for (int i = 0; i < 16; i++) s->past[i] = 0;
}

void wheel_drag(wheel_t *s, float angle) { if (s->held) s->finger = angle; }

void wheel_lift(wheel_t *s)
{
    if (s->held && s->caught)
    {
        // The lift is noticed late: what counts is how the finger went a little before.
        float w = 0;
        for (int i = 6; i < 14; i++) w += s->past[(s->clock - i) & 15] / 8;
        s->w = clamp(w * 1.25f, -75, 75);
    }
    s->held = s->caught = false;
}

wheel_hit_t wheel_step(wheel_t *s, float wind, float gx, float gy, float dt)
{
    wheel_hit_t hit = {0, 0, false};
    s->clock++;
    if (s->held && s->caught)
    {
        // The paper bends a little before it follows.
        const float d = clamp(around(s->finger - s->last), -.5f, .5f);
        s->last = s->finger;
        s->past[s->clock & 15] = d / dt;
        s->pull += d;
        const float go = clamp(s->pull * 70, -90, 90);
        s->w += (go - s->w) * .4f;
        s->pull -= s->w * dt;
    }
    else
    {
        if (!(s->clock & 3) || s->held)
        {
            // Its heavier side is drawn at a = 0 where a clock has its five.
            const float t = -1.05f - s->a, c = cosf(t), n = sinf(t);
            s->pull = -HEAVY * (c * gy - n * gx);
        }
        const float v = s->w * ARM, u = fabsf(wind);
        // From behind the pockets are closed: it turns the other way, and badly.
        float acc = PUSH * u * ((wind > 0 ? PITCH * wind : PITCH * .4f * wind) - v);
        acc += s->pull - s->w * .12f - (s->w > 0 ? .042f : .095f) * s->w * fabsf(s->w);
        s->w += acc * dt;
        const float rub = (RUB + u * 1.1f) * dt;
        s->w = s->w > rub ? s->w - rub : s->w < -rub ? s->w + rub : 0;
        s->w = clamp(s->w, -130, 130);
    }
    const float was = s->a;
    float now = was + s->w * dt;
    if (s->held && !s->caught)
    {
        // Vane after vane strikes the finger until it holds one.
        const int p = (int)floorf((was - s->finger) / (PI / 2)), q = (int)floorf((now - s->finger) / (PI / 2));
        if (p != q) { hit.slap = fabsf(s->w); s->w *= .42f; }
        if (fabsf(s->w) < 7)
        {
            s->caught = true;
            s->last = s->finger;
            s->pull = 0;
        }
    }
    const int p = (int)floorf(was / (PI / 2)), q = (int)floorf(now / (PI / 2));
    hit.stick = p > q ? p - q : q - p;
    if (now >= 2 * PI) { now -= 2 * PI; hit.turned = true; }
    if (now < 0) { now += 2 * PI; hit.turned = true; }
    s->a = now >= 0 && now < 2 * PI ? now : 0;
    return hit;
}

// How well 29 ms fit what came 3 to 14 ms before them: a note, or a voice from 71 Hz on, does.
static float repeats(const int16_t *x)
{
    enum { NEAR = 9, FAR = 42, N = 128 - FAR };
    int top = 1, down = 0, best = 0, y[128];
    for (int i = 0; i < 128; i++) { const int v = x[i] < 0 ? -x[i] : x[i]; if (v > top) top = v; }
    while (top >> down > 1023) down++;
    for (int i = 0; i < 128; i++) y[i] = x[i] >> down;
    int own = 1, other = 1;
    for (int i = FAR; i < 128; i++) own += y[i] * y[i];
    for (int i = FAR - NEAR; i < 128 - NEAR; i++) other += y[i] * y[i];
    for (int lag = NEAR; lag <= FAR; lag++)
    {
        int sum = 0;
        for (int i = FAR; i < 128; i++) sum += y[i] * y[i - lag];
        const int mean = (own >> 1) + (other >> 1) + 1;
        const int fit = sum <= 0 ? 0 : (int)((int64_t)sum * 1000 / mean);
        if (fit > best) best = fit;
        if (lag < FAR) other += y[FAR - lag - 1] * y[FAR - lag - 1] - y[127 - lag] * y[127 - lag];
    }
    return best * .001f;
}

// A window of 21 ms: the longer the better the spectrum, the shorter the sooner the wheel starts.
static void hear_window(blow_t *s)
{
    if (s->heard < 12) { s->heard++; return; }          // the microphone settles
    const float more = s->keen == 1 ? 2.f : s->keen == 2 ? .5f : 1.f;
    s->lows += (sqrtf((float)s->low) - s->lows) * .4f;
    s->alls += (sqrtf((float)s->all) - s->alls) * .4f;
    const float e = sqrtf((float)s->all);
    s->loud = e;
    s->tone += (repeats(s->past) - s->tone) * .4f;
    // Rumbling air counts from a whisper on. What has nothing below 100 Hz, a voice or the console's own
    // loudspeakers, has to be four times as strong, and so may be any blowing through a deaf microphone.
    const float deep = clamp((s->lows / (s->alls + 1) - .2f) / .3f, 0, 1);
    float need = (BLOW_LOUD - (BLOW_LOUD - BLOW_SOFT) * deep) / more;
    const float sung = clamp((s->tone - TONE_NONE) / (TONE_SURE - TONE_NONE), 0, 1);
    need *= 1 + 6 * sung * sung;
    const float usual = s->usual * 3;
    if (need < usual) need = usual < BLOW_SURE / more ? usual : BLOW_SURE / more;
    const bool blows = e > (s->on ? need * .5f : need);
    s->sure = blows ? (s->sure < 6 ? s->sure + 1 : 6) : s->sure > 0 ? s->sure - 1 : 0;
    s->on = s->on ? s->sure > 0 : s->sure >= 3;
    // What is always there: a fan, a train, the song. It is learned slowly and forgotten soon.
    s->usual += (e - s->usual) * (e < s->usual ? .15f : s->on ? .0015f : .008f);
    const float want = s->on ? clamp(1.05f * sqrtf(e * more / BLOW_SOFT), .6f, 5) : 0;
    s->wind += (want - s->wind) * (want > s->wind ? .5f : s->on ? .12f : .22f);
    if (s->wind < .02f) s->wind = 0;
}

void blow_feed(blow_t *s, const int16_t *pcm, int n)
{
    for (int i = 0; i < n; i++)
    {
        s->sum += pcm[i];
        if (++s->n < 16) continue;
        // 2975 Hz from here on.
        const int32_t x = s->sum;                       // 16 times the sample
        s->n = 0;
        s->sum = 0;
        if (!s->heard) { s->heard = 1; s->dc = x; }
        s->dc += (x - s->dc) >> 7;                      // 4 Hz
        const int32_t y = x - s->dc;
        s->a += (y - s->a) >> 2;                        // twice 136 Hz
        s->b += (s->a - s->b) >> 2;
        s->c += (y - s->c) >> 1;                        // 330 Hz
        const int32_t low = s->b >> 4, all = y >> 4;
        s->past[64 + s->count] = (int16_t)clampi((y - s->c) >> 4, 32767);
        s->low += (uint32_t)(low * low) >> 6;
        s->all += (uint32_t)(all * all) >> 6;
        if (++s->count < 64) continue;
        s->count = 0;
        hear_window(s);                                 // every 21 ms
        s->low = s->all = 0;
        for (int k = 0; k < 64; k++) s->past[k] = s->past[64 + k];
    }
}
