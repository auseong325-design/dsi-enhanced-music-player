// The floppy: its shutter comes home and no harder than its spring allows, stays in its bed whatever is done to it, the
// sheet comes to rest, and a drive that reads always finds its end.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "phys_floppy.c"

#define DT (1 / 240.f)
static float rnd(void) { return rand() * 2.f / RAND_MAX - 1; }
static float energy(const slide_t *s) { return .5f * s->v * s->v + SLIDE_PUSH * s->x + .5f * SLIDE_RATE * s->x * s->x; }

int main(void)
{
    for (float from = .1f; from <= 1.301f; from += .2f)
    {
        slide_t s = {.x = from};
        float most = 0, first = 0, before = energy(&s);
        int steps = 0, hits = 0;
        for (; steps < 240 && (s.x > 0 || s.v != 0); steps++)
        {
            const slide_hit_t h = slide_step(&s, 0, DT);
            if (h.shut > 0) { hits++; if (!first) first = h.shut; }
            if (h.shut > most) most = h.shut;
            assert(energy(&s) <= before * 1.06f + 30);          // steps of 1 ms: a little more than exact
            before = energy(&s) < before ? energy(&s) : before;
        }
        printf("let go at %.1f mm: shut after %3.0f ms, hits it at %.2f m/s, %d knocks\n", from * 10, steps * DT * 1000, first / 100, hits);
        assert(steps < 24 && first == most && most < sqrtf(2 * (SLIDE_PUSH + SLIDE_RATE * from / 2) * from) * 1.05f);
    }
    // Ten minutes of anything.
    slide_t s = {0};
    film_t f = {0};
    head_t h;
    int knocks = 0, reads = 0;
    float longest = 0, shortest = 99, t = 0;
    head_start(&h, 5);
    for (int i = 0; i < 240 * 600; i++)
    {
        if (rand() % 40 == 0) s.held = !s.held;
        if (rand() % 9 == 0) s.hand = rnd() * 4;
        const slide_hit_t hit = slide_step(&s, rnd() * 20000, DT);
        assert(s.x >= 0 && s.x <= SLIDE_MAX && isfinite(s.v) && fabsf(s.v) < 400 && hit.shut < 400 && hit.open < 400);
        knocks += hit.shut > 9;
        film_step(&f, rand() & 1, rnd() * .3f, DT);
        assert(isfinite(f.a) && fabsf(f.a) < 7 && fabsf(f.w) <= 60);
        const int what = head_step(&h, DT);
        assert(h.track >= 0 && h.track < 80);
        t += DT;
        if (what == HEAD_DONE) { if (t > longest) longest = t; if (t < shortest) shortest = t; t = 0; reads++; head_start(&h, rand()); }
    }
    printf("%d knocks in ten minutes; %d times read, %.1f to %.1f s\n", knocks, reads, shortest, longest);
    assert(shortest > 3 && longest < 12);
    f.w = 40;
    int n = 0;
    while (f.w != 0 && n < 9999) { film_step(&f, false, 0, DT); n++; }
    printf("the sheet at 40 rad/s rests after %.2f s\n", n * DT);
    assert(n < 240 * 2);
    puts("floppy: PASS");
    return 0;
}
