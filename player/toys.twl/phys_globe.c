#include <math.h>
#include <string.h>
#include "phys_globe.h"

static float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static int32_t dice(globe_t *s) { s->seed = s->seed * 1664525u + 1013904223u; return (int32_t)(s->seed >> 8 & 0xFFFF) - 32768; }
int32_t globe_ground(int32_t r2) { return -110100 - r2 * 3 / 40; }              // -1.68 cm, 0.075 lower for every cm2

static int32_t square(int32_t a) { a >>= 8; return a * a; }     // of a place: cm2 * 65536

void globe_reset(globe_t *s)
{
    memset(s, 0, sizeof *s);
    s->seed = 70;
    for (int i = 0; i < SNOW_N; i++)
    {
        int32_t x, z, r2;
        do { x = dice(s) * 4; z = dice(s) * 4; r2 = square(x) + square(z); } while (r2 > 34 * CM / 10);
        s->p[i][0] = x;
        s->p[i][2] = z;
        s->p[i][1] = globe_ground(r2) + 1966;
    }
    s->lying = SNOW_N;
    s->bubble[1] = 2.5f;
}

void globe_step(globe_t *s, const float down[3], const float spin[3], float jolt, float song)
{
    const float dt = 1 / 60.f;
    // Seen from the glass, still water turns the other way. It catches up in about a second.
    float rel[3], n = 0;
    for (int i = 0; i < 3; i++)
    {
        s->water[i] += (spin[i] - s->water[i]) * dt * .9f;
        rel[i] = clamp(s->water[i] - spin[i], -9, 9);
        n += rel[i] * rel[i];
    }
    s->swirl = clamp(s->swirl + (jolt * 1.6f + (n > 1e-4f ? sqrtf(n) : 0) * .8f - s->swirl * .55f) * dt * 2, 0, 9);
    s->current += (clamp(song, 0, 1) - s->current) * (song > s->current ? .02f : .008f);
    if (s->current < .002f) s->current = 0;

    // From here on whole numbers. Turning: radians a step * 65536.
    const float turn = CM / 60.f;
    int32_t w[3], fall[3];
    for (int i = 0; i < 3; i++) { w[i] = (int32_t)(rel[i] * turn); fall[i] = (int32_t)(down[i] * turn * .34f); }    // 3.4 mm/s and more
    // The song's round: once about the middle in some eight seconds, up near the house, down along the glass.
    const int32_t round_ = (int32_t)(s->current * turn * .85f), up = (int32_t)(s->current * turn * .95f), mix = (int32_t)(s->swirl * turn * 4.8f) >> 8, kick = (int32_t)(s->swirl * turn * 1.35f);
    const bool lift = s->swirl > .5f, level = down[1] < -.5f;
    const uint32_t chance = s->current > .12f ? (uint32_t)((s->current - .12f) * 800) : 0;    // of 65536 a step
    w[1] += round_;
    s->lying = 0;
    for (int i = 0; i < SNOW_N; i++)
    {
        int32_t *p = s->p[i], *e = s->eddy[i], r2 = square(p[0]) + square(p[2]), g = globe_ground(r2);
        bool lying = level && p[1] < g + 3900;
        if (lying)
        {
            s->lying++;
            if (!lift)
            {
                if (!chance || (uint32_t)(dice(s) + 32768) >= chance) continue;         // it stays where it fell
                e[1] = up * 2 + (dice(s) >> 6);                                 // the current takes it along
                p[1] = g + 6000;
                lying = false;
            }
        }
        const int32_t x = p[0] >> 5, y = p[1] >> 5, z = p[2] >> 5, size = 8 + (i & 7);  // big ones faster
        for (int j = 0; j < 3; j++) e[j] += ((dice(s) * mix >> 7) - e[j]) >> 4;
        int32_t v[3];
        v[0] = ((w[1] * z - w[2] * y) >> 11) + (fall[0] * size >> 3) + e[0];
        v[1] = ((w[2] * x - w[0] * z) >> 11) + (fall[1] * size >> 3) + e[1] + (lying ? kick : 0);
        v[2] = ((w[0] * y - w[1] * x) >> 11) + (fall[2] * size >> 3) + e[2];
        if (up && level)
        {
            const int32_t in = 3 * CM - r2;                                     // rises within 1.7 cm of the middle
            v[1] += (up >> 4) * (in >> 10) >> 4;
            const int32_t o = y > -900 ? y + 700 : -200;                        // outwards above, a little inwards below
            v[0] += ((up >> 3) * (x >> 3) >> 8) * o >> 13;
            v[2] += ((up >> 3) * (z >> 3) >> 8) * o >> 13;
        }
        for (int j = 0; j < 3; j++) p[j] += v[j];
        const int32_t r = square(p[0]) + square(p[1]) + square(p[2]);
        if (r > 449800)                                                         // 2.62 cm, squared
        {
            const float k = 2.619f / sqrtf(r / (float)CM);
            for (int j = 0; j < 3; j++) p[j] = (int32_t)(p[j] * k);
        }
        g = globe_ground(square(p[0]) + square(p[2])) + 1966;
        if (p[1] < g) p[1] = g;
    }
    // The air that was left in when it was filled runs along the glass to the highest place.
    float out = 0, along = 0, *b = s->bubble;
    for (int j = 0; j < 3; j++)
    {
        const int a = (j + 1) % 3, c = (j + 2) % 3;
        s->bv[j] += (-down[j] * 26 - s->bv[j] * 3.2f + (rel[a] * b[c] - rel[c] * b[a]) * 1.2f) * dt;
        b[j] += s->bv[j] * dt;
        out += b[j] * b[j];
    }
    out = 2.66f / (sqrtf(out) + 1e-6f);
    for (int j = 0; j < 3; j++) { b[j] *= out; along += s->bv[j] * b[j] * (1 / 2.66f); }
    for (int j = 0; j < 3; j++) s->bv[j] -= along * b[j] * (1 / 2.66f);
    if (b[1] < -1.2f) { b[1] = -1.2f; if (s->bv[1] < 0) s->bv[1] = 0; }
}

void globe_tap(globe_t *s, float x, float y)
{
    const int32_t cx = (int32_t)(clamp(x, -4, 4) * CM), cy = (int32_t)(clamp(y, -4, 4) * CM);
    for (int i = 0; i < SNOW_N; i++)
    {
        const int32_t dx = s->p[i][0] - cx, dy = s->p[i][1] - cy;
        if (square(dx) + square(dy) > 9 * CM / 10) continue;
        s->eddy[i][0] += dx >> 5;
        s->eddy[i][1] += 3400;
        s->p[i][1] += 5000;
    }
}

void comb_file(const pluck_t *n, int count, int8_t tone[TEETH], uint8_t *tooth)
{
    struct { int8_t tone; uint8_t uses, cut, turn, first; } v[TEETH];
    int kinds = 0, at = 0;
    for (int t = -24; t < 36 && kinds < TEETH; t++)
    {
        int uses = 0;
        for (int i = 0; i < count; i++) uses += n[i].tone == t;
        if (!uses) continue;
        v[kinds].tone = t;
        v[kinds].uses = uses;
        v[kinds].cut = 1;
        v[kinds++].turn = 0;
    }
    for (int left = kinds ? TEETH - kinds : 0; left > 0; left--)
    {
        int best = 0;
        for (int i = 1; i < kinds; i++) if (v[i].uses * v[best].cut > v[best].uses * v[i].cut) best = i;
        v[best].cut++;
    }
    for (int i = 0; i < kinds; i++)
    {
        v[i].first = at;
        for (int k = 0; k < v[i].cut; k++) tone[at++] = v[i].tone;
    }
    for (int i = 0; i < count; i++)
        for (int k = 0; k < kinds; k++)
            if (v[k].tone == n[i].tone) { tooth[i] = v[k].first + v[k].turn; v[k].turn = (v[k].turn + 1) % v[k].cut; }
}
