// Pens for sticker photos: a light line with a coloured edge, as on the
// photo booths, and stars that fall from the pen.
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "photo_page.h"
#include "icons.h"

typedef struct { uint16_t core, edge; } look_t;             // edge 0 = none
static const look_t looks[PENS] = {
    {RGB(255, 255, 255), RGB(250, 72, 142)}, {RGB(255, 255, 255), RGB(52, 142, 232)}, {RGB(255, 255, 255), RGB(146, 84, 214)},
    {RGB(255, 255, 255), RGB(222, 40, 54)}, {RGB(255, 255, 255), RGB(34, 158, 92)}, {RGB(255, 255, 255), RGB(246, 132, 24)},
    {RGB(255, 230, 92), RGB(116, 66, 28)}, {RGB(255, 140, 186), RGB(255, 255, 255)}, {RGB(52, 42, 48), RGB(255, 255, 255)},
    {RGB(255, 255, 255), 0}, {RGB(52, 42, 48), 0}};
static const uint8_t core_d[3] = {2, 3, 5}, edge_d[3] = {4, 5, 9};

// ---------------------------------------------------------------------------
// The line. Each step of a pixel lays the edge, then the last steps of the
// core again, so a crossing looks like a ribbon over a ribbon.

enum { BACK = 8 };
static struct {
    uint16_t core[25], edge[81];
    int cd, ed, again;
    int px, py, mx, my, points;     // Q4
    int16_t way[BACK][2];
    unsigned steps;
    bool on, wipe;
} line;

static void disc(uint16_t *px, int d, uint16_t c)
{
    for (int y = 0; y < d; y++)
        for (int x = 0; x < d; x++)
        {
            const int i = 2 * x + 1 - d, j = 2 * y + 1 - d;
            px[y * d + x] = i * i + j * j < d * d - 1 ? c : 0;
        }
}

static void step_to(int x, int y)
{
    int16_t *w = line.way[line.steps++ % BACK];
    w[0] = x >> 4; w[1] = y >> 4;
    if (line.ed) canvas_paste(&b->cv, line.edge, line.ed, line.ed, w[0] - line.ed / 2, w[1] - line.ed / 2, 1);
    int n = line.ed ? line.again : 1;
    if ((unsigned)n > line.steps) n = line.steps;
    for (int i = n; i > 0; i--)
    {
        const int16_t *q = line.way[(line.steps - i) % BACK];
        canvas_paste(&b->cv, line.core, line.cd, line.cd, q[0] - line.cd / 2, q[1] - line.cd / 2, 1);
    }
}

static int size_of(int v) { return v < 0 ? -v : v; }

// From the last middle to the next one, bent towards the point between.
static void curve(int cx, int cy, int x, int y)
{
    const int x0 = line.mx, y0 = line.my;
    int n = (size_of(cx - x0) + size_of(cy - y0) + size_of(x - cx) + size_of(y - cy)) / 9;
    if (n < 1) n = 1;
    if (n > 512) n = 512;
    int lx = x0 >> 4, ly = y0 >> 4;
    for (int i = 1; i <= n; i++)
    {
        const int u = n - i, k = n * n;
        const int qx = (u * u * x0 + 2 * u * i * cx + i * i * x) / k, qy = (u * u * y0 + 2 * u * i * cy + i * i * y) / k;
        if (qx >> 4 == lx && qy >> 4 == ly) continue;
        lx = qx >> 4; ly = qy >> 4;
        step_to(qx, qy);
    }
    line.mx = x; line.my = y;
}

void deco_pen_down(int pen, int size, int x, int y)
{
    line.wipe = pen == PEN_ERASER;
    line.on = true;
    if (line.wipe)
    {
        const pen_t p = {.ink = INK_ERASER, .size = 6 + size * 8, .seed = 1};
        canvas_pen_down(&b->cv, &p, x, y);
        return;
    }
    const look_t *l = &looks[pen];
    line.cd = l->edge ? core_d[size] : core_d[size] + 1;
    line.ed = l->edge ? edge_d[size] : 0;
    line.again = (line.cd + line.ed + 1) / 2;
    if (line.again > BACK) line.again = BACK;
    if (line.cd > 5) line.cd = 5;
    disc(line.core, line.cd, l->core);
    if (line.ed) disc(line.edge, line.ed, l->edge);
    line.steps = 0;
    line.points = 1;
    line.px = line.mx = x; line.py = line.my = y;
    canvas_begin(&b->cv);
    step_to(x, y);
}

void deco_pen_move(int x, int y)
{
    if (!line.on) return;
    if (line.wipe) { canvas_pen_move(&b->cv, x, y); return; }
    if (x == line.px && y == line.py) return;
    curve(line.px, line.py, (line.px + x) / 2, (line.py + y) / 2);
    line.px = x; line.py = y;
    line.points++;
}

void deco_pen_up(void)
{
    if (!line.on) return;
    line.on = false;
    if (line.wipe) { canvas_pen_up(&b->cv); return; }
    if (line.points > 1) curve(line.px, line.py, line.px, line.py);
    canvas_end(&b->cv);
}

// ---------------------------------------------------------------------------
// Stars from the pen

typedef struct { uint8_t w, h; const char *px; } bit_t;     // w white, a b two colours
static const bit_t bits[4][3] = {
    {{3, 3, ".a.awa.a."}, {5, 5, "..a....a..aawaa..a....a.."},
     {9, 9, "....a........a........b.......awa...aabwwwbaa...awa.......b........a........a...."}},
    {{3, 3, ".a.aaa.a."}, {5, 5, "..a..aawaa.aaa..aaa.a...a"},
     {9, 9, "....a.......aaa......awa..aaaawwaaa.aawwwaa...aaaaa...aaaaaaa..aaa.aaa..a.....a.."}},
    {{3, 3, "a.aaaa.a."}, {5, 5, ".a.a.awaaaaaaaa.aaa...a.."},
     {9, 8, ".aaa.aaa.awwaaaaaaawaaaaaaaaaaaaaaa.aaaaaaa...aaaaa.....aaa.......a....."}},
    {{3, 3, "aaaawaaaa"}, {5, 5, ".aaa.aw..aa...aa...a.aaa."},
     {7, 7, "..aaa...a...a.aww...aaw....aa.....a.a...a...aaa.."}},
};
static const uint16_t tints[3][4] = {
    {RGB(255, 222, 84), RGB(255, 246, 190), RGB(255, 190, 48), RGB(255, 255, 255)},
    {RGB(255, 110, 168), RGB(255, 188, 214), RGB(250, 72, 142), RGB(255, 255, 255)},
    {RGB(255, 222, 84), RGB(120, 206, 255), RGB(255, 128, 180), RGB(150, 232, 176)}};

static struct { int kind, size, x, y, left; uint32_t rnd; bool on; } fall;

static unsigned chance(void) { return (fall.rnd = fall.rnd * 1664525u + 1013904223u) >> 16; }

static void tint(uint16_t *px, const bit_t *t, int set, unsigned pick)
{
    const uint16_t a = tints[set][pick & 3], two = shade(a, 8);
    for (int i = 0; i < t->w * t->h; i++)
        px[i] = t->px[i] == 'a' ? a : t->px[i] == 'b' ? two : t->px[i] == 'w' ? RGB(255, 255, 255) : 0;
}

static void drop_one(int x, int y)
{
    // Small ones often, large ones now and then.
    const unsigned r = chance() % 8, wide = 6 + fall.size * 5;
    const int s = r < 4 ? 0 : r < 7 ? 1 : 2;
    const bit_t *t = &bits[fall.kind / 3][s];
    uint16_t px[81];
    tint(px, t, fall.kind % 3, chance());
    x += (int)(chance() % (2 * wide + 1)) - (int)wide;
    y += (int)(chance() % (2 * wide + 1)) - (int)wide;
    canvas_paste(&b->cv, px, t->w, t->h, x - t->w / 2, y - t->h / 2, 1);
}

void deco_sparkle_down(int kind, int size, int x, int y)
{
    fall.kind = kind; fall.size = size;
    fall.x = x; fall.y = y;
    fall.left = 0;
    fall.rnd ^= x * 31 + y * 7919 + cpuGetTiming();
    fall.on = canvas_begin(&b->cv);
    if (fall.on) { drop_one(x >> 4, y >> 4); drop_one(x >> 4, y >> 4); }
}

void deco_sparkle_move(int x, int y)
{
    if (!fall.on) return;
    const int dx = x - fall.x, dy = y - fall.y, far = size_of(dx) > size_of(dy) ? size_of(dx) : size_of(dy);
    if (!far) return;
    for (fall.left += far; fall.left >= 96; fall.left -= 96)
    {
        const int k = far - (fall.left - 96);
        drop_one((fall.x + dx * k / far) >> 4, (fall.y + dy * k / far) >> 4);
    }
    fall.x = x; fall.y = y;
}

void deco_sparkle_up(void) { if (fall.on) canvas_end(&b->cv); fall.on = false; }

// ---------------------------------------------------------------------------
// Text

uint16_t *deco_text(const char *text, int pen, int *w, int *h)
{
    const look_t *l = &looks[pen % PENS];
    int tw, th;
    uint16_t *t = text_pixels(text, FONT_16, l->core, &tw, &th);
    if (!t) return NULL;
    const int W = tw + 2, H = th + 2;
    uint16_t *px = calloc(W * H, 2);
    if (px)
    {
        for (int y = 0; l->edge && y < th; y++)
            for (int x = 0; x < tw; x++)
                if (t[y * tw + x] & 0x8000)
                    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) px[(y + j) * W + x + i] = l->edge;
        for (int y = 0; y < th; y++)
            for (int x = 0; x < tw; x++) if (t[y * tw + x] & 0x8000) px[(y + 1) * W + x + 1] = l->core;
        *w = W; *h = H;
    }
    free(t);
    return px;
}

// A corner is cut where two neighbours are alike and the others are not
// (the rule known as EPX and Scale3x).
uint16_t *deco_big(const uint16_t *px, int w, int h, int by)
{
    uint16_t *big = malloc((size_t)w * h * by * by * 2);
    if (!big) return NULL;
    #define AT(i, j) ((i) < 0 || (j) < 0 || (i) >= w || (j) >= h ? 0 : px[(j) * w + (i)])
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            const uint16_t c = px[y * w + x], u = AT(x, y - 1), n = AT(x, y + 1), l = AT(x - 1, y), r = AT(x + 1, y);
            uint16_t *o = big + (y * w * by + x) * by;
            for (int j = 0; j < by; j++) for (int i = 0; i < by; i++) o[j * w * by + i] = c;
            if (by < 2 || u == n || l == r) continue;
            const bool ul = l == u, ur = r == u, nl = l == n, nr = r == n;
            const int e = by - 1, row = w * by;
            if (ul) o[0] = u;
            if (ur) o[e] = u;
            if (nl) o[e * row] = n;
            if (nr) o[e * row + e] = n;
            if (by != 3) continue;
            const uint16_t a = AT(x - 1, y - 1), b2 = AT(x + 1, y - 1), d2 = AT(x - 1, y + 1), f = AT(x + 1, y + 1);
            if ((ul && c != b2) || (ur && c != a)) o[1] = u;
            if ((ul && c != d2) || (nl && c != a)) o[row] = l;
            if ((ur && c != f) || (nr && c != b2)) o[row + 2] = r;
            if ((nl && c != f) || (nr && c != d2)) o[2 * row + 1] = n;
        }
    #undef AT
    return big;
}

// ---------------------------------------------------------------------------
// Samples for choosing

void deco_pen_cell(int pen, int x, int y)
{
    if (pen == PEN_ERASER)
    {
        int w, h;
        icon_size(IC_T_ERASER, &w, &h);
        icon_draw(BOT, IC_T_ERASER, x + (27 - w) / 2, y + (27 - h) / 2, T->text);
        return;
    }
    // A short wave.
    static const uint8_t wave[17] = {17, 15, 13, 11, 10, 9, 10, 12, 14, 16, 17, 17, 16, 14, 12, 10, 9};
    uint16_t core[9], edge[25];
    const look_t *l = &looks[pen];
    const uint16_t soft = blend(T->panel, T->text, 90);
    disc(core, 3, l->core);
    disc(edge, 5, l->edge ? l->edge : pen == 9 ? soft : l->core);
    for (int i = 0; i < 17; i++) pixels_draw(BOT, edge, 5, 5, 5, x + 3 + i, y + wave[i] - 2);
    for (int i = 0; i < 17; i++) pixels_draw(BOT, core, 3, 3, 3, x + 4 + i, y + wave[i] - 1);
}

void deco_sparkle_cell(int kind, int x, int y)
{
    static const uint8_t at[5][3] = {{2, 4, 9}, {1, 16, 4}, {1, 5, 3}, {1, 17, 18}, {0, 12, 21}};
    // On a dark ground, as they look on a photo.
    rect(BOT, x + 2, y + 2, 23, 23, RGB(74, 66, 108));
    for (int i = 0; i < 5; i++)
    {
        const bit_t *t = &bits[kind / 3][at[i][0]];
        uint16_t px[81];
        tint(px, t, kind % 3, i);
        pixels_draw(BOT, px, t->w, t->w, t->h, x + at[i][1], y + at[i][2] - (at[i][0] == 2 ? 1 : 0));
    }
}
