// The ring game: ten minutes of pumping, tilting and shaking; nothing leaves the tank, and it comes to rest.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "phys_rings.c"

static tank_t t;
static const float up_[3] = {0, -975, -60};
static float f(fx v) { return v / 65536.f; }

static void go(const float pull[3], float spin, float stir, float a, float b)
{
    const fx p[3] = {FX(pull[0]), FX(pull[1]), FX(pull[2])}, h[2] = {FX(a), FX(b)};
    tank_step(&t, p, FX(spin), FX(stir), h);
}

static double energy(void)
{
    double e = 0;
    for (int j = 0; j < NODES; j++) for (int i = 0; i < NODES; i++) e += pow(f(t.u[j][i]), 2) + pow(f(t.v[j][i]), 2);
    for (int i = 0; i < RINGS_N; i++) for (int k = 0; k < 3; k++) e += pow(f(t.ring[i].v[k]), 2) + pow(f(t.ring[i].w[k]) * .3, 2);
    return e;
}

static void inside(void)
{
    for (int i = 0; i < RINGS_N; i++)
    {
        const ring_t *r = &t.ring[i];
        const float n = f(r->n[0]) * f(r->n[0]) + f(r->n[1]) * f(r->n[1]) + f(r->n[2]) * f(r->n[2]);
        assert(n > .8f && n < 1.2f);
        assert(fabsf(f(r->p[0])) < TANK_X && f(r->p[1]) > 0 && f(r->p[1]) < TANK_Y && fabsf(f(r->p[2])) < TANK_Z);
        assert(r->peg >= -1 && r->peg < PEGS_N);
        if (r->peg >= 0) assert(hypotf(f(r->p[0] - peg_at[r->peg][0]), f(r->p[2] - peg_at[r->peg][2])) < .75f);
    }
    assert(fabsf(f(t.air[0])) <= TANK_X && f(t.air[1]) >= 0 && f(t.air[1]) <= TANK_Y);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    // A ring let go in still water: 3 to 6 cm/s, and it flutters.
    tank_reset(&t, 1);
    t.ring[7].p[0] = FX(1.9); t.ring[7].p[1] = FX(5.6); t.ring[7].n[0] = FX(.25);
    float low = 9, swing = 0;
    int fell = 0;
    for (int s = 0; s < 240 * 4; s++)
    {
        go(up_, 0, 0, 0, 0);
        if (s > 120 && t.ring[7].p[1] > FX(1)) { swing = fmaxf(swing, fabsf(f(t.ring[7].n[0]))); fell = s; low = fminf(low, f(t.ring[7].v[1])); }
    }
    const float sink = 4.4f / (fell / 240.f);
    printf("sinks %.1f cm/s, leans up to %.2f, fastest %.1f\n", sink, swing, low);
    assert(sink > 2.4f && sink < 6.5f && swing > .08f);
    // A full press of the left button lifts what lies over it; a short one less.
    float high[2] = {0, 0}, most[2] = {0, 0};
    for (int n = 0; n < 2; n++)
    {
        tank_reset(&t, 1);
        for (int s = 0; s < 480; s++) go(up_, 0, 0, 0, 0);
        for (int s = 0; s < 480; s++)
        {
            go(up_, 0, 0, s < (n ? 60 : 10) ? 1 : 0, 0);
            for (int i = 0; i < RINGS_N; i++) high[n] = fmaxf(high[n], f(t.ring[i].p[1]));
            for (int j = 0; j < NODES; j++) for (int i = 0; i < NODES; i++) most[n] = fmaxf(most[n], f(t.v[j][i]));
        }
    }
    printf("lifts to %.1f cm (tap), %.1f cm (held); water %.0f and %.0f cm/s\n", high[0], high[1], most[0], most[1]);
    assert(high[1] > 4 && high[0] < high[1]);
    // Playing it: both buttons at random. How long until a ring hangs, how many after a minute?
    int first = 0, sum = 0, runs = argc > 1 ? 40 : 12;
    for (int seed = 1; seed <= runs; seed++)
    {
        srand(seed);
        tank_reset(&t, seed);
        int hold[2] = {0, 0}, got = 0;
        for (int s = 0; s < 240 * 60; s++)
        {
            for (int k = 0; k < 2; k++) { if (hold[k] > -100) hold[k]--; if (hold[k] <= -60 && rand() % 90 == 0) hold[k] = 12 + rand() % 40; }
            go(up_, 0, 0, hold[0] > 0, hold[1] > 0);
            if (!got && tank_hanging(&t, -1)) got = s;
        }
        first += got ? got : 240 * 60;
        sum += tank_hanging(&t, -1);
    }
    printf("the first ring hangs after %.0f s, %.1f of 8 after a minute\n", first / 240.f / runs, sum / (float)runs);
    // They stay there while the water moves, and come off when it is shaken hard or turned over.
    int stay = 0, off = 0, over = 0;
    for (int seed = 1; seed <= runs; seed++)
        for (int way = 0; way < 3; way++)
        {
            tank_reset(&t, seed);
            srand(seed);
            for (int i = 0; i < 6; i++) tank_hang(&t, i, i % 3);
            for (int s = 0; s < 240 * 6; s++)
            {
                const float a = s / 240.f, shake[3] = {900 * sinf(a * 31), -975 + 2600 * sinf(a * 27), 0}, head[3] = {0, 960, 100};
                if (way == 0) go(up_, 0, 0, s % 120 < 40, (s + 60) % 120 < 40);
                else if (way == 1) go(shake, 2 * sinf(a * 20), 9, 0, 0);
                else go(head, 0, 1, 0, 0);
            }
            *(way == 0 ? &stay : way == 1 ? &off : &over) += tank_hanging(&t, -1);
        }
    // Four on the pegs, four loose ones that are pumped about and fall on them; the case nods with every press.
    int among = 0, lost[PEGS_N] = {0};
    for (int seed = 1; seed <= runs; seed++)
    {
        tank_reset(&t, seed);
        srand(seed);
        for (int i = 0; i < 4; i++) tank_hang(&t, i, i % 3);
        for (int s = 0; s < 240 * 20; s++)
        {
            // Short presses of both, then long ones of either.
            const int a = s < 2400 ? s % 104 : s % 600, b = s < 2400 ? (s + 32) % 104 : (s + 300) % 600, held = s < 2400 ? 30 : 120;
            const float nod = (a < 12 ? 260 : a < 24 ? -260 : 0) + (b < 12 ? -260 : b < 24 ? 260 : 0), pull[3] = {nod * .4f, -975 + nod, 60};
            go(pull, 0, fabsf(nod) * .004f, a < held, b < held);
        }
        for (int i = 0; i < 4; i++) { among += t.ring[i].peg >= 0; lost[i % 3] += t.ring[i].peg != i % 3; }
    }
    printf("of 4 hanging among loose ones, 20 s of pumping leave %.2f; lost from the pegs: %d %d %d in %d runs\n", among / (float)runs, lost[0], lost[1], lost[2], runs);
    assert(among == 4 * runs);
    printf("of 6 hanging: pumping leaves %.1f, shaking %.1f, upside down %.1f\n", stay / (float)runs, off / (float)runs, over / (float)runs);
    assert(over == 0 && stay > 4 * runs && off < 3 * runs);
    // Ten minutes of anything, then rest.
    for (int seed = 1; seed <= 3; seed++)
    {
        srand(seed);
        tank_reset(&t, seed);
        float p[3] = {0, -980, 0}, to[3] = {0, -980, 0}, stir = 0, spin = 0;
        for (int s = 0; s < 240 * 600; s++)
        {
            if (rand() % 100 == 0) for (int k = 0; k < 3; k++) to[k] = rand() % 6000 - 3000;
            if (rand() % 400 == 0) { stir = rand() % 12; spin = rand() % 20 - 10; }
            for (int k = 0; k < 3; k++) p[k] += (to[k] - p[k]) * .2f;
            if (rand() % 50 == 0) tank_bubble(&t, FX(rand() % 6 - 3), FX(rand() % 6), rand() % 40);
            go(p, spin, stir, (rand() % 5) / 4.f, (s / 50) & 1);
            if (s % 7 == 0) inside();
        }
        double last = 1e18;
        for (int s = 0; s < 240 * 40; s++)
        {
            go(up_, 0, 0, 0, 0);
            if (s % 2400 == 2399) { const double e = energy(); printf("%s%.2f", s < 2400 ? "energy after 10 s, 20 s ...: " : ", ", e); assert(e < last + 1); last = e; }
        }
        puts("");
        inside();
        if (last >= 8)
            for (int i = 0; i < RINGS_N; i++)
            {
                const ring_t *r = &t.ring[i];
                printf("%d peg %d rest %d p %.2f %.2f %.2f v %.2f %.2f %.2f n %.2f %.2f %.2f w %.2f %.2f %.2f\n", i, r->peg, r->rest, f(r->p[0]), f(r->p[1]), f(r->p[2]), f(r->v[0]), f(r->v[1]), f(r->v[2]),
                       f(r->n[0]), f(r->n[1]), f(r->n[2]), f(r->w[0]), f(r->w[1]), f(r->w[2]));
            }
        assert(last < 8);
    }
    puts("rings ok");
    return 0;
}
