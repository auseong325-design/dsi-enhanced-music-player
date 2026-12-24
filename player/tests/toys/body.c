// A toy in the hand: pushes from its own parts must never add up. The folding
// phone of the first version turned downwards a little with every fold.
#include <assert.h>
#include "toy.h"
#include "../../toys.twl/gx.c"
#include "../../toys.twl/body.c"

// The console's tables, near enough
int sinLerp(int a) { return (int)lrint(sin(a * (6.283185307 / 32768)) * 4096); }
int cosLerp(int a) { return (int)lrint(cos(a * (6.283185307 / 32768)) * 4096); }

static float apart(const rot_t *a, const rot_t *b)
{
    float e[3];
    rot_home(a, b, e);
    return sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
}

int main(void)
{
    body_t b;
    const rot_t home = rot_rest(-24, -14);
    assert(fabsf(home.m[3]) < 1e-5f);                       // lines of writing are level
    // Folded and unfolded a thousand times, harder one way than the other, at any moment.
    body_set(&b, home);
    srand(7);
    for (int i = 0; i < 1000; i++)
    {
        body_nod(&b, 0, i & 1 ? 1.9f : -1.1f);
        for (int s = 0, n = 20 + rand() % 200; s < n; s++) { body_step(&b); assert(fabsf(b.nod[0]) < .2f); }
    }
    for (int s = 0; s < 480; s++) body_step(&b);
    assert(b.nod[0] == 0 && b.nod_w[0] == 0);
    assert(apart(&b.r, &home) < 1e-3f);
    // Thrown about for ten minutes: a turn stays a turn, and it comes home.
    for (int s = 0, down = 0, x = 128, y = 100; s < 240 * 600; s++)
    {
        if (!(rand() % 90)) { down = !down; if (down) body_down(&b, x = rand() % 256, y = 22 + rand() % 170); else body_up(&b); }
        if (down) { x += rand() % 21 - 10; y += rand() % 21 - 10; body_move(&b, x, y); }
        if (!(rand() % 500)) body_nod(&b, rand() % 3, rand() % 13 - 6);
        if (!(rand() % 2000)) body_tilt(&b, KEY_LEFT | KEY_UP);
        body_step(&b);
        for (int i = 0; i < 9; i++) assert(isfinite(b.r.m[i]) && fabsf(b.r.m[i]) < 1.001f);
        assert(b.jolt >= 0 && b.jolt <= 12 && fabsf(b.at[0]) < 3 && fabsf(b.at[1]) < 3);
    }
    const float *m = b.r.m;
    const float det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    assert(fabsf(det - 1) < 1e-2f);
    body_up(&b);
    b.homing = true;
    for (int s = 0; s < 240 * 4; s++) body_step(&b);
    assert(apart(&b.r, &home) < 1e-3f);
    puts("body ok");
    return 0;
}
