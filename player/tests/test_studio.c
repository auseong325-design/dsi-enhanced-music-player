// The drawing core and its files: undo against saved pictures, the shown
// picture against a full recomputation, PNG and GIF round trips.
#include "../studio.twl/canvas.h"
#include "../studio.twl/pack.h"
#include "../studio.twl/trail.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

size_t music_inflate_work(void);
size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);
static size_t inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib)
{
    memset(work, 0, music_inflate_work());
    return music_inflate(work, src, len, dst, cap, zlib);
}

typedef struct { uint8_t *data; size_t n, cap; } buffer_t;
static bool sink(void *ctx, const void *data, size_t n)
{
    buffer_t *b = ctx;
    if (b->n + n > b->cap) b->data = realloc(b->data, b->cap = (b->n + n) * 2);
    memcpy(b->data + b->n, data, n);
    b->n += n;
    return true;
}
static void save(const char *name, const buffer_t *b)
{
    FILE *f = fopen(name, "wb");
    if (f) { fwrite(b->data, 1, b->n, f); fclose(f); }
}

static int at(int limit) { return rand() % limit; }

static void check_flat(canvas_t *c)
{
    static uint16_t old[CV_MAX_W * CV_MAX_H];
    memcpy(old, c->flat, c->w * c->h * 2);
    int x, y, w, h;
    canvas_take_dirty(c, &x, &y, &w, &h);
    canvas_flatten(c, 0, 0, c->w, c->h);
    for (int i = 0; i < c->w * c->h; i++)
        if (old[i] != c->flat[i])
        {
            printf("flat differs at %d,%d: %04x %04x\n", i % c->w, i / c->w, old[i], c->flat[i]);
            abort();
        }
}

static void operation(canvas_t *c)
{
    pen_t pen = {at(INK_COUNT), 1 + at(at(4) ? 8 : CV_MAX_SIZE), !at(5), rand(), rand()};
    switch (at(12))
    {
    case 0: canvas_begin(c); canvas_fill(c, at(c->w), at(c->h), rand(), NULL); canvas_end(c); break;
    case 1:
    {
        canvas_begin(c);
        int x = at(c->w), y = at(c->h), s = at(SHAPE_COUNT);
        for (int i = 0; i < 4; i++)
        {
            canvas_revert(c);
            canvas_shape(c, &pen, s, x, y, at(c->w + 60) - 30, at(c->h + 60) - 30);
        }
        canvas_end(c);
        break;
    }
    case 2:
    {
        static uint16_t px[80 * 80];
        int w = 1 + at(80), h = 1 + at(80);
        canvas_begin(c);
        canvas_cut(c, px, at(c->w) - 20, at(c->h) - 20, w, h, at(2));
        canvas_paste(c, px, w, h, at(c->w) - 40, at(c->h) - 40, 1 + at(4));
        canvas_end(c);
        break;
    }
    case 3: canvas_begin(c); canvas_flip(c, at(2)); canvas_end(c); break;
    case 4: if (!at(8)) { canvas_begin(c); canvas_erase(c); canvas_end(c); } break;
    case 5: if (!at(4)) { canvas_begin(c); canvas_merge(c); canvas_end(c); } break;
    case 6: if (c->layers > 1) c->active = at(2); break;
    default:
    {
        int x = at(c->w * 16), y = at(c->h * 16);
        canvas_pen_down(c, &pen, x, y);
        for (int n = at(40); n--;)
        {
            x += at(600) - 300; y += at(600) - 300;
            canvas_pen_move(c, x, y);
            if (!at(6)) canvas_pen_rest(c);
        }
        canvas_pen_up(c);
    }
    }
}

static void test_undo(int w, int h, int layers, size_t ring, int seed)
{
    canvas_t *c = malloc(sizeof(*c));
    size_t bytes = w * h * 2 * layers;
    void *mem = malloc(canvas_bytes(w, h, layers)), *undo = malloc(ring);
    assert(canvas_init(c, mem, w, h, layers, undo, ring));
    canvas_paper(c, seed % PAPER_COUNT);
    srand(seed);
    enum { KEEP = 64 };
    uint8_t *past[KEEP] = {0};
    int steps = 0, most = 0;
    for (int i = 0; i < KEEP; i++) past[i] = malloc(bytes);
    memcpy(past[0], c->layer[0], bytes);
    for (int round = 0; round < 30; round++)
    {
        for (int i = at(12); i--;)
        {
            // The step number, whatever was forgotten at the old end.
            int before = (c->first + c->done) % CV_OPS;
            operation(c);
            if (c->count && (c->first + c->done) % CV_OPS == before)
            {
                assert(!memcmp(past[steps % KEEP], c->layer[0], bytes));
                continue;
            }
            if (!c->count) steps = 0;       // too large to undo: history starts again
            else steps++;
            memcpy(past[steps % KEEP], c->layer[0], bytes);
        }
        check_flat(c);
        if (c->count > most) most = c->count;
        int back = at(12), n = 0;
        while (n < back && steps && canvas_undo(c))
        {
            n++; steps--;
            assert(!memcmp(past[steps % KEEP], c->layer[0], bytes));
        }
        check_flat(c);
        int again = at(n + 1);
        while (again-- && canvas_redo(c))
        {
            steps++;
            assert(!memcmp(past[steps % KEEP], c->layer[0], bytes));
        }
        check_flat(c);
    }
    printf("undo %dx%d, %d layers, %zu KB: up to %d steps kept\n", w, h, layers, ring >> 10, most);
    for (int i = 0; i < KEEP; i++) free(past[i]);
    free(undo); free(mem); free(c);
}

static void test_png(const char *name, canvas_t *c, bool alpha, uint8_t mark)
{
    static pack_t pack;
    static uint16_t thumb[THUMB_W * THUMB_H];
    png_thumb(c->flat, c->w, c->h, thumb);
    png_page_t page = {c->w, c->h, alpha ? c->layer[0] : c->flat, {c->layer[0], c->layers > 1 ? c->layer[1] : NULL},
                       c->layers, c->active, c->paper, mark, thumb, NULL, 0};
    buffer_t b = {0};
    assert(png_write(&pack, &page, sink, &b, NULL));
    save(name, &b);
    size_t size = b.n;
    png_info_t info;
    assert(png_info(b.data, b.n, &info));
    assert(info.w == c->w && info.h == c->h && info.layers == c->layers && info.paper == c->paper && info.mark == mark);
    const uint16_t *t = png_find_thumb(b.data, b.n);
    assert(t && !memcmp(t, thumb, sizeof(thumb)));
    size_t bytes = (size_t)c->w * c->h * 2;
    uint8_t *copy = malloc(b.n), *raw = malloc(png_raw_bytes(&info));
    void *work = malloc(music_inflate_work());
    uint16_t *out = malloc(bytes * 2);
    memcpy(copy, b.data, b.n);
    assert(png_read_layers(copy, b.n, &info, inflate, work, out));
    assert(!memcmp(out, c->layer[0], bytes * c->layers));
    memcpy(copy, b.data, b.n);
    assert(png_read(copy, b.n, &info, inflate, work, raw, out));
    for (int i = 0; i < c->w * c->h; i++)
        assert(page.px[i] & 0x8000 ? out[i] == page.px[i] : out[i] == 0);
    // Damaged files must be refused or survive, never read outside.
    for (int i = 0; i < 300; i++)
    {
        size_t n = at(3) ? b.n : (size_t)at(b.n);
        uint8_t *bad = malloc(n + 1);
        memcpy(bad, b.data, n);
        for (int k = at(8) + 1; k-- && n;) bad[at(4) ? at(n < 400 ? n : 400) : at(n)] = rand();
        png_info_t j;
        if (png_info(bad, n, &j) && j.w * j.h <= c->w * c->h)
        {
            uint8_t *two = malloc(n + 1), *r = malloc(png_raw_bytes(&j) + 1);
            memcpy(two, bad, n);
            png_find_thumb(bad, n);
            png_read_layers(two, n, &j, inflate, work, out);
            png_read(bad, n, &j, inflate, work, r, out);
            free(two); free(r);
        }
        free(bad);
    }
    printf("%s: %zu bytes, type %d\n", name, size, info.type);
    free(copy); free(raw); free(work); free(out); free(b.data);
}

static void stroke(canvas_t *c, int ink, int size, uint16_t color, int y, int seed)
{
    pen_t pen = {ink, size, 0, color, seed};
    canvas_pen_down(c, &pen, 20 * 16, y * 16);
    for (int x = 28; x <= 236; x += 8)
    {
        int d = (x / 8) % 8;
        canvas_pen_move(c, x * 16, (y + (d < 4 ? d : 8 - d) * 2 - 4) * 16);
        if (ink == INK_SPRAY) canvas_pen_rest(c);
    }
    canvas_pen_up(c);
}

// Drawn again from its trail, a picture is the same, whatever was undone.
static void test_trail(int w, int h, int layers, size_t room, size_t ring, int seed)
{
    canvas_t *c = malloc(sizeof(*c)), *d = malloc(sizeof(*d));
    size_t bytes = (size_t)w * h * 2 * layers;
    void *mem = malloc(canvas_bytes(w, h, layers)), *undo = malloc(ring);
    void *mem2 = malloc(canvas_bytes(w, h, layers)), *undo2 = malloc(65536);
    uint8_t *data = malloc(room);
    trail_t t;
    replay_t *r = malloc(sizeof(*r));
    assert(canvas_init(c, mem, w, h, layers, undo, ring));
    canvas_wipe(c, PAPER_LINED);
    srand(seed);
    trail_start(&t, c, data, room, 0);
    int full = 0, same = 0;
    for (int round = 0; round < 60; round++)
    {
        for (int i = at(6); i--;) operation(c);
        if (!at(4)) canvas_paper(c, at(PAPER_COUNT));
        for (int i = at(round % 7 ? 3 : 20); i--;) canvas_undo(c);
        for (int i = at(6); i--;) canvas_redo(c);
        if (round == 20 && t.at) trail_start(&t, c, data, room, t.at);    // saved and opened again
        if (round == 20) { c->count = c->done = 0; }
        assert(t.at <= t.end && t.end <= room);
        if (!t.at) continue;
        if (!replay_open(r, data, t.at)) { printf("trail damaged, seed %d round %d\n", seed, round); abort(); }
        if (t.missed) { full++; continue; }
        assert(canvas_init(d, mem2, w, h, layers, undo2, 65536));
        while (replay_run(r, d, 1 + at(400), NULL)) {}
        if (r->cost != r->total || memcmp(c->layer[0], d->layer[0], bytes))
        {
            printf("trail differs, seed %d round %d, %u of %u\n", seed, round, r->cost, r->total);
            abort();
        }
        same++;
        if (round % 10 == 9)
        {
            // Anything may be in a file.
            uint8_t *bad = malloc(t.at);
            for (int k = 0; k < 20; k++)
            {
                uint32_t n = at(3) ? t.at : at(t.at) + 1;
                memcpy(bad, data, n);
                for (int j = at(5) + 1; j--;) bad[at(n)] = rand();
                replay_open(r, bad, n);
                canvas_wipe(d, 0);
                for (int j = 0; j < 40 && replay_run(r, d, 100, NULL); j++) {}
            }
            free(bad);
        }
    }
    printf("trail %d x %d: %d the same, %d full, %u bytes\n", w, h, same, full, t.at);
    assert(same > 5 || full > 5);
    // In the file and out of it.
    if (t.at && layers == 2 && w == 256)
    {
        static pack_t pack;
        png_page_t page = {.w = w, .h = h, .px = c->flat, .layer = {c->layer[0], c->layer[1]}, .count = 2,
                           .trail = data, .trail_bytes = t.at};
        buffer_t b = {0};
        assert(png_write(&pack, &page, sink, &b, NULL));
        png_info_t info;
        assert(png_info(b.data, b.n, &info));
        void *work = malloc(music_inflate_work());
        uint8_t *out = malloc(bytes), *back = malloc(room), *two = malloc(b.n);
        memcpy(two, b.data, b.n);
        size_t packed = png_read_trail(b.data, b.n, &info, inflate, work, NULL, 0);
        assert(packed && png_read_layers(b.data, b.n, &info, inflate, work, (uint16_t *)out));
        assert(!memcmp(out, c->layer[0], bytes));
        assert(png_read_trail(b.data, b.n, &info, inflate, work, back, room) == t.at && !memcmp(back, data, t.at));
        assert(!png_read_trail(two, b.n, &info, inflate, work, back, t.at / 2));
        free(work); free(out); free(back); free(two); free(b.data);
    }
    free(mem); free(undo); free(mem2); free(undo2); free(data); free(r); free(c); free(d);
}

static void samples(const char *dir)
{
    char name[256];
    canvas_t *c = malloc(sizeof(*c));
    void *mem = malloc(canvas_bytes(256, 192, 2)), *undo = malloc(1 << 20);
    assert(canvas_init(c, mem, 256, 192, 2, undo, 1 << 20));
    static const uint16_t colors[] = {0x9084, 0x8000 | 5 | 6 << 5 | 20 << 10, 0x8000 | 25 | 5 << 5 | 6 << 10,
                                      0x8000 | 30 | 20 << 5 | 3 << 10, 0x8000 | 31 | 30 << 5 | 10 << 10,
                                      0x8000 | 28 | 9 << 5 | 12 << 10, 0x8000 | 8 | 18 << 5 | 26 << 10,
                                      0x8000 | 6 | 20 << 5 | 9 << 10, 0x8000 | 28 | 14 << 5 | 24 << 10, 0x8000, 0};
    for (int paper = 0; paper < PAPER_COUNT; paper++)
    {
        canvas_wipe(c, paper);
        c->active = 1;
        for (int ink = 0; ink < INK_ERASER; ink++)
            stroke(c, ink, ink == INK_PENCIL ? 2 : ink == INK_PEN ? 3 : ink == INK_SPRAY ? 20 : 12,
                   paper >= PAPER_BLACK ? canvas_mix(colors[ink], 0xffff, 18) : colors[ink], 12 + ink * 18, ink);
        check_flat(c);
        snprintf(name, sizeof(name), "%s/paper%d.png", dir, paper);
        test_png(name, c, false, 0);
    }
    canvas_wipe(c, PAPER_WHITE);
    c->active = 0;
    pen_t pen = {INK_CRAYON, 8, 0, colors[2], 3}, thin = {INK_PEN, 2, 1, colors[0], 3};
    canvas_begin(c);
    canvas_shape(c, &pen, SHAPE_OVAL, 20, 20, 110, 90);
    canvas_end(c);
    canvas_begin(c);
    canvas_shape(c, &thin, SHAPE_RECT, 130, 20, 200, 70);
    canvas_shape(c, &thin, SHAPE_OVAL_FULL, 140, 90, 190, 150);
    canvas_shape(c, &thin, SHAPE_LINE, 10, 180, 120, 100);
    canvas_end(c);
    canvas_begin(c);
    canvas_fill(c, 65, 55, colors[4], NULL);
    canvas_end(c);
    check_flat(c);
    snprintf(name, sizeof(name), "%s/shapes.png", dir);
    test_png(name, c, true, 9);
    // A picture with many colours.
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++)
            c->layer[0][y * 256 + x] = 0x8000 | (x >> 3) | (y / 6) << 5 | ((x + y) >> 4 & 31) << 10;
    canvas_flatten(c, 0, 0, 256, 192);
    snprintf(name, sizeof(name), "%s/photo.png", dir);
    test_png(name, c, false, 0);
    free(undo); free(mem); free(c);
}

static void test_gif(const char *dir)
{
    enum { W = 256, H = 192, N = 40 };
    static gif_t g;
    static uint8_t frames[N][W * H], index[W * H], work[16384];
    buffer_t b = {0};
    uint16_t palette[4] = {0xffff, 0x8000, 0x801f, 0x8000};
    assert(gif_begin(&g, W, H, "DSi-Flip 1 fps=80", sink, &b));
    for (int i = 0; i < N; i++)
    {
        for (int k = 0; k < W * H; k++)
        {
            int x = k % W - 60 - i * 3, y = k / W - 90;
            frames[i][k] = i > 30 ? rand() & 3 : x * x + y * y < 900 ? 1 : abs(y - 40) < 2 ? 2 : 0;
        }
        palette[1] = 0x8000 | (i & 31);
        assert(gif_frame(&g, frames[i], palette, 12));
    }
    assert(gif_end(&g));
    char name[256];
    snprintf(name, sizeof(name), "%s/flip.gif", dir);
    save(name, &b);
    gif_reader_t r;
    uint16_t back[4];
    {
        // Many colours, and only the part that changed.
        static uint32_t table[GIF_SLOTS];
        static uint8_t rgb[768], now[W * H];
        buffer_t wide = {0};
        for (int i = 0; i < 256; i++) { rgb[i * 3] = i; rgb[i * 3 + 1] = i >> 3 << 3; rgb[i * 3 + 2] = 255 - i; }
        assert(gif_begin_wide(&g, W, H, NULL, rgb, sink, &wide));
        int box[12][4];
        for (int i = 0; i < 12; i++)
        {
            int x = i ? at(W) : 0, y = i ? at(H) : 0, w = i ? 1 + at(W - x) : W, h = i ? 1 + at(H - y) : H;
            for (int k = 0; k < h; k++)
                for (int j = 0; j < w; j++) now[(y + k) * W + x + j] = i % 3 == 1 ? rand() : (i * 40 + j / 9 + k / 7);
            box[i][0] = x; box[i][1] = y; box[i][2] = w; box[i][3] = h;
            memcpy(frames[i], now, sizeof(now));
            assert(gif_frame_wide(&g, now, W, x, y, w, h, 10 + i, table));
        }
        assert(gif_end(&g) && gif_open(&r, wide.data, wide.n));
        memset(index, 0, sizeof(index));
        for (int i = 0; i < 12; i++)
        {
            assert(gif_next(&r, index, back, work) == 1 && r.hundredths == 10 + i);
            if (memcmp(index, frames[i], W * H)) { printf("wide frame %d differs, %d %d %d %d\n", i, box[i][0], box[i][1], box[i][2], box[i][3]); abort(); }
        }
        assert(gif_next(&r, index, back, work) == 0);
        char name[256];
        snprintf(name, sizeof(name), "%s/wide.gif", dir);
        save(name, &wide);
        free(wide.data);
        for (int i = 0; i < 12; i++)
            for (int k = 0; k < W * H; k++)
            {
                int x = k % W - 60 - i * 3, y = k / W - 90;
                frames[i][k] = x * x + y * y < 900 ? 1 : abs(y - 40) < 2 ? 2 : 0;
            }
    }
    assert(gif_open(&r, b.data, b.n));
    for (int i = 0; i < N; i++)
    {
        assert(gif_next(&r, index, back, work) == 1);
        assert(!memcmp(index, frames[i], W * H) && r.hundredths == 12 && r.colors == 4);
        assert(back[1] == (0x8000 | (i & 31)) && back[2] == 0x801f);
    }
    assert(gif_next(&r, index, back, work) == 0 && !strcmp(r.comment, "DSi-Flip 1 fps=80"));
    for (int i = 0; i < 600; i++)
    {
        size_t n = at(b.n);
        uint8_t *bad = malloc(n + 1);
        memcpy(bad, b.data, n);
        for (int k = at(6) + 1; k-- && n;) bad[at(n)] = rand();
        if (gif_open(&r, bad, n) && r.w * r.h <= W * H)
            for (int k = 0; k < 60 && gif_next(&r, index, back, work) == 1; k++) {}
        free(bad);
    }
    printf("%s: %zu bytes, %d frames\n", name, b.n, N);
    free(b.data);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    for (int seed = 0; seed < 12; seed++) test_undo(256, 192, 2, 1 << 20, seed);
    test_undo(256, 384, 2, 1 << 20, 50);
    test_undo(192, 192, 1, 256 << 10, 51);
    for (int seed = 60; seed < 66; seed++) test_undo(48 + seed, 32 + seed, 1 + seed % 2, 32768, seed);
    test_undo(16, 16, 1, 32768, 70);
    for (int seed = 0; seed < 8; seed++) test_trail(256, 192, 2, 1 << 20, 1 << 20, seed);
    test_trail(256, 192, 2, 12000, 1 << 20, 20);
    test_trail(256, 192, 2, 1 << 20, 48 << 10, 23);
    test_trail(256, 192, 2, 5000, 48 << 10, 24);
    test_trail(256, 384, 2, 1 << 20, 256 << 10, 21);
    test_trail(48, 48, 1, 1 << 20, 65536, 22);
    samples(dir);
    test_gif(dir);
    puts("studio ok");
}
