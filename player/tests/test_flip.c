// Host test of the flipbook's core (studio.twl/flip*.c): drawing against a
// slow copy of the same page, pages and undo against plain arrays, packing,
// files, and files that are damaged or come from other programs.
// usage: test_flip DIR PART, with PART 0..5, or test_flip DIR foreign.gif ...
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../studio.twl/flip.h"

enum { W = FLIP_W, H = FLIP_H, POOL = 896 * 1024 };
static uint32_t rnd = 1;
static uint32_t any(void) { rnd ^= rnd << 13; rnd ^= rnd >> 17; return rnd ^= rnd << 5; }
static int at(int n) { return any() % n; }

typedef struct { uint8_t p[2][H][W]; } slow_t;
static bool get(const flip_bits_t *b, int l, int x, int y) { return b->layer[l][y][x >> 5] >> (x & 31) & 1; }
static void same(const flip_bits_t *b, const slow_t *s)
{
    for (int l = 0; l < 2; l++) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) assert(get(b, l, x, y) == s->p[l][y][x]);
}
static bool tone_at(int tone, int x, int y)
{
    return tone == FLIP_SOLID || (tone == FLIP_HALF ? ((x + y) & 1) == 0 : (y & 3) == 0 ? (x & 3) == 0 : (y & 3) == 2 && (x & 3) == 2);
}

typedef struct { flip_t *b; void *m; } book_t;
static book_t book(size_t pool, int look)
{
    book_t k = {malloc(sizeof(flip_t)), aligned_alloc(32, (flip_bytes(pool) + 31) & ~31)};
    flip_init(k.b, k.m, pool, look);
    return k;
}
static void done(book_t k) { free(k.b); free(k.m); }

// ---------------------------------------------------------------------------
// Pen

static void round_dab(slow_t *s, const flip_pen_t *p, int x, int y)
{
    const int d = p->size;
    for (int j = 0; j < d; j++)
    {
        const int v = 2 * j + 1 - d;
        int wide = d;
        while (wide > 1 && (wide - 1) * (wide - 1) + v * v > d * d) wide -= 2;
        for (int i = (d - wide) / 2; i < d - (d - wide) / 2; i++)
        {
            const int px = x - d / 2 + i, py = y - d / 2 + j;
            if (px < 0 || py < 0 || px >= W || py >= H) continue;
            if (p->clear) s->p[p->layer][py][px] = 0;
            else if (tone_at(p->tone, px, py)) s->p[p->layer][py][px] = 1;
        }
    }
}

// A stroke written down plainly: the whole way as points, then the corners
// out, then one dab a point.
static int way[60000][2], ways;
static void go_to(int x, int y)
{
    int cx = way[ways - 1][0], cy = way[ways - 1][1], dx = abs(x - cx), dy = -abs(y - cy), sx = x > cx ? 1 : -1, sy = y > cy ? 1 : -1, e = dx + dy;
    while (cx != x || cy != y)
    {
        const int e2 = 2 * e;
        if (e2 >= dy) { e += dy; cx += sx; }
        if (e2 <= dx) { e += dx; cy += sy; }
        way[ways][0] = cx; way[ways++][1] = cy;
    }
}
static int pix(double v, int size) { return (int)floor((v + (size & 1 ? 0 : 8)) / 16); }
static void slow_stroke(slow_t *s, const flip_pen_t *pen, int (*q)[2], int n)
{
    ways = 0;
    way[ways][0] = pix(q[0][0], pen->size); way[ways++][1] = pix(q[0][1], pen->size);
    int px = q[0][0], py = q[0][1], mx = px, my = py;
    for (int i = 1; i < n; i++)
    {
        if (q[i][0] == px && q[i][1] == py) continue;
        const int nx = (px + q[i][0]) >> 1, ny = (py + q[i][1]) >> 1;
        const int far = (abs(px - mx) + abs(py - my) + abs(nx - px) + abs(ny - py)) >> 4;
        int k = 0;
        while (k < 5 && far > 3 << k) k++;
        for (int j = 1; j <= 1 << k; j++)
        {
            const double t = (double)j / (1 << k), a = (1 - t) * (1 - t), m = 2 * t * (1 - t), z = t * t;
            go_to(pix(floor(a * mx + m * px + z * nx + (k ? .5 : 0)), pen->size), pix(floor(a * my + m * py + z * ny + (k ? .5 : 0)), pen->size));
        }
        mx = nx; my = ny; px = q[i][0]; py = q[i][1];
    }
    go_to(pix(px, pen->size), pix(py, pen->size));
    int last = -1;
    for (int i = 0; i < ways; i++)
    {
        if (pen->size <= 2 && last >= 0 && i + 1 < ways && abs(way[i + 1][0] - way[last][0]) == 1 && abs(way[i + 1][1] - way[last][1]) == 1) continue;
        // No gap: every dab touches the one before.
        if (last >= 0) assert(abs(way[i][0] - way[last][0]) <= 1 && abs(way[i][1] - way[last][1]) <= 1);
        round_dab(s, pen, way[i][0], way[i][1]);
        last = i;
    }
}

static void random_stroke(flip_t *b, slow_t *s)
{
    int q[60][2], n = 1 + at(50);
    q[0][0] = at(W * 16); q[0][1] = at(H * 16);
    const int fast = 1 << (3 + at(7));
    for (int i = 1; i < n; i++) for (int k = 0; k < 2; k++) q[i][k] = q[i - 1][k] + at(2 * fast + 1) - fast;
    for (int i = 0; i < n; i++)
    {
        if (q[i][0] < -900) q[i][0] = -900;
        if (q[i][1] < -900) q[i][1] = -900;
        if (q[i][0] > (W + 60) * 16) q[i][0] = (W + 60) * 16;
        if (q[i][1] > (H + 60) * 16) q[i][1] = (H + 60) * 16;
    }
    static const uint8_t sizes[] = {1, 1, 2, 2, 3, 4, 6, 10, 16, 20, 24};
    const flip_pen_t pen = {sizes[at(11)], at(3), at(2), at(4) == 0};
    flip_pen_down(b, &pen, q[0][0], q[0][1]);
    for (int i = 1; i < n; i++) flip_pen_move(b, q[i][0], q[i][1]);
    flip_pen_up(b);
    if (s) slow_stroke(s, &pen, q, n);
}

static void slow_fill(slow_t *s, int x, int y, int layer, int tone)
{
    static uint8_t in[H][W];
    static int queue[W * H];
    int kind[2] = {s->p[0][y][x], 0}, n = 0;
    kind[1] = kind[0] ? 0 : s->p[1][y][x];
    memset(in, 0, sizeof(in));
#define LOOKS(a, b) (s->p[0][b][a] == kind[0] && (kind[0] || s->p[1][b][a] == kind[1]))
    queue[n++] = y * W + x;
    in[y][x] = 1;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 4; k++)
        {
            const int a = queue[i] % W + (k == 0) - (k == 1), b = queue[i] / W + (k == 2) - (k == 3);
            if (a < 0 || b < 0 || a >= W || b >= H || in[b][a] || !LOOKS(a, b)) continue;
            in[b][a] = 1;
            queue[n++] = b * W + a;
        }
    for (int i = 0; i < n; i++) s->p[layer][queue[i] / W][queue[i] % W] = tone_at(tone, queue[i] % W, queue[i] / W);
}

static void test_drawing(void)
{
    book_t k = book(POOL, 0);
    flip_t *b = k.b;
    static slow_t s, steps[80];
    memset(&s, 0, sizeof(s));
    int kept = 0;
    bool ahead = false;     // a step was taken back and nothing changed since
    for (int round = 0; round < 700; round++)
    {
        if (round % 90 == 0) { flip_clear(b); memset(&s, 0, sizeof(s)); flip_reset(b, 0); kept = 0; ahead = false; }
        const slow_t before = s;
        const int what = at(12);
        if (what < 8) random_stroke(b, &s);
        else if (what < 10)
        {
            const int x = at(W), y = at(H), l = at(2), t = at(3);
            flip_fill(b, x, y, l, t);
            slow_fill(&s, x, y, l, t);
        }
        else if (what == 10)
        {
            // Move a piece around, some of it over the edge.
            const int x = at(W + 40) - 20, y = at(H + 40) - 20, w = 1 + at(120), h = 1 + at(120);
            if (flip_lift(b, x, y, w, h))
            {
                int dx = 0, dy = 0;
                for (int i = at(5); i >= 0; i--) { flip_shift(b, at(300) - 150, at(300) - 150); dx = b->dx; dy = b->dy; }
                slow_t n = s;
                for (int l = 0; l < 2; l++)
                {
                    for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) if (i >= x && i < x + w && j >= y && j < y + h) n.p[l][j][i] = 0;
                    for (int j = 0; j < H; j++) for (int i = 0; i < W; i++)
                        if (i >= x && i < x + w && j >= y && j < y + h && s.p[l][j][i] && i + dx >= 0 && i + dx < W && j + dy >= 0 && j + dy < H) n.p[l][j + dy][i + dx] = 1;
                }
                s = n;
                same(b->now, &s);
                if (at(2)) flip_drop(b);
                else assert(flip_begin(b) && !flip_end(b));     // any other operation puts it down
            }
        }
        else
        {
            const int x = at(W - 30), y = at(H - 30), w = 1 + at(30), h = 1 + at(30);
            bool some = false;
            for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) some |= s.p[0][j][i] || s.p[1][j][i];
            assert(flip_area_copy(b, x, y, w, h) == some);
            if (some)
            {
                assert(flip_area_paste(b));
                flip_shift(b, 3, 2);
                flip_drop(b);
                for (int l = 0; l < 2; l++) for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++)
                    if (before.p[l][j][i] && i + 3 < W && j + 2 < H) s.p[l][j + 2][i + 3] = 1;
            }
        }
        same(b->now, &s);
        if (memcmp(&before, &s, sizeof(s)))
        {
            if (kept == 80) memmove(steps, steps + 1, sizeof(s) * --kept);
            steps[kept++] = before;
            ahead = false;
        }
        if (at(15) == 0)
        {
            // Back as far as it goes (at least 20 steps), and forward again.
            const slow_t here = s;
            int n = 0;
            while (flip_undo(b)) { n++; assert(n <= kept); same(b->now, &steps[kept - n]); }
            assert(n >= (kept < 20 ? kept : 20));
            for (int i = n; i > 0; i--) { assert(flip_redo(b)); same(b->now, i > 1 ? &steps[kept - i + 1] : &here); }
            assert(flip_can_redo(b) == ahead);
            if (at(2) && n)
            {
                assert(flip_undo(b));
                s = steps[--kept];
                ahead = true;
            }
        }
    }
    done(k);
    puts("drawing, fill, pieces and undo: 700 rounds equal the slow copy");
}

// A thin line has one pixel a step and no knots.
static void test_line(void)
{
    book_t k = book(POOL, 0);
    for (int round = 0; round < 200; round++)
    {
        flip_reset(k.b, 0);
        const double a = round * M_PI / 100, len = 85;
        const flip_pen_t pen = {1, 0, 0, false};
        flip_pen_down(k.b, &pen, 128 * 16 + 8, 96 * 16 + 8);
        for (int i = 1; i <= 8; i++) flip_pen_move(k.b, 128 * 16 + 8 + (int)(cos(a) * len * 2 * i), 96 * 16 + 8 + (int)(sin(a) * len * 2 * i));
        flip_pen_up(k.b);
        int n = 0;
        for (int y = 1; y < H - 1; y++) for (int x = 1; x < W - 1; x++)
        {
            if (!get(k.b->now, 0, x, y)) continue;
            n++;
            const bool e = get(k.b->now, 0, x + 1, y), w = get(k.b->now, 0, x - 1, y), s = get(k.b->now, 0, x, y + 1), o = get(k.b->now, 0, x, y - 1);
            assert(!((e || w) && (s || o)));
        }
        const int want = (int)fmax(fabs(cos(a) * len), fabs(sin(a) * len)) + 1;
        if (abs(n - want) > 2) printf("direction %d: %d pixels for %d\n", round, n, want);
        assert(abs(n - want) <= 4);
    }
    done(k);
    puts("thin lines: 200 directions without gaps or knots");
}

// ---------------------------------------------------------------------------
// Pages

static void random_page(flip_bits_t *p, int kind)
{
    memset(p, 0, sizeof(*p));
    if (kind == 0) { uint32_t *v = p->layer[0][0]; for (int i = 0; i < FLIP_RAW / 4; i++) v[i] = any(); }
    else if (kind == 1) for (int i = 0; i < 400; i++) p->layer[at(2)][at(H)][at(8)] |= 1u << at(32);
    else if (kind == 2) for (int y = 0; y < H; y++) for (int x = 0; x < 8; x++) p->layer[y & 1][y][x] = y & 1 ? 0xaaaaaaaa : 0x55555555;
    else if (kind == 3) memset(p, 0xff, sizeof(*p));
}

static void test_packing(void)
{
    book_t k = book(POOL, 0);
    static uint8_t out[FLIP_PACKED + 16], bad[FLIP_PACKED + 16];
    static flip_bits_t p, q;
    size_t drawn = 0, most = 0;
    int lines = 0;
    for (int i = 0; i < 600; i++)
    {
        const int kind = i & 7;
        if (kind < 4) random_page(&p, kind);
        else
        {
            if (kind == 4) flip_reset(k.b, 0);
            for (int n = 0; n < 6; n++) random_stroke(k.b, NULL);
            if (kind == 7) flip_fill(k.b, at(W), at(H), at(2), at(3));
            p = *k.b->now;
        }
        memset(out, 0x5a, sizeof(out));
        const size_t n = flip_pack(&p, out);
        assert(n <= FLIP_PACKED && n <= FLIP_RAW + 1);
        for (int j = 0; j < 16; j++) assert(out[(n < FLIP_PACKED ? n : FLIP_PACKED) + j] == 0x5a || n + j >= sizeof(out));
        assert(flip_unpack(out, n, &q) && !memcmp(&p, &q, sizeof(p)));
        if (kind >= 4) { drawn += n; lines++; }
        if (n > most) most = n;
        assert(!flip_unpack(out, n - 1, &q) && !flip_unpack(out, 0, &q));
        for (int j = 0; j < 20; j++)
        {
            size_t m = 1 + at(n);
            uint8_t *tight = malloc(m);
            memcpy(tight, out, m);
            for (int z = at(5); z >= 0; z--) tight[at(at(2) ? m : m < 100 ? m : 100)] = any();
            flip_unpack(tight, m, &q);
            free(tight);
        }
    }
    (void)bad;
    printf("packing: 600 pages, drawn ones %zu bytes on average of %d, the largest %zu\n", drawn / lines, FLIP_RAW, most);
    done(k);
}

enum { MOST = FLIP_PAGES };
typedef struct { uint32_t id; uint8_t look; } plain_t;

// A page is marked with a number that can be read back from its pixels.
static void mark_page(flip_t *b, uint32_t id)
{
    flip_begin(b);
    memset(b->now, 0, sizeof(*b->now));
    if (id) for (int y = 20; y < 40; y++) { b->now->layer[0][y][2] = id; b->now->layer[1][y + 50][3] = ~id * (y & 1); }
    flip_end(b);
}
static uint32_t page_mark(const flip_t *b, int i)
{
    static flip_bits_t p;
    flip_read(b, i, &p);
    for (int y = 21; y < 40; y++) assert(p.layer[0][y][2] == p.layer[0][20][2]);
    return p.layer[0][20][2];
}

static void sound(const flip_t *b)
{
    // The bookkeeping of the pool agrees with who uses it.
    static int refs[FLIP_BLOCKS];
    memset(refs, 0, sizeof(refs));
    for (int i = 0; i < b->head->count; i++) if (b->head->leaf[i].block != FLIP_NONE) refs[b->head->leaf[i].block]++;
    for (int i = 0; i < b->clips; i++) if (b->clip[i].block != FLIP_NONE) refs[b->clip[i].block]++;
    uint32_t steps = 0, live = 0;
    for (int i = 0; i < b->steps; i++)
        if (b->step[i].block != FLIP_NONE) { refs[b->step[i].block]++; steps += 4 + ((b->block[b->step[i].block].size + 3) & ~3); }
    if (b->area != FLIP_NONE) refs[b->area]++;
    for (int i = 0; i < FLIP_BLOCKS; i++)
    {
        assert(refs[i] == b->block[i].refs);
        if (!refs[i]) continue;
        live += 4 + ((b->block[i].size + 3) & ~3);
        assert(b->block[i].at + b->block[i].size <= b->head->used);
    }
    assert(live == b->live && steps == b->steps_live && b->head->used <= b->cap);
}

static void test_pages(void)
{
    book_t k = book(POOL, 0);
    flip_t *b = k.b;
    static plain_t list[2 * MOST], clip[MOST], t[2 * MOST];
    int n = 1, clips = 0;
    uint32_t next = 1;
    list[0] = (plain_t){0, 0};
    for (int round = 0; round < 6000; round++)
    {
        const int i = at(n), c = 1 + at(n - i < 12 ? n - i : 12);
        switch (at(9))
        {
        case 0: case 1:
            if (flip_go(b, i)) { mark_page(b, next); list[i].id = next++; }
            break;
        case 2:
        {
            bool ok = flip_insert(b, i + 1, at(2));
            assert(ok == (n < MOST));
            if (ok)
            {
                memmove(list + i + 2, list + i + 1, sizeof(*list) * (n - i - 1));
                list[i + 1] = (plain_t){0, list[i].look};
                n++;
                assert(flip_at(b) == i + 1);
            }
            break;
        }
        case 3:
            if (n + c <= MOST)
            {
                assert(flip_repeat(b, i, c));
                memmove(list + i + 2 * c, list + i + c, sizeof(*list) * (n - i - c));
                memcpy(list + i + c, list + i, sizeof(*list) * c);
                n += c;
            }
            else assert(!flip_repeat(b, i, c));
            break;
        case 4:
            if (n > 40 || at(3) == 0)
            {
                assert(flip_delete(b, i, c));
                memcpy(clip, list + i, sizeof(*list) * c);
                clips = c;
                memmove(list + i, list + i + c, sizeof(*list) * (n - i - c));
                n -= c;
                if (!n) { n = 1; list[0] = (plain_t){0, clip[0].look}; }
            }
            break;
        case 5:
        {
            const int to = at(n - c + 1);
            flip_go(b, at(n));
            const uint32_t open = page_mark(b, flip_at(b));
            assert(flip_move(b, i, c, to) && page_mark(b, flip_at(b)) == open);
            memcpy(t, list + i, sizeof(*list) * c);
            memmove(list + i, list + i + c, sizeof(*list) * (n - i - c));
            memmove(list + to + c, list + to, sizeof(*list) * (n - c - to));
            memcpy(list + to, t, sizeof(*list) * c);
            break;
        }
        case 6:
            assert(flip_copy(b, i, c));
            memcpy(clip, list + i, sizeof(*list) * c);
            clips = c;
            break;
        case 7:
        {
            const int got = flip_paste(b, i), want = clips > MOST - n ? MOST - n : clips;
            assert(got == want);
            memmove(list + i + got, list + i, sizeof(*list) * (n - i));
            memcpy(list + i, clip, sizeof(*list) * got);
            n += got;
            break;
        }
        case 8:
            if (flip_go(b, i))
            {
                const int look = FLIP_LOOK(at(3), at(3), at(2));
                flip_set_look(b, look);
                list[i].look = look;
            }
        }
        assert(flip_count(b) == n);
        if (round % 7 == 0) sound(b);
        if (round % 40 == 0)
            for (int j = 0; j < n; j++) assert(page_mark(b, j) == list[j].id && flip_look(b, j) == list[j].look);
    }
    // Undo belongs to its page, also after a visit to another.
    flip_reset(b, 0);
    for (int i = 0; i < 25; i++) mark_page(b, 100 + i);
    assert(flip_insert(b, 1, true) && flip_length(b) == 1);
    for (int i = 0; i < 25; i++) mark_page(b, 200 + i);
    assert(flip_length(b) == 2);
    assert(flip_go(b, 0));
    for (int i = 24; i > 0; i--) { assert(flip_undo(b)); assert(page_mark(b, 0) == (uint32_t)(99 + i)); }
    assert(flip_go(b, 1) && page_mark(b, 1) == 224);
    for (int i = 24; i > 0; i--) { assert(flip_undo(b)); assert(page_mark(b, 1) == (uint32_t)(199 + i)); }
    assert(flip_go(b, 0) && flip_redo(b) && page_mark(b, 0) == 101);
    done(k);
    puts("pages: 6000 operations equal a plain list");
}

static void test_full(void)
{
    // Pages of noise do not get smaller: the pool fills, nothing gets lost.
    book_t k = book(200 * 1024, 0);
    flip_t *b = k.b;
    static flip_bits_t want[40], p;
    int n = 0;
    for (;; n++)
    {
        assert(flip_begin(b));
        random_page(b->now, 0);
        want[n] = *b->now;
        flip_end(b);
        sound(b);
        if (!flip_insert(b, n + 1, false)) break;
        assert(n < 39);
    }
    assert(n >= 12);
    assert(!flip_begin(b));
    for (int i = 0; i <= n; i++) { flip_read(b, i, &p); assert(!memcmp(&p, &want[i], sizeof(p))); }
    for (int i = n; i >= 0; i--) { assert(flip_go(b, i)); assert(!memcmp(b->now, &want[i], sizeof(p))); }
    assert(flip_delete(b, 0, 3) && flip_begin(b));      // the copy of them gives way
    flip_end(b);
    for (int i = 3; i <= n; i++) { flip_read(b, i - 3, &p); assert(!memcmp(&p, &want[i], sizeof(p))); }
    sound(b);
    // At least 20 steps, also with the most expensive changes.
    book_t big = book(POOL, 0);
    static flip_bits_t old[30];
    for (int i = 0; i < 30; i++)
    {
        old[i] = *big.b->now;
        assert(flip_begin(big.b));
        random_page(big.b->now, 0);
        flip_end(big.b);
    }
    for (int i = 29; i >= 0; i--) { assert(flip_undo(big.b)); assert(!memcmp(big.b->now, &old[i], sizeof(p))); }
    done(big);
    printf("full: %d pages of noise in 200 KB, then a clear no\n", n + 1);
    done(k);
}

// ---------------------------------------------------------------------------
// Seeing

static void test_view(void)
{
    book_t k = book(POOL, 0);
    static uint16_t out[W * H], ref[W * H];
    static flip_bits_t a, c;
    static flip_row_t near[H], far[H];
    for (int round = 0; round < 60; round++)
    {
        flip_reset(k.b, 0);
        for (int i = 0; i < 5; i++) random_stroke(k.b, NULL);
        a = *k.b->now;
        for (int i = 0; i < 5; i++) random_stroke(k.b, NULL);
        c = *k.b->now;
        const int look = FLIP_LOOK(at(3), at(3), at(2));
        flip_colors_t col;
        flip_colors(look, &col);
        col.ghost[0] = flip_ghost_color(look, 0);
        col.ghost[1] = flip_ghost_color(look, 1);
        flip_ghost(&c, near);
        flip_ghost(&a, far);
        int x0 = at(W), x1 = x0 + 1 + at(W - x0), y0 = at(H), y1 = y0 + 1 + at(H - y0);
        if (round < 5) { x0 = y0 = 0; x1 = W; y1 = H; }
        for (int i = 0; i < W * H; i++) out[i] = ref[i] = i;
        flip_show(out, &a, at(4) ? near : NULL, far, &col, 0, 0, 0, 0);
        const bool one = at(4), two = at(4);
        flip_show(out, &a, one ? near : NULL, two ? far : NULL, &col, x0, y0, x1, y1);
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++)
            ref[y * W + x] = get(&a, 0, x, y) ? col.ink[0] : get(&a, 1, x, y) ? col.ink[1] :
                one && (get(&c, 0, x, y) || get(&c, 1, x, y)) ? col.ghost[0] :
                two && (get(&a, 0, x, y) || get(&a, 1, x, y)) ? col.ghost[1] : col.paper;
        assert(!memcmp(out, ref, sizeof(out)));
        // Small views: the share of every pixel, reckoned in fractions.
        static const int sizes[][2] = {{144, 108}, {44, 33}, {94, 72}, {128, 96}, {152, 114}, {160, 120}};
        const int w = sizes[round % 6][0], h = sizes[round % 6][1];
        static uint16_t small[160 * 120], part[160 * 120];
        flip_small(&a, look, w, h, 16, small, w, 0, 0, w, h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        {
            double cover[2] = {0, 0};
            for (int j = y * H / h; j < H && j * h < (y + 1) * H; j++) for (int i = x * W / w; i < W && i * w < (x + 1) * W; i++)
            {
                const double sx = fmin((i + 1) * w, (x + 1) * W) - fmax(i * w, x * W), sy = fmin((j + 1) * h, (y + 1) * H) - fmax(j * h, y * H);
                if (sx <= 0 || sy <= 0) continue;
                if (get(&a, 0, i, j)) cover[0] += sx * sy / (W * H);
                else if (get(&a, 1, i, j)) cover[1] += sx * sy / (W * H);
            }
            for (int s = 0; s < 15; s += 5)
            {
                const double v = (col.paper >> s & 31) * (1 - cover[0] - cover[1]) + (col.ink[0] >> s & 31) * cover[0] + (col.ink[1] >> s & 31) * cover[1];
                assert(fabs(v - (small[y * w + x] >> s & 31)) < 5);
            }
        }
        x0 = at(w); x1 = x0 + 1 + at(w - x0); y0 = at(h); y1 = y0 + 1 + at(h - y0);
        memcpy(part, small, sizeof(part));
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) part[y * w + x] = 0;
        flip_small(&a, look, w, h, 16, part, w, x0, y0, x1, y1);
        assert(!memcmp(part, small, sizeof(uint16_t) * w * h));
        int d0, d1;
        const bool differ = flip_differ(&a, &c, &d0, &d1);
        for (int y = 0; y < H; y++)
        {
            const bool row = memcmp(a.layer[0][y], c.layer[0][y], 32) || memcmp(a.layer[1][y], c.layer[1][y], 32);
            if (row) assert(differ && y >= d0 && y < d1);
            if (differ && (y == d0 || y == d1 - 1)) assert(row);
        }
    }
    done(k);
    puts("views: pages, ghosts and small pictures equal the reference");
}

static void test_time(void)
{
    for (int i = 0; i < 11; i++)
    {
        assert(flip_speed_index(flip_speeds[i]) == i);
        for (int n = 0; n < 400; n++)
        {
            // Page n starts at n / speed seconds, not a frame earlier.
            const uint32_t start = (uint32_t)((n * 10000ull + flip_speeds[i] - 1) / flip_speeds[i]);
            assert(flip_frame_at(start, flip_speeds[i], 0, 1000, false) == n);
            if (start) assert(flip_frame_at(start - 1, flip_speeds[i], 0, 1000, false) == n - 1);
        }
    }
    assert(flip_frame_at(100000, 80, 2, 10, true) == (800 + 2) % 10 && flip_frame_at(100000, 80, 2, 10, false) == -1);
    puts("time ok");
}

// ---------------------------------------------------------------------------
// Files

typedef struct { uint8_t *data; size_t n, cap; } buffer_t;
static bool sink(void *ctx, const void *data, size_t n)
{
    buffer_t *b = ctx;
    if (b->n + n > b->cap) { b->cap = (b->n + n) * 2; b->data = realloc(b->data, b->cap); }
    memcpy(b->data + b->n, data, n);
    b->n += n;
    return true;
}
static bool reader(void *ctx, uint32_t from, void *out, uint32_t n)
{
    const buffer_t *b = ctx;
    if (from > b->n || n > b->n - from) return false;
    memcpy(out, b->data + from, n);
    return true;
}
static void save(const char *dir, const char *name, const buffer_t *b)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(b->data, 1, b->n, f) == b->n);
    fclose(f);
}

static void equal_books(const flip_t *a, const flip_t *b, bool only_seen)
{
    static flip_bits_t p, q;
    const int n = flip_length(a);
    assert(flip_count(b) == n);
    for (int i = 0; i < n; i++)
    {
        flip_read(a, i, &p);
        flip_read(b, i, &q);
        if (!only_seen) { assert(!memcmp(&p, &q, sizeof(p)) && flip_look(a, i) == flip_look(b, i)); continue; }
        flip_colors_t c, d;
        flip_colors(flip_look(a, i), &c);
        flip_colors(flip_look(b, i), &d);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
        {
            const uint16_t u = get(&p, 0, x, y) ? c.ink[0] : get(&p, 1, x, y) ? c.ink[1] : c.paper;
            const uint16_t v = get(&q, 0, x, y) ? d.ink[0] : get(&q, 1, x, y) ? d.ink[1] : d.paper;
            assert(u == v);
        }
    }
}

static void script(const char *dir, const char *name, const flip_t *b)
{
    // For the check with other programs: the colours each page must have.
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.raw", dir, name);
    FILE *f = fopen(path, "wb");
    assert(f);
    static flip_bits_t p;
    static uint16_t px[W * H];
    for (int i = 0; i < flip_length(b); i++)
    {
        flip_read(b, i, &p);
        flip_colors_t c;
        flip_colors(flip_look(b, i), &c);
        flip_show(px, &p, NULL, NULL, &c, 0, 0, W, H);
        fwrite(px, 2, W * H, f);
    }
    fclose(f);
}

static void test_files(const char *dir, int first, int step)
{
    static uint8_t work[FLIP_WRITE_WORK] __attribute__((aligned(8))), frames[FLIP_FRAMES_WORK] __attribute__((aligned(8)));
    book_t a = book(POOL, 0), c = book(POOL, 0), small = book(20 * 1024, 0);
    for (int i = first; i < 11; i += step)
    {
        flip_t *b = a.b;
        flip_reset(b, 0);
        b->head->speed = flip_speeds[i];
        b->head->loop = i != 3;
        const int pages = i == 0 ? 1 : i == 10 ? 300 : 12 + i;
        for (int k = 0; k < pages; k++)
        {
            if (k) assert(k % 5 == 4 ? flip_repeat(b, flip_at(b), 1) : flip_insert(b, k, false));
            if (k % 7 == 3) flip_set_look(b, FLIP_LOOK(at(3), at(3), at(2)));
            if (k % 5 != 4) for (int n = 0; n < 3; n++) random_stroke(b, NULL);
            if (k % 11 == 5) flip_fill(b, at(W), at(H), at(2), at(3));
        }
        if (i & 1) assert(flip_insert(b, flip_count(b), true) && flip_length(b) == pages);
        buffer_t file = {0};
        assert(flip_write(b, work, sink, &file, NULL));
        char name[32];
        snprintf(name, sizeof(name), "film%02d.gif", i);
        save(dir, name, &file);
        script(dir, name, b);
        assert(flip_load(c.b, file.n, reader, &file, false, NULL) == FLIP_OK);
        sound(c.b);
        equal_books(b, c.b, false);
        assert(c.b->head->speed == flip_speeds[i] && c.b->head->loop == (i != 3));
        // Continued and saved again without a change, the file is the same.
        buffer_t again = {0};
        assert(flip_write(c.b, work, sink, &again, NULL) && again.n == file.n && !memcmp(again.data, file.data, file.n));
        // A small pool takes the first pages.
        assert(flip_load(small.b, file.n, reader, &file, true, NULL) == FLIP_OK && flip_count(small.b) >= 1);
        // A picture that was changed: the block is not used any more, the pictures are.
        file.data[file.n - 60] ^= 1;
        assert(flip_load(c.b, file.n, reader, &file, false, NULL) == FLIP_FRAMES);
        file.data[file.n - 60] ^= 1;
        assert(flip_load_frames(c.b, file.data, file.n, frames, false, NULL));
        equal_books(b, c.b, true);
        assert(c.b->head->speed == flip_speeds[i]);
        printf("%s: %d pages, %zu bytes, %d.%d a second\n", name, pages, file.n, flip_speeds[i] / 10, flip_speeds[i] % 10);
        // A draft.
        size_t n;
        const uint8_t *d = flip_draft(b, "more", 4, &n);
        assert(d && !memcmp(d + (n -= 4), "more", 4));
        uint8_t *copy = malloc(n);
        memcpy(copy, d, n);
        assert(flip_restore(c.b, copy, n));
        sound(c.b);
        assert(flip_count(c.b) == flip_count(b) && flip_at(c.b) == flip_at(b) && flip_length(c.b) == flip_length(b));
        const int rounds = i == 10 ? 60 : 400;
        for (int k = 0; k < rounds; k++)
        {
            uint8_t *bad = malloc(n);
            memcpy(bad, copy, n);
            for (int z = at(4); z >= 0; z--) bad[at(at(2) ? n : 2600 < n ? 2600 : n)] = any();
            const size_t m = at(4) ? n : at(n);
            if (flip_restore(c.b, bad, m))
            {
                sound(c.b);
                random_stroke(c.b, NULL);
                flip_go(c.b, at(flip_count(c.b)));
                random_stroke(c.b, NULL);
                flip_commit(c.b);
            }
            free(bad);
        }
        free(copy);
        // Damaged files.
        for (int k = 0; k < rounds; k++)
        {
            const size_t m = at(3) ? file.n : (size_t)at(file.n);
            buffer_t bad = {malloc(m + 1), m, m};
            memcpy(bad.data, file.data, m);
            for (int z = at(8); z >= 0 && m; z--) bad.data[at(at(3) ? m < 900 ? m : 900 : m)] = any();
            const bool quick = at(2);
            if (flip_load(c.b, m, reader, &bad, quick, NULL) == FLIP_OK) sound(c.b);
            uint8_t *exact = malloc(m ? m : 1);
            memcpy(exact, bad.data, m);
            if (flip_load_frames(c.b, exact, m, frames, quick, NULL)) sound(c.b);
            free(exact);
            free(bad.data);
        }
        free(again.data);
        free(file.data);
    }
    done(a); done(c); done(small);
}

static void test_foreign(int count, char **path)
{
    static uint8_t frames[FLIP_FRAMES_WORK] __attribute__((aligned(8)));
    book_t c = book(POOL, 0);
    for (int i = 0; i < count; i++)
    {
        FILE *f = fopen(path[i], "rb");
        assert(f);
        fseek(f, 0, SEEK_END);
        buffer_t b = {NULL, ftell(f), 0};
        rewind(f);
        b.data = malloc(b.n);
        assert(fread(b.data, 1, b.n, f) == b.n);
        fclose(f);
        const int kind = flip_load(c.b, b.n, reader, &b, false, NULL);
        const bool ok = kind == FLIP_OK || flip_load_frames(c.b, b.data, b.n, frames, false, NULL);
        const char *name = strrchr(path[i], '/') ? strrchr(path[i], '/') + 1 : path[i];
        printf("%s: %s, %d pages, %d.%d a second\n", name, kind == FLIP_OK ? "our block" : ok ? "from its pictures" : "refused",
               flip_count(c.b), c.b->head->speed / 10, c.b->head->speed % 10);
        // Names say what must happen.
        if (strstr(name, "no-")) assert(!ok);
        if (strstr(name, "yes-"))
        {
            assert(ok && kind != FLIP_OK);
            char ref[600];
            snprintf(ref, sizeof(ref), "%s.raw", path[i]);
            FILE *r = fopen(ref, "rb");
            static uint16_t want[W * H], got[W * H];
            if (r)
            {
                static flip_bits_t p;
                for (int k = 0; k < flip_count(c.b); k++)
                {
                    assert(fread(want, 2, W * H, r) == W * H);
                    flip_read(c.b, k, &p);
                    flip_colors_t col;
                    flip_colors(flip_look(c.b, k), &col);
                    flip_show(got, &p, NULL, NULL, &col, 0, 0, W, H);
                    assert(!memcmp(want, got, sizeof(got)));
                }
                assert(fread(want, 2, 1, r) == 0);
                fclose(r);
            }
        }
        for (int k = 0; k < 300; k++)
        {
            const size_t m = at(3) ? b.n : (size_t)at(b.n);
            uint8_t *bad = malloc(m + 1);
            memcpy(bad, b.data, m);
            for (int z = at(6); z >= 0 && m; z--) bad[at(at(3) ? m < 900 ? m : 900 : m)] = any();
            flip_load_frames(c.b, bad, m, frames, at(2), NULL);
            free(bad);
        }
        free(b.data);
    }
    done(c);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *dir = argc > 1 ? argv[1] : ".";
    if (argc > 2 && argv[2][1]) { test_foreign(argc - 2, argv + 2); puts("foreign ok"); return 0; }
    const int part = argc > 2 ? atoi(argv[2]) : -1;
    rnd += part * 77 + 77;
    if (part <= 0) { test_time(); test_line(); test_drawing(); }
    if (part < 0 || part == 1) { test_packing(); test_view(); }
    if (part < 0 || part == 2) { test_pages(); test_full(); }
    if (part < 0) test_files(dir, 0, 1);
    if (part >= 3) test_files(dir, part - 3, 3);
    puts("flip ok");
}
