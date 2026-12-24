// The things in the bottom drawer: two minutes of pushing, and none leaves it or keeps moving by itself.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "phys.h"

int main(void)
{
    enum { N = 12 };
    const float wide = 11.3f, high = 7.1f, dt = 1 / 60.f;
    for (int seed = 1; seed <= 20; seed++)
    {
        srand(seed);
        heap_thing_t t[N + 1] = {0};
        for (int i = 0; i < N; i++)
            t[i] = (heap_thing_t){.x = (i % 4 - 1.5f) * 5.4f, .y = (1 - i / 4) * 4.5f, .a = i * .3f, .r = .7f + i % 3 * .3f, .half = i % 4 * .4f, .heavy = .4f + i % 5 * .4f};
        float worst = 0;
        for (int s = 0; s < 60 * 120; s++)
        {
            const float pull[2] = {rand() % 900 ? 0 : (rand() % 400) - 200, 0};
            heap_hit_t hit[4];
            if (s % 40 == 0 && s < 60 * 100)
            {
                const int k = rand() % N;
                t[k].vx += rand() % 120 - 60;
                t[k].vy += rand() % 120 - 60;
                t[k].w += rand() % 12 - 6;
            }
            const int n = heap_step(t, N, wide, high, pull, hit, 4, dt);
            assert(n >= 0 && n <= 4);
            for (int i = 0; i < N; i++)
            {
                assert(isfinite(t[i].x) && isfinite(t[i].y) && isfinite(t[i].a));
                const float x = fabsf(t[i].x) + fabsf(cosf(t[i].a)) * t[i].half + t[i].r - wide, y = fabsf(t[i].y) + fabsf(sinf(t[i].a)) * t[i].half + t[i].r - high;
                if (x > worst) worst = x;
                if (y > worst) worst = y;
            }
        }
        float left = 0;
        for (int i = 0; i < N; i++) left += fabsf(t[i].vx) + fabsf(t[i].vy) + fabsf(t[i].w);
        if (seed == 1 || worst > .3f) printf("seed %d: worst %.2f cm into the wall, %.3f left\n", seed, worst, left);
        assert(worst < .6f);
        assert(left < .5f);
    }
    puts("drawer ok");
    return 0;
}
