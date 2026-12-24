// Written from ISO/IEC 18004. The way of a picture: a threshold that follows
// the light, dark and light runs of 1:1:3:1:1 in rows and columns, three such
// marks that form a corner, straight lines along their edges, the view of the
// square through those lines, the small alignment marks that pull it straight,
// one grey value for each module, and Reed-Solomon over GF(256) with 0x11d.
// Whole numbers only. Every loop has a bound that the picture cannot move.
#include <setjmp.h>
#include <string.h>
#include "qr_read.h"

// By level L, M, Q, H and version: check words of a block, and blocks.
static const uint8_t check[4][40] = {
    {7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28, 28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26, 26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28},
    {13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24, 28, 28, 26, 30, 28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30, 28, 28, 26, 28, 30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30}
};
static const uint8_t blocks[4][40] = {
    {1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 6, 6, 6, 6, 7, 8, 8, 9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25},
    {1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16, 17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49},
    {1, 1, 2, 2, 4, 4, 6, 6, 8, 8, 8, 10, 12, 16, 12, 17, 16, 18, 21, 20, 23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56, 59, 62, 65, 68},
    {1, 1, 2, 4, 4, 4, 5, 6, 8, 8, 11, 11, 16, 16, 18, 16, 19, 21, 25, 25, 25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66, 70, 74, 77, 81}
};

enum { SIDE_MAX = 177, CELLS = SIDE_MAX * SIDE_MAX, WORDS = 3706, NODES = 7, SPOTS = 96, LEVELS = 64, CHECK_MAX = 30 };
enum { DARK = 1, FIXED = 2, SURE = 2 };         // of a module; from bit SURE on: how sure, 0..63

enum { FAR = 1 << 20 };           // nothing is ever looked for beyond, Q6
typedef struct { int x, y; } pt_t;
typedef struct { int x, y, size; uint8_t count, light; } spot_t;    // Q6 pixels; light: the mark is light on dark
typedef struct { pt_t c, u, v; } mark_t;        // middle in Q10 pixels; the ways to the next module, Q10
// From modules to pixels. hx, hy: half modules from the middle of the first mark.
typedef struct { int32_t a, b, d, e, g, h, w; int x0, y0, shift, k; } view_t;

typedef struct {
    const uint8_t *grey;
    int w, h, stride, flip;     // flip 255: light on dark
    bool (*pause)(void);
    jmp_buf stop;               // back to qr_read(); the search holds nothing but this room
    int spots, contrast, side, version;
    view_t view;
    spot_t spot[SPOTS];
    int node[NODES], nodes;
    pt_t off[NODES][NODES];     // Q6: where the alignment marks lie, seen from the view
    uint8_t low[LEVELS], high[LEVELS], mean[LEVELS * LEVELS], span[LEVELS * LEVELS], level[LEVELS * LEVELS];
    uint16_t sum[LEVELS], grain[LEVELS];
    uint8_t cell[CELLS], module[CELLS];
    uint8_t coded[WORDS], sure[WORDS], plain[WORDS], block[256], doubt[256];
    uint8_t power[512], log[256];
    uint8_t raw[WORDS];
    int raws, charset, size;
    bool odd;
    char text[QR_READ_TEXT];
    uint32_t bits[];            // one a pixel, 1 = dark, the first in the highest bit
} reader_t;

static void rest(reader_t *r) { if (r->pause && !r->pause()) longjmp(r->stop, 1); }
static int least(int a, int b) { return a < b ? a : b; }
static int most(int a, int b) { return a > b ? a : b; }
static int away(int a) { return a < 0 ? -a : a; }
static int within(int a, int lo, int hi) { return a < lo ? lo : a > hi ? hi : a; }

static uint32_t root(uint64_t v)
{
    uint64_t r = 0;
    for (uint64_t bit = (uint64_t)1 << 62; bit; bit >>= 2)
    {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
    }
    return (uint32_t)r;
}

static uint32_t length(pt_t a) { return root((uint64_t)((int64_t)a.x * a.x) + (uint64_t)((int64_t)a.y * a.y)); }

size_t qr_read_room(int w, int h)
{
    if (w < 48 || h < 48 || w > QR_READ_SIDE || h > QR_READ_SIDE) return 0;
    return sizeof(reader_t) + (size_t)((w + 31) / 32) * h * 4;
}

// ---------------------------------------------------------------------------
// Dark and light

// The middle between dark and light for each block of 8 or 16 pixels. Blocks
// without contrast, the inside of large modules and plain paper, look at the
// blocks around them to say which of the two they are.
static void light_map(reader_t *r)
{
    const int s = r->w > 320 || r->h > 320 ? 4 : 3, bw = r->w >> s, bh = r->h >> s, step = s - 2, n = 1 << s, all = bw * bh;
    int rough[64] = {0};        // blocks by the mean difference of neighbouring pixels
    for (int by = 0; by < bh; by++)
    {
        for (int bx = 0; bx < bw; bx++) { r->sum[bx] = r->grain[bx] = 0; r->low[bx] = 255; r->high[bx] = 0; }
        for (int y = by << s; y < (by + 1) << s; y += step)
        {
            const uint8_t *p = r->grey + y * r->w;
            for (int bx = 0; bx < bw; bx++)
            {
                int sum = 0, grain = 0, lo = r->low[bx], hi = r->high[bx];
                for (int i = 0; i < n; i += 2, p += 2)
                {
                    const int v = p[0] + p[1];      // two together are less noisy
                    sum += v;
                    grain += away(p[0] - p[1]);
                    if (v >> 1 < lo) lo = v >> 1;
                    if (v >> 1 > hi) hi = v >> 1;
                }
                r->sum[bx] += sum >> (s - 3);
                r->grain[bx] += grain;
                r->low[bx] = lo; r->high[bx] = hi;
            }
        }
        for (int bx = 0; bx < bw; bx++)
        {
            const int i = by * bw + bx;
            r->mean[i] = r->sum[bx] >> 6;
            r->span[i] = r->high[bx] > r->low[bx] ? r->high[bx] - r->low[bx] : 0;
            r->level[i] = (r->high[bx] + r->low[bx]) >> 1;
            rough[least(63, r->grain[bx] >> (s == 4 ? 6 : 5))]++;
        }
        if ((by & 3) == 3) rest(r);
    }
    // What contrast is here depends on the strongest there is and on the noise,
    // which the calmest blocks show.
    int count[32] = {0}, strong = 31, seen = 0, noise = 0;
    for (int calm = rough[0]; noise < 24 && calm < all / 20; ) calm += rough[++noise];
    for (int i = 0; i < all; i++) count[r->span[i] >> 3]++;
    while (strong > 0 && (seen += count[strong]) < all / 20) strong--;
    const int need = most(most(14, strong * 8 / 5), noise * 4);
    // level 0: not known yet. Once down, once up.
    for (int i = 0; i < all; i++) r->level[i] = r->span[i] >= need ? most(1, r->level[i]) : 0;
    for (int way = 0; way < 2; way++)
        for (int i = 0; i < all; i++)
        {
            const int at = way ? all - 1 - i : i, x = at % bw, y = at / bw, d = way ? -1 : 1;
            if (r->span[at] >= need) continue;
            int sum = r->level[at] * 2, n = r->level[at] ? 2 : 0;
            #define FROM(dx, dy) do { const int nx = x + (dx), ny = y + (dy); \
                if (nx >= 0 && nx < bw && ny >= 0 && ny < bh && r->level[ny * bw + nx]) { sum += r->level[ny * bw + nx]; n++; } } while (0)
            FROM(-d, 0); FROM(-d, -d); FROM(0, -d); FROM(d, -d);
            #undef FROM
            if (n) r->level[at] = sum / n;
        }
    for (int i = 0; i < all; i++)
        if (r->span[i] < need && r->level[i])
            r->level[i] = within(r->mean[i] >= r->level[i] ? least(r->level[i], r->mean[i] - need / 2) : most(r->level[i], r->mean[i] + need / 2), 1, 255);
    rest(r);
    // Smooth over 3 x 3 blocks, in place: mean[] takes the result.
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++)
        {
            int sum = 0, n = 0;
            for (int j = most(0, y - 1); j <= least(bh - 1, y + 1); j++)
                for (int i = most(0, x - 1); i <= least(bw - 1, x + 1); i++)
                {
                    const int k = i == x && j == y ? 2 : 1;
                    sum += (r->level[j * bw + i] ? r->level[j * bw + i] : 128) * k;
                    n += k;
                }
            r->mean[y * bw + x] = sum / n;
        }
    rest(r);

    for (int y = 0; y < r->h; y++)
    {
        const int fy = within(y - n / 2, 0, ((bh - 1) << s) - 1), row = fy >> s, part = fy & (n - 1);
        const uint8_t *a = r->mean + row * bw, *b = bh > 1 ? a + bw : a, *p = r->grey + y * r->w;
        const uint8_t *up = y ? p - r->w : p, *down = y + 1 < r->h ? p + r->w : p;
        uint32_t *o = r->bits + y * r->stride, word = 0;
        int x = 0, was = 0, left = p[0];
        for (int bx = 0; bx <= bw; bx++)
        {
            // From the middle of one block to the middle of the next.
            const int at = least(bx, bw - 1), now = a[at] * (n - part) + b[at] * part;
            const int end = bx < bw ? (bx << s) + n / 2 : r->w, step_x = bx && bx < bw ? now - was : 0;
            int t = (bx && bx < bw ? was : now) << s;
            for (; x < end; x++, t += step_x)
            {
                // A pixel and its four neighbours: single grains break the runs.
                const int v = p[x], sum = 4 * v + left + p[x + (x + 1 < r->w)] + up[x] + down[x];
                left = v;
                word = word << 1 | ((sum << (2 * s - 3)) < t);
                if ((x & 31) == 31) *o++ = word;
            }
            was = now;
        }
        if (x & 31) *o = word << (32 - (x & 31));
        if ((y & 15) == 15) rest(r);
    }
}

static int dark(const reader_t *r, int x, int y) { return r->bits[y * r->stride + (x >> 5)] >> (31 - (x & 31)) & 1; }

// The next place in the row that has another colour than x.
static int change(const uint32_t *row, int x, int end)
{
    const uint32_t c = (row[x >> 5] << (x & 31)) >> 31 ? ~(uint32_t)0 : 0;
    uint32_t v = (row[x >> 5] ^ c) << (x & 31);
    if (v) return least(x + __builtin_clz(v), end);
    for (x = (x | 31) + 1; x < end; x += 32)
        if ((v = row[x >> 5] ^ c)) return least(x + __builtin_clz(v), end);
    return end;
}

// 1:1:3:1:1, each half a module and half a pixel more or less.
static bool ratio(const int *n, int all)
{
    const int a = 2 * all, tight = all + 7;
    return all >= 10 && away(14 * n[0] - a) < tight && away(14 * n[1] - a) < tight && away(14 * n[3] - a) < tight &&
           away(14 * n[4] - a) < tight && away(14 * n[2] - 3 * a) < 3 * all + 7;
}

// The five runs through x, y in a column or a row. Returns their length, 0 =
// no mark; *middle in half pixels.
static int through(const reader_t *r, int x, int y, bool column, int about, int *middle)
{
    const int c = dark(r, x, y), end = column ? r->h : r->w, from = column ? y : x, limit = about * 2;
    int n[5] = {0}, at[2];
    #define SAME(p) (column ? dark(r, x, p) : dark(r, p, y))
    for (int way = 0; way < 2; way++)
    {
        const int d = way ? 1 : -1;
        int p = from + (way ? 1 : 0);
        for (int k = 2; k >= 0; k--)
        {
            const int want = k == 1 ? !c : c, slot = way ? 4 - k : k;
            while (p >= 0 && p < end && n[slot] <= limit && SAME(p) == want) { n[slot]++; p += d; }
            if (k && (p < 0 || p >= end || n[slot] > limit)) return 0;
            if (k == 2) at[way] = p;
        }
    }
    #undef SAME
    const int all = n[0] + n[1] + n[2] + n[3] + n[4];
    if (!ratio(n, all)) return 0;
    *middle = at[0] + 1 + at[1];
    return all;
}

// How sure a mark is: the rows that found it, less where many missed it. The
// core of a mark is three modules high and every second row is looked at.
static int weight(const spot_t *s) { return s->count * s->count * 171 / most(16, s->size); }

static void spot_add(reader_t *r, int x, int y, int size, int light)
{
    int weak = -1, least_weight = 1 << 20;
    for (int i = 0; i < r->spots; i++)
    {
        spot_t *s = &r->spot[i];
        if (s->light == light && away(s->x - x) < 2 * s->size && away(s->y - y) < 2 * s->size && size < 2 * s->size && s->size < 2 * size)
        {
            const int n = least(s->count, 15);
            s->x = (s->x * n + x) / (n + 1);
            s->y = (s->y * n + y) / (n + 1);
            s->size = (s->size * n + size) / (n + 1);
            if (s->count < 255) s->count++;
            return;
        }
        // One that the rows have passed gives its place to a new one if it must.
        if (r->spots < SPOTS || y <= s->y + 3 * s->size) continue;
        const int w = weight(s);
        if (w < least_weight) { least_weight = w; weak = i; }
    }
    if (r->spots < SPOTS) weak = r->spots++;
    else if (weak < 0 || least_weight > 6 * 4) return;
    r->spot[weak] = (spot_t){x, y, size, 1, light};
}

static void find_spots(reader_t *r)
{
    int work = 0;
    for (int y = 1; y < r->h; y += 2)
    {
        const uint32_t *row = r->bits + y * r->stride;
        int n[5] = {0}, runs = 0;
        for (int x = 0; x < r->w; )
        {
            const int to = change(row, x, r->w);
            n[0] = n[1]; n[1] = n[2]; n[2] = n[3]; n[3] = n[4]; n[4] = to - x;
            x = to;
            if (++runs < 6 || x >= r->w) continue;      // the first run began before the picture
            const int all = n[0] + n[1] + n[2] + n[3] + n[4];
            if (!ratio(n, all)) continue;
            const int cx = x - n[4] - n[3] - (n[2] + 1) / 2;
            int my, mx;
            const int tall = through(r, cx, y, true, all, &my);
            if (++work > 24) { work = 0; rest(r); }
            if (!tall || tall * 5 < all * 2 || all * 5 < tall * 2) continue;
            const int wide = through(r, cx, my / 2, false, all, &mx);
            if (!wide) continue;
            spot_add(r, mx * 32, my * 32, (tall + wide) * 32 / 7, !dark(r, cx, y));
        }
        if ((y & 31) == 31) { work = 0; rest(r); }
    }
}

// ---------------------------------------------------------------------------
// Grey at a point: between four pixels, x and y in Q6 pixels.

static int at(const reader_t *r, int x, int y)
{
    x -= 32; y -= 32;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > (r->w - 1) * 64 - 1) x = (r->w - 1) * 64 - 1;
    if (y > (r->h - 1) * 64 - 1) y = (r->h - 1) * 64 - 1;
    const uint8_t *p = r->grey + (y >> 6) * r->w + (x >> 6), *q = p + r->w;
    x &= 63; y &= 63;
    const int a = p[0] * 64 + (p[1] - p[0]) * x, b = q[0] * 64 + (q[1] - q[0]) * x;
    return (a * 64 + (b - a) * y) >> 12 ^ r->flip;
}

// From inside a mark outwards: where its dark ring ends. from in Q10 pixels,
// d the way of one module; the distance comes back in 1/256 module, 0 = no end.
static int ray(const reader_t *r, pt_t from, pt_t d, int *contrast)
{
    enum { FIRST = 12, STEPS = 34 };        // from 1.5 modules on, eight to a module
    uint8_t s[STEPS];
    int x = from.x * 8 + d.x * FIRST, y = from.y * 8 + d.y * FIRST, lo = 6;
    for (int i = 0; i < STEPS; i++, x += d.x, y += d.y) s[i] = at(r, x >> 7, y >> 7);
    for (int i = 7; i <= 20; i++) if (s[i] < s[lo]) lo = i;
    int hi = lo;
    for (int i = lo + 1; i <= lo + 13 && i < STEPS; i++) if (s[i] > s[hi]) hi = i;
    const int c = s[hi] - s[lo];
    if (c < 12) return 0;
    if (contrast) *contrast += c;
    const int mid = s[lo] + s[hi];
    int i = lo;
    while (i < hi && 2 * s[i + 1] < mid) i++;
    if (i == hi) return 0;
    // Between i and i + 1.
    const int rise = 2 * (s[i + 1] - s[i]);
    return (FIRST + i) * 32 + (rise > 0 ? within((mid - 2 * s[i]) * 32 / rise, 0, 32) : 0);
}

static pt_t step(pt_t p, pt_t d, int by) { return (pt_t){p.x + (int)((int64_t)d.x * by >> 8), p.y + (int)((int64_t)d.y * by >> 8)}; }
static pt_t minus(pt_t a) { return (pt_t){-a.x, -a.y}; }

// Middle and ways of one mark from its four outer edges. u and v come as a
// guess and leave as measured.
static bool measure(const reader_t *r, mark_t *m, int *contrast)
{
    for (int again = 0; again < 2; again++)
        for (int way = 0; way < 2; way++)
        {
            pt_t *d = way ? &m->v : &m->u;
            int a = ray(r, m->c, *d, NULL), b = ray(r, m->c, minus(*d), NULL);
            if (!a && !b) return false;
            if (!a) a = b;          // one side is damaged
            if (!b) b = a;
            m->c = step(m->c, *d, (a - b) / 2);
            *d = (pt_t){(int)((int64_t)d->x * (a + b) / 1792), (int)((int64_t)d->y * (a + b) / 1792)};
            if (length(*d) < 1024) return false;        // less than a pixel
        }
    for (int again = 0; again < 2; again++)
    {
        // Distances of each edge at seven places along it, and a line through them.
        int mid[4], slope[4];
        for (int side = 0; side < 4; side++)
        {
            const pt_t out = side == 0 ? m->u : side == 1 ? minus(m->u) : side == 2 ? m->v : minus(m->v), along = side < 2 ? m->v : m->u;
            int t[7], left = 0;
            for (int k = 0; k < 7; k++) left += (t[k] = ray(r, step(m->c, along, (k - 3) * 256), out, again ? contrast : NULL)) != 0;
            for (;;)
            {
                if (left < 4) return false;
                int n = 0, sk = 0, skk = 0, st = 0, skt = 0, worst = -1, far = 0;
                for (int k = 0; k < 7; k++) if (t[k]) { n++; sk += k - 3; skk += (k - 3) * (k - 3); st += t[k]; skt += (k - 3) * t[k]; }
                const int det = n * skk - sk * sk;
                if (!det) return false;
                slope[side] = (n * skt - sk * st) * 16 / det;       // Q12
                mid[side] = (st * 16 - slope[side] * sk) / n;
                for (int k = 0; k < 7; k++)
                {
                    const int e = t[k] ? away(t[k] * 16 - mid[side] - slope[side] * (k - 3)) : 0;
                    if (e > far) { far = e; worst = k; }
                }
                if (far < 1300) break;      // a third of a module
                t[worst] = 0;
                left--;
            }
        }
        const pt_t u = m->u, v = m->v;
        m->c = step(step(m->c, u, (mid[0] - mid[1]) / 32), v, (mid[2] - mid[3]) / 32);
        // The edges on both sides of u lean the same way.
        const int lean_v = (slope[0] - slope[1]) / 2, lean_u = (slope[2] - slope[3]) / 2;
        const int long_u = (mid[0] + mid[1]) / 7, long_v = (mid[2] + mid[3]) / 7;
        #define MIX(p, a, q, b) (int)(((int64_t)(p) * (a) + (int64_t)(q) * (b)) >> 12)
        m->u = (pt_t){MIX(u.x, long_u, v.x, lean_u), MIX(u.y, long_u, v.y, lean_u)};
        m->v = (pt_t){MIX(v.x, long_v, u.x, lean_v), MIX(v.y, long_v, u.y, lean_v)};
        #undef MIX
        const uint32_t lu = length(m->u), lv = length(m->v);
        if (lu < 1024 || lv < 1024 || lu > 3 * lv || lv > 3 * lu) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// The view of the square between the middles of three marks and a fourth
// point, k half modules wide.

static bool view_open(view_t *v, const pt_t p[4], int k)
{
    // Q6 from the first point. After P. Heckbert's closed form for a quadrilateral.
    const int64_t x1 = p[1].x - p[0].x, x2 = p[2].x - p[0].x, x3 = p[3].x - p[0].x, y1 = p[1].y - p[0].y, y2 = p[2].y - p[0].y,
                  y3 = p[3].y - p[0].y, sx = x2 - x1 - x3, sy = y2 - y1 - y3, dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2;
    const int64_t det = dx2 * dy1 - dx1 * dy2, g = dx2 * sy - sx * dy2, h = sx * dy1 - dx1 * sy;      // det > 0: clockwise
    if (det <= 0) return false;
    int64_t c[7] = {x1 * (det + g), x3 * (det + h), y1 * (det + g), y3 * (det + h), g, h, det * k}, big = 1;
    for (int i = 0; i < 7; i++) if ((c[i] < 0 ? -c[i] : c[i]) > big) big = c[i] < 0 ? -c[i] : c[i];
    int s = 0;
    while (big >> s >= (int64_t)1 << 30) s++;
    for (int i = 0; i < 7; i++) c[i] >>= s;
    *v = (view_t){(int32_t)c[0], (int32_t)c[1], (int32_t)c[2], (int32_t)c[3], (int32_t)c[4], (int32_t)c[5], (int32_t)c[6], p[0].x, p[0].y, 0, k};
    int64_t lo = INT64_MAX, hi = 0;
    for (int i = 0; i < 4; i++)
    {
        const int64_t d = (int64_t)v->g * (i & 1 ? k + 10 : -10) + (int64_t)v->h * (i & 2 ? k + 10 : -10) + v->w;
        if (d < lo) lo = d;
        if (d > hi) hi = d;
    }
    if (lo <= 0 || hi / 5 > lo) return false;       // seen from behind, or too flat
    while (hi >> v->shift >= 1 << 14) v->shift++;
    return lo >> v->shift > 0;
}

static pt_t look(const view_t *v, int hx, int hy)
{
    const int d = most(1, (int)(((int64_t)v->g * hx + (int64_t)v->h * hy + v->w) >> v->shift));
    const int x = (int)(((int64_t)v->a * hx + (int64_t)v->b * hy) >> v->shift) / d, y = (int)(((int64_t)v->d * hx + (int64_t)v->e * hy) >> v->shift) / d;
    return (pt_t){v->x0 + within(x, -FAR, FAR), v->y0 + within(y, -FAR, FAR)};
}

// The ways of one module there, Q6.
static void ways(const view_t *v, int hx, int hy, pt_t *a, pt_t *b)
{
    const pt_t l = look(v, hx - 4, hy), m = look(v, hx + 4, hy), o = look(v, hx, hy - 4), q = look(v, hx, hy + 4);
    *a = (pt_t){(m.x - l.x) / 4, (m.y - l.y) / 4};
    *b = (pt_t){(q.x - o.x) / 4, (q.y - o.y) / 4};
}

// How much this place looks like an alignment mark: 256 = just like one.
static int like(const reader_t *r, pt_t p, pt_t a, pt_t b)
{
    int dark_sum = 0, light_sum = 0;
    for (int j = -2; j <= 2; j++)
        for (int i = -2; i <= 2; i++)
        {
            const int v = at(r, p.x + a.x * i + b.x * j, p.y + a.y * i + b.y * j);
            if (away(i) == 2 || away(j) == 2 || !(i | j)) dark_sum += v;
            else light_sum += v;
        }
    return (light_sum * 17 - dark_sum * 8) * 2 / r->contrast;       // 136 x contrast at best
}

// Looks for an alignment mark up to `reach` half modules around p.
static bool seek(reader_t *r, const view_t *v, int hx, int hy, pt_t *p, int reach)
{
    pt_t a, b, best = *p;
    int score = -100000;
    ways(v, hx, hy, &a, &b);
    const pt_t from = *p;
    for (int j = -reach; j <= reach; j++)
    {
        for (int i = -reach; i <= reach; i++)
        {
            const pt_t q = {from.x + (a.x * i + b.x * j) / 2, from.y + (a.y * i + b.y * j) / 2};
            // A mark far from where it should be has to be clearer.
            const int s = like(r, q, a, b) - (i * i + j * j) * 40 / (reach * reach);
            if (s > score) { score = s; best = q; }
        }
        if (reach > 6) rest(r);
    }
    for (int fine = 4; fine <= 8; fine *= 2)
    {
        const pt_t mid = best;
        for (int j = -1; j <= 1; j++)
            for (int i = -1; i <= 1; i++)
            {
                const pt_t q = {mid.x + (a.x * i + b.x * j) / fine, mid.y + (a.y * i + b.y * j) / fine};
                const int s = like(r, q, a, b);
                if (s > score) { score = s; best = q; }
            }
    }
    *p = best;
    return score > 95;
}

// Dark and light in turn between the marks, in both directions. 256 = clear.
static int timing(const reader_t *r, const view_t *v)
{
    int sum = 0, n = 0;
    for (int i = 10; i <= v->k - 10; i += 2, n++)
    {
        // Module 6 is six half modules from the middle of the mark.
        const pt_t p = look(v, i, 6), q = look(v, 6, i);
        const int d = at(r, p.x, p.y) + at(r, q.x, q.y);
        sum += i & 2 ? -d : d;
    }
    // An odd number begins and ends with the same colour.
    if (n & 1) { const pt_t p = look(v, v->k - 10, 6), q = look(v, 6, v->k - 10); const int d = at(r, p.x, p.y) + at(r, q.x, q.y); sum += (v->k - 10) & 2 ? d : -d; n--; }
    return n ? sum * 256 / (n * r->contrast) : 0;
}

// ---------------------------------------------------------------------------
// The modules

static int words_in(int version)
{
    int n = (16 * version + 128) * version + 64;
    if (version >= 2)
    {
        const int a = version / 7 + 2;
        n -= (25 * a - 10) * a - 55;
        if (version >= 7) n -= 36;
    }
    return n / 8;
}

static void lay_out(reader_t *r, int version)
{
    const int side = r->side = 17 + 4 * version, last = side - 7;
    r->version = version;
    r->nodes = version == 1 ? 0 : version / 7 + 2;
    const int gap = r->nodes < 2 ? 0 : version == 32 ? 26 : (version * 4 + r->nodes * 2 + 1) / (r->nodes * 2 - 2) * 2;
    for (int i = 0; i < r->nodes; i++) r->node[i] = i ? last - (r->nodes - 1 - i) * gap : 6;
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++)
            r->module[y * side + x] = (x < 9 && y < 9) || (x >= side - 8 && y < 9) || (x < 9 && y >= side - 8) || x == 6 || y == 6 ||
                                      (version >= 7 && ((x >= side - 11 && y < 6) || (y >= side - 11 && x < 6))) ? FIXED : 0;
    for (int j = 0; j < r->nodes; j++)
        for (int i = 0; i < r->nodes; i++)
        {
            if ((!i && !j) || (!i && j == r->nodes - 1) || (i == r->nodes - 1 && !j)) continue;
            for (int y = r->node[j] - 2; y <= r->node[j] + 2; y++)
                for (int x = r->node[i] - 2; x <= r->node[i] + 2; x++) r->module[y * side + x] = FIXED;
        }
}

// Paper bends and lenses do too: from version 7 on there are marks all over
// the code, and each tells how far the view is off there.
static void straighten(reader_t *r)
{
    const int n = r->nodes, end = n - 1;
    memset(r->off, 0, sizeof(r->off));
    if (n < 3) return;
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++)
        {
            if ((!i && !j) || (!i && j == end) || (i == end && !j)) continue;
            // As its neighbours say, then as it is found.
            pt_t o = {0, 0};
            if (i && j) o = (pt_t){r->off[j - 1][i].x + r->off[j][i - 1].x - r->off[j - 1][i - 1].x, r->off[j - 1][i].y + r->off[j][i - 1].y - r->off[j - 1][i - 1].y};
            else if (i) o = r->off[j][i - 1];
            else o = r->off[j - 1][i];
            const int hx = 2 * r->node[i] - 6, hy = 2 * r->node[j] - 6;
            const pt_t at_view = look(&r->view, hx, hy);
            pt_t a, b, p = {at_view.x + o.x, at_view.y + o.y};
            ways(&r->view, hx, hy, &a, &b);
            const int far = 3 * most(most(away(a.x), away(a.y)), most(away(b.x), away(b.y)));
            if (seek(r, &r->view, hx, hy, &p, 3)) o = (pt_t){p.x - at_view.x, p.y - at_view.y};
            r->off[j][i] = (pt_t){within(o.x, -far, far), within(o.y, -far, far)};
            if (i & 1) rest(r);
        }
}

static void sample(reader_t *r)
{
    const int side = r->side, n = r->nodes, k = r->view.k;
    pt_t a, b;
    ways(&r->view, k / 2, k / 2, &a, &b);
    // Large modules: five points of each, a quarter from its middle.
    const bool large = least((int)length(a), (int)length(b)) > 200;
    const pt_t c = {(a.x + b.x) / 4, (a.y + b.y) / 4}, d = {(a.x - b.x) / 4, (a.y - b.y) / 4};
    uint8_t *o = r->cell;
    for (int y = 0, row = 0; y < side; y++)
    {
        const int hy = 2 * y - 6;
        while (row < n - 2 && y >= r->node[row + 1]) row++;
        pt_t line[NODES] = {{0, 0}};
        for (int i = 0; n > 2 && i < n; i++)
        {
            const int gap = r->node[row + 1] - r->node[row], part = within(y - r->node[row], 0, gap);
            const pt_t p = r->off[row][i], q = r->off[row + 1][i];
            line[i] = (pt_t){p.x * 16 + (q.x - p.x) * 16 * part / gap, p.y * 16 + (q.y - p.y) * 16 * part / gap};
        }
        pt_t from = look(&r->view, -6, hy);
        for (int x = 0; x < side; x += 4)
        {
            // Straight over four modules, true at both ends.
            const pt_t to = look(&r->view, 2 * x + 2, hy);
            for (int i = 0; i < 4 && x + i < side; i++)
            {
                int px = from.x + ((to.x - from.x) * i >> 2), py = from.y + ((to.y - from.y) * i >> 2);
                if (n > 2)
                {
                    int col = 0;
                    while (col < n - 2 && x + i >= r->node[col + 1]) col++;
                    const int gap = r->node[col + 1] - r->node[col], part = within(x + i - r->node[col], 0, gap);
                    px += (line[col].x + (line[col + 1].x - line[col].x) * part / gap) >> 4;
                    py += (line[col].y + (line[col + 1].y - line[col].y) * part / gap) >> 4;
                }
                int v = at(r, px, py);
                if (large) v = (4 * v + at(r, px + c.x, py + c.y) + at(r, px - c.x, py - c.y) + at(r, px + d.x, py + d.y) + at(r, px - d.x, py - d.y)) >> 3;
                *o++ = v;
            }
            from = to;
        }
        if ((y & 7) == 7) rest(r);
    }
}

// Dark or light against the mean of 9 x 9 modules. sharp takes away what a
// blurred picture gave a module from its four neighbours.
static void decide(reader_t *r, int sharp)
{
    enum { R = 4 };
    const int side = r->side;
    uint16_t column[SIDE_MAX];
    memset(column, 0, sizeof(column));
    for (int y = 0; y < R; y++) for (int x = 0; x < side; x++) column[x] += r->cell[y * side + x];
    for (int y = 0; y < side; y++)
    {
        if (y + R < side) for (int x = 0; x < side; x++) column[x] += r->cell[(y + R) * side + x];
        if (y > R) for (int x = 0; x < side; x++) column[x] -= r->cell[(y - R - 1) * side + x];
        const int rows = least(side - 1, y + R) - most(0, y - R) + 1;
        const uint8_t *p = r->cell + y * side, *up = y ? p - side : p, *down = y + 1 < side ? p + side : p;
        uint8_t *m = r->module + y * side;
        int sum = 0;
        for (int x = 0; x < R; x++) sum += column[x];
        for (int x = 0; x < side; x++)
        {
            if (x + R < side) sum += column[x + R];
            if (x > R) sum -= column[x - R - 1];
            const int n = rows * (least(side - 1, x + R) - most(0, x - R) + 1);
            const int around = up[x] + down[x] + p[x ? x - 1 : 0] + p[x + 1 < side ? x + 1 : x];
            const int d = (16 * p[x] + sharp * (4 * p[x] - around)) * n - 16 * sum;
            m[x] = (m[x] & FIXED) | (d < 0) | least(63, away(d) >> 11) << SURE;
        }
        if ((y & 31) == 31) rest(r);
    }
}

static bool module_at(const reader_t *r, bool mirrored, int x, int y)
{
    return r->module[mirrored ? x * r->side + y : y * r->side + x] & DARK;
}

static int bits_apart(uint32_t a) { return __builtin_popcount(a); }

// Level and mask from the better of the two places. Returns the wrong bits.
static int format(const reader_t *r, bool mirrored, int *level, int *mask)
{
    const int side = r->side;
    uint32_t read[2] = {0, 0};
    for (int i = 0; i < 15; i++)
    {
        const int x = i < 8 ? 8 : i == 8 ? 7 : 14 - i, y = i < 6 ? i : i < 8 ? i + 1 : 8;
        read[0] |= (uint32_t)module_at(r, mirrored, x, y) << i;
        read[1] |= (uint32_t)(i < 8 ? module_at(r, mirrored, side - 1 - i, 8) : module_at(r, mirrored, 8, side - 15 + i)) << i;
    }
    int best = 99;
    for (int data = 0; data < 32; data++)
    {
        uint32_t left = data;
        for (int i = 0; i < 10; i++) left = left << 1 ^ (left >> 9) * 0x537;
        const uint32_t bits = ((uint32_t)data << 10 | left) ^ 0x5412;
        const int a = bits_apart(bits ^ read[0]), b = bits_apart(bits ^ read[1]), n = least(a, b) * 4 + (a + b > 6);
        if (n < best) { best = n; *level = data >> 3 ^ 1; *mask = data & 7; }     // L is 01, M 00, Q 11, H 10
    }
    return best / 4;
}

// The version written beside two of the marks, 0 = not readable. Needs a view
// that is right near the marks only.
static int version_read(const reader_t *r, const view_t *v, int middle)
{
    int found = 0, best = 4;
    for (int way = 0; way < 2; way++)
    {
        uint32_t read = 0;
        for (int i = 0; i < 18; i++)
        {
            // 11 to 9 modules before the end; a mark's middle is 3.5 before it.
            const int far = v->k - 14 + 2 * (i % 3), near = 2 * (i / 3) - 6;
            const pt_t p = way ? look(v, near, far) : look(v, far, near);
            read |= (uint32_t)(at(r, p.x, p.y) < middle) << i;
        }
        for (int n = 7; n <= 40; n++)
        {
            uint32_t left = n;
            for (int i = 0; i < 12; i++) left = left << 1 ^ (left >> 11) * 0x1f25;
            // Read in a mirror, both places change sides and are the same again.
            const int d = bits_apart(((uint32_t)n << 12 | left) ^ read);
            if (d < best) { best = d; found = n; }
        }
    }
    return found;
}

static bool masked(int mask, int x, int y)
{
    switch (mask)
    {
    case 0: return !((x + y) & 1);
    case 1: return !(y & 1);
    case 2: return !(x % 3);
    case 3: return !((x + y) % 3);
    case 4: return !((x / 3 + y / 2) & 1);
    case 5: return !((x * y) & 1) && !((x * y) % 3);
    case 6: return !((((x * y) & 1) + (x * y) % 3) & 1);
    default: return !((((x + y) & 1) + (x * y) % 3) & 1);
    }
}

static void collect(reader_t *r, bool mirrored, int mask)
{
    uint8_t turn[12][12];           // every mask repeats after twelve
    const int side = r->side, all = words_in(r->version);
    for (int y = 0; y < 12; y++) for (int x = 0; x < 12; x++) turn[y][x] = masked(mask, x, y);
    int n = 0, bits = 0, word = 0, sure = 63;
    for (int right = side - 1, col = 0; right >= 1; right -= 2, col++)
    {
        if (right == 6) right = 5;
        const bool up = (right + 1) & 2 ? false : true;
        const int c0 = right % 12, c1 = (right - 1) % 12;
        for (int i = 0; i < side && n < all; i++)
        {
            const int y = up ? side - 1 - i : i, m = y % 12;
            for (int j = 0; j < 2 && n < all; j++)
            {
                const int x = right - j, v = r->module[mirrored ? x * side + y : y * side + x];
                if (v & FIXED) continue;
                word = word << 1 | ((v & DARK) ^ turn[m][j ? c1 : c0]);
                if (v >> SURE < sure) sure = v >> SURE;
                if (++bits < 8) continue;
                r->coded[n] = word;
                r->sure[n++] = sure;
                bits = word = 0;
                sure = 63;
            }
        }
        if ((col & 15) == 15) rest(r);
    }
}

// Stains: four by four modules of one colour hardly ever happen in a code. What
// they hold is not to be trusted.
static void stains(reader_t *r)
{
    const int side = r->side;
    for (int y = 0; y + 4 <= side; y++)
    {
        for (int x = 0; x + 4 <= side; x++)
        {
            const uint8_t *p = r->module + y * side + x;
            const int c = p[0] & DARK;
            bool same = true;
            for (int i = 1; i < 16 && same; i++) same = (p[(i >> 2) * side + (i & 3)] & DARK) == c;
            if (same) for (int i = 0; i < 16; i++) r->module[(y + (i >> 2)) * side + x + (i & 3)] &= DARK | FIXED;
        }
        if ((y & 15) == 15) rest(r);
    }
}

// ---------------------------------------------------------------------------
// Reed-Solomon

static void field(reader_t *r)
{
    for (int i = 0, v = 1; i < 255; i++)
    {
        r->power[i] = r->power[i + 255] = v;
        r->log[v] = i;
        v = v << 1 ^ (v >> 7) * 0x11d;
    }
    r->power[510] = r->power[0];
    r->power[511] = r->power[1];
    r->log[0] = 0;
}

static uint8_t mul(const reader_t *r, uint8_t a, uint8_t b) { return a && b ? r->power[r->log[a] + r->log[b]] : 0; }

static bool syndromes(const reader_t *r, const uint8_t *d, int n, int count, uint8_t *s)
{
    int any = 0;
    for (int i = 0; i < count; i++)
    {
        int v = 0;
        for (int k = 0; k < n; k++) v = (v ? r->power[r->log[v] + i] : 0) ^ d[k];
        s[i] = v;
        any |= v;
    }
    return any;
}

// Corrects n words of d, the last `count` of them checks. erased: places that
// are known to be bad. spare: checks that stay unused, so that noise does not
// turn into a word.
static bool correct(const reader_t *r, uint8_t *d, int n, int count, const uint8_t *erased, int gone, int spare)
{
    uint8_t s[CHECK_MAX], l[CHECK_MAX + 2] = {1}, b[CHECK_MAX + 2], t[CHECK_MAX + 2], o[CHECK_MAX], where[CHECK_MAX];
    if (!syndromes(r, d, n, count, s)) return true;
    if (gone > count - spare) return false;
    for (int i = 0; i < gone; i++)
    {
        const uint8_t x = r->power[(n - 1 - erased[i]) % 255];
        for (int j = i + 1; j > 0; j--) l[j] ^= mul(r, l[j - 1], x);
    }
    memcpy(b, l, sizeof(b));
    int errors = gone;
    for (int k = gone + 1; k <= count; k++)
    {
        uint8_t off = 0;
        for (int i = 0; i < k; i++) off ^= mul(r, l[i], s[k - 1 - i]);
        if (!off)
        {
            memmove(b + 1, b, CHECK_MAX + 1);
            b[0] = 0;
            continue;
        }
        t[0] = l[0];
        for (int i = 0; i <= CHECK_MAX; i++) t[i + 1] = l[i + 1] ^ mul(r, off, b[i]);
        if (2 * errors <= k + gone - 1)
        {
            errors = k + gone - errors;
            const int back = 255 - r->log[off];
            for (int i = 0; i <= CHECK_MAX + 1; i++) b[i] = l[i] ? r->power[r->log[l[i]] + back] : 0;
        }
        else
        {
            memmove(b + 1, b, CHECK_MAX + 1);
            b[0] = 0;
        }
        memcpy(l, t, sizeof(l));
    }
    int degree = 0;
    for (int i = 0; i <= CHECK_MAX + 1; i++) if (l[i]) degree = i;
    if (!degree || degree > count || 2 * (degree - gone) + gone > count - spare) return false;
    // The places: where the polynomial is zero.
    int found = 0;
    for (int k = 0; k < n; k++)
    {
        const int back = (255 - k) % 255;       // of the word k places before the end
        int v = l[0];
        for (int i = 1, p = back; i <= degree; i++, p = (p + back) % 255) if (l[i]) v ^= r->power[r->log[l[i]] + p];
        if (v) continue;
        if (found == degree) return false;
        where[found++] = k;
    }
    if (found != degree) return false;
    for (int i = 0; i < count; i++)
    {
        o[i] = 0;
        for (int j = 0; j <= least(i, degree); j++) o[i] ^= mul(r, l[j], s[i - j]);
    }
    for (int e = 0; e < found; e++)
    {
        const int k = where[e], back = (255 - k) % 255;
        int top = 0, below = 0;
        for (int i = 0, p = 0; i < count; i++, p = (p + back) % 255) if (o[i]) top ^= r->power[r->log[o[i]] + p];
        for (int i = 1, p = 0; i <= degree; i += 2, p = (p + 2 * back) % 255) if (l[i]) below ^= r->power[r->log[l[i]] + p];
        if (!below) return false;
        if (top) d[n - 1 - k] ^= r->power[(r->log[top] + 255 - r->log[below] + k) % 255];
    }
    return !syndromes(r, d, n, count, s);
}

static bool repair(reader_t *r, int level, bool strict)
{
    const int all = words_in(r->version), count = blocks[level][r->version - 1], extra = check[level][r->version - 1];
    const int unsure = most(2, r->contrast / 12);           // a quarter of what is usual
    const int small = all / count - extra, longer = all % count, room = all - count * extra;
    // Small codes keep some checks back (the p of the standard).
    const int spare = r->version == 1 ? (level == 0 ? 3 : level == 1 ? 2 : 1) : r->version == 2 && !level ? 2 : r->version == 3 && !level ? 1 : 0;
    for (int b = 0, to = 0; b < count; b++)
    {
        const int len = small + (b >= count - longer);
        for (int i = 0; i < len + extra; i++)
        {
            const int from = i < small ? i * count + b : i < len ? small * count + b - (count - longer) : room + (i - len) * count + b;
            r->block[i] = r->coded[from];
            r->doubt[i] = r->sure[from];
        }
        if (!correct(r, r->block, len + extra, extra, NULL, 0, spare))
        {
            // The words that are least sure, as many as may be bad, and then half of them.
            uint8_t bad[CHECK_MAX];
            int n = 0;
            const int limit = extra - most(spare, extra > 12 ? 4 : 3);
            if (strict || limit < 1) return false;
            while (n < limit)
            {
                int k = -1;
                for (int i = 0; i < len + extra; i++) if (r->doubt[i] < (k < 0 ? unsure : r->doubt[k])) k = i;
                if (k < 0) break;
                bad[n++] = k;
                r->doubt[k] = 255;
            }
            bool good = false;
            for (int take = n; take > 0 && !good; take /= 2) good = correct(r, r->block, len + extra, extra, bad, take, most(spare, 2));
            if (!good) return false;
        }
        memcpy(r->plain + to, r->block, len);
        to += len;
        if ((b & 1) == 1) rest(r);
    }
    return true;
}

// ---------------------------------------------------------------------------
// The text

extern const uint16_t cp949_table[126 * 190] __attribute__((weak));
extern const uint8_t sjis_row[128] __attribute__((weak));
extern const uint16_t sjis_table[47][188] __attribute__((weak));
enum { GUESS = -1, LATIN = 3, SHIFT_JIS = 20, UTF16 = 25, UTF8 = 26, KOREAN = 30 };     // as in ECI

static void put(reader_t *r, uint32_t c)
{
    if (c == '\r') { r->odd = true; c = '\n'; }
    else if (c == '\n' && r->odd) { r->odd = false; return; }       // one line end for \r\n
    else r->odd = false;
    if (c < 32 && c != '\n') { if (!c) return; c = ' '; }
    if (c == 0xfeff || (c >= 0x7f && c < 0xa0) || (c >= 0xd800 && c < 0xe000) || c > 0x10ffff) return;
    if (r->size > QR_READ_TEXT - 5) return;
    char *t = r->text + r->size;
    if (c < 0x80) { t[0] = c; r->size++; }
    else if (c < 0x800) { t[0] = 0xc0 | c >> 6; t[1] = 0x80 | (c & 63); r->size += 2; }
    else if (c < 0x10000) { t[0] = 0xe0 | c >> 12; t[1] = 0x80 | (c >> 6 & 63); t[2] = 0x80 | (c & 63); r->size += 3; }
    else { t[0] = 0xf0 | c >> 18; t[1] = 0x80 | (c >> 12 & 63); t[2] = 0x80 | (c >> 6 & 63); t[3] = 0x80 | (c & 63); r->size += 4; }
}

// One character of the bytes, or -1. *n: how many bytes it took.
static int utf8_char(const uint8_t *p, int left, int *n)
{
    const int c = p[0], len = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
    if (!len || len > left) return -1;
    uint32_t v = len == 1 ? c : c & (0x7f >> len);
    for (int i = 1; i < len; i++) { if ((p[i] & 0xc0) != 0x80) return -1; v = v << 6 | (p[i] & 63); }
    if ((len == 3 && v < 0x800) || (len == 4 && (v < 0x10000 || v > 0x10ffff)) || (v >= 0xd800 && v < 0xe000)) return -1;
    *n = len;
    return v;
}

static int korean_char(const uint8_t *p, int left, int *n)
{
    *n = 1;
    if (p[0] < 0x80) return p[0];
    *n = 2;
    if (!cp949_table || left < 2 || p[0] < 0x81 || p[0] > 0xfe || p[1] < 0x41 || p[1] > 0xfe) return -1;
    const int c = cp949_table[(p[0] - 0x81) * 190 + p[1] - 0x41];
    return c ? c : -1;
}

static int japanese_char(const uint8_t *p, int left, int *n)
{
    *n = 1;
    if (p[0] < 0x80) return p[0];
    if (p[0] >= 0xa1 && p[0] < 0xe0) return 0xff61 + p[0] - 0xa1;
    *n = 2;
    if (!sjis_row || left < 2 || p[1] < 0x40 || p[1] == 0x7f || p[1] > 0xfc) return -1;
    const int row = sjis_row[p[0] - 0x80], c = row ? sjis_table[row - 1][p[1] - 0x40 - (p[1] > 0x7f)] : 0;
    return c ? c : -1;
}

// Characters if the bytes are such a text, more for the everyday ones; -1 = no.
static int fits(const uint8_t *p, int n, int charset)
{
    int good = 0;
    for (int i = 0, k = 1; i < n; i += k)
    {
        const int c = charset == UTF8 ? utf8_char(p + i, n - i, &k) : charset == KOREAN ? korean_char(p + i, n - i, &k) : japanese_char(p + i, n - i, &k);
        if (c < 0 || (c < 32 && c != '\n' && c != '\r' && c != '\t' && c != 0x1d && c != 0x1e && c != 4)) return -1;
        if (charset == KOREAN ? c >= 0xac00 && c < 0xd7a4 && p[i] >= 0xb0 && p[i + 1] >= 0xa1 : c >= 0x3041 && c < 0x30ff) good += 2;
        else good += k > 1 && c >= 0x4e00 && c < 0xa000;
    }
    return good;
}

static bool flush(reader_t *r)
{
    const uint8_t *p = r->raw;
    const int n = r->raws;
    int charset = r->charset;
    if (!n) return true;
    if (charset != UTF16 && charset != LATIN && (charset != UTF8 || fits(p, n, UTF8) < 0) && (charset != KOREAN || fits(p, n, KOREAN) < 0) &&
        (charset != SHIFT_JIS || fits(p, n, SHIFT_JIS) < 0))
    {
        const int korean = fits(p, n, KOREAN), japanese = fits(p, n, SHIFT_JIS);
        charset = LATIN;
        if (fits(p, n, UTF8) >= 0) charset = UTF8;
        else if (korean >= 0 && korean >= japanese) charset = KOREAN;
        else if (japanese >= 0) charset = SHIFT_JIS;
        else if (n >= 2 && ((p[0] == 0xfe && p[1] == 0xff) || (p[0] == 0xff && p[1] == 0xfe))) charset = UTF16;
        else for (int i = 0; i < n; i++) if ((p[i] < 32 && p[i] != '\n' && p[i] != '\r' && p[i] != '\t') || (p[i] >= 0x7f && p[i] < 0xa0)) return false;
    }
    const bool swapped = charset == UTF16 && n >= 2 && p[0] == 0xff && p[1] == 0xfe;
    for (int i = 0, k = 1, c; i < n; i += k)
    {
        if (charset == LATIN) c = p[i];
        else if (charset == UTF16)
        {
            k = 2;
            if (i + 1 >= n) break;
            #define UNIT(at) (swapped ? p[(at) + 1] << 8 | p[at] : p[at] << 8 | p[(at) + 1])
            c = UNIT(i);
            if (c >= 0xd800 && c < 0xdc00 && i + 3 < n) { const int d = UNIT(i + 2); if (d >= 0xdc00 && d < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + d - 0xdc00; k = 4; } }
            #undef UNIT
        }
        else c = charset == UTF8 ? utf8_char(p + i, n - i, &k) : charset == KOREAN ? korean_char(p + i, n - i, &k) : japanese_char(p + i, n - i, &k);
        if (c >= 0) put(r, c);
    }
    r->raws = 0;
    return true;
}

typedef struct { const uint8_t *p; int at, end; } bits_t;
static int take(bits_t *b, int n)       // -1 = not that many left
{
    if (b->end - b->at < n) return -1;
    int v = 0;
    for (; n; n--, b->at++) v = v << 1 | (b->p[b->at >> 3] >> (7 - (b->at & 7)) & 1);
    return v;
}

static bool understand(reader_t *r, const uint8_t *data, int words, qr_code_t *out)
{
    static const char set[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
    const int large = r->version < 10 ? 0 : r->version < 27 ? 1 : 2;
    bits_t b = {data, 0, words * 8};
    bool goods = false, whole = true;       // goods: % stands for a separator
    r->size = r->raws = 0;
    r->charset = GUESS;
    r->odd = false;
    out->binary = false;
    out->part = out->parts = 0;
    for (int parts = 0; whole && parts < 1000; parts++)
    {
        const int mode = take(&b, 4);
        if (mode <= 0) break;
        if (mode != 4 && !flush(r)) { out->binary = true; break; }
        // How many characters; the bits by kind and version.
        static const uint8_t width[9][3] = {[1] = {10, 12, 14}, [2] = {9, 11, 13}, [4] = {8, 16, 16}, [8] = {8, 10, 12}};
        int n = mode < 9 && width[mode][0] ? take(&b, width[mode][large]) : 0;
        if (n < 0) return false;
        switch (mode)
        {
        case 1:
            for (; n > 0; n -= 3)
            {
                const int k = least(n, 3), v = take(&b, k * 3 + 1);
                if (v < 0 || v >= (k == 3 ? 1000 : k == 2 ? 100 : 10)) { whole = false; break; }
                if (k == 3) put(r, '0' + v / 100);
                if (k >= 2) put(r, '0' + v / 10 % 10);
                put(r, '0' + v % 10);
            }
            break;
        case 2:
            for (; n > 0; n -= 2)
            {
                const int v = take(&b, n > 1 ? 11 : 6);
                if (v < 0 || v >= (n > 1 ? 45 * 45 : 45)) { whole = false; break; }
                char c[2] = {set[n > 1 ? v / 45 : v], n > 1 ? set[v % 45] : 0};
                if (goods && c[0] == '%' && c[1] != '%') c[0] = ' ';
                else if (goods && c[0] == '%') { c[1] = 0; }
                else if (goods && c[1] == '%') c[1] = ' ';
                put(r, c[0]);
                if (c[1]) put(r, c[1]);
            }
            break;
        case 4:
            for (; n > 0; n--)
            {
                const int v = take(&b, 8);
                if (v < 0) { whole = false; break; }
                if (r->raws < WORDS) r->raw[r->raws++] = v;
            }
            break;
        case 8:
            for (; n > 0; n--)
            {
                const int v = take(&b, 13);
                if (v < 0) { whole = false; break; }
                int c = v / 0xc0 << 8 | v % 0xc0, k;
                c += c < 0x1f00 ? 0x8140 : 0xc140;
                const uint8_t pair[2] = {c >> 8, c & 255};
                c = pair[0] >= 0x80 ? japanese_char(pair, 2, &k) : -1;
                put(r, c < 0 ? 0xfffd : c);
            }
            break;
        case 7:
        {
            int v = take(&b, 8);
            if (v >= 0x80 && v < 0xc0) { const int w = take(&b, 8); v = w < 0 ? -1 : (v & 0x3f) << 8 | w; }
            else if (v >= 0xc0) { const int w = take(&b, 16); v = w < 0 ? -1 : (v & 0x1f) << 16 | w; }
            if (v < 0) whole = false;
            r->charset = v == 1 || v == 3 || v == 23 ? LATIN : v == SHIFT_JIS || v == UTF16 || v == UTF8 || v == KOREAN ? v : GUESS;
            break;
        }
        case 3:
        {
            const int index = take(&b, 4), last = take(&b, 4);
            if (take(&b, 8) < 0) whole = false;
            else if (index <= last) { out->part = index + 1; out->parts = last + 1; }
            break;
        }
        case 5: goods = true; break;
        case 9: goods = true; if (take(&b, 8) < 0) whole = false; break;
        default: whole = false; break;
        }
    }
    if (!whole) return false;       // half a text is none
    if (!out->binary && !flush(r)) out->binary = true;
    if (out->binary)
    {
        // Not a text: the numbers of its bytes, eight to a group.
        static const char hex[] = "0123456789ABCDEF";
        const int show = least(r->raws, 1024);
        r->size = 0;
        for (int i = 0; i < show; i++)
        {
            if (i) put(r, i & 7 ? ' ' : '\n');
            put(r, hex[r->raw[i] >> 4]);
            put(r, hex[r->raw[i] & 15]);
        }
    }
    r->text[r->size] = 0;
    out->text = r->text;
    out->size = r->size;
    return r->size > 0;
}

// ---------------------------------------------------------------------------

// One reading of the sampled modules.
static bool decode(reader_t *r, qr_code_t *out)
{
    static const uint8_t sharp[3] = {2, 5, 0};
    for (int way = 0; way < 3; way++)
    {
        decide(r, sharp[way]);
        int level[2] = {0}, mask[2] = {0}, wrong[2];
        for (int m = 0; m < 2; m++) wrong[m] = format(r, m, &level[m], &mask[m]);
        const int first = wrong[1] < wrong[0];
        for (int k = 0; k < 2; k++)
        {
            const int m = k ? !first : first;
            if (wrong[m] > 3) break;
            collect(r, m, mask[m]);
            bool good = repair(r, level[m], true);
            if (!good && !k)
            {
                stains(r);
                collect(r, m, mask[m]);
                good = repair(r, level[m], false);
            }
            if (!good) continue;
            const int words = words_in(r->version) - blocks[level[m]][r->version - 1] * check[level[m]][r->version - 1];
            if (!understand(r, r->plain, words, out)) continue;
            out->version = r->version;
            out->level = level[m];
            out->mask = mask[m];
            out->mirrored = m;
            return true;
        }
    }
    return false;
}

static void corners(const reader_t *r, qr_code_t *out)
{
    const int k = r->view.k;
    const pt_t p[4] = {look(&r->view, -7, -7), look(&r->view, k + 7, -7), look(&r->view, k + 7, k + 7), look(&r->view, -7, k + 7)};
    for (int i = 0; i < 4; i++) { out->x[i] = within(p[i].x >> 6, -2000, 3000); out->y[i] = within(p[i].y >> 6, -2000, 3000); }
    pt_t a, b;
    ways(&r->view, k / 2, k / 2, &a, &b);
    out->module = (length(a) + length(b)) / 8;
}

static pt_t q6(pt_t p) { return (pt_t){(p.x + 8) >> 4, (p.y + 8) >> 4}; }

// Three marks: a at the corner, then b and c clockwise around the picture.
// *marks: they fit together, whether or not more can be made out.
static qr_state_t attempt(reader_t *r, const spot_t *sa, const spot_t *sb, const spot_t *sc, qr_code_t *out, bool *marks)
{
    const spot_t *s[3] = {sa, sb, sc};
    mark_t m[3];
    r->flip = sa->light ? 255 : 0;
    // The way to the next module: towards the other marks, as long as the runs say.
    pt_t u = {sb->x - sa->x, sb->y - sa->y}, v = {sc->x - sa->x, sc->y - sa->y};
    const int lu = most(1, length(u)), lv = most(1, length(v));
    int contrast = 0;
    for (int i = 0; i < 3; i++)
    {
        // A run across a turned mark is longer than the mark is wide.
        const int big = most(away(u.x), away(u.y));
        const int size = (int)((int64_t)s[i]->size * 16 * big / lu);
        m[i] = (mark_t){{s[i]->x * 16, s[i]->y * 16}, {(int)((int64_t)u.x * size / lu), (int)((int64_t)u.y * size / lu)},
                        {(int)((int64_t)v.x * size / lv), (int)((int64_t)v.y * size / lv)}};
        rest(r);
        if (!measure(r, &m[i], &contrast)) return QR_NOTHING;
    }
    r->contrast = most(8, contrast / 84);       // 3 marks, 4 sides, 7 places
    rest(r);
    // Modules from mark to mark. The width of a module changes with the distance:
    // what counts is the geometric mean of both ends.
    u = (pt_t){m[1].c.x - m[0].c.x, m[1].c.y - m[0].c.y};
    v = (pt_t){m[2].c.x - m[0].c.x, m[2].c.y - m[0].c.y};
    const uint32_t mu = root((uint64_t)length(m[0].u) * length(m[1].u)), mv = root((uint64_t)length(m[0].v) * length(m[2].v));
    if (!mu || !mv) return QR_NOTHING;
    const int nu = (int)((uint64_t)length(u) * 16 / mu), nv = (int)((uint64_t)length(v) * 16 / mv);     // Q4
    if (nu < 11 * 16 || nv < 11 * 16 || nu > 190 * 16 || nv > 190 * 16 || nu * 3 > nv * 5 || nv * 3 > nu * 5) return QR_NOTHING;
    *marks = true;
    const int guess = within(((nu + nv) / 2 - 10 * 16 + 32) >> 6, 1, 40);

    // The fourth corner: along the far edges of the two outer marks.
    pt_t p[4] = {q6(m[0].c), q6(m[1].c), {0, 0}, q6(m[2].c)};
    p[2] = (pt_t){p[1].x + p[3].x - p[0].x, p[1].y + p[3].y - p[0].y};
    const pt_t bv = m[1].v, cu = m[2].u, gap = {m[2].c.x - m[1].c.x, m[2].c.y - m[1].c.y};
    const int64_t cross = (int64_t)bv.x * cu.y - (int64_t)bv.y * cu.x, top = (int64_t)gap.x * cu.y - (int64_t)gap.y * cu.x;
    if (cross)
    {
        const int64_t t = top * 256 / cross;            // modules from b, Q8
        const int64_t about = (int64_t)(nu + nv) * 8;
        if (t > about / 2 && t < about * 2) p[2] = q6((pt_t){m[1].c.x + (int)(bv.x * t >> 8), m[1].c.y + (int)(bv.y * t >> 8)});
    }

    // The version whose timing lines fit best.
    int best = 0, second = 0, score = 0, score2 = 0;
    const int spread = guess > 14 ? 2 : 1;
    for (int n = most(1, guess - spread); n <= least(40, guess + spread); n++)
    {
        view_t w;
        if (!view_open(&w, p, 2 * (10 + 4 * n))) return QR_NOTHING;
        const int t = timing(r, &w);
        rest(r);
        if (t > score) { second = best; score2 = score; best = n; score = t; }
        else if (t > score2) { second = n; score2 = t; }
    }
    if (score < 32) return QR_NOTHING;
    if (guess >= 6)
    {
        view_t w;
        if (view_open(&w, p, 2 * (10 + 4 * best)))
        {
            const int n = version_read(r, &w, at(r, p[0].x, p[0].y) + r->contrast / 2);
            if (n && n != best && away(n - guess) <= 3) { second = best; score2 = score; best = n; }
        }
    }
    rest(r);

    for (int tries = 0; tries < 2 && best; tries++, best = score2 > 32 ? second : 0)
    {
        const int k = 2 * (10 + 4 * best);
        const pt_t far = p[2];
        lay_out(r, best);
        if (!view_open(&r->view, p, k)) return QR_SEEN;
        if (best >= 2)
        {
            // The alignment mark near the fourth corner says where it really is.
            pt_t seen = look(&r->view, k - 6, k - 6);
            if (seek(r, &r->view, k - 6, k - 6, &seen, least(12, 5 + k / 24)))
            {
                for (int i = 0; i < 5; i++)
                {
                    const pt_t is = look(&r->view, k - 6, k - 6);
                    p[2].x += (int)((int64_t)(seen.x - is.x) * k * k / ((k - 6) * (k - 6)));
                    p[2].y += (int)((int64_t)(seen.y - is.y) * k * k / ((k - 6) * (k - 6)));
                    if (!view_open(&r->view, p, k)) { p[2] = far; view_open(&r->view, p, k); break; }
                }
            }
            rest(r);
        }
        straighten(r);
        sample(r);
        corners(r, out);
        out->inverted = r->flip != 0;
        if (decode(r, out)) return QR_READ;
        if (best >= 2 && (p[2].x != far.x || p[2].y != far.y))
        {
            // The mark may have been a wrong one: once more without it.
            p[2] = far;
            if (view_open(&r->view, p, k))
            {
                straighten(r);
                sample(r);
                if (decode(r, out)) { corners(r, out); return QR_READ; }
            }
        }
        p[2] = far;
    }
    return QR_SEEN;
}

typedef struct { int score; uint8_t a, b, c; } corner_t;

// Not inlined: a function that calls setjmp() shares no stack slots, its frame would be 1.6 KB.
static __attribute__((noinline)) qr_state_t search(reader_t *r, qr_code_t *out)
{
    enum { TAKE = 24, BEST = 8 };
    field(r);
    light_map(r);
    find_spots(r);
    // The marks that most rows crossed come first.
    for (int i = 0; i < least(TAKE, r->spots); i++)
    {
        int top = i;
        for (int j = i + 1; j < r->spots; j++) if (weight(&r->spot[j]) > weight(&r->spot[top])) top = j;
        const spot_t t = r->spot[i];
        r->spot[i] = r->spot[top];
        r->spot[top] = t;
    }
    const int n = least(TAKE, r->spots);
    corner_t best[BEST];
    int found = 0;
    for (int a = 0; a < n; a++)
    {
        rest(r);
        for (int b = 0; b < n; b++)
            for (int c = b + 1; c < n; c++)
            {
                const spot_t *s = r->spot;
                if (a == b || a == c || s[a].light != s[b].light || s[a].light != s[c].light) continue;
                const int x1 = (s[b].x - s[a].x) >> 4, y1 = (s[b].y - s[a].y) >> 4, x2 = (s[c].x - s[a].x) >> 4, y2 = (s[c].y - s[a].y) >> 4;     // Q2
                const uint32_t l1 = x1 * x1 + y1 * y1, l2 = x2 * x2 + y2 * y2, lo = l1 < l2 ? l1 : l2, hi = l1 < l2 ? l2 : l1;
                const int big = most(s[a].size, most(s[b].size, s[c].size)), little = least(s[a].size, least(s[b].size, s[c].size));
                if (hi > lo * 5 || big * 2 > little * 5) continue;
                // At least 9 modules apart; a turned mark seems up to 1.4 times larger.
                if (lo < (uint32_t)(big * big >> 8) * 81 / 2) continue;
                // The angle: 45 to 135 degrees.
                const int dot = away(x1 * x2 + y1 * y2);
                if ((uint64_t)dot * dot * 2 > (uint64_t)l1 * l2) continue;
                const int score = (int)((hi - lo) / 4 / most(1, hi >> 8)) + (int)((uint32_t)dot / most(1, hi >> 8)) + (big - little) * 256 / big +
                                  2400 / (4 + least(weight(&s[a]), least(weight(&s[b]), weight(&s[c]))));
                int at = found;
                while (at > 0 && best[at - 1].score > score) at--;
                if (at == BEST) continue;
                if (found < BEST) found++;
                memmove(best + at + 1, best + at, (found - 1 - at) * sizeof(*best));
                const bool turn = (int64_t)x1 * y2 - (int64_t)y1 * x2 < 0;
                best[at] = (corner_t){score, a, turn ? c : b, turn ? b : c};
            }
    }
    rest(r);
    qr_state_t state = QR_NOTHING;
    int full = 0;
    bool marks = false;
    for (int i = 0; i < found && full < 3; i++)
    {
        const qr_state_t s = attempt(r, &r->spot[best[i].a], &r->spot[best[i].b], &r->spot[best[i].c], out, &marks);
        if (s == QR_READ) return s;
        if (s == QR_SEEN) { state = s; full++; }
    }
    if (state != QR_SEEN) memset(out, 0, sizeof(*out));
    return marks ? QR_SEEN : state;
}

qr_state_t qr_read(void *room, const uint8_t *grey, int w, int h, qr_code_t *out, bool (*pause)(void))
{
    reader_t *r = room;
    if (!room || !grey || !out || !qr_read_room(w, h)) return QR_NOTHING;
    memset(out, 0, sizeof(*out));
    r->grey = grey;
    r->w = w;
    r->h = h;
    r->stride = (w + 31) / 32;
    r->pause = pause;
    r->spots = 0;
    r->flip = 0;
    r->size = 0;
    out->text = r->text;
    r->text[0] = 0;
    qr_state_t state = QR_STOPPED;
    if (!setjmp(r->stop)) state = search(r, out);
    else memset(out, 0, sizeof(*out));
    if (state == QR_READ) return state;
    out->text = r->text;
    out->size = 0;
    r->text[0] = 0;
    return state;
}
