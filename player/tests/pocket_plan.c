// A flight for a script that cannot see: pocket_plan TITLE ARTIST ROOFS prints the frames between the keys (test_toys, moves of the lying telephone).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pocket/games/plane.h"
enum { GRID = 4 };                      // frames between two looks
static int margin, want; static int flaps[4000], n;
static uint32_t mix(uint32_t h, const char *t) { for (; t && *t; t++) h = (h ^ (uint8_t)*t) * 16777619u; return (h ^ 31) * 16777619u; }
static int steps_to(int frame) { return (int)(frame * 240.0 / 59.8261); }
static bool clear_(const plane_t *g)
{
    if (g->state != PLANE_FLIES) return false;
    plane_gate_t s[PLANE_SEEN]; const int k = plane_gates(g, s), y = plane_height(g);
    if (y < 22 + margin || y > 122 - margin) return false;
    for (int i = 0; i < k; i++) if (PLANE_X + 9 > s[i].x - 3 && PLANE_X - 9 < s[i].x + PLANE_WIDE + 2) { const int h = s[i].gap / 2; if (y - 3 - margin < s[i].y - h || y + 5 + margin > s[i].y + h) return false; }
    return true;
}
static long tries;
static bool go(const plane_t *g, int frame)
{
    if (g->passed >= want) return true;
    if (++tries > 400000) return false;
    const bool low = plane_height(g) > g->gate[g->passed - g->first] + 5;
    for (int k = 0; k < 2; k++)
    {
        plane_t t = *g; const bool flap = low ^ k; bool ok = true; const int at = n;
        if (flap && at && frame - flaps[at - 1] < 12) continue;
        if (flap) { plane_key(&t); flaps[n++] = frame; }
        for (int i = steps_to(frame); i < steps_to(frame + GRID) && ok; i++) { plane_step(&t); ok = clear_(&t); }
        if (ok && go(&t, frame + GRID)) return true;
        n = at;
    }
    return false;
}
int main(int c, char **v)
{
    const uint32_t id = mix(mix(2166136261u, v[1]), c > 2 && *v[2] ? v[2] : NULL);
    want = atoi(v[3]);
    for (margin = 14; margin >= 0; margin--)
    {
        plane_t g; memset(&g, 0, sizeof(g)); plane_new(&g, id); plane_key(&g); n = 0; tries = 0; flaps[n++] = 0;
        plane_t t = g; for (int i = 0; i < steps_to(GRID); i++) plane_step(&t);
        if (!go(&t, GRID)) continue;
        int good = 0, least = 999;
        for (int r = 0; r < 2000; r++)
        {
            plane_t q = g; int f = 1; int due = n > 1 ? steps_to(flaps[1]) + rand() % 6 : 1 << 30;
            for (int i = 0; q.state == PLANE_FLIES && q.passed < want; i++) { while (i == due) { plane_key(&q); f++; due = f < n ? steps_to(flaps[f]) + rand() % 6 : 1 << 30; } plane_step(&q); if (f >= n && i > steps_to(flaps[n - 1]) + 400) break; }
            good += q.passed >= want; if (q.passed < least) least = q.passed;
        }
        printf("margin %d, survives %d of 2000, at least %d roofs\n[", margin, good, least);
        for (int i = 1; i < n; i++) printf("%d%s", flaps[i] - flaps[i - 1], i + 1 < n ? ", " : "]\n");
        return 0;
    }
    puts("no way"); return 1;
}
