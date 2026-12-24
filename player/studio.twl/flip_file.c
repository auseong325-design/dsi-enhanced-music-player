// The flipbook as a file: a GIF animation for everyone, and inside it an
// application block "DSiDRAW1" "PAG" with the packed pages, so that drawing
// goes on exactly where it stopped. The last block, "DSiDRAW1" "END", holds
// the checksum of everything before it: a file that another program has
// written again is read from its pictures instead.
#include "flip.h"
#include <stdlib.h>
#include <string.h>
#include "storage.h"

enum { HEAD = 10, TAIL = 21, SAME = 1, OWN = 0 };
static const char mark[] = "DSiDRAW1";

static uint32_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }

// ---------------------------------------------------------------------------
// Writing

typedef struct { pack_sink_t sink; void *ctx; uint32_t crc; bool once, ok; int have; uint8_t part[256]; } out_t;

static bool put(void *ctx, const void *data, size_t n)
{
    out_t *o = ctx;
    // Without the loop block a program shows the film once.
    if (o->once && n == 19 && !memcmp(data, "\x21\xff\x0bNETSCAPE2.0", 14)) return o->ok;
    o->crc = store_crc(o->crc, data, n);
    return o->ok = o->ok && o->sink(o->ctx, data, n);
}

static void part_end(out_t *o)
{
    if (!o->have) return;
    o->part[0] = o->have;
    put(o, o->part, o->have + 1);
    o->have = 0;
}

static void part(out_t *o, const void *data, size_t n)
{
    const uint8_t *p = data;
    while (n)
    {
        size_t k = 255 - o->have;
        if (k > n) k = n;
        memcpy(o->part + 1 + o->have, p, k);
        o->have += k;
        p += k;
        n -= k;
        if (o->have == 255) part_end(o);
    }
}

// The same drawing again costs four bytes. Looked for among the pages before.
static int same_page(const flip_t *b, int page)
{
    const flip_leaf_t *l = b->head->leaf;
    if (l[page].block == FLIP_NONE || b->block[l[page].block].refs < 2) return -1;
    for (int i = page - 1; i >= 0; i--) if (l[i].block == l[page].block) return i;
    return -1;
}

static void private_part(const flip_t *b, out_t *o, int pages)
{
    uint32_t size = 0;
    for (int i = 0; i < pages; i++)
    {
        size_t n;
        flip_packed(b, i, &n);
        size += same_page(b, i) >= 0 ? 4 : 4 + n;
    }
    put(o, "\x21\xff\x0b", 3);
    put(o, mark, 8);
    put(o, "PAG", 3);
    const int speed = b->head->speed;
    const uint8_t head[HEAD] = {1, b->head->loop, pages, pages >> 8, speed, speed >> 8, size, size >> 8, size >> 16, size >> 24};
    part(o, head, HEAD);
    for (int i = 0; i < pages; i++)
    {
        size_t n;
        const uint8_t *data = flip_packed(b, i, &n);
        const int same = same_page(b, i), v = same >= 0 ? same : (int)n;
        const uint8_t top[4] = {b->head->leaf[i].look, same >= 0 ? SAME : OWN, v, v >> 8};
        part(o, top, 4);
        if (same < 0) part(o, data, n);
    }
    part_end(o);
    put(o, "", 1);
}

static void indices(const flip_bits_t *p, uint8_t *out)
{
    static const uint32_t four[16] = {0, 1, 0x100, 0x101, 0x10000, 0x10001, 0x10100, 0x10101, 0x1000000, 0x1000001,
                                      0x1000100, 0x1000101, 0x1010000, 0x1010001, 0x1010100, 0x1010101};
    uint32_t *o = (uint32_t *)out;
    for (int y = 0; y < FLIP_H; y++)
        for (int i = 0; i < FLIP_WORDS; i++)
        {
            uint32_t a = p->layer[0][y][i], b = p->layer[1][y][i] & ~a;
            for (int k = 0; k < 8; k++, a >>= 4, b >>= 4) *o++ = four[a & 15] | four[b & 15] << 1;
        }
}

bool flip_write(flip_t *b, void *work, pack_sink_t sink, void *ctx, void (*step)(int done, int all))
{
    if (!flip_commit(b)) return false;
    uint8_t *index = work;
    gif_t *g = (gif_t *)(index + FLIP_W * FLIP_H);
    static out_t o;
    o = (out_t){.sink = sink, .ctx = ctx, .once = !b->head->loop, .ok = true};
    const int pages = flip_length(b);
    gif_begin(g, FLIP_W, FLIP_H, NULL, put, &o);
    private_part(b, &o, pages);
    uint32_t shown = 0;
    for (int i = 0; i < pages && o.ok; i++)
    {
        if (step) step(i, pages);
        flip_read(b, i, b->temp);
        indices(b->temp, index);
        flip_colors_t c;
        flip_colors(flip_look(b, i), &c);
        const uint16_t palette[4] = {c.paper, c.ink[0], c.ink[1], c.paper};
        // Hundredths of a second, rounded so that the film keeps its length.
        const uint32_t until = ((uint32_t)(i + 1) * 1000 * 2 / b->head->speed + 1) / 2;
        gif_frame(g, index, palette, until - shown);
        shown = until;
    }
    const uint32_t crc = o.crc;
    const uint8_t sum[6] = {4, crc, crc >> 8, crc >> 16, crc >> 24, 0};
    put(&o, "\x21\xff\x0b", 3);
    put(&o, mark, 8);
    put(&o, "END", 3);
    put(&o, sum, 6);
    gif_end(g);
    return o.ok;
}

// ---------------------------------------------------------------------------
// Reading our own block

typedef struct { flip_read_t read; void *ctx; uint32_t at, size; int left; bool ok; } in_t;

// The next n bytes of the block, across its parts of at most 255.
static bool more(in_t *s, uint8_t *out, uint32_t n)
{
    while (n && s->ok)
    {
        if (!s->left)
        {
            uint8_t k;
            if (s->at >= s->size || !s->read(s->ctx, s->at, &k, 1) || !k) { s->ok = false; break; }
            s->at++;
            s->left = k;
        }
        const uint32_t k = n < (uint32_t)s->left ? n : (uint32_t)s->left;
        if (k > s->size - s->at || !s->read(s->ctx, s->at, out, k)) { s->ok = false; break; }
        out += k;
        s->at += k;
        s->left -= k;
        n -= k;
    }
    return s->ok;
}

// Position of our block, 0 = there is none before the first picture.
static uint32_t find_part(uint32_t size, flip_read_t read, void *ctx)
{
    uint8_t h[14];
    uint32_t at = 13;
    if (!read(ctx, 0, h, 13)) return 0;
    if (h[10] & 0x80) at += 3 * (2u << (h[10] & 7));
    while (at + 14 < size)
    {
        if (!read(ctx, at, h, 14) || h[0] != 0x21) return 0;
        if (h[1] == 0xff && h[2] == 11 && !memcmp(h + 3, mark, 8) && !memcmp(h + 11, "PAG", 3)) return at + 14;
        at += 2;
        for (;;)
        {
            uint8_t n;
            if (at >= size || !read(ctx, at, &n, 1)) return 0;
            at += 1 + n;
            if (!n) break;
        }
    }
    return 0;
}

static bool intact(uint32_t size, flip_read_t read, void *ctx, void (*pump)(void))
{
    static uint8_t piece[1024];
    uint8_t tail[TAIL];
    uint32_t crc = 0, end = size - TAIL;
    if (!read(ctx, end, tail, TAIL) || memcmp(tail, "\x21\xff\x0b", 3) || memcmp(tail + 3, mark, 8) || memcmp(tail + 11, "END\4", 4) ||
        tail[19] || tail[20] != 0x3b) return false;
    for (uint32_t at = 0; at < end;)
    {
        const uint32_t n = end - at < sizeof(piece) ? end - at : sizeof(piece);
        if (!read(ctx, at, piece, n)) return false;
        crc = store_crc(crc, piece, n);
        at += n;
        if (pump && !(at & 16383)) pump();
    }
    return crc == u32(tail + 15);
}

int flip_load(flip_t *b, uint32_t size, flip_read_t read, void *ctx, bool quick, void (*pump)(void))
{
    uint8_t h[13];
    flip_reset(b, 0);
    if (size < 13 + TAIL || !read(ctx, 0, h, 13) || memcmp(h, "GIF8", 4)) return FLIP_BAD;
    if (u16(h + 6) != FLIP_W || u16(h + 8) != FLIP_H) return FLIP_FRAMES;
    const uint32_t at = find_part(size, read, ctx);
    if (!at || (!quick && !intact(size, read, ctx, pump))) return FLIP_FRAMES;
    in_t s = {read, ctx, at, size, 0, true};
    uint8_t head[HEAD], top[4], *data = (uint8_t *)b->lift;      // and rest behind it
    if (!more(&s, head, HEAD) || head[0] != 1) return FLIP_FRAMES;
    const int pages = u16(head + 2);
    if (pages < 1 || pages > FLIP_PAGES) return FLIP_FRAMES;
    b->head->count = 0;
    bool ok = true;
    for (int i = 0; i < pages && ok; i++)
    {
        if (pump && !(i & 7)) pump();
        const bool got = more(&s, top, 4);
        const uint32_t n = u16(top + 2);
        ok = got && (top[1] == SAME ? flip_add_same(b, n, top[0]) : top[1] == OWN && n && n <= FLIP_PACKED && more(&s, data, n) &&
                     flip_add_packed(b, data, n, top[0]));
    }
    if ((!ok && !quick) || !flip_opened(b)) { flip_reset(b, 0); return FLIP_FRAMES; }
    b->head->loop = head[1] & 1;
    b->head->speed = flip_speeds[flip_speed_index(u16(head + 4))];
    return FLIP_OK;
}

// ---------------------------------------------------------------------------
// Any GIF of few colours. gif_next() unpacks the pixels; colours, clear
// pixels and what happens to a picture before the next one are read here.

enum { COLORS = 32, CLEAR = 0 };
typedef struct { uint16_t color[COLORS]; int count, disposal, clear; } film_t;

static int number_of(film_t *f, uint16_t color)
{
    for (int i = 1; i < f->count; i++) if (f->color[i] == color) return i;
    if (f->count == COLORS) return -1;
    f->color[f->count] = color;
    return f->count++;
}

// Looks ahead to the next picture: its control block, place and colours.
static bool look_ahead(const gif_reader_t *r, film_t *f, const uint8_t **colors, int *count, int place[4])
{
    const uint8_t *p = r->file;
    size_t at = r->at;
    f->disposal = 0;
    f->clear = -1;
    while (at < r->size)
    {
        if (p[at] == 0x21)
        {
            if (r->size - at < 3) return false;
            if (p[at + 1] == 0xf9 && p[at + 2] >= 4 && r->size - at > 7)
            {
                f->disposal = p[at + 3] >> 2 & 7;
                f->clear = p[at + 3] & 1 ? p[at + 6] : -1;
            }
            for (at += 2; at < r->size && p[at]; ) at += 1 + p[at];
            at++;
            continue;
        }
        if (p[at] != 0x2c || r->size - at < 11) return false;
        for (int i = 0; i < 4; i++) place[i] = u16(p + at + 1 + i * 2);
        const int flags = p[at + 9];
        *count = flags & 0x80 ? 2 << (flags & 7) : r->global_count;
        *colors = flags & 0x80 ? p + at + 10 : p + 13;
        return !(flags & 0x80) || (size_t)*count * 3 < r->size - at - 10;
    }
    return false;
}

static int far_from(uint16_t a, uint16_t b)
{
    int d = 0;
    for (int s = 0; s < 15; s += 5) { const int v = (a >> s & 31) - (b >> s & 31); d += v * v; }
    return d;
}

// The picture as a page: its paper, then the ink each colour is nearest to.
static bool to_page(const film_t *f, const uint8_t *px, int w, int h, flip_bits_t *out, int *look)
{
    uint32_t many[COLORS] = {0};
    for (int i = 0; i < w * h; i++) many[px[i]]++;
    int used = 0, most = 0;
    for (int i = 0; i < COLORS; i++)
    {
        used += many[i] > 0;
        if (many[i] > many[most]) most = i;
    }
    if (used > 4 + (many[CLEAR] > 0)) return false;
    // Our own papers are known by their colour, others by their size.
    int paper = many[CLEAR] ? CLEAR : most;
    bool dark = false, known = false;
    for (int i = 1; i < f->count && !known; i++)
        for (int k = 0; k < 2 && !known; k++)
            if (many[i] && f->color[i] == flip_paper(FLIP_LOOK(0, 0, k))) { paper = i; dark = k; known = true; }
    // A page that is covered all over: its inks tell the paper.
    for (int k = 0; k < 2 && !known && !many[CLEAR]; k++)
    {
        known = true;
        for (int i = 1; i < f->count; i++)
        {
            bool ours = !many[i];
            for (int n = 0; n < FLIP_INKS; n++) ours |= f->color[i] == flip_ink_color(FLIP_LOOK(0, 0, k), n);
            known &= ours;
        }
        if (known) { paper = -1; dark = k; }
    }
    if (!known && paper != CLEAR)
        dark = far_from(f->color[paper], flip_paper(FLIP_LOOK(0, 0, 1))) < far_from(f->color[paper], flip_paper(0));
    const int side = FLIP_LOOK(0, 0, dark);
    int ink[COLORS], layer[FLIP_INKS] = {0, 1, 1};
    uint32_t inks[FLIP_INKS] = {0};
    for (int i = 0; i < COLORS; i++)
    {
        ink[i] = -1;
        if (!many[i] || i == paper || i == CLEAR) continue;
        int best = far_from(f->color[i], flip_paper(side));
        for (int k = 0; k < FLIP_INKS; k++)
        {
            const int d = far_from(f->color[i], flip_ink_color(side, k));
            if (d < best) { best = d; ink[i] = k; }
        }
        if (ink[i] >= 0) inks[ink[i]] += many[i];
    }
    // Two layers, two inks: the smallest of three joins the rear one.
    int front = FLIP_BLACK, rear = inks[FLIP_RED] >= inks[FLIP_BLUE] ? FLIP_RED : FLIP_BLUE;
    if (!inks[FLIP_BLACK] && inks[FLIP_RED] && inks[FLIP_BLUE]) { front = FLIP_RED; rear = FLIP_BLUE; layer[FLIP_RED] = 0; }
    *look = FLIP_LOOK(front, rear, dark);
    memset(out, 0, sizeof(*out));
    const int x0 = (FLIP_W - w) / 2, y0 = (FLIP_H - h) / 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++, px++)
            if (ink[*px] >= 0) out->layer[layer[ink[*px]]][y + y0][(x + x0) >> 5] |= 1u << ((x + x0) & 31);
    return true;
}

bool flip_load_frames(flip_t *b, const uint8_t *file, size_t size, void *work, bool quick, void (*pump)(void))
{
    gif_reader_t *r = work;
    flip_reset(b, 0);
    if (!gif_open(r, file, size) || r->w > FLIP_W || r->h > FLIP_H) return false;
    // index: 0..3 and more of the picture itself; seen: numbers of film_t.color.
    uint8_t *index = (uint8_t *)work + ((sizeof(*r) + 7) & ~(size_t)7), *seen = index + FLIP_W * FLIP_H, *kept = seen + FLIP_W * FLIP_H, *lzw = kept + FLIP_W * FLIP_H;
    uint16_t palette[4], *number = (uint16_t *)(lzw + 16384);       // of 256 colours
    film_t *f = (film_t *)(number + 256);
    memset(f, 0, sizeof(*f));
    f->count = 1;
    memset(seen, CLEAR, r->w * r->h);
    uint32_t time = 0;
    int before = 0, was[4] = {0}, frames = 0;
    b->head->count = 0;
    while (b->head->count < FLIP_PAGES)
    {
        const uint8_t *colors;
        int count, place[4];
        if (pump) pump();
        if (!look_ahead(r, f, &colors, &count, place)) break;
        const int disposal = f->disposal, clear = f->clear;
        if (gif_next(r, index, palette, lzw) != 1) break;
        // The picture before this one leaves its place empty, if it asked to.
        if (before == 2)
            for (int y = was[1]; y < was[1] + was[3]; y++) memset(seen + y * r->w + was[0], CLEAR, was[2]);
        if (before == 3) memcpy(seen, kept, r->w * r->h);
        if (disposal == 3) memcpy(kept, seen, r->w * r->h);
        bool ok = true;
        memset(number, 0xff, 256 * sizeof(*number));
        for (int y = place[1]; y < place[1] + place[3] && ok; y++)
            for (int x = place[0]; x < place[0] + place[2]; x++)
            {
                const int v = index[y * r->w + x];
                if (v == clear) continue;
                if (number[v] == 0xffff)
                {
                    const uint8_t *c = colors + v * 3;
                    const int n = v < count ? number_of(f, 0x8000 | c[2] >> 3 << 10 | c[1] >> 3 << 5 | c[0] >> 3) : -1;
                    if (n < 0) { ok = false; break; }
                    number[v] = n;
                }
                seen[y * r->w + x] = number[v];
            }
        int look;
        ok = ok && to_page(f, seen, r->w, r->h, b->temp, &look) && flip_add_bits(b, b->temp, look);
        if (!ok)
        {
            if (quick && b->head->count) break;
            flip_reset(b, 0);
            return false;
        }
        before = disposal;
        memcpy(was, place, sizeof(was));
        time += r->hundredths < 2 ? 10 : r->hundredths;
        frames++;
    }
    if (!flip_opened(b)) { flip_reset(b, 0); return false; }
    b->head->speed = flip_speeds[flip_speed_index(time ? (int)((uint32_t)frames * 1000 / time) : 80)];
    return true;
}
