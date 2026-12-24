#include <string.h>
#include "photo.h"
#include "sprites.h"

#define C(r, g, b) (0x8000 | (b) >> 3 << 10 | (g) >> 3 << 5 | (r) >> 3)

enum { TILE_HEARTS, TILE_STARS, TILE_CHECK, TILE_LINES, TILE_CHERRIES, TILE_NIGHT, TILE_CLOUDS, TILE_DAISIES, TILE_NOTES,
       TILE_KRAFT, TILE_PLAIN, TILE_PAWS, TILES };
enum { PIECE_HOLE, PIECE_RING, PIECE_TAPE1, PIECE_TAPE2, PIECE_POSTMARK, PIECE_EDGE, PIECES };
static const sprite_t tiles[TILES] = {
#include "photo_tiles.inc"
};
static const sprite_t pieces[PIECES] = {
#include "photo_pieces.inc"
};

enum { EDGE_NONE, EDGE_LINE, EDGE_PRINT, EDGE_SCALLOP, EDGE_PERF, EDGE_DOUBLE };
enum { P = 64, LAST = 255 };        // from P on: pieces
typedef struct { uint8_t what; int16_t x, y; } deco_t;
typedef struct {
    const char *ko, *en;
    uint8_t tile, edge;
    uint16_t paper, a, b, c, line;
    slot_t four, step, one;         // step: how far the next one is, in x and y
    deco_t on4[7], on1[7];
} frame_t;

#define STOP {LAST, 0, 0}
#define USUAL {15, 8, 108, 81}, {118, 87, 0, 0}, {24, 9, 208, 156}
static const frame_t frames[PHOTO_FRAMES] = {
    {"하트", "Hearts", TILE_HEARTS, EDGE_LINE, C(255, 200, 220), C(255, 168, 200), C(255, 236, 244), 0, C(224, 72, 128), USUAL,
     {{ST_STAR, 1, 0}, {ST_HEART, 230, 1}, {ST_HEART, 116, 80}, {ST_SHINE, 232, 166}, STOP},
     {{ST_STAR, 6, 1}, {ST_HEART, 222, 2}, {ST_HEART, 10, 152}, {ST_SHINE, 224, 154}, STOP}},
    {"별", "Stars", TILE_STARS, EDGE_LINE, C(120, 180, 240), C(255, 232, 120), C(255, 255, 255), C(214, 236, 255), C(40, 84, 170), USUAL,
     {{ST_STAR, 230, 0}, {ST_SHINE, 2, 72}, {ST_STAR, 115, 78}, {ST_SHINE, 230, 100}, {ST_STAR, 1, 164}, STOP},
     {{ST_STAR, 226, 0}, {ST_SHINE, 6, 6}, {ST_SHINE, 228, 90}, {ST_STAR, 8, 150}, STOP}},
    {"체크", "Check", TILE_CHECK, EDGE_PRINT, C(255, 250, 244), C(232, 84, 92), C(252, 212, 212), 0, C(150, 40, 52), USUAL,
     {{ST_RIBBON, 114, 81}, {ST_BERRY, 1, 0}, {ST_BERRY, 231, 164}, STOP},
     {{ST_RIBBON, 113, 0}, {ST_BERRY, 8, 146}, {ST_BERRY, 224, 146}, STOP}},
    {"필름", "Film", TILE_PLAIN, EDGE_NONE, C(26, 24, 30), C(240, 238, 228), 0, 0, C(70, 66, 74), USUAL, {STOP}, {STOP}},
    {"공책", "Notebook", TILE_LINES, EDGE_PRINT, C(255, 253, 244), C(176, 208, 236), 0, 0, C(170, 170, 176),
     {22, 17, 104, 78}, {112, 84, 0, 0}, {28, 18, 200, 150},
     {{P + PIECE_TAPE1, 57, 12}, {P + PIECE_TAPE2, 169, 12}, {P + PIECE_TAPE2, 57, 95}, {P + PIECE_TAPE1, 169, 95},
      {ST_GOOD, 202, 138}, STOP},
     {{P + PIECE_TAPE1, 22, 14}, {P + PIECE_TAPE2, 200, 14}, {ST_GOOD, 198, 134}, STOP}},
    {"체리", "Cherry", TILE_CHERRIES, EDGE_SCALLOP, C(255, 244, 220), C(226, 60, 72), C(255, 190, 196), C(92, 160, 84), C(226, 60, 72), USUAL,
     {{ST_CHERRY, 0, 0}, {ST_CHERRY, 230, 164}, {ST_CHERRY, 115, 78}, STOP},
     {{ST_CHERRY, 6, 2}, {ST_CHERRY, 224, 146}, STOP}},
    {"밤", "Night", TILE_NIGHT, EDGE_LINE, C(36, 40, 92), C(255, 236, 150), C(150, 170, 230), C(255, 250, 220), C(16, 18, 48), USUAL,
     {{ST_MOON, 229, 1}, {ST_STAR, 1, 76}, {ST_STAR, 116, 76}, {ST_BUS, 112, 168}, STOP},
     {{ST_MOON, 218, 3}, {ST_STAR, 6, 6}, {ST_BUS, 112, 163}, STOP}},
    {"구름", "Clouds", TILE_CLOUDS, EDGE_LINE, C(150, 208, 246), C(255, 255, 255), C(208, 232, 250), 0, C(70, 130, 200), USUAL,
     {{ST_SUN2, 1, 0}, {ST_CLOUD2, 226, 76}, {ST_CLOUD2, 113, 82}, {ST_CLOUD2, 0, 168}, STOP},
     {{ST_SUN2, 5, 2}, {ST_CLOUD2, 220, 60}, {ST_CLOUD2, 6, 150}, STOP}},
    {"데이지", "Daisy", TILE_DAISIES, EDGE_SCALLOP, C(172, 226, 200), C(255, 255, 255), C(252, 206, 70), C(92, 176, 130), C(70, 150, 110), USUAL,
     {{ST_FLOWER, 1, 1}, {ST_CLOVER, 231, 76}, {ST_CHICK, 115, 78}, {ST_FLOWER, 229, 165}, {ST_CLOVER, 2, 82}, STOP},
     {{ST_FLOWER, 8, 4}, {ST_CLOVER, 226, 6}, {ST_CHICK, 10, 148}, {ST_FLOWER, 224, 148}, STOP}},
    {"음악", "Music", TILE_NOTES, EDGE_LINE, C(190, 168, 232), C(255, 255, 255), C(112, 82, 176), C(230, 216, 250), C(84, 58, 148), USUAL,
     {{ST_CASS, 112, 81}, {ST_NOTE2, 230, 1}, {ST_PHONES, 0, 0}, {ST_NOTE2, 1, 164}, STOP},
     {{ST_PHONES, 6, 0}, {ST_NOTE2, 224, 4}, {ST_CASS, 112, 163}, STOP}},
    {"고양이", "Cat", TILE_PAWS, EDGE_DOUBLE, C(255, 236, 184), 0, C(246, 200, 128), 0, C(150, 98, 52), USUAL,
     {{ST_CAT, 113, 77}, {ST_PAW, 1, 1}, {ST_PAW, 231, 169}, STOP},
     {{ST_CAT, 114, 160}, {ST_PAW, 8, 6}, {ST_PAW, 224, 152}, STOP}},
    {"우표", "Postage", TILE_KRAFT, EDGE_PERF, C(214, 184, 140), C(196, 164, 120), C(230, 204, 164), 0, C(255, 252, 244),
     {18, 10, 104, 78}, {116, 90, 0, 0}, {30, 13, 196, 147},
     {{P + PIECE_POSTMARK, 97, 76}, STOP}, {{P + PIECE_POSTMARK, 184, 134}, STOP}},
};

static const frame_t *of(int frame) { return &frames[(unsigned)frame < PHOTO_FRAMES ? frame : 0]; }
const char *photo_frame_name(int frame, bool english) { return english ? of(frame)->en : of(frame)->ko; }

int photo_slots(int frame, bool four, slot_t out[4])
{
    const frame_t *f = of(frame);
    if (!four) { out[0] = f->one; return 1; }
    for (int i = 0; i < 4; i++)
        out[i] = (slot_t){f->four.x + (i & 1) * f->step.x, f->four.y + (i >> 1) * f->step.y, f->four.w, f->four.h};
    return 4;
}

static uint16_t color(const frame_t *f, char c)
{
    return c == '.' ? 0 : c == 'a' ? f->a : c == 'b' ? f->b : c == 'c' ? f->c : sprite_color(c);
}

static void dot(uint16_t *px, int x, int y, uint16_t c)
{
    if ((unsigned)x < PHOTO_W && (unsigned)y < PHOTO_H) px[y * PHOTO_W + x] = c;
}

static void box(uint16_t *px, int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) dot(px, i, j, c);
}

static void sprite(uint16_t *px, const frame_t *f, const sprite_t *s, int x, int y)
{
    const char *p = s->px;
    for (int j = 0; j < s->h; j++) for (int i = 0; i < s->w; i++, p++) if (*p != '.') dot(px, x + i, y + j, color(f, *p));
}

static void paper(uint16_t *px, int stride, int w, int h, const frame_t *f)
{
    const sprite_t *t = &tiles[f->tile];
    for (int y = 0; y < h; y++)
    {
        const char *row = t->px + y % t->h * t->w;
        for (int x = 0, i = 0; x < w; x++)
        {
            const uint16_t c = color(f, row[i]);
            px[y * stride + x] = c ? c : f->paper;
            if (++i == t->w) i = 0;
        }
    }
}

static uint16_t darker(uint16_t c) { return 0x8000 | ((c >> 2 & 0x1ce7) + (c >> 1 & 0x3def)); }

static void edge(uint16_t *px, const frame_t *f, const slot_t *s)
{
    const int x = s->x, y = s->y, w = s->w, h = s->h;
    const uint16_t white = C(255, 255, 255);
    switch (f->edge)
    {
    case EDGE_LINE:         // white with a thin line around, its corners off
        box(px, x - 2, y - 3, w + 4, h + 6, f->line);
        box(px, x - 3, y - 2, w + 6, h + 4, f->line);
        box(px, x - 2, y - 2, w + 4, h + 4, white);
        break;
    case EDGE_PRINT:        // a print lying on the paper
        for (int j = y - 1; j < y + h + 5; j++)
            for (int i = x - 1; i < x + w + 5; i++)
                if ((unsigned)i < PHOTO_W && (unsigned)j < PHOTO_H) dot(px, i, j, darker(px[j * PHOTO_W + i]));
        box(px, x - 3, y - 3, w + 6, h + 6, white);
        break;
    case EDGE_DOUBLE:
        box(px, x - 4, y - 4, w + 8, h + 8, f->line);
        box(px, x - 3, y - 3, w + 6, h + 6, f->paper);
        box(px, x - 1, y - 1, w + 2, h + 2, f->line);
        break;
    case EDGE_SCALLOP:      // lace: a row of small half circles
        for (int k = 0; k < 2; k++)
        {
            const uint16_t c = k ? white : f->line;
            for (int i = 0; i * 6 < w; i++)
                for (int j = -3 - !k; j <= 0; j++)
                {
                    const int r = -j == 4 ? 1 : -j == 3 ? k ? 1 : 2 : k ? 2 : 3, at = x + 3 + i * 6;
                    box(px, at - r, y + j, 2 * r, 1, c);
                    box(px, at - r, y + h - 1 - j, 2 * r, 1, c);
                }
            for (int i = 0; i * 6 < h; i++)
                for (int j = -3 - !k; j <= 0; j++)
                {
                    const int r = -j == 4 ? 1 : -j == 3 ? k ? 1 : 2 : k ? 2 : 3, at = y + 3 + i * 6;
                    box(px, x + j, at - r, 1, 2 * r, c);
                    box(px, x + w - 1 - j, at - r, 1, 2 * r, c);
                }
        }
        break;
    case EDGE_PERF:         // a stamp: bites of the paper all around
        for (int j = y - 5; j < y + h + 6; j++)
            for (int i = x - 5; i < x + w + 6; i++)
                if ((i > x + w + 4 || j > y + h + 4) && (unsigned)i < PHOTO_W && (unsigned)j < PHOTO_H)
                    dot(px, i, j, darker(px[j * PHOTO_W + i]));
        for (int j = -5; j < h + 5; j++)
            for (int i = -5; i < w + 5; i++)
            {
                const int e = i < -3 ? -3 - i : i > w + 2 ? i - w - 2 : 0, g = j < -3 ? -3 - j : j > h + 2 ? j - h - 2 : 0;
                const int a = (i + 5) % 6, b = (j + 5) % 6;
                if ((g && (a < 3 - (g < 2) * 2)) || (e && (b < 3 - (e < 2) * 2))) continue;
                dot(px, x + i, y + j, f->line);
            }
        break;
    }
}

void photo_frame(uint16_t *px, int frame, bool four)
{
    const frame_t *f = of(frame);
    slot_t s[4];
    const int n = photo_slots(frame, four, s);
    paper(px, PHOTO_W, PHOTO_W, PHOTO_H, f);
    if (frame == 3)
    {
        for (int y = 3; y < PHOTO_H; y += 16)
        {
            sprite(px, f, &pieces[PIECE_HOLE], 3, y);
            sprite(px, f, &pieces[PIECE_HOLE], PHOTO_W - 11, y);
        }
        sprite(px, f, &pieces[PIECE_EDGE], 84, four ? 181 : 174);
    }
    if (frame == 4)
    {
        // The margin and the wire.
        box(px, 14, 0, 1, PHOTO_H, C(240, 130, 140));
        for (int x = 6; x < PHOTO_W; x += 12) sprite(px, f, &pieces[PIECE_RING], x, 0);
    }
    for (int i = 0; i < n; i++)
    {
        edge(px, f, &s[i]);
        box(px, s[i].x, s[i].y, s[i].w, s[i].h, C(214, 216, 222));
    }
}

void photo_deco(uint16_t *px, int frame, bool four)
{
    const frame_t *f = of(frame);
    for (const deco_t *d = four ? f->on4 : f->on1; d->what != LAST; d++)
        sprite(px, f, d->what >= P ? &pieces[d->what - P] : &stamps[d->what], d->x, d->y);
}

void photo_swatch(uint16_t *px, int stride, int frame)
{
    enum { W = 27, H = 25 };
    const frame_t *f = of(frame);
    paper(px, stride, W, H, f);
    if (frame == 3) for (int y = 2; y < H; y += 6) for (int x = 1; x < W; x += W - 5)
        for (int k = 0; k < 9; k++) px[(y + k / 3) * stride + x + k % 3] = f->a;
    // Two small pictures.
    for (int k = 0; k < 2; k++)
        for (int y = 0; y < 9; y++)
            for (int x = 0; x < 15; x++)
            {
                const bool rim = !x || !y || x == 14 || y == 8;
                px[(3 + k * 11 + y) * stride + 6 + x] = rim ? f->edge == EDGE_NONE || f->edge == EDGE_DOUBLE ? f->line : C(255, 255, 255) :
                                                       y < 5 ? C(150, 206, 246) : C(110, 186, 120);
            }
}

// ---------------------------------------------------------------------------
// Films

typedef struct { uint8_t at[5]; } bend_t;       // the curve at 0, 1/4, 1/2, 3/4 and 1

void film_make(film_t *f, int film)
{
    // How much of its own colour stays, of 256, and the curves.
    static const struct { int own; bend_t c[3]; } kinds[PHOTO_FILMS] = {
        {256, {{{0, 64, 128, 191, 255}}, {{0, 64, 128, 191, 255}}, {{0, 64, 128, 191, 255}}}},
        {0, {{{4, 52, 130, 204, 252}}, {{4, 52, 130, 204, 252}}, {{8, 56, 130, 202, 248}}}},
        {24, {{{44, 104, 168, 220, 254}}, {{26, 76, 136, 192, 238}}, {{16, 50, 98, 150, 204}}}},
        {90, {{{6, 40, 100, 172, 240}}, {{14, 62, 128, 194, 248}}, {{52, 112, 170, 218, 255}}}},
        {176, {{{46, 98, 154, 206, 246}}, {{44, 88, 142, 194, 236}}, {{62, 96, 136, 178, 214}}}},
    };
    const int own = kinds[film].own, all = 256 - own;
    // Luminance 77 150 29 of 256; the three of a sum never pass 1023.
    for (int i = 0; i < 256; i++)
    {
        const uint32_t v = i * 1027 >> 8;       // 0..1023
        const uint32_t r = v * 77 * all >> 16, g = v * 150 * all >> 16, b = v * 29 * all >> 16, k = v * own >> 8;
        f->r[i] = (r + k) << 20 | r << 10 | r;
        f->g[i] = g << 20 | (g + k) << 10 | g;
        f->b[i] = b << 20 | b << 10 | (b + k);
    }
    for (int c = 0; c < 3; c++)
        for (int i = 0; i < 1024; i++)
        {
            // Through the five points without corners.
            const uint8_t *p = kinds[film].c[c].at;
            const int s = i >> 8, t = i & 255;
            const int p1 = p[s], p2 = p[s + 1], p0 = s ? p[s - 1] : 2 * p1 - p2, p3 = s < 3 ? p[s + 2] : 2 * p2 - p1;
            const int a = 2 * p1, b = p2 - p0, d = 2 * p0 - 5 * p1 + 4 * p2 - p3, e = 3 * p1 - p0 - 3 * p2 + p3;
            const int v = (a + ((b + ((d + (e * t >> 8)) * t >> 8)) * t >> 8) + 1) >> 1;
            f->curve[c][i] = film == FILM_NONE ? i >> 2 : v < 0 ? 0 : v > 255 ? 255 : v;
        }
}

// ---------------------------------------------------------------------------
// Smaller, by the average of what each pixel covers

typedef struct {
    uint32_t *sum;          // dw * 3, of the pixels above
    uint32_t *line;         // dw * 3, of this row
    uint8_t *px;            // dw * 3, a finished row
    int sw, sh, dw, dh;
    int row, left;          // finished rows; units of height still missing
    void (*out)(void *to, int row, const uint8_t *rgb);
    void *to;
} small_t;

static void small_open(small_t *m, void *work, int sw, int sh, int dw, int dh)
{
    m->sum = work;
    m->line = m->sum + dw * 3;
    m->px = (uint8_t *)(m->line + dw * 3);
    m->sw = sw; m->sh = sh; m->dw = dw; m->dh = dh;
    m->row = 0;
    m->left = sh;
    memset(m->sum, 0, dw * 3 * 4);
}

static void small_row(small_t *m, const uint8_t *in)
{
    // A pixel is dw units wide, a finished one sw.
    uint32_t *o = m->line, r = 0, g = 0, b = 0;
    int need = m->sw;
    for (int x = 0; x < m->sw; x++, in += 3)
    {
        int k = m->dw;
        while (k >= need)
        {
            o[0] = r + in[0] * need; o[1] = g + in[1] * need; o[2] = b + in[2] * need;
            o += 3;
            r = g = b = 0;
            k -= need;
            need = m->sw;
        }
        if (k) { r += in[0] * k; g += in[1] * k; b += in[2] * k; need -= k; }
    }
    const int n = m->dw * 3;
    int k = m->dh;
    while (k >= m->left && m->row < m->dh)
    {
        uint8_t *px = m->px;
        const uint32_t area = (uint32_t)m->sw * m->sh, inv = 0xffffffffu / area + (area > 1);
        for (int i = 0; i < n; i++)
        {
            const uint32_t v = m->sum[i] + m->line[i] * m->left;
            const uint32_t q = ((uint64_t)(v + (area >> 1)) * inv) >> 32;
            px[i] = q > 255 ? 255 : q;
        }
        m->out(m->to, m->row++, px);
        memset(m->sum, 0, n * 4);
        k -= m->left;
        m->left = m->sh;
    }
    if (k > 0 && m->row < m->dh)
    {
        for (int i = 0; i < n; i++) m->sum[i] += m->line[i] * k;
        m->left -= k;
    }
}

typedef struct { uint16_t *px; const film_t *f; int x, y, w, stride; } put_t;
static void put_row(void *to, int row, const uint8_t *p)
{
    const put_t *t = to;
    static const uint8_t grid[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}};   // 0..7: under one step of 5 bits
    const uint8_t *d = grid[row & 3];
    uint16_t *o = t->px + (t->y + row) * t->stride + t->x;
    for (int x = 0; x < t->w; x++, p += 3)
    {
        const uint32_t v = t->f->r[p[0]] + t->f->g[p[1]] + t->f->b[p[2]];
        int r = t->f->curve[0][v >> 20], g = t->f->curve[1][v >> 10 & 1023], b = t->f->curve[2][v & 1023];
        const int k = d[x & 3];
        r -= r >> 5; g -= g >> 5; b -= b >> 5;      // room for the pattern below white
        o[x] = 0x8000 | (b + k) >> 3 << 10 | (g + k) >> 3 << 5 | (r + k) >> 3;
    }
}

void photo_put(uint16_t *sheet, const slot_t *s, const uint8_t *rgb, const film_t *f, void *work)
{
    put_t to = {sheet, f, s->x, s->y, s->w, PHOTO_W};
    small_t m;
    small_open(&m, work, PHOTO_W, PHOTO_H, s->w, s->h);
    m.out = put_row;
    m.to = &to;
    for (int y = 0; y < PHOTO_H; y++) small_row(&m, rgb + y * PHOTO_W * 3);
}

static void keep_row(void *to, int row, const uint8_t *p) { memcpy((uint8_t *)to + row * PHOTO_W * 3, p, PHOTO_W * 3); }

// The part of w x h that is 4:3.
static void middle(int w, int h, int *x, int *y, int *cw, int *ch)
{
    *cw = w; *ch = h;
    if (w * 3 > h * 4) *cw = h * 4 / 3; else *ch = w * 3 / 4;
    if (*cw < 1) *cw = 1;
    if (*ch < 1) *ch = 1;
    *x = (w - *cw) / 2;
    *y = (h - *ch) / 2;
}

static int byte(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// Y U Y V to 8 bits a colour; n is even.
static void yuv_row(uint8_t *o, const uint8_t *p, int n)
{
    for (int x = 0; x < n; x += 2, p += 4, o += 6)
    {
        const int u = p[1] - 128, v = p[3] - 128;
        const int r = 359 * v >> 8, g = (88 * u + 183 * v) >> 8, b = 454 * u >> 8;
        o[0] = byte(p[0] + r); o[1] = byte(p[0] - g); o[2] = byte(p[0] + b);
        o[3] = byte(p[2] + r); o[4] = byte(p[2] - g); o[5] = byte(p[2] + b);
    }
}

void photo_from_yuv(uint8_t *rgb, const uint8_t *yuv, int w, int h, void *work, void (*pump)(void))
{
    uint8_t *row = (uint8_t *)work + SMALL_WORK(256);
    small_t m;
    small_open(&m, work, w, h, PHOTO_W, PHOTO_H);
    m.out = keep_row;
    m.to = rgb;
    for (int y = 0; y < h; y++)
    {
        yuv_row(row, yuv + y * w * 2, w);
        small_row(&m, row);
        if (pump && !(y & 31)) pump();
    }
}

void photo_shape(int sw, int sh, int w, int h, slot_t *s)
{
    int cw = sw, ch = sh;
    if (cw * h > ch * w) cw = ch * w / h; else ch = cw * h / w;
    cw &= ~1;
    if (cw < 2) cw = 2;
    if (ch < 1) ch = 1;
    *s = (slot_t){(sw - cw) / 2 & ~1, (sh - ch) / 2, cw, ch};
}

typedef struct { small_t m; put_t to; const uint8_t *yuv; uint8_t *row; int sw, y; slot_t from; } cut_t;
enum { CUT_AT = SMALL_WORK(PHOTO_CUT_W) + PHOTO_CUT_W * 3 };
_Static_assert(CUT_AT % 8 == 0 && CUT_AT + sizeof(cut_t) <= PHOTO_CUT_WORK, "the state lies behind the rows");

void photo_cut_open(void *work, uint16_t *out, int w, int h, const uint8_t *yuv, int sw, const slot_t *from, const film_t *f)
{
    cut_t *c = (cut_t *)((uint8_t *)work + CUT_AT);
    *c = (cut_t){.to = {out, f, 0, 0, w, w}, .yuv = yuv, .row = (uint8_t *)work + SMALL_WORK(PHOTO_CUT_W), .sw = sw, .from = *from};
    small_open(&c->m, work, from->w, from->h, w, h);
    c->m.out = put_row;
    c->m.to = &c->to;
}

bool photo_cut_rows(void *work, int rows)
{
    cut_t *c = (cut_t *)((uint8_t *)work + CUT_AT);
    for (; rows > 0 && c->y < c->from.h; rows--, c->y++)
    {
        yuv_row(c->row, c->yuv + ((c->from.y + c->y) * c->sw + c->from.x) * 2, c->from.w);
        small_row(&c->m, c->row);
    }
    return c->y >= c->from.h;
}

void photo_cut(uint16_t *out, int w, int h, const uint8_t *yuv, int sw, const slot_t *from, const film_t *f, void *work, void (*pump)(void))
{
    photo_cut_open(work, out, w, h, yuv, sw, from, f);
    while (!photo_cut_rows(work, 32)) if (pump) pump();
}

void photo_to_yuv(uint8_t *yuv, const uint16_t *px, int n)
{
    for (int i = 0; i < n; i += 2, px += 2, yuv += 4)
    {
        int c[2][3];
        for (int k = 0; k < 2; k++)
            for (int j = 0; j < 3; j++) { const int v = px[k] >> (j * 5) & 31; c[k][j] = v << 3 | v >> 2; }
        const int r = (c[0][0] + c[1][0]) >> 1, g = (c[0][1] + c[1][1]) >> 1, b = (c[0][2] + c[1][2]) >> 1;
        yuv[0] = (77 * c[0][0] + 150 * c[0][1] + 29 * c[0][2]) >> 8;
        yuv[2] = (77 * c[1][0] + 150 * c[1][1] + 29 * c[1][2]) >> 8;
        yuv[1] = 128 + ((-43 * r - 85 * g + 128 * b) >> 8);
        yuv[3] = 128 + ((128 * r - 107 * g - 21 * b) >> 8);
    }
}

void photo_film(uint8_t *yuv, int w, int h, const film_t *f, void (*pump)(void))
{
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x += 2, yuv += 4)
        {
            uint8_t c[6];
            yuv_row(c, yuv, 2);
            for (int k = 0; k < 6; k += 3)
            {
                const uint32_t v = f->r[c[k]] + f->g[c[k + 1]] + f->b[c[k + 2]];
                c[k] = f->curve[0][v >> 20]; c[k + 1] = f->curve[1][v >> 10 & 1023]; c[k + 2] = f->curve[2][v & 1023];
            }
            const int r = (c[0] + c[3]) >> 1, g = (c[1] + c[4]) >> 1, b = (c[2] + c[5]) >> 1;
            yuv[0] = (77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8;
            yuv[2] = (77 * c[3] + 150 * c[4] + 29 * c[5]) >> 8;
            yuv[1] = 128 + ((-43 * r - 85 * g + 128 * b) >> 8);
            yuv[3] = 128 + ((128 * r - 107 * g - 21 * b) >> 8);
        }
        if (pump && !(y & 15)) pump();
    }
}

// Steps to the pixel on the right and to the one below in the turned picture,
// which is a x b. Returns where its first pixel is.
static int turned(int w, int h, int turn, bool mirror, int *a, int *b, int *dx, int *dy)
{
    *a = turn & 1 ? h : w; *b = turn & 1 ? w : h;
    *dx = turn & 1 ? -w : 1; *dy = turn & 1 ? 1 : w;
    if (turn & 2) { *dx = -*dx; *dy = -*dy; }
    if (mirror) { if (turn & 1) *dy = -*dy; else *dx = -*dx; }
    return (*dx < 0 ? (*a - 1) * -*dx : 0) + (*dy < 0 ? (*b - 1) * -*dy : 0);
}

void photo_fit(uint16_t *out, int w, int h, const uint8_t *rgb, int sw, int sh, int turn, bool mirror, const film_t *f, void *work, void (*pump)(void))
{
    uint8_t *row = (uint8_t *)work + SMALL_WORK(256);
    int a, b, dx, dy;
    slot_t s;
    rgb += turned(sw, sh, turn, mirror, &a, &b, &dx, &dy) * 3;
    photo_shape(a, b, w, h, &s);
    put_t to = {out, f, 0, 0, w, w};
    small_t m;
    small_open(&m, work, s.w, s.h, w, h);
    m.out = put_row;
    m.to = &to;
    for (int y = 0; y < s.h; y++)
    {
        const uint8_t *p = rgb + ((s.y + y) * dy + s.x * dx) * 3;
        for (int x = 0; x < s.w; x++, p += dx * 3) { row[x * 3] = p[0]; row[x * 3 + 1] = p[1]; row[x * 3 + 2] = p[2]; }
        small_row(&m, row);
        if (pump && !(y & 31)) pump();
    }
}

void photo_from_pixels(uint8_t *rgb, const uint16_t *px, int w, int h, int turn, bool mirror, void *work, void (*pump)(void))
{
    uint8_t *row = (uint8_t *)work + SMALL_WORK(256);
    int a, b, dx, dy, x0, y0, cw, ch;
    px += turned(w, h, turn, mirror, &a, &b, &dx, &dy);
    middle(a, b, &x0, &y0, &cw, &ch);
    small_t m;
    small_open(&m, work, cw, ch, PHOTO_W, PHOTO_H);
    m.out = keep_row;
    m.to = rgb;
    for (int y = 0; y < ch; y++)
    {
        const uint16_t *p = px + (y0 + y) * dy + x0 * dx;
        for (int x = 0; x < cw; x++, p += dx)
        {
            const int c = *p, r = c & 31, g = c >> 5 & 31, b5 = c >> 10 & 31;
            row[x * 3] = r << 3 | r >> 2; row[x * 3 + 1] = g << 3 | g >> 2; row[x * 3 + 2] = b5 << 3 | b5 >> 2;
        }
        small_row(&m, row);
        if (pump && !(y & 31)) pump();
    }
}

void photo_live(uint16_t *out, const uint16_t *in, const film_t *f, bool mirror)
{
    // Three of four: 1, 2 + 3 mixed, 4, which keeps thin lines.
    for (int y = 0; y < 144; y++)
    {
        const uint16_t *p = in + (y / 3 * 4 + (y % 3 == 2 ? 3 : y % 3)) * 256;
        uint16_t *o = mirror ? out + 191 : out;
        const int d = mirror ? -1 : 1;
        for (int x = 0; x < 64; x++, p += 4)
        {
            uint32_t c[3] = {p[0], ((p[1] & 0x7bde) + (p[2] & 0x7bde)) >> 1, p[3]};
            for (int i = 0; i < 3; i++, o += d)
            {
                if (f)
                {
                    const uint32_t v = f->r[(c[i] & 31) << 3] + f->g[(c[i] >> 5 & 31) << 3] + f->b[(c[i] >> 10 & 31) << 3];
                    c[i] = f->curve[2][v & 1023] >> 3 << 10 | f->curve[1][v >> 10 & 1023] >> 3 << 5 | f->curve[0][v >> 20] >> 3;
                }
                *o = 0x8000 | c[i];
            }
        }
        out += 192;
    }
}

void photo_small(uint16_t *out, const uint8_t *rgb, const film_t *f)
{
    for (int y = 0; y < 144; y++)
    {
        const uint8_t *p = rgb + (y / 3 * 4 + (y % 3 == 2 ? 3 : y % 3)) * 768;
        for (int x = 0; x < 192; x += 3, p += 12)
            for (int i = 0; i < 3; i++)
            {
                const uint8_t *q = p + (i == 2 ? 9 : i * 3), *n = i == 1 ? q + 3 : q;
                const uint32_t v = f->r[(q[0] + n[0]) >> 1] + f->g[(q[1] + n[1]) >> 1] + f->b[(q[2] + n[2]) >> 1];
                *out++ = 0x8000 | f->curve[2][v & 1023] >> 3 << 10 | f->curve[1][v >> 10 & 1023] >> 3 << 5 | f->curve[0][v >> 20] >> 3;
            }
    }
}

static inline int light(uint32_t c) { return ((c & 31) * 77 + (c >> 5 & 31) * 150 + (c >> 10 & 31) * 29) * 33 >> 10; }

void photo_range(const uint16_t *view, uint8_t range[2])
{
    uint16_t many[64] = {0};
    for (int y = 0; y < 192; y += 4) for (int x = 0; x < 256; x += 4) many[light(view[y * 256 + x]) >> 2]++;
    int lo = 0, hi = 63;
    for (int n = many[0]; n < 100 && lo < 40; n += many[++lo]) {}
    for (int n = many[63]; n < 100 && hi > 24; n += many[--hi]) {}
    // A view without contrast stays pale instead of turning into noise.
    if (hi - lo < 16) { lo = lo > 47 ? 47 : lo; hi = lo + 16; }
    range[0] = lo * 4;
    range[1] = hi * 4 + 3;
}

void photo_dots(uint32_t (*rows)[8], const uint16_t *view, const uint8_t range[2], void *work)
{
    // A pattern of four rows and columns, which also packs well (flip.c).
    static const uint8_t grid[4][4] = {{8, 136, 40, 168}, {200, 72, 232, 104}, {56, 184, 24, 152}, {248, 120, 216, 88}};
    uint8_t *line[3] = {work, (uint8_t *)work + 256, (uint8_t *)work + 512};
    const int lo = range[0], k = 65280 / (range[1] - lo);
    for (int x = 0; x < 256; x++) line[0][x] = line[1][x] = light(view[x]);
    for (int y = 0; y < 192; y++, view += 256)
    {
        const uint8_t *u = line[0], *c = line[1], *d = c;
        if (y < 191)
        {
            for (int x = 0; x < 256; x++) line[2][x] = light(view[256 + x]);
            d = line[2];
        }
        const uint8_t *g = grid[y & 3];
        for (int i = 0; i < 8; i++)
        {
            uint32_t w = 0;
            for (int j = 0; j < 32; j++)
            {
                // Edges a little stronger: one ink loses them first.
                const int x = i * 32 + j, a = c[x], around = c[x ? x - 1 : 0] + c[x < 255 ? x + 1 : 255] + u[x] + d[x];
                const int v = ((a + ((4 * a - around) * 3 >> 3) - lo) * k) >> 8;
                if (v < g[j & 3]) w |= 1u << j;
            }
            rows[y][i] = w;
        }
        uint8_t *was = line[0];
        line[0] = line[1]; line[1] = line[2]; line[2] = was;
    }
}
