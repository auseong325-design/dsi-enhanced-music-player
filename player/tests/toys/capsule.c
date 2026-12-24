// The capsules in their box: ten minutes of shaking and turning. None leaves
// it, nothing overflows, no energy comes from nowhere, and they lie still in the end.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "phys_capsule.c"

static double energy(const caps_t *c, const int32_t g[3])
{
    double e = 0;
    for (int i = 0; i < CAPS; i++)
        if (c->is[i] == CAP_IN) for (int k = 0; k < 3; k++) e += .5 * c->v[i][k] * (double)c->v[i][k] - (double)g[k] * c->p[i][k];
    return e / CAPS;
}

static float inside(const caps_t *c)                    // how far one is in a wall or in another
{
    int worst = 0;
    for (int i = 0; i < CAPS; i++)
    {
        if (c->is[i] != CAP_IN) continue;
        for (int k = 0; k < 3; k++)
        {
            const int lo = k == 1 ? CAP_R : -c->room[k];
            assert(c->p[i][k] >= lo && c->p[i][k] <= c->room[k]);
        }
        for (int j = 0; j < i; j++)
        {
            if (c->is[j] != CAP_IN) continue;
            double d = 0;
            for (int k = 0; k < 3; k++) d += pow(c->p[i][k] - c->p[j][k], 2);
            const int in = 2 * CAP_R - (int)sqrt(d);
            if (in > worst) worst = in;
        }
        for (int a = 0; a < 3; a++)
            for (int b = a; b < 3; b++)
            {
                double s = 0;
                for (int k = 0; k < 3; k++) s += c->r[i][a * 3 + k] / 16384. * c->r[i][b * 3 + k] / 16384.;
                assert(fabs(s - (a == b)) < .03);
            }
    }
    return worst / 4096.f;
}

int main(void)
{
    setbuf(stdout, NULL);
    static caps_t c;
    const int32_t down[3] = {0, -272, -15};
    cap_hit_t hit;
    int longest = 0, hits = 0;
    float worst = 0, rest = 0;
    for (int seed = 1; seed <= 12; seed++)
    {
        c.seed = seed * 7919;
        srand(seed);
        caps_reset(&c, 2.43f, 3.74f, 1.95f);
        for (int s = 0; s < CAP_STEPS * 50; s++)        // 12 x 50 seconds
        {
            static float a, b, k;
            if (s % 45 == 0) { a = rand() % 628 / 100.f; b = rand() % 628 / 100.f; k = rand() % 3 ? 1 : rand() % 5; }
            const int32_t g[3] = {(int32_t)(272 * k * sinf(a) * cosf(b)), (int32_t)(-272 * k * cosf(a)), (int32_t)(272 * k * sinf(a) * sinf(b))};
            caps_step(&c, g, rand() % 4 ? 0 : 200, &hit);
            hits += hit.hard > 0;
            const float in = inside(&c);
            if (in > worst) worst = in;
        }
        // left alone: no energy from nowhere, asleep within a few seconds
        double e = 1e18, up = 0;
        int n = 0;
        while (caps_step(&c, down, 0, &hit) && n < 1200)
        {
            const double now = energy(&c, down);
            if (n > 1 && now - e > up) up = now - e;
            if (now < e) e = now;
            if (getenv("SHOW") && n % 60 == 0) { int m = 0; for (int i = 0; i < CAPS; i++) { int s = abs(c.v[i][0]) + abs(c.v[i][1]) + abs(c.v[i][2]); if (s > m) m = s; } printf("%d: e %.1f fastest %d deepest %.3f\n", n, now, m, inside(&c)); }
            n++;
        }
        if (n > longest) longest = n;
        rest = inside(&c) > rest ? inside(&c) : rest;
        if (getenv("SHOW") && inside(&c) > .2f) for (int i = 0; i < CAPS; i++) printf("  %d: %.2f %.2f %.2f\n", i, c.p[i][0] / 4096., c.p[i][1] / 4096., c.p[i][2] / 4096.);
        printf("seed %d: still after %.1f s, energy up by %.2f mm of height at most\n", seed, n / 60., up / 272 / 4096 * 40);
        assert(n < 1200 && up / 272 / 4096 * 40 < 4);
        // the plate takes one away, another is put in
        const int k = caps_lowest(&c, -1);
        assert(k >= 0);
        c.is[k] = CAP_SINKS;
        for (n = 0; c.is[k] != CAP_OUT && n < 200; n++) caps_step(&c, down, 100, &hit);
        assert(n < 60);
        caps_put(&c, k);
        for (n = 0; caps_step(&c, down, 0, &hit) && n < 1200; n++) {}
        assert(n < 1200);
        inside(&c);
    }
    printf("capsule ok: %d knocks, at most %.2f units into each other while shaken, %.3f at rest, %.1f s until still\n", hits, worst, rest, longest / 60.);
    assert(rest < .2f);
    return 0;
}
