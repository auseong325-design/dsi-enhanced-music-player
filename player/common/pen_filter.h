// What the readings of the touch panel mean. No console calls: tested on a
// PC (tests/test_pen.c), used by the ARM7 (pen.c).
//
// The chip of a DSi gathers five readings in a buffer, and reading empties
// it. Until the buffer is full again, which takes some milliseconds, the
// chip answers "no stylus". One empty answer is therefore not a lift. With
// little pressure, just after the touch and before the lift, the panel also
// reads aside: such readings differ among themselves, or lie far away from
// the ones before and after.
#ifndef MUSIC_PEN_FILTER_H
#define MUSIC_PEN_FILTER_H
#include <stdbool.h>
#include <stdint.h>

// Spread of the best three of five readings up to which a position counts:
// the limits BlocksDS uses for its regular input (libnds, input.c, Zlib).
enum { PEN_NOISE_FIRST = 38, PEN_NOISE_HELD = 50, PEN_NOISE_FAINT = 20 };

typedef struct
{
    bool down;
    uint8_t per;            // readings a frame
    uint8_t miss;           // in a row, while down
    uint8_t seen;           // in a row, while up
    uint8_t ago;            // readings since the lift
    bool doubt;             // a position far away waits for the next one
    uint16_t x, y, fx, fy;  // 12 bit, as the panel counts
} pen_filter_t;

typedef struct { uint8_t n; bool came, left, faint; uint16_t x[2], y[2]; } pen_found_t;   // faint: little pressure

static inline void pen_filter_start(pen_filter_t *f, int per)
{
    *f = (pen_filter_t){.per = per, .ago = 255};
}

// About a pixel: 15 counts across, 19 down.
static inline int pen_apart(int ax, int ay, int bx, int by)
{
    int dx = ax > bx ? ax - bx : bx - ax, dy = ay > by ? ay - by : by - ay;
    dx = dx * 17 >> 8;
    dy = dy * 13 >> 8;
    return dx > dy ? dx : dy;
}

static inline void pen_found(pen_filter_t *f, pen_found_t *r, int x, int y, int noise)
{
    // A slow hand is quieter than the panel; a quick one is taken as it is.
    // The more the readings differ, the less they move it.
    int d = pen_apart(x, y, f->x, f->y), part = d < 2 ? 32 : d < 4 ? 48 : 64;
    if (r->came) part = 64;
    else if (noise > 14) part = part * (PEN_NOISE_HELD + 2 - noise) / 38;
    int nx = f->x + (x - f->x) * part / 64, ny = f->y + (y - f->y) * part / 64;
    // At rest every reading still goes out, at the same place.
    if (r->came || (nx - f->x) * (nx - f->x) + (ny - f->y) * (ny - f->y) >= 36) { f->x = nx; f->y = ny; }
    r->x[r->n] = f->x;
    r->y[r->n++] = f->y;
}

// ok: the chip gave a position. noise: spread of its readings.
static inline pen_found_t pen_filter(pen_filter_t *f, bool ok, int x, int y, int noise)
{
    pen_found_t r = {.faint = noise > PEN_NOISE_FAINT};
    if (!x || !y || noise > (f->down ? PEN_NOISE_HELD : PEN_NOISE_FIRST)) ok = false;
    if (!ok)
    {
        f->seen = 0;
        if (!f->down) { if (f->ago < 255) f->ago++; return r; }
        // Gone for 17 to 33 ms: 2 of 1, 3 of 2, 5 of 5 readings a frame.
        if (++f->miss <= f->per && (f->per < 5 || f->miss < 5)) return r;
        f->down = f->doubt = false;
        f->ago = 0;
        r.left = true;
        return r;
    }
    f->miss = 0;
    if (!f->down)
    {
        // The stylus that springs back at the same place within a tenth of
        // a second has to stay for a second reading.
        if (f->ago < 6 * f->per && pen_apart(x, y, f->x, f->y) < 12 && !f->seen) { f->seen = 1; f->ago++; return r; }
        f->down = r.came = true;
        f->doubt = false;
        pen_found(f, &r, x, y, noise);
        return r;
    }
    const int far = f->per > 2 ? 20 : f->per > 1 ? 28 : 40;
    if (f->doubt)
    {
        f->doubt = false;
        // It went on from there: a quick stroke. Else that was the panel.
        if (pen_apart(x, y, f->fx, f->fy) < pen_apart(x, y, f->x, f->y)) pen_found(f, &r, f->fx, f->fy, 0);
    }
    else if (pen_apart(x, y, f->x, f->y) > far)
    {
        f->doubt = true;
        f->fx = x;
        f->fy = y;
        return r;
    }
    pen_found(f, &r, x, y, noise);
    return r;
}

// Middle of the three of five readings that lie closest together.
static inline int pen_middle(uint16_t v[5], int *noise)
{
    for (int i = 1; i < 5; i++)
    {
        uint16_t t = v[i];
        int j = i;
        for (; j && v[j - 1] > t; j--) v[j] = v[j - 1];
        v[j] = t;
    }
    int at = 1, best = v[3] - v[1];
    if (v[2] - v[0] < best) { best = v[2] - v[0]; at = 0; }
    if (v[4] - v[2] < best) { best = v[4] - v[2]; at = 2; }
    if (best > *noise) *noise = best;
    return ((v[at] + v[at + 1] + v[at + 2]) * 5 + v[at + 1]) >> 4;
}

// Two readings a frame are tried on a DSi, first within a touch. Where every
// other one stays empty, or the stylus is back at once when the second one
// is left out for a while, the chip is slower: one a frame from then on.
typedef struct { uint8_t last, score, rest, full; } pen_pace_t;
static inline bool pen_half_way(const pen_pace_t *p, bool down) { return !p->rest && (down || p->full >= 6); }
static inline bool pen_too_quick(pen_pace_t *p, bool full, const pen_found_t *r)
{
    p->last = (p->last << 1 | full) & 7;
    if (p->last == 5) p->score += 8;
    else if (p->last == 7 && p->score) p->score--;
    if (p->full < 6) p->full = full ? p->full + 1 : 0;
    if (r->came && p->rest) p->score += 16;
    if (r->left) p->rest = 6;                   // frames, counted by the caller
    return p->score >= 32;
}
#endif
