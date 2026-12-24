// The snow globe on a PC: the snow stays inside, falls, lies still, follows a song gently; the comb has a
// tooth for every note and lets it rest.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../toys.twl/phys_globe.c"

static float rnd(void) { return (float)rand() / RAND_MAX * 2 - 1; }
static void check(const globe_t *s)
{
    for (int i = 0; i < SNOW_N; i++)
    {
        const double x = s->p[i][0] / 65536., y = s->p[i][1] / 65536., z = s->p[i][2] / 65536.;
        assert(x * x + y * y + z * z < 2.75 * 2.75);
        assert(y > -1.68 - .075 * (x * x + z * z) - .02);
    }
    float b = 0;
    for (int j = 0; j < 3; j++) { assert(isfinite(s->bubble[j]) && isfinite(s->bv[j]) && isfinite(s->water[j])); b += s->bubble[j] * s->bubble[j]; }
    assert(b < 2.8f * 2.8f && s->swirl >= 0 && s->swirl <= 9);
}

int main(void)
{
    static globe_t s;
    setvbuf(stdout, NULL, _IONBF, 0);
    const float down[3] = {0, -1, 0}, none[3] = {0, 0, 0};
    globe_reset(&s);
    check(&s);
    // Left alone nothing moves.
    static globe_t was;
    was = s;
    for (int i = 0; i < 600; i++) globe_step(&s, down, none, 0, 0);
    assert(!memcmp(was.p, s.p, sizeof(s.p)) && s.lying == SNOW_N);
    // Shaken, then put down.
    for (int i = 0; i < 90; i++) { const float w[3] = {rnd() * 6, rnd() * 6, rnd() * 6}; globe_step(&s, down, w, 8, 0); check(&s); }
    printf("shaken: %d of %d lie\n", s.lying, SNOW_N);
    assert(s.lying < SNOW_N / 3);
    int half = 0, all = 0;
    for (int i = 0; i < 3600; i++)
    {
        globe_step(&s, down, none, 0, 0);
        check(&s);
        if (!half && s.lying > SNOW_N / 2) half = i;
        if (!all && s.lying > SNOW_N * 97 / 100) all = i;
    }
    printf("half of it lies after %.1f s, all after %.1f s\n", half / 60., all / 60.);
    assert(half > 120 && all > 300 && all < 1800);
    // A song: the louder the more, never a storm.
    for (int k = 1; k <= 4; k++)
    {
        const float level = k * .25f;
        float up = 0, top = 0, fast = 0;
        for (int i = 0; i < 3600; i++)
        {
            was = s;
            globe_step(&s, down, none, 0, level);
            check(&s);
            if (i < 1800) continue;
            up += SNOW_N - s.lying;
            for (int q = 0; q < SNOW_N; q++)
            {
                float d = 0;
                for (int j = 0; j < 3; j++) d += powf((s.p[q][j] - was.p[q][j]) / 65536.f * 60, 2);
                if (d > fast) fast = d;
                if (s.p[q][1] / 65536.f > top) top = s.p[q][1] / 65536.f;
            }
        }
        printf("song at %.2f: %.0f flakes in the water, up to %.1f cm, at most %.1f cm/s\n", level, up / 1800, top, sqrtf(fast));
        assert(sqrtf(fast) < 5);
        if (k == 1) assert(up / 1800 < 30);
        if (k == 4) assert(up / 1800 > 40);
    }
    for (int i = 0; i < 2400; i++) globe_step(&s, down, none, 0, 0);
    float wide = 0;
    for (int q = 0; q < SNOW_N; q++) wide += hypotf(s.p[q][0], s.p[q][2]) / 65536 / SNOW_N;
    printf("40 s after the song: %d lie, on average %.2f cm from the middle\n", s.lying, wide);
    assert(wide > .9f && wide < 1.9f);                              // no heap, no ring
    assert(s.lying > SNOW_N * 9 / 10);
    globe_tap(&s, 0, -1.8f);
    for (int i = 0; i < 6; i++) globe_step(&s, down, none, 0, 0);
    printf("a tap: %d fly\n", SNOW_N - s.lying);
    assert(s.lying < SNOW_N - 3 && s.lying > SNOW_N / 5);
    // Ten minutes of nonsense.
    srand(5);
    float d[3] = {0, -1, 0}, w[3] = {0, 0, 0}, jolt = 0, song = 0;
    for (int i = 0; i < 36000; i++)
    {
        if (!(rand() % 40))
        {
            float n = 0;
            for (int j = 0; j < 3; j++) { d[j] = rnd(); w[j] = rnd() * 14; n += d[j] * d[j]; }
            for (int j = 0; j < 3; j++) d[j] /= sqrtf(n) + 1e-6f;
            jolt = rand() % 3 ? 0 : (rnd() + 1) * 6;
            song = (rnd() + 1) / 2;
        }
        if (!(rand() % 200)) globe_tap(&s, rnd() * 9, rnd() * 9);
        globe_step(&s, d, w, jolt, song);
        check(&s);
    }
    // Combs.
    for (int k = 0; k < 200; k++)
    {
        pluck_t n[120];
        int8_t tone[TEETH] = {0};
        uint8_t tooth[120];
        const int count = 1 + rand() % 120, kinds = 1 + rand() % TEETH;
        for (int i = 0; i < count; i++) n[i] = (pluck_t){i * 2, (int8_t)(rand() % kinds - 12)};
        memset(tooth, 255, sizeof(tooth));
        comb_file(n, count, tone, tooth);
        for (int i = 0; i < count; i++) assert(tooth[i] < TEETH && tone[tooth[i]] == n[i].tone);
        for (int i = 1; i < TEETH; i++) assert(tone[i] >= tone[i - 1]);
    }
    puts("globe ok");
    return 0;
}
