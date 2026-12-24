#include "canvas.h"
#include <stdlib.h>
#include <string.h>

#define C15(r, g, b) ((uint16_t)(0x8000 | ((b) >> 3) << 10 | ((g) >> 3) << 5 | (r) >> 3))
enum { STACK = 2048, GRAIN = 64, TILE_BYTES = 4 + 2 + CV_TILE * CV_TILE * 2 };

#define LOG(c, ...) do { if ((c)->log) (c)->log((c)->log_ctx, c, &(canvas_step_t){__VA_ARGS__}); } while (0)

// ---------------------------------------------------------------------------
// Paper

uint16_t canvas_paper_at(int paper, int x, int y)
{
    switch (paper)
    {
    case PAPER_CREAM: return C15(255, 247, 225);
    case PAPER_LINED: return x == 24 ? C15(246, 150, 160) : y % 18 == 17 ? C15(176, 205, 232) : C15(255, 253, 244);
    case PAPER_GRID: return x % 12 == 11 || y % 12 == 11 ? C15(200, 224, 214) : C15(255, 255, 250);
    case PAPER_KRAFT:
    {
        // Short fibres, always in the same places.
        uint32_t v = (uint32_t)(x * 7 + (y >> 1) * 193) * 2654435761u >> 24;
        return v < 9 ? C15(186, 146, 98) : v > 247 ? C15(222, 188, 140) : C15(208, 170, 120);
    }
    case PAPER_BLACK: return C15(24, 24, 32);
    case PAPER_BOARD: return C15(32, 78, 62);
    case PAPER_CLEAR: return 0x7fff;    // what lies below shows
    default: return 0xffff;
    }
}

// ---------------------------------------------------------------------------
// Picture

static void dirty(canvas_t *c, int x0, int y0, int x1, int y1)
{
    if (x0 < c->x0) c->x0 = x0;
    if (y0 < c->y0) c->y0 = y0;
    if (x1 > c->x1) c->x1 = x1;
    if (y1 > c->y1) c->y1 = y1;
}

bool canvas_take_dirty(canvas_t *c, int *x, int *y, int *w, int *h)
{
    if (c->x1 <= c->x0) return false;
    *x = c->x0; *y = c->y0;
    *w = c->x1 - c->x0; *h = c->y1 - c->y0;
    c->x0 = c->y0 = 0x7fff;
    c->x1 = c->y1 = 0;
    return true;
}

static bool cut(const canvas_t *c, int *x, int *y, int *w, int *h)
{
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*w > c->w - *x) *w = c->w - *x;
    if (*h > c->h - *y) *h = c->h - *y;
    return *w > 0 && *h > 0;
}

void canvas_flatten(canvas_t *c, int x, int y, int w, int h)
{
    if (!cut(c, &x, &y, &w, &h)) return;
    const bool low = c->visible & 1, high = c->layers > 1 && (c->visible & 2);
    const bool plain = c->paper != PAPER_LINED && c->paper != PAPER_GRID && c->paper != PAPER_KRAFT;
    const uint16_t blank = canvas_paper_at(c->paper, 0, 0);
    for (int j = y; j < y + h; j++)
    {
        const uint16_t *a = c->layer[0] + j * c->w, *b = high ? c->layer[1] + j * c->w : NULL;
        uint16_t *o = c->flat + j * c->w;
        for (int i = x; i < x + w; i++)
        {
            uint16_t v = b ? b[i] : 0;
            if (!(v & 0x8000) && low) v = a[i];
            o[i] = v & 0x8000 ? v : plain ? blank : canvas_paper_at(c->paper, i, j);
        }
    }
    dirty(c, x, y, x + w, y + h);
}

void canvas_show(canvas_t *c, int visible)
{
    c->visible = visible;
    canvas_flatten(c, 0, 0, c->w, c->h);
}

void canvas_paper(canvas_t *c, int paper)
{
    c->paper = (unsigned)paper < PAPER_COUNT ? paper : PAPER_WHITE;
    canvas_flatten(c, 0, 0, c->w, c->h);
}

size_t canvas_bytes(int w, int h, int layers)
{
    return (size_t)w * h * 2 * (layers + 1) + STACK * 4 + GRAIN * GRAIN + ((size_t)w * h + 7) / 8 + 8;
}

// Low-frequency noise, so that a crayon leaves clumps and not static.
static void make_grain(uint8_t *g)
{
    uint32_t r = 0x2545f491;
    uint8_t row[GRAIN];
    for (int i = 0; i < GRAIN * GRAIN; i++)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        g[i] = r >> 24;
    }
    for (int y = 0; y < GRAIN; y++)
    {
        uint8_t *p = g + y * GRAIN;
        memcpy(row, p, GRAIN);
        for (int x = 0; x < GRAIN; x++) p[x] = (row[x] * 2 + row[(x + 1) & 63] + row[(x + 63) & 63]) >> 2;
    }
    for (int x = 0; x < GRAIN; x++)
    {
        for (int y = 0; y < GRAIN; y++) row[y] = g[y * GRAIN + x];
        for (int y = 0; y < GRAIN; y++)
        {
            int v = (row[y] * 2 + row[(y + 1) & 63] + row[(y + 63) & 63]) >> 2;
            // The blur pulled everything to the middle. Spread it again.
            v = 128 + (v - 128) * 9 / 4;
            g[y * GRAIN + x] = v < 0 ? 0 : v > 255 ? 255 : v;
        }
    }
}

bool canvas_init(canvas_t *c, void *memory, int w, int h, int layers, void *undo, size_t undo_bytes)
{
    if (!c || !memory || w < 8 || h < 8 || w > CV_MAX_W || h > CV_MAX_H || layers < 1 || layers > 2 ||
        !undo || undo_bytes < 32768) return false;
    memset(c, 0, sizeof(*c));
    c->w = w; c->h = h;
    c->tw = (w + CV_TILE - 1) / CV_TILE;
    c->th = (h + CV_TILE - 1) / CV_TILE;
    c->layers = layers;
    c->active = layers - 1;
    c->visible = 3;
    uint8_t *p = memory;
    c->stack = (int16_t (*)[2])p; p += STACK * 4;
    for (int i = 0; i < layers; i++) { c->layer[i] = (uint16_t *)p; p += w * h * 2; }
    c->flat = (uint16_t *)p; p += w * h * 2;
    c->grain = p; p += GRAIN * GRAIN;
    c->mask = p;
    c->ring = undo;
    c->cap = undo_bytes & ~3u;
    c->rnd = 0x1234567;
    c->x0 = c->y0 = 0x7fff;
    make_grain(c->grain);
    canvas_wipe(c, PAPER_WHITE);
    return true;
}

void canvas_wipe(canvas_t *c, int paper)
{
    for (int i = 0; i < c->layers; i++) memset(c->layer[i], 0, c->w * c->h * 2);
    memset(c->mask, 0, (c->w * c->h + 7) / 8);
    c->mask_used = c->open = c->drawing = c->lost = false;
    c->head = c->tail = 0;
    c->first = c->count = c->done = 0;
    canvas_paper(c, paper);
}

// ---------------------------------------------------------------------------
// Undo

static void ring_put(canvas_t *c, const void *data, uint32_t n)
{
    uint32_t at = c->head % c->cap, part = c->cap - at;
    if (part > n) part = n;
    memcpy(c->ring + at, data, part);
    memcpy(c->ring, (const uint8_t *)data + part, n - part);
    c->head += n;
}

static void ring_get(const canvas_t *c, uint32_t from, void *data, uint32_t n)
{
    uint32_t at = from % c->cap, part = c->cap - at;
    if (part > n) part = n;
    memcpy(data, c->ring + at, part);
    memcpy((uint8_t *)data + part, c->ring, n - part);
}

static canvas_op_t *op_at(canvas_t *c, int i) { return &c->ops[(c->first + i) % CV_OPS]; }

// Makes room by forgetting the oldest steps. False if one step alone is too large.
static bool ring_room(canvas_t *c, uint32_t n)
{
    while (c->head + n - c->tail > c->cap)
    {
        if (!c->count || c->lost) return false;
        c->tail = op_at(c, 0)->at + op_at(c, 0)->size;
        c->first = (c->first + 1) % CV_OPS;
        c->count--;
        if (c->done) c->done--;
    }
    return true;
}

// Runs of equal pixels: count | 0x8000, value. Otherwise count, values.
static int pack_tile(const canvas_t *c, int layer, int tile, uint16_t *out)
{
    uint16_t px[CV_TILE * CV_TILE];
    int x = tile % c->tw * CV_TILE, y = tile / c->tw * CV_TILE;
    int w = c->w - x < CV_TILE ? c->w - x : CV_TILE, h = c->h - y < CV_TILE ? c->h - y : CV_TILE, n = 0;
    for (int j = 0; j < h; j++, n += w) memcpy(px + n, c->layer[layer] + (y + j) * c->w + x, w * 2);
    int o = 0;
    for (int i = 0; i < n;)
    {
        int run = 1;
        while (i + run < n && px[i + run] == px[i]) run++;
        if (run >= 3)
        {
            out[o++] = 0x8000 | run;
            out[o++] = px[i];
            i += run;
            continue;
        }
        int start = i;
        while (i < n && !(i + 2 < n && px[i] == px[i + 1] && px[i] == px[i + 2])) i++;
        out[o++] = i - start;
        memcpy(out + o, px + start, (i - start) * 2);
        o += i - start;
    }
    return o;
}

static void unpack_tile(canvas_t *c, int layer, int tile, const uint16_t *in, int words)
{
    uint16_t px[CV_TILE * CV_TILE];
    int x = tile % c->tw * CV_TILE, y = tile / c->tw * CV_TILE;
    int w = c->w - x < CV_TILE ? c->w - x : CV_TILE, h = c->h - y < CV_TILE ? c->h - y : CV_TILE, n = 0;
    for (int i = 0; i < words;)
    {
        int k = in[i] & 0x7fff;
        if (n + k > CV_TILE * CV_TILE) return;
        if (in[i] & 0x8000)
        {
            for (int j = 0; j < k; j++) px[n + j] = in[i + 1];
            i += 2;
        }
        else
        {
            memcpy(px + n, in + i + 1, k * 2);
            i += 1 + k;
        }
        n += k;
    }
    for (int j = 0; j < h; j++) memcpy(c->layer[layer] + (y + j) * c->w + x, px + j * w, w * 2);
    canvas_flatten(c, x, y, w, h);
}

static bool store_tile(canvas_t *c, int layer, int tile)
{
    // Header, then the packed pixels. Built here, copied once.
    static uint16_t buf[2 + CV_TILE * CV_TILE + 96];
    int n = pack_tile(c, layer, tile, buf + 2);
    buf[0] = tile | layer << 15;
    buf[1] = n;
    if (!ring_room(c, 4 + 2 * n)) return false;
    ring_put(c, buf, 4 + 2 * n);
    return true;
}

static uint32_t load_tile(canvas_t *c, uint32_t at, bool apply, uint16_t head[2])
{
    static uint16_t buf[CV_TILE * CV_TILE + 96];
    ring_get(c, at, head, 4);
    if (apply && head[1] <= sizeof(buf) / 2)
    {
        ring_get(c, at + 4, buf, head[1] * 2);
        unpack_tile(c, head[0] >> 15, head[0] & 0x7fff, buf, head[1]);
    }
    return at + 4 + head[1] * 2;
}

bool canvas_begin(canvas_t *c)
{
    if (c->open) return false;
    // A new step replaces everything that was undone.
    if (c->done < c->count)
    {
        c->head = op_at(c, c->done)->at;
        c->count = c->done;
    }
    if (c->count == CV_OPS)
    {
        c->tail = op_at(c, 0)->at + op_at(c, 0)->size;
        c->first = (c->first + 1) % CV_OPS;
        c->count--;
        c->done--;
    }
    if (!c->count) c->tail = c->head;
    memset(c->saved, 0, sizeof(c->saved));
    c->open = true;
    c->lost = false;
    c->open_at = c->head;
    c->open_tiles = 0;
    LOG(c, .what = CS_BEGIN);
    return true;
}

static void touch_tiles(canvas_t *c, int x0, int y0, int x1, int y1)
{
    if (!c->open || c->lost) return;
    uint32_t *bits = c->saved[c->active];
    for (int ty = y0 / CV_TILE; ty <= (y1 - 1) / CV_TILE; ty++)
        for (int tx = x0 / CV_TILE; tx <= (x1 - 1) / CV_TILE; tx++)
        {
            int t = ty * c->tw + tx;
            if (bits[t >> 5] >> (t & 31) & 1) continue;
            if (!store_tile(c, c->active, t))
            {
                // Larger than the whole history: this step cannot be undone.
                c->lost = true;
                return;
            }
            bits[t >> 5] |= 1u << (t & 31);
            c->open_tiles++;
        }
}

static void drop_history(canvas_t *c)
{
    c->first = c->count = c->done = 0;
    c->head = c->tail = 0;
}

void canvas_end(canvas_t *c)
{
    if (!c->open) return;
    uint32_t at = c->open_at;
    for (int i = 0; i < c->open_tiles && !c->lost; i++)
    {
        uint16_t head[2];
        at = load_tile(c, at, false, head);
        if (!store_tile(c, head[0] >> 15, head[0] & 0x7fff)) c->lost = true;
    }
    c->open = false;
    LOG(c, .what = CS_END, .n = c->lost || c->open_tiles);
    if (c->lost) { drop_history(c); c->lost = false; return; }
    if (!c->open_tiles) return;
    canvas_op_t *op = op_at(c, c->count);
    *op = (canvas_op_t){c->open_at, c->head - c->open_at, c->open_tiles};
    c->count++;
    c->done = c->count;
}

void canvas_revert(canvas_t *c)
{
    if (!c->open || c->lost) return;
    LOG(c, .what = CS_REVERT);
    uint32_t at = c->open_at;
    uint16_t head[2];
    for (int i = 0; i < c->open_tiles; i++) at = load_tile(c, at, true, head);
    c->head = c->open_at;
    c->open_tiles = 0;
    memset(c->saved, 0, sizeof(c->saved));
}

bool canvas_undo(canvas_t *c)
{
    if (c->open || !c->done) return false;
    LOG(c, .what = CS_UNDO);
    const canvas_op_t *op = op_at(c, --c->done);
    uint32_t at = op->at;
    uint16_t head[2];
    for (int i = 0; i < op->tiles; i++) at = load_tile(c, at, true, head);
    return true;
}

bool canvas_redo(canvas_t *c)
{
    if (c->open || c->done == c->count) return false;
    LOG(c, .what = CS_REDO);
    const canvas_op_t *op = op_at(c, c->done++);
    uint32_t at = op->at;
    uint16_t head[2];
    for (int i = 0; i < op->tiles * 2; i++) at = load_tile(c, at, i >= op->tiles, head);
    return true;
}

// ---------------------------------------------------------------------------
// Pens

uint16_t canvas_hue(uint32_t position)
{
    unsigned p = position % 192, f = p % 32;
    unsigned r, g, b;
    switch (p / 32)
    {
    case 0: r = 31; g = f; b = 0; break;
    case 1: r = 31 - f; g = 31; b = 0; break;
    case 2: r = 0; g = 31; b = f; break;
    case 3: r = 0; g = 31 - f; b = 31; break;
    case 4: r = f; g = 0; b = 31; break;
    default: r = 31; g = 0; b = 31 - f; break;
    }
    // Poster paint, not lamp light: full yellow and cyan glare on this LCD.
    g = g * 27 / 31;
    return 0x8000 | b << 10 | g << 5 | r;
}

static uint32_t next_random(canvas_t *c)
{
    c->rnd ^= c->rnd << 13; c->rnd ^= c->rnd >> 17; c->rnd ^= c->rnd << 5;
    return c->rnd;
}

static void round_span(canvas_t *c, int d)
{
    if (d == c->span_size) return;
    c->span_size = d;
    for (int y = 0; y < d; y++)
    {
        int b = 2 * y + 1 - d, n = 0;
        for (int x = 0; x < d; x++)
        {
            int a = 2 * x + 1 - d;
            n += a * a + b * b <= d * d + (d > 3 ? d / 3 : 0);
        }
        c->span[y] = n;
    }
}

// Tools that must not darken where one stroke crosses itself.
static bool masked(int ink)
{
    return ink == INK_MARKER || ink == INK_LIGHT || ink == INK_CRAYON || ink == INK_CHALK || ink == INK_PENCIL ||
           ink == INK_GEL;
}

static inline void show_pixel(canvas_t *c, int at, uint16_t v)
{
    // The picture changes only where nothing covers the active layer.
    if (c->active == 0 && c->layers > 1 && (c->visible & 2) && (c->layer[1][at] & 0x8000)) return;
    if (!(c->visible >> c->active & 1)) return;
    c->flat[at] = v;
}

static uint16_t below(const canvas_t *c, int at)
{
    if (c->active == 1 && (c->visible & 1) && (c->layer[0][at] & 0x8000)) return c->layer[0][at];
    return canvas_paper_at(c->paper, at % c->w, at / c->w);
}

// Ink that lies flat on the picture under it, like felt pen on paper.
static inline uint16_t under(const canvas_t *c, int at)
{
    uint16_t v = c->layer[c->active][at];
    return v & 0x8000 ? v : c->flat[at];
}

static uint16_t multiply(uint16_t a, uint16_t b)
{
    unsigned r = (a & 31) * (b & 31) / 31, g = (a >> 5 & 31) * (b >> 5 & 31) / 31;
    unsigned l = (a >> 10 & 31) * (b >> 10 & 31) / 31;
    return 0x8000 | l << 10 | g << 5 | r;
}

static void dab_row(canvas_t *c, int x, int y, int n, int from_edge)
{
    if (y < 0 || y >= c->h) return;
    int x1 = x + n, start = x;
    if (x < 0) x = 0;
    if (x1 > c->w) x1 = c->w;
    if (x >= x1) return;
    uint16_t *row = c->layer[c->active] + y * c->w;
    const int ink = c->pen.ink;
    uint16_t color = ink == INK_RAINBOW ? canvas_hue(c->hue >> 8) : c->pen.color;
    int at = y * c->w + x;
    if (ink == INK_PEN || ink == INK_BRUSH || ink == INK_RAINBOW)
    {
        for (int i = x; i < x1; i++, at++) { row[i] = color; show_pixel(c, at, color); }
        return;
    }
    if (ink == INK_ERASER)
    {
        for (int i = x; i < x1; i++, at++)
            if (row[i]) { row[i] = 0; show_pixel(c, at, below(c, at)); }
        return;
    }
    const uint8_t *tooth = c->grain + (y & 63) * GRAIN;
    for (int i = x; i < x1; i++, at++)
    {
        if (c->mask[at >> 3] >> (at & 7) & 1) continue;
        uint16_t v;
        int edge = i - start < x1 - 1 - i ? i - start : start + n - 1 - i;
        if (from_edge < edge) edge = from_edge;
        switch (ink)
        {
        case INK_MARKER: v = canvas_mix(under(c, at), color, 21); break;
        case INK_LIGHT:
            v = c->paper == PAPER_BLACK || c->paper == PAPER_BOARD ? canvas_mix(under(c, at), color, 15)
                                                                   : multiply(under(c, at), color);
            break;
        case INK_CRAYON:
        {
            // Wax catches the raised grain first. The rim is thinner.
            int limit = edge < 1 ? 128 : edge < 2 ? 178 : 216;
            if (tooth[i & 63] > limit) continue;
            v = canvas_mix(under(c, at), color, tooth[i & 63] > limit - 40 ? 20 : 28);
            break;
        }
        case INK_CHALK:
        {
            int limit = edge < 1 ? 96 : 158;
            int g = (tooth[i & 63] + c->grain[((y * 3 + 17) & 63) * GRAIN + ((i * 3) & 63)]) >> 1;
            if (g > limit) continue;
            v = canvas_mix(under(c, at), color, g > limit - 28 ? 13 : 25);
            break;
        }
        case INK_GEL:
        {
            // Glitter: mostly the colour, some lighter and a few white flakes.
            uint32_t r = (at + c->pen.seed) * 2654435761u;
            r = (r ^ r >> 15) * 2246822519u >> 24;
            v = r < 10 ? 0xffff : r < 60 ? canvas_mix(color, 0xffff, 15) : r > 236 ? canvas_mix(color, 0x8000, 7) : color;
            break;
        }
        default:    // Pencil
            if (n > 1 && tooth[i & 63] > (edge < 1 ? 206 : 238)) continue;
            v = canvas_mix(under(c, at), color, n > 1 ? 25 : 28);
        }
        c->mask[at >> 3] |= 1 << (at & 7);
        row[i] = v;
        show_pixel(c, at, v);
    }
}

static void dab_once(canvas_t *c, int x, int y, int d)
{
    int top = y - (d >> 1), left = x - (d >> 1);
    int x0 = left < 0 ? 0 : left, y0 = top < 0 ? 0 : top;
    int x1 = left + d > c->w ? c->w : left + d, y1 = top + d > c->h ? c->h : top + d;
    if (x1 <= x0 || y1 <= y0) return;
    touch_tiles(c, x0, y0, x1, y1);
    dirty(c, x0, y0, x1, y1);
    if (c->pen.ink == INK_SPRAY)
    {
        // A cloud that thickens the longer the stylus stays.
        int r = d / 2, dots = 3 + d * d / 40;
        uint16_t *layer = c->layer[c->active];
        for (int i = 0; i < dots; i++)
        {
            uint32_t v = next_random(c);
            int a = (int)(v & 255) - 128, b = (int)(v >> 8 & 255) - 128;
            if (a * a + b * b > 128 * 128) continue;
            int far = (v >> 16 & 3) ? 1 : 0;    // denser in the middle
            int px = x + a * r / (far ? 176 : 128), py = y + b * r / (far ? 176 : 128);
            if (px < x0 || px >= x1 || py < y0 || py >= y1) continue;
            int at = py * c->w + px;
            layer[at] = c->pen.color;
            show_pixel(c, at, c->pen.color);
        }
        return;
    }
    round_span(c, d);
    if (c->pen.ink == INK_MARKER || c->pen.ink == INK_LIGHT)
    {
        // A slanted felt tip: narrow from left to right, tall.
        int n = d / 3 + 1;
        for (int j = 0; j < d; j++) dab_row(c, x - n / 2 + (d / 2 - j) / 4, top + j, n, 9);
        return;
    }
    for (int j = 0; j < d; j++)
        dab_row(c, x - c->span[j] / 2, top + j, c->span[j], j < d - 1 - j ? j : d - 1 - j);
}

static void dab(canvas_t *c)
{
    int d = c->width >> 8, x = c->cx >> 8, y = c->cy >> 8;
    if (d < 1) d = 1;
    dab_once(c, x, y, d);
    if (c->pen.mirror) dab_once(c, c->w - 1 - x, y, d);
}

static int length(int dx, int dy)
{
    // Within 4 percent, no square root.
    dx = abs(dx); dy = abs(dy);
    int big = dx > dy ? dx : dy, small = dx > dy ? dy : dx;
    return (big * 123 + small * 51) >> 7;
}

static int spacing(const canvas_t *c)
{
    int d = c->width >> 8;
    if (c->pen.ink == INK_SPRAY) return d < 8 ? 384 : d * 256 / 5;
    return d < 9 ? 256 : d * 256 / 7;
}

// A straight run of dabs from the pen position, Q8.
static void run_to(canvas_t *c, int x, int y)
{
    int dx = x - c->cx, dy = y - c->cy, len = length(dx, dy), x0 = c->cx, y0 = c->cy, at = c->rest;
    while (at <= len)
    {
        if (len)
        {
            c->cx = x0 + (int)((int64_t)dx * at / len);
            c->cy = y0 + (int)((int64_t)dy * at / len);
        }
        dab(c);
        int step = spacing(c);
        at += step;
        c->hue += step / 3;
    }
    c->rest = at - len;
    c->cx = x;
    c->cy = y;
}

static void clear_mask(canvas_t *c)
{
    if (c->mask_used) memset(c->mask, 0, (c->w * c->h + 7) / 8);
    c->mask_used = false;
}

static void pen_start(canvas_t *c, const pen_t *pen, int x, int y)
{
    c->pen = *pen;
    if (c->pen.ink >= INK_COUNT) c->pen.ink = INK_PEN;
    if (c->pen.size < 1) c->pen.size = 1;
    if (c->pen.size > CV_MAX_SIZE) c->pen.size = CV_MAX_SIZE;
    c->pen.color |= 0x8000;
    c->rnd = (pen->seed + 1u) * 2654435761u | 1;
    c->hue = pen->seed << 8;
    clear_mask(c);
    c->mask_used = masked(c->pen.ink);
    c->width = c->pen.size << 8;
    // A wet brush starts with its tip.
    if (c->pen.ink == INK_BRUSH) c->width = c->width / 3 < 256 ? 256 : c->width / 3;
    c->cx = x;
    c->cy = y;
    c->rest = 0;
}

void canvas_pen_down(canvas_t *c, const pen_t *pen, int x, int y)
{
    if (c->open && !c->drawing) return;
    if (!c->open) canvas_begin(c);
    LOG(c, .what = CS_DOWN, .pen = pen, .x = x, .y = y);
    c->drawing = true;
    x = x * 16 + 128;
    y = y * 16 + 128;
    pen_start(c, pen, x, y);
    c->px = c->mx = x;
    c->py = c->my = y;
    c->points = 1;
    run_to(c, x, y);
}

void canvas_pen_move(canvas_t *c, int x, int y)
{
    if (!c->drawing) return;
    const int at_x = x, at_y = y;
    x = x * 16 + 128;
    y = y * 16 + 128;
    int step = length(x - c->px, y - c->py);
    if (!step) return;
    LOG(c, .what = CS_MOVE, .x = at_x, .y = at_y);
    if (c->pen.ink == INK_BRUSH)
    {
        // Quick lines come out thin, slow ones swell to the full width.
        int full = c->pen.size << 8, k = 288 - step / 12;
        int want = full * (k < 90 ? 90 : k > 256 ? 256 : k) >> 8;
        c->width += (want - c->width) / 4;
        if (c->width < 256) c->width = 256;
    }
    // Curve from the last midpoint to the next, with the last point as control.
    int mx = (c->px + x) / 2, my = (c->py + y) / 2;
    int n = (length(c->px - c->mx, c->py - c->my) + length(mx - c->px, my - c->py)) / 1024 + 1;
    if (n > 24) n = 24;
    for (int i = 1; i <= n; i++)
    {
        int t = i * 256 / n, u = 256 - t;
        run_to(c, (int)(((int64_t)c->mx * u * u + (int64_t)c->px * 2 * t * u + (int64_t)mx * t * t) >> 16),
               (int)(((int64_t)c->my * u * u + (int64_t)c->py * 2 * t * u + (int64_t)my * t * t) >> 16));
    }
    c->mx = mx; c->my = my;
    c->px = x; c->py = y;
    c->points++;
}

void canvas_pen_rest(canvas_t *c)
{
    if (!c->drawing || c->pen.ink != INK_SPRAY) return;
    LOG(c, .what = CS_REST);
    dab(c);
}

void canvas_pen_up(canvas_t *c)
{
    if (!c->drawing) return;
    LOG(c, .what = CS_UP);
    if (c->points > 1)
    {
        if (c->pen.ink == INK_BRUSH)
        {
            // Lift: the tail runs out to a point.
            int x0 = c->cx, y0 = c->cy, w = c->width;
            for (int i = 1; i <= 4; i++)
            {
                c->width = w * (5 - i) / 5 < 256 ? 256 : w * (5 - i) / 5;
                run_to(c, x0 + (c->px - x0) * i / 4, y0 + (c->py - y0) * i / 4);
            }
        }
        else run_to(c, c->px, c->py);
    }
    c->drawing = false;
    canvas_end(c);
}

// ---------------------------------------------------------------------------
// Shapes, fills, pasting

static const uint8_t quarter[33] = {
    0, 13, 25, 37, 50, 62, 74, 86, 98, 109, 120, 131, 142, 152, 162, 171, 180, 189, 197, 205, 212, 219, 225, 231,
    236, 240, 244, 247, 250, 252, 254, 255, 255
};

static int sine(int a)     // 128 steps per turn, -255..255
{
    a &= 127;
    int v = a < 32 ? quarter[a] : a < 64 ? quarter[64 - a] : a < 96 ? quarter[a - 64] : quarter[128 - a];
    return a < 64 ? v : -v;
}

static void solid(canvas_t *c, int x0, int x1, int y, uint16_t color)
{
    if (y < 0 || y >= c->h) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= c->w) x1 = c->w - 1;
    if (x0 > x1) return;
    touch_tiles(c, x0, y, x1 + 1, y + 1);
    uint16_t *row = c->layer[c->active] + y * c->w;
    for (int x = x0; x <= x1; x++) { row[x] = color; show_pixel(c, y * c->w + x, color); }
    dirty(c, x0, y, x1 + 1, y + 1);
}

static int root(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit)
    {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

void canvas_shape(canvas_t *c, const pen_t *pen, int shape, int x0, int y0, int x1, int y1)
{
    LOG(c, .what = CS_SHAPE, .pen = pen, .n = shape, .x = x0, .y = y0, .w = x1, .h = y1);
    pen_t p = *pen;
    if (p.ink == INK_BRUSH) p.ink = INK_PEN;
    p.color |= 0x8000;
    #define Q(v) ((v) * 256 + 128)
    if (shape == SHAPE_RECT_FULL || shape == SHAPE_OVAL_FULL)
    {
        if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
        int w = x1 - x0 + 1, h = y1 - y0 + 1;
        for (int side = 0; side <= p.mirror; side++)
        {
            int left = side ? c->w - 1 - x1 : x0;
            for (int j = 0; j < h; j++)
            {
                int inset = 0;
                if (shape == SHAPE_OVAL_FULL)
                {
                    int b = 2 * j + 1 - h, half = root((uint32_t)(h * h - b * b)) * w / h;
                    inset = (w - half) / 2;
                }
                solid(c, left + inset, left + w - 1 - inset, y0 + j, p.color);
            }
        }
        return;
    }
    if (shape == SHAPE_LINE)
    {
        pen_start(c, &p, Q(x0), Q(y0));
        run_to(c, Q(x1), Q(y1));
    }
    else if (shape == SHAPE_RECT)
    {
        pen_start(c, &p, Q(x0), Q(y0));
        run_to(c, Q(x1), Q(y0));
        run_to(c, Q(x1), Q(y1));
        run_to(c, Q(x0), Q(y1));
        run_to(c, Q(x0), Q(y0));
    }
    else
    {
        int mx = (Q(x0) + Q(x1)) / 2, my = (Q(y0) + Q(y1)) / 2, rx = abs(x1 - x0) * 128, ry = abs(y1 - y0) * 128;
        pen_start(c, &p, mx + rx, my);
        for (int a = 1; a <= 128; a++) run_to(c, mx + rx * sine(a + 32) / 255, my + ry * sine(a) / 255);
    }
    #undef Q
}

static inline bool bit_get(const uint8_t *m, int at) { return m[at >> 3] >> (at & 7) & 1; }
static inline void bit_set(uint8_t *m, int at) { m[at >> 3] |= 1 << (at & 7); }

void canvas_fill(canvas_t *c, int x, int y, uint16_t color, void (*pump)(void))
{
    if ((unsigned)x >= (unsigned)c->w || (unsigned)y >= (unsigned)c->h) return;
    LOG(c, .what = CS_FILL, .x = x, .y = y, .n = color);
    const int w = c->w;
    const uint16_t *px = c->flat, old = px[y * w + x];
    color |= 0x8000;
    clear_mask(c);
    c->mask_used = true;
    // Find the area on the picture as it is seen, then paint the active layer:
    // lines drawn above hold the colour that is filled below.
    int n = 0, rows = 0;
    bool full = false;
    c->stack[n][0] = x; c->stack[n++][1] = y;
    do
    {
        while (n)
        {
            x = c->stack[--n][0];
            y = c->stack[n][1];
            const uint16_t *row = px + y * w;
            if (bit_get(c->mask, y * w + x)) continue;
            int a = x, b = x;
            while (a > 0 && row[a - 1] == old) a--;
            while (b < w - 1 && row[b + 1] == old) b++;
            for (int i = a; i <= b; i++) bit_set(c->mask, y * w + i);
            for (int side = -1; side <= 1; side += 2)
            {
                int yy = y + side;
                if ((unsigned)yy >= (unsigned)c->h) continue;
                const uint16_t *next = px + yy * w;
                bool in = false;
                for (int i = a; i <= b; i++)
                {
                    bool free_ = next[i] == old && !bit_get(c->mask, yy * w + i);
                    if (free_ && !in)
                    {
                        if (n < STACK) { c->stack[n][0] = i; c->stack[n++][1] = yy; }
                        else full = true;
                    }
                    in = free_;
                }
            }
            if (pump && !(++rows & 127)) pump();
        }
        if (!full) break;
        // A maze can need more spans than the stack holds. Pick up what was
        // dropped: open pixels next to filled ones.
        full = false;
        for (int yy = 0; yy < c->h && !full; yy++)
            for (int i = 0; i < w; i++)
            {
                int at = yy * w + i;
                if (px[at] != old || bit_get(c->mask, at)) continue;
                if (!((i && bit_get(c->mask, at - 1)) || (i < w - 1 && bit_get(c->mask, at + 1)) ||
                      (yy && bit_get(c->mask, at - w)) || (yy < c->h - 1 && bit_get(c->mask, at + w)))) continue;
                if (n == STACK) { full = true; break; }
                c->stack[n][0] = i; c->stack[n++][1] = yy;
            }
        if (pump) pump();
    } while (n);
    uint16_t *layer = c->layer[c->active];
    for (int yy = 0; yy < c->h; yy++)
    {
        int first = -1, last = 0;
        for (int i = 0; i < w; i++)
        {
            if (!(i & 7) && !((yy * w + i) & 7) && !c->mask[(yy * w + i) >> 3]) { i += 7; continue; }
            if (bit_get(c->mask, yy * w + i)) { if (first < 0) first = i; last = i; }
        }
        if (first < 0) continue;
        touch_tiles(c, first, yy, last + 1, yy + 1);
        for (int i = first; i <= last; i++)
            if (bit_get(c->mask, yy * w + i)) { layer[yy * w + i] = color; show_pixel(c, yy * w + i, color); }
        dirty(c, first, yy, last + 1, yy + 1);
        if (pump && !(yy & 31)) pump();
    }
}

void canvas_paste(canvas_t *c, const uint16_t *px, int w, int h, int x, int y, int scale)
{
    if (!px || w <= 0 || h <= 0 || scale < 1 || scale > 4) return;
    int X = x, Y = y, W = w * scale, H = h * scale;
    if (!cut(c, &X, &Y, &W, &H)) return;
    LOG(c, .what = CS_PASTE, .px = px, .w = w, .h = h, .x = x, .y = y, .n = scale);
    touch_tiles(c, X, Y, X + W, Y + H);
    uint16_t *layer = c->layer[c->active];
    for (int j = Y; j < Y + H; j++)
    {
        const uint16_t *s = px + (j - y) / scale * w;
        for (int i = X; i < X + W; i++)
        {
            uint16_t v = s[scale == 1 ? i - x : (i - x) / scale];
            if (!(v & 0x8000)) continue;
            layer[j * c->w + i] = v;
            show_pixel(c, j * c->w + i, v);
        }
    }
    dirty(c, X, Y, X + W, Y + H);
}

void canvas_cut(canvas_t *c, uint16_t *out, int x, int y, int w, int h, bool clear)
{
    int X = x, Y = y, W = w, H = h;
    if (out) memset(out, 0, (size_t)w * h * 2);
    if (!cut(c, &X, &Y, &W, &H)) return;
    if (clear) LOG(c, .what = CS_CUT, .x = x, .y = y, .w = w, .h = h);
    if (clear) touch_tiles(c, X, Y, X + W, Y + H);
    for (int j = Y; j < Y + H; j++)
    {
        uint16_t *row = c->layer[c->active] + j * c->w + X;
        if (out) memcpy(out + (j - y) * w + X - x, row, W * 2);
        if (clear) memset(row, 0, W * 2);
    }
    if (clear) canvas_flatten(c, X, Y, W, H);
}

void canvas_flip(canvas_t *c, bool vertical)
{
    LOG(c, .what = CS_FLIP, .n = vertical);
    int keep = c->active;
    for (int l = 0; l < c->layers; l++)
    {
        c->active = l;
        touch_tiles(c, 0, 0, c->w, c->h);
        uint16_t *p = c->layer[l];
        if (vertical)
            for (int y = 0; y < c->h / 2; y++)
                for (int x = 0; x < c->w; x++)
                {
                    uint16_t *a = p + y * c->w + x, *b = p + (c->h - 1 - y) * c->w + x, t = *a;
                    *a = *b; *b = t;
                }
        else
            for (int y = 0; y < c->h; y++)
                for (int x = 0; x < c->w / 2; x++)
                {
                    uint16_t *a = p + y * c->w + x, *b = p + y * c->w + c->w - 1 - x, t = *a;
                    *a = *b; *b = t;
                }
    }
    c->active = keep;
    canvas_flatten(c, 0, 0, c->w, c->h);
}

void canvas_merge(canvas_t *c)
{
    if (c->layers < 2) return;
    LOG(c, .what = CS_MERGE);
    int keep = c->active, n = c->w * c->h;
    for (c->active = 0; c->active < 2; c->active++) touch_tiles(c, 0, 0, c->w, c->h);
    for (int i = 0; i < n; i++)
        if (c->layer[1][i] & 0x8000) { c->layer[0][i] = c->layer[1][i]; c->layer[1][i] = 0; }
    c->active = keep;
    canvas_flatten(c, 0, 0, c->w, c->h);
}

void canvas_erase(canvas_t *c)
{
    LOG(c, .what = CS_ERASE);
    touch_tiles(c, 0, 0, c->w, c->h);
    memset(c->layer[c->active], 0, c->w * c->h * 2);
    canvas_flatten(c, 0, 0, c->w, c->h);
}
