// From the readings of the stylus (60 to 300 a second) to a line: about 240
// positions a second on a curve through them. No console calls: tested on a
// PC (tests/test_pen.c), used by the drawing pages (studio/pen.twl.c).
#ifndef MUSIC_PEN_CURVE_H
#define MUSIC_PEN_CURVE_H
#include <stdbool.h>

typedef struct
{
    int per;            // readings a frame
    int n;              // positions in p: the last three readings
    bool quick;         // the first position goes out at once
    bool begun, doubted, faint;
    int p[3][2];        // sixteenths of a pixel
    int x, y;           // passed on last
} pen_curve_t;

typedef void (*pen_out_t)(int x, int y, bool down, bool start);

static inline int pen_way(const int a[2], const int b[2])
{
    int dx = a[0] > b[0] ? a[0] - b[0] : b[0] - a[0], dy = a[1] > b[1] ? a[1] - b[1] : b[1] - a[1];
    return dx > dy ? dx + dy / 2 : dy + dx / 2;
}

static inline void pen_curve_pass(pen_curve_t *c, int x, int y, pen_out_t out)
{
    if (c->begun && x == c->x && y == c->y) return;
    out(x, y, true, !c->begun);
    c->begun = true;
    c->x = x;
    c->y = y;
}

// The way from p[1] to p[2]; next is the reading after it.
static inline void pen_curve_piece(pen_curve_t *c, const int next[2], pen_out_t out)
{
    static const signed char w[3][4] = {{-9, 111, 29, -3}, {-8, 72, 72, -8}, {-3, 29, 111, -9}};
    const int step = c->per == 1 ? 1 : c->per == 2 ? 2 : 4;
    for (int i = step; i < 4; i += step)
    {
        int v[2];
        for (int k = 0; k < 2; k++)
            v[k] = (c->p[0][k] * w[i - 1][0] + c->p[1][k] * w[i - 1][1] + c->p[2][k] * w[i - 1][2] + next[k] * w[i - 1][3]) >> 7;
        pen_curve_pass(c, v[0], v[1], out);
    }
    pen_curve_pass(c, c->p[2][0], c->p[2][1], out);
}

// faint: read with little pressure.
static inline void pen_curve_add(pen_curve_t *c, int x, int y, bool faint, pen_out_t out)
{
    const int at[2] = {x, y};
    const bool was_faint = c->faint;
    c->faint = faint;
    if (!c->n)
    {
        c->p[2][0] = x; c->p[2][1] = y;
        c->begun = c->doubted = false;
        c->n = 1;
        if (c->quick) pen_curve_pass(c, x, y, out);
        return;
    }
    if (c->n == 1)
    {
        // The panel may read aside at the first contact: a start far from
        // everything that follows is dropped.
        if (!c->quick && !c->doubted && pen_way(c->p[2], at) > (was_faint ? 4 : c->per == 1 ? 48 : 24) * 16)
        {
            c->doubted = true;
            c->p[2][0] = x; c->p[2][1] = y;
            return;
        }
        pen_curve_pass(c, c->p[2][0], c->p[2][1], out);
        for (int k = 0; k < 2; k++) { c->p[0][k] = c->p[1][k] = c->p[2][k]; c->p[2][k] = at[k]; }
        c->n = 2;
        return;
    }
    pen_curve_piece(c, at, out);
    for (int k = 0; k < 2; k++) { c->p[0][k] = c->p[1][k]; c->p[1][k] = c->p[2][k]; c->p[2][k] = at[k]; }
    c->n = 3;
}

static inline void pen_curve_lift(pen_curve_t *c, pen_out_t out)
{
    if (!c->n) return;
    // The last reading waited. Little pressure throws it aside: it counts
    // only if it was firm and the hand can have come that far.
    if (c->n == 1) pen_curve_pass(c, c->p[2][0], c->p[2][1], out);
    else if (!c->faint && pen_way(c->p[1], c->p[2]) <= 2 * pen_way(c->p[0], c->p[1]) + (c->n == 2 ? 24 : 6) * 16) pen_curve_piece(c, c->p[2], out);
    out(c->x, c->y, false, false);
    c->n = 0;
}
#endif
