#include "plane.h"

// A second has 240 steps: a pull of 300 units/s2 and a flap of 98 units/s, as they were tried out.
enum { PULL = 341, FLAP = -26760, DROP = -16384, HEAVY = 478, FASTEST = 90000 };
enum { ENTER = 200, CEILING = 20, GROUND = 126, HIGHEST = 44, LOWEST = 92, AGAIN = 84 };
#define UNIT 65536

static int unit(int32_t v) { return (int)(v >= 0 ? v / UNIT : -((-v + UNIT - 1) / UNIT)); }
static int gone(const plane_t *g) { return (int)(g->flown * 448u / 2560); }        // 42 units a second

// The first five are wider, for the thumb to find its beat.
int plane_gap(int number) { return number < 5 ? 53 - 2 * number : 43; }

static int next_gate(plane_t *g, int from)
{
    g->dice = g->dice * 1664525u + 1013904223u;
    const int y = from + (int)((g->dice >> 16) * 53 >> 16) - 26;
    return y < HIGHEST ? HIGHEST : y > LOWEST ? LOWEST : y;
}

void plane_new(plane_t *g, uint32_t seed)
{
    const uint32_t waited = g->waited;
    *g = (plane_t){.seed = seed, .dice = seed, .y = 70 * UNIT, .waited = waited};
    for (int i = 0, y = 66; i <= PLANE_SEEN; i++) g->gate[i] = (int16_t)(y = next_gate(g, y));
}

unsigned plane_key(plane_t *g)
{
    if (g->state == PLANE_READY) { g->state = PLANE_FLIES; g->since = 0; g->v = FLAP; return PLANE_FLAPPED | PLANE_BEGAN; }
    if (g->state == PLANE_FLIES) { g->v = FLAP; return PLANE_FLAPPED; }
    if (g->state == PLANE_OVER && g->since > AGAIN) { plane_new(g, g->seed); return PLANE_BEGAN; }
    return 0;
}

int plane_gates(const plane_t *g, plane_gate_t out[PLANE_SEEN])
{
    int n = 0;
    if (g->state == PLANE_READY) return 0;
    for (int i = 0; i < PLANE_SEEN; i++)
    {
        const int number = g->first + i, x = ENTER + number * PLANE_STEP - gone(g);
        if (x < PLANE_W + 4) out[n++] = (plane_gate_t){x, g->gate[i], plane_gap(number), number};
    }
    return n;
}

unsigned plane_step(plane_t *g)
{
    unsigned what = 0;
    g->since++;
    if (g->state == PLANE_READY) { g->waited++; return 0; }
    if (g->state == PLANE_FLIES)
    {
        g->flown++;
        g->v += PULL;
        if (g->v > FASTEST) g->v = FASTEST;
        g->y += g->v;
        if (g->y < CEILING * UNIT) { g->y = CEILING * UNIT; if (g->v < 0) g->v = 0; }
        const int y = unit(g->y), way = gone(g);
        for (int i = 0; i < 2; i++)
        {
            const int number = g->first + i, x = ENTER + number * PLANE_STEP - way, half = plane_gap(number) / 2 + 1;
            if (number >= g->passed && x + PLANE_WIDE < PLANE_X) { g->passed = number + 1; what |= PLANE_PASSED; }
            if (PLANE_X + 7 > x - 2 && PLANE_X - 7 < x + PLANE_WIDE + 1 && (y - 2 < g->gate[i] - half || y + 4 > g->gate[i] + half))
            {
                g->state = PLANE_FALLS;
                g->since = 0;
                g->v = DROP;
                return what | PLANE_HIT;
            }
        }
        if (ENTER + g->first * PLANE_STEP + PLANE_WIDE + 8 < way)       // out of the picture on the left
        {
            for (int i = 0; i < PLANE_SEEN; i++) g->gate[i] = g->gate[i + 1];
            g->gate[PLANE_SEEN] = (int16_t)next_gate(g, g->gate[PLANE_SEEN]);
            g->first++;
        }
        if (y > GROUND) { g->state = PLANE_OVER; g->since = 0; g->y = GROUND * UNIT; what |= PLANE_HIT; }
    }
    else if (g->state == PLANE_FALLS)
    {
        g->v += HEAVY;
        g->y += g->v;
        if (unit(g->y) > GROUND) { g->y = GROUND * UNIT; g->state = PLANE_OVER; g->since = 0; }
    }
    return what;
}

int plane_height(const plane_t *g)
{
    // Before the start it hangs in the air, three units up and down.
    static const int8_t wave[16] = {0, 1, 2, 3, 3, 3, 2, 1, 0, -1, -2, -3, -3, -3, -2, -1};
    return unit(g->y) + (g->state == PLANE_READY ? wave[g->waited / 24 & 15] : 0);
}
int plane_way(const plane_t *g) { return (int)(g->waited / 6) + gone(g); }
int plane_tilt(const plane_t *g)
{
    if (g->state == PLANE_READY) return 0;
    const int t = (int)(g->v * 240 / (26 * UNIT));
    return t < -4 ? -4 : t > 5 ? 5 : t;
}
