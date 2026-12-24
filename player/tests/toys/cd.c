// The jewel case: its lid falls shut or stays, never leaves its room, and the disc on the finger loses its speed and
// never gains any; the speeds of a real player at both ends of a disc.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "phys_cd.c"

#define DT (1 / 240.f)
static float rnd(void) { return rand() * 2.f / RAND_MAX - 1; }

int main(void)
{
    for (float from = 10; from < 122; from += 16)
    {
        cover_t s = {.a = from};
        float shut = 0, stop = 0;
        int n = 0;
        for (; n < 240 * 4; n++)
        {
            const cover_hit_t h = cover_step(&s, DT);
            if (h.shut > shut) shut = h.shut;
            if (h.stop > stop) stop = h.stop;
            if (s.a <= 0 || (s.w == 0 && n > 5)) break;
        }
        printf("lid let go at %3.0f: rests at %5.1f after %.2f s, shuts with %3.0f, stop %3.0f degrees/s\n", from, s.a, n * DT, shut, stop);
        assert(n < 240 * 4 && (from < 59) == (s.a <= 0));
    }
    // Ten minutes of anything.
    cover_t s = {0};
    top_t t = {0};
    float most = 0;
    int opened = 0;
    for (int i = 0; i < 240 * 600; i++)
    {
        if (rand() % 90 == 0) s.held = !s.held;
        if (rand() % 30 == 0) s.hand = rnd() * 200;
        const cover_hit_t h = cover_step(&s, DT);
        opened += h.loose;
        assert(s.a >= 0 && s.a <= COVER_STOP && isfinite(s.w) && fabsf(s.w) <= 1000 && h.shut <= 1000 && h.stop <= 1000);
        if (rand() % 400 == 0) top_push(&t, rnd() * 300);
        top_step(&t, rand() % 3 == 0, rnd() * .5f, DT);
        const float lean = sqrtf(t.x * t.x + t.y * t.y);
        assert(isfinite(t.a) && fabsf(t.a) < 7 && fabsf(t.w) <= 90 && isfinite(lean));
        if (lean > most) most = lean;
    }
    printf("%d times opened; the disc leaned by %.0f degrees at most\n", opened, most * 57.3f);
    assert(most < .55f && opened > 20);
    t = (top_t){0};
    top_push(&t, 60);
    float last = t.w;
    int n = 0;
    for (; t.w != 0 && n < 240 * 90; n++) { top_step(&t, false, 0, DT); assert(t.w <= last); last = t.w; }
    printf("pushed to %.0f turns a minute it stands after %.1f s\n", 60 * 9.549f, n * DT);
    assert(n < 240 * 40 && n > 240 * 6);
    const float a = disc_rpm(disc_radius(0)), b = disc_rpm(disc_radius(DISC_END));
    printf("read at %.0f turns a minute first, at %.0f last\n", a, b);
    assert(a > 465 && a < 500 && b > 215 && b < 240);
    puts("cd: PASS");
    return 0;
}
