// The flipbook on screen: colours, pages with their neighbours shining
// through, and small views. See flip.h.
#include "flip.h"
#include <string.h>

#define C(r, g, b) (0x8000 | (b) >> 3 << 10 | (g) >> 3 << 5 | (r) >> 3)

uint16_t flip_paper(int look) { return flip_dark(look) ? C(38, 36, 44) : C(252, 250, 246); }

uint16_t flip_ink_color(int look, int ink)
{
    static const uint16_t light[] = {C(28, 28, 34), C(214, 40, 50), C(40, 90, 210)},
                          dark[] = {C(246, 244, 236), C(244, 88, 88), C(108, 164, 250)};
    return (flip_dark(look) ? dark : light)[ink < FLIP_INKS ? ink : 0];
}

uint16_t flip_ghost_color(int look, int which)
{
    static const uint16_t light[] = {C(246, 186, 192), C(226, 214, 232), C(182, 220, 198)},
                          dark[] = {C(128, 62, 72), C(80, 66, 92), C(56, 104, 80)};
    return (flip_dark(look) ? dark : light)[which];
}

void flip_colors(int look, flip_colors_t *c)
{
    c->paper = flip_paper(look);
    for (int i = 0; i < 2; i++) c->ink[i] = flip_ink_color(look, flip_ink(look, i));
    c->ghost[0] = c->ghost[1] = c->paper;
}

void flip_ghost(const flip_bits_t *p, flip_row_t out[FLIP_H])
{
    const uint32_t *a = p->layer[0][0], *b = p->layer[1][0];
    uint32_t *o = out[0];
    for (int i = 0; i < FLIP_LAYER / 4; i++) o[i] = a[i] | b[i];
}

typedef uint32_t __attribute__((may_alias)) pair_t;

void flip_show(uint16_t *out, const flip_bits_t *p, const flip_row_t *near, const flip_row_t *far,
               const flip_colors_t *c, int x0, int y0, int x1, int y1)
{
    if (x0 >= x1 || y0 >= y1) return;
    static const flip_row_t none;
    const uint32_t paper = c->paper | (uint32_t)c->paper << 16;
    const uint16_t front = c->ink[0], rear = c->ink[1], one = c->ghost[0], two = c->ghost[1];
    for (int y = y0; y < y1; y++)
    {
        const uint32_t *f = p->layer[0][y], *r = p->layer[1][y], *g = near ? near[y] : none, *h = far ? far[y] : none;
        for (int i = x0 >> 5; i <= (x1 - 1) >> 5; i++)
        {
            uint32_t a = f[i], b = r[i], n = g[i], m = h[i];
            const int from = i == x0 >> 5 ? x0 & 31 : 0, to = i == (x1 - 1) >> 5 ? ((x1 - 1) & 31) + 1 : 32;
            uint16_t *o = out + y * 256 + i * 32 + from, *end = o + to - from;
            // First the paper in one go, then only what is drawn on it.
            uint16_t *w = o;
            if ((uintptr_t)w & 2) *w++ = (uint16_t)paper;
            for (; end - w >= 8; w += 8) { pair_t *q = (pair_t *)w; q[0] = q[1] = q[2] = q[3] = paper; }
            while (w < end) *w++ = (uint16_t)paper;
            uint32_t any = a | b | n | m;
            if (!any) continue;
            any = (any >> from) & (0xffffffffu >> (32 - (to - from)));
            a >>= from; b >>= from; n >>= from;
            while (any)
            {
                const int k = __builtin_ctz(any);
                const uint32_t bit = any & -any;
                any ^= bit;
                o[k] = a & bit ? front : b & bit ? rear : n & bit ? one : two;
            }
        }
    }
}

bool flip_differ(const flip_bits_t *a, const flip_bits_t *b, int *y0, int *y1)
{
    int first = -1, last = -1;
    for (int y = 0; y < FLIP_H; y++)
    {
        uint32_t d = 0;
        for (int l = 0; l < 2; l++)
        {
            const uint32_t *p = a->layer[l][y], *q = b->layer[l][y];
            for (int i = 0; i < FLIP_WORDS; i += 4) d |= (p[i] ^ q[i]) | (p[i + 1] ^ q[i + 1]) | (p[i + 2] ^ q[i + 2]) | (p[i + 3] ^ q[i + 3]);
        }
        if (!d) continue;
        if (first < 0) first = y;
        last = y;
    }
    *y0 = first;
    *y1 = last + 1;
    return first >= 0;
}

// ---------------------------------------------------------------------------
// Small views. Every set pixel gives its share to the one or two columns and
// rows of the small picture it falls on.

enum { SMALL_W = 160, LEVELS = 9 };
static uint16_t sum[2][2][SMALL_W + 2];         // row, layer, column
static uint8_t col[FLIP_W], share_a[FLIP_W];    // its left column, and how much of the pixel lies there
static int cols_for;

// Weight makes thin lines heavier than they are (16 = as they are), but a
// pattern must not become solid: only what is all covered gets all the ink.
static int heavy(int level, int weight)
{
    const int k = level * 2 * weight, most = 160 + 12 * level;
    return k < most ? k : most;
}

static uint16_t mix3(uint16_t paper, uint16_t a, int ka, uint16_t b, int kb)
{
    uint16_t out = 0x8000;
    if (ka > 256) ka = 256;
    if (kb > 256 - ka) kb = 256 - ka;
    for (int s = 0; s < 15; s += 5)
    {
        const int p = paper >> s & 31, v = (p * (256 - ka - kb) + (a >> s & 31) * ka + (b >> s & 31) * kb + 128) >> 8;
        out |= v << s;
    }
    return out;
}

static void add_row(const uint32_t *row, uint32_t mask, int i, uint16_t *to, int weight, int rest, uint16_t *next, int w)
{
    for (uint32_t v = row[i] & mask; v; v &= v - 1)
    {
        const int x = i * 32 + __builtin_ctz(v), k = col[x], a = share_a[x], z = w - a;
        to[k] += a * weight;
        if (z) to[k + 1] += z * weight;
        if (!rest) continue;
        next[k] += a * rest;
        if (z) next[k + 1] += z * rest;
    }
}

void flip_small(const flip_bits_t *p, int look, int w, int h, int weight, uint16_t *out, int stride,
                int x0, int y0, int x1, int y1)
{
    if (w > SMALL_W || h > FLIP_H || w < 1 || h < 1) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    if (x0 >= x1 || y0 >= y1) return;
    if (cols_for != w)
    {
        cols_for = w;
        for (int x = 0; x < FLIP_W; x++)
        {
            const int at = x * w, left = FLIP_W - (at & (FLIP_W - 1));
            col[x] = at / FLIP_W;
            share_a[x] = left < w ? left : w;
        }
    }
    flip_colors_t c;
    flip_colors(look, &c);
    // Share of paper that is covered, in eighths, for both layers.
    uint16_t color[LEVELS * LEVELS];
    for (int a = 0; a < LEVELS; a++)
        for (int b = 0; b < LEVELS; b++) color[a * LEVELS + b] = mix3(c.paper, c.ink[0], heavy(a, weight), c.ink[1], heavy(b, weight));
    const uint32_t scale = ((uint32_t)(LEVELS - 1) << 20) / (FLIP_W * FLIP_H);
    // The rows and columns of the page that touch the part asked for.
    const int sx0 = x0 * FLIP_W / w, sx1 = (x1 * FLIP_W + w - 1) / w;
    int sy = y0 * FLIP_H / h;
    memset(sum, 0, sizeof(sum));
    int now = 0, y = sy * h / FLIP_H;
    for (; y < y1; sy++)
    {
        // Row sy covers sy * h .. sy * h + h of units; FLIP_H of them make a row of the picture.
        const int at = sy * h, left = (y + 1) * FLIP_H - at, here = left < h ? left : h;
        if (sy < FLIP_H)
        {
            const uint32_t *f = p->layer[0][sy], *r = p->layer[1][sy];
            uint16_t (*a)[SMALL_W + 2] = sum[now], (*n)[SMALL_W + 2] = sum[now ^ 1];
            for (int i = sx0 >> 5; i <= (sx1 - 1) >> 5 && i < FLIP_WORDS; i++)
            {
                if (!(f[i] | r[i])) continue;
                add_row(f, 0xffffffffu, i, a[0], here, h - here, n[0], w);
                add_row(r, ~f[i], i, a[1], here, h - here, n[1], w);
            }
        }
        if (left > h) continue;
        if (y >= y0)
        {
            uint16_t *o = out + y * stride + x0;
            const uint16_t *a = sum[now][0] + x0, *b = sum[now][1] + x0;
            for (int x = x0; x < x1; x++, a++, b++)
                *o++ = !(*a | *b) ? c.paper : color[((*a * scale + 0x80000) >> 20) * LEVELS + ((*b * scale + 0x80000) >> 20)];
        }
        memset(sum[now], 0, sizeof(sum[now]));
        now ^= 1;
        y++;
    }
}
