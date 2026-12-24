#include <stdlib.h>
#include <string.h>
#include "phys_capsule.h"
#ifdef __arm__                                          // long products: the short instructions have none
#pragma GCC target("arm")
#pragma GCC optimize("O3")
#endif

enum { ONE = 4096, WIDE = 2 * CAP_R, HARD = 330, FAST = 2200 };     // HARD: 5 units a second, 20 cm/s: from there on a knock

static int32_t rnd(caps_t *c, int range)
{
    c->seed = c->seed * 1664525u + 1013904223u;
    return (int32_t)((c->seed >> 8) % (unsigned)range);
}

static inline int32_t mul(int32_t a, int32_t b) { return a * b >> 12; }     // both below 2^15 or so

static void stand(caps_t *c, int i)                     // any way round
{
    static const int8_t turn[6][9] = {{1, 0, 0, 0, 1, 0, 0, 0, 1}, {0, 1, 0, 0, 0, 1, 1, 0, 0}, {0, 0, 1, 1, 0, 0, 0, 1, 0},
        {-1, 0, 0, 0, -1, 0, 0, 0, 1}, {0, -1, 0, 1, 0, 0, 0, 0, 1}, {1, 0, 0, 0, 0, -1, 0, 1, 0}};
    const int8_t *t = turn[rnd(c, 6)];
    for (int k = 0; k < 9; k++) c->r[i][k] = (int16_t)(t[k] * 16383);
    for (int k = 0; k < 3; k++) c->w[i][k] = rnd(c, 801) - 400;
}

void caps_put(caps_t *c, int i)
{
    c->p[i][0] = rnd(c, c->room[0]) - c->room[0] / 2;
    c->p[i][1] = c->room[1];
    c->p[i][2] = rnd(c, c->room[2]) - c->room[2] / 2;
    memset(c->v[i], 0, sizeof(c->v[i]));
    c->is[i] = CAP_IN;
    stand(c, i);
    c->asleep = false;
    c->calm = c->alone = 0;
}

void caps_reset(caps_t *c, float wide, float high, float deep)
{
    const uint32_t seed = c->seed | 1;
    memset(c, 0, sizeof(*c));
    c->seed = seed;
    c->room[0] = (int32_t)(wide * ONE) - CAP_R;
    c->room[1] = (int32_t)(high * ONE) - CAP_R;
    c->room[2] = (int32_t)(deep * ONE) - CAP_R;
    for (int i = 0; i < CAPS; i++)
    {
        caps_put(c, i);
        c->p[i][0] = (i % 4 - 1) * (c->room[0] * 2 / 3) - c->room[0] / 3 + rnd(c, 300);
        c->p[i][1] = CAP_R + i / 12 * WIDE + rnd(c, 200);
        c->p[i][2] = (i / 4 % 3 - 1) * c->room[2] + rnd(c, 300) - 150;
    }
}

int caps_lowest(const caps_t *c, int but_not)
{
    int best = -1;
    for (int i = 0; i < CAPS; i++)
        if (c->is[i] == CAP_IN && i != but_not && c->p[i][1] < CAP_R + CAP_R / 3 && (best < 0 || c->p[i][2] > c->p[best][2])) best = i;
    return best;
}

static void knock(cap_hit_t *hit, int hard, int x)
{
    if (hard > hit->hard) { hit->hard = hard; hit->x = x; }
}

// A ball rolls on what it touches: n is where the other thing pushes from, v how the ball moves along it.
static void roll(int32_t w[3], const int32_t n[3], const int32_t v[3])
{
    // turning = n x v / radius, and 1 / .60 = 5 / 3
    w[0] += (mul(n[1], v[2]) - mul(n[2], v[1])) * 5 / 12 - w[0] / 4;
    w[1] += (mul(n[2], v[0]) - mul(n[0], v[2])) * 5 / 12 - w[1] / 4;
    w[2] += (mul(n[0], v[1]) - mul(n[1], v[0])) * 5 / 12 - w[2] / 4;
}

enum { NEAR = WIDE + 500, NEARS = CAPS * 7 };
static uint8_t near_[NEARS][2];

static int neighbours(const caps_t *c)
{
    int n = 0;
    for (int i = 1; i < CAPS; i++)
    {
        if (c->is[i] != CAP_IN) continue;
        const int32_t x = c->p[i][0] + NEAR, y = c->p[i][1] + NEAR, z = c->p[i][2] + NEAR;
        for (int j = 0; j < i; j++)
        {
            const int32_t *b = c->p[j];
            if ((uint32_t)(x - b[0]) > 2u * NEAR || (uint32_t)(y - b[1]) > 2u * NEAR || (uint32_t)(z - b[2]) > 2u * NEAR || c->is[j] != CAP_IN || n == NEARS) continue;
            near_[n][0] = i;
            near_[n++][1] = j;
        }
    }
    return n;
}

// Returns how many of the pairs are worth another look: the first pass drops those that are well apart.
static int pairs(caps_t *c, int count, bool first, cap_hit_t *hit)
{
    int kept = 0;
    for (int at = 0; at < count; at++)
    {
        const int i = near_[at][0], j = near_[at][1];
        int32_t *a = c->p[i], *va = c->v[i];
        const int32_t *b = c->p[j];
        const int32_t dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        const int32_t rest = WIDE * WIDE - dx * dx - dy * dy - dz * dz;     // at most 3 x NEAR squared, that fits
        if (first && rest > -2 * WIDE * 420) { near_[kept][0] = i; near_[kept++][1] = j; }
        if (rest <= 0) continue;
        // 1 / distance from the first terms of its series: no root. q: how far one is in the other, 4096 = all the way
        const int32_t q = rest / (WIDE * WIDE >> 12), f = ONE + q / 2 + mul(mul(q, q), 1536 + mul(q, 1280 + q / 2));
        int32_t n[3] = {mul(dx * 5 / 6, f), mul(dy * 5 / 6, f), mul(dz * 5 / 6, f)};
        if (q > 3900) { n[0] = 0; n[1] = ONE; n[2] = 0; }
        const int32_t deep = mul(rest / (2 * WIDE) * 3 / 8, ONE + q / 2);
        // Too many in one layer hold each other fast: one has to give way upwards.
        if (q > 1000)
        {
            int32_t *hop = (dx >> 4) * c->felt[0] + (dy >> 4) * c->felt[1] + (dz >> 4) * c->felt[2] <= 0 ? va : c->v[j];
            for (int k = 0; k < 3; k++) hop[k] -= c->felt[k] / 2;
        }
        int32_t *vb = c->v[j], near = 0;
        for (int k = 0; k < 3; k++)
        {
            const int32_t push = mul(n[k], deep);
            a[k] += push;
            c->p[j][k] -= push;
            near -= mul(n[k], va[k] - vb[k]);
        }
        if (near <= 0) continue;
        if (first && near > HARD) knock(hit, near, (a[0] + b[0]) / 2);
        const int32_t j_ = near > HARD ? near * 11 / 16 : near / 2;        // what is left of a fast one: .38
        for (int k = 0; k < 3; k++)
        {
            const int32_t push = mul(n[k], j_);
            va[k] += push;
            vb[k] -= push;
        }
        if (first)
        {
            const int32_t v[3] = {va[0] - vb[0], va[1] - vb[1], va[2] - vb[2]}, o[3] = {-v[0], -v[1], -v[2]}, m[3] = {-n[0], -n[1], -n[2]};
            roll(c->w[i], n, v);
            roll(c->w[j], m, o);
        }
    }
    return first ? kept : count;
}

static void walls(caps_t *c, int i, bool first, int wheel, cap_hit_t *hit)
{
    int32_t *p = c->p[i], *v = c->v[i];
    const int32_t lo[3] = {-c->room[0], CAP_R, -c->room[2]};
    for (int k = 0; k < 3; k++)
    {
        const int side = p[k] < lo[k] ? 1 : p[k] > c->room[k] ? -1 : 0;
        if (!side) continue;
        p[k] = side > 0 ? lo[k] : c->room[k];
        const int32_t in = -v[k] * side;                // speed into the wall
        if (in > 0)
        {
            if (first && in > HARD) knock(hit, in, p[0]);
            v[k] = in > HARD ? in * side * 3 / 8 : 0;
        }
        if (!first) continue;
        int32_t n[3] = {0, 0, 0}, along[3] = {v[0], v[1], v[2]};
        n[k] = side * ONE;
        along[k] = 0;
        if (k == 1 && side > 0 && wheel)                // the plate takes it round
        {
            const int32_t at[3] = {mul(p[2], wheel), 0, -mul(p[0], wheel)};
            for (int q = 0; q < 3; q += 2) { along[q] -= at[q]; v[q] -= along[q] / 6; }
        }
        else for (int q = 0; q < 3; q++) if (q != k) v[q] -= v[q] / 48;
        roll(c->w[i], n, along);
    }
}

static void turn(int16_t r[9], const int32_t w[3])
{
    // every column is a direction of the ball: d = w x column, then the three are made square again
    int32_t c[3][3];
    for (int k = 0; k < 3; k++)
    {
        const int32_t x = r[k], y = r[3 + k], z = r[6 + k];
        c[k][0] = x + ((w[1] * z - w[2] * y) >> 12);
        c[k][1] = y + ((w[2] * x - w[0] * z) >> 12);
        c[k][2] = z + ((w[0] * y - w[1] * x) >> 12);
    }
    for (int k = 0; k < 2; k++)
    {
        if (k)
        {
            const int32_t s = (c[0][0] * c[1][0] >> 14) + (c[0][1] * c[1][1] >> 14) + (c[0][2] * c[1][2] >> 14);
            for (int q = 0; q < 3; q++) c[1][q] -= c[0][q] * s >> 14;
        }
        const int32_t len = (c[k][0] * c[k][0] >> 14) + (c[k][1] * c[k][1] >> 14) + (c[k][2] * c[k][2] >> 14), f = (3 * 16384 - len) >> 1;
        for (int q = 0; q < 3; q++) c[k][q] = c[k][q] * f >> 14;
    }
    c[2][0] = (c[0][1] * c[1][2] - c[0][2] * c[1][1]) >> 14;
    c[2][1] = (c[0][2] * c[1][0] - c[0][0] * c[1][2]) >> 14;
    c[2][2] = (c[0][0] * c[1][1] - c[0][1] * c[1][0]) >> 14;
    for (int k = 0; k < 3; k++)
        for (int q = 0; q < 3; q++)
        {
            const int32_t v = c[k][q];
            r[q * 3 + k] = (int16_t)(v > 16384 ? 16384 : v < -16384 ? -16384 : v);
        }
}

bool caps_step(caps_t *c, const int32_t pull[3], int wheel, cap_hit_t *hit)
{
    hit->hard = 0;
    const int other = abs(pull[0] - c->felt[0]) + abs(pull[1] - c->felt[1]) + abs(pull[2] - c->felt[2]);
    if (c->asleep && other < 24 && !wheel) return false;
    if (other >= 24 || wheel) { c->asleep = false; c->calm = c->alone = 0; memcpy(c->felt, pull, sizeof(c->felt)); }
    if (c->alone < 999) c->alone++;
    const int drag = c->alone > 150 ? 3 : c->alone > 75 ? 5 : 7;      // left alone, a heap comes to rest
    for (int i = 0; i < CAPS; i++)
    {
        int32_t *v = c->v[i], *p = c->p[i];
        if (c->is[i] == CAP_SINKS)
        {
            p[1] -= 130;
            if (p[1] < -CAP_R - 200) c->is[i] = CAP_OUT;
            continue;
        }
        if (c->is[i] != CAP_IN) continue;
        for (int k = 0; k < 3; k++)
        {
            v[k] += pull[k];
            v[k] -= v[k] >> drag;
            v[k] = v[k] > FAST ? FAST : v[k] < -FAST ? -FAST : v[k];
            p[k] += v[k];
        }
    }
    int count = neighbours(c);
    for (int pass = 0; pass < 3; pass++)
    {
        count = pairs(c, count, !pass, hit);
        for (int i = 0; i < CAPS; i++) if (c->is[i] == CAP_IN) walls(c, i, !pass, wheel, hit);
    }
    int most = 0;
    for (int i = 0; i < CAPS; i++)
    {
        if (c->is[i] != CAP_IN) { most = c->is[i] == CAP_SINKS ? ONE : most; continue; }
        int32_t *v = c->v[i], *w = c->w[i];
        int s = 0;
        for (int k = 0; k < 3; k++)
        {
            w[k] = w[k] > 1000 ? 1000 : w[k] < -1000 ? -1000 : w[k];      // 14 radians a second
            s += abs(v[k]);
        }
        if (s < 60) for (int k = 0; k < 3; k++) { v[k] -= v[k] / 4; w[k] -= w[k] / 4; }     // it settles
        if (s > most) most = s;
        if (abs(w[0]) + abs(w[1]) + abs(w[2]) > 24) turn(c->r[i], w);
    }
    c->calm = most < (c->alone > 200 ? 1000 : 420) ? c->calm + 1 : 0;             // gravity alone gives a lying one 280 in each step
    if (c->calm > 40) c->asleep = true;
    return true;
}
