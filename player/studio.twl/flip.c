// The flipbook: pages, undo and drawing. See flip.h.
#include "flip.h"
#include <stdlib.h>
#include <string.h>

enum { TOP = 4 };           // bytes in front of every block of the pool: number and size
enum { UNUSED = 0xffff };   // number of a block that was given back

static inline uint32_t up4(uint32_t n) { return (n + 3) & ~3u; }
static inline int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---------------------------------------------------------------------------
// Packing. A layer is compared with the row above it (or two or four rows
// above, for tones); what is left is mostly zero. One nibble a row says which
// of its four pairs of words hold anything, one byte a pair which of the
// eight bytes, then these bytes follow.

enum { P_EMPTY, P_RAW, P_PLAIN, P_ONE, P_TWO, P_FOUR, P_COUNT };
static const uint8_t back[P_COUNT] = {0, 0, 0, 1, 2, 4};

static inline uint32_t used_bytes(uint32_t x)       // bit 0..3: this byte is not zero
{
    x = ((x & 0x7f7f7f7fu) + 0x7f7f7f7fu) | x;
    x = x >> 7 & 0x01010101u;
    return (x | x >> 7 | x >> 14 | x >> 21) & 15;
}

static const uint8_t ones[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};

static uint32_t measure(const flip_row_t *p, int *mode)
{
    uint32_t cost[4] = {FLIP_H / 2, FLIP_H / 2, FLIP_H / 2, FLIP_H / 2}, any = 0;
    static const flip_row_t zero;
    for (int y = 0; y < FLIP_H; y++)
    {
        const uint32_t *r = p[y], *a = y >= 1 ? p[y - 1] : zero, *b = y >= 2 ? p[y - 2] : zero, *c = y >= 4 ? p[y - 4] : zero;
        for (int x = 0; x < FLIP_WORDS; x += 2)
        {
            const uint32_t v = r[x], w = r[x + 1];
            const uint32_t around = v | w | a[x] | a[x + 1] | b[x] | b[x + 1] | c[x] | c[x + 1];
            if (!around) continue;
            any |= v | w;
            const uint32_t d[4][2] = {{v, w}, {v ^ a[x], w ^ a[x + 1]}, {v ^ b[x], w ^ b[x + 1]}, {v ^ c[x], w ^ c[x + 1]}};
            for (int i = 0; i < 4; i++)
                if (d[i][0] | d[i][1]) cost[i] += 1 + ones[used_bytes(d[i][0])] + ones[used_bytes(d[i][1])];
        }
    }
    *mode = P_EMPTY;
    if (!any) return 0;
    int best = 0;
    for (int i = 1; i < 4; i++) if (cost[i] < cost[best]) best = i;
    if (cost[best] >= FLIP_LAYER) { *mode = P_RAW; return FLIP_LAYER; }
    *mode = P_PLAIN + best;
    return cost[best];
}

static uint8_t *encode(const flip_row_t *p, int mode, uint8_t *out)
{
    if (mode == P_EMPTY) return out;
    if (mode == P_RAW) { memcpy(out, p, FLIP_LAYER); return out + FLIP_LAYER; }
    static const flip_row_t zero;
    uint8_t *flags = out;
    memset(flags, 0, FLIP_H / 2);
    out += FLIP_H / 2;
    const int up = back[mode];
    for (int y = 0; y < FLIP_H; y++)
    {
        const uint32_t *r = p[y], *a = up && y >= up ? p[y - up] : zero;
        for (int x = 0; x < 4; x++)
        {
            const uint32_t d[2] = {r[x * 2] ^ a[x * 2], r[x * 2 + 1] ^ a[x * 2 + 1]};
            if (!(d[0] | d[1])) continue;
            flags[y >> 1] |= 1 << (x + (y & 1) * 4);
            *out++ = used_bytes(d[0]) | used_bytes(d[1]) << 4;
            for (int i = 0; i < 2; i++)
                for (uint32_t v = d[i]; v; v >>= 8) if (v & 255) *out++ = v;
        }
    }
    return out;
}

static const uint8_t *decode(const uint8_t *in, const uint8_t *end, int mode, flip_row_t *p)
{
    if (mode == P_EMPTY) { memset(p, 0, FLIP_LAYER); return in; }
    if (mode >= P_COUNT) return NULL;
    if (mode == P_RAW)
    {
        if (end - in < FLIP_LAYER) return NULL;
        memcpy(p, in, FLIP_LAYER);
        return in + FLIP_LAYER;
    }
    if (end - in < FLIP_H / 2) return NULL;
    const uint8_t *flags = in;
    in += FLIP_H / 2;
    const int up = back[mode];
    for (int y = 0; y < FLIP_H; y++)
    {
        uint32_t *r = p[y];
        if (up && y >= up) memcpy(r, p[y - up], sizeof(flip_row_t));
        else memset(r, 0, sizeof(flip_row_t));
        int have = flags[y >> 1] >> ((y & 1) * 4) & 15;
        for (int x = 0; have; x++, have >>= 1)
        {
            if (!(have & 1)) continue;
            if (in >= end) return NULL;
            const uint32_t which = *in++;
            if (end - in < ones[which & 15] + ones[which >> 4]) return NULL;
            for (int i = 0; i < 8; i++)
                if (which >> i & 1) r[x * 2 + (i >> 2)] ^= (uint32_t)*in++ << (i & 3) * 8;
        }
    }
    return in;
}

static uint32_t page_size(const flip_bits_t *p, int mode[2])
{
    uint32_t n = 1 + measure(p->layer[0], &mode[0]);
    return n + measure(p->layer[1], &mode[1]);
}

static void page_encode(const flip_bits_t *p, const int mode[2], uint8_t *out)
{
    *out++ = mode[0] | mode[1] << 4;
    out = encode(p->layer[0], mode[0], out);
    encode(p->layer[1], mode[1], out);
}

size_t flip_pack(const flip_bits_t *p, uint8_t out[FLIP_PACKED])
{
    int mode[2];
    size_t n = page_size(p, mode);
    page_encode(p, mode, out);
    return n;
}

bool flip_unpack(const uint8_t *data, size_t n, flip_bits_t *out)
{
    const uint8_t *p = data + 1, *end = data + n;
    if (n && (p = decode(p, end, data[0] & 15, out->layer[0])) && (p = decode(p, end, data[0] >> 4, out->layer[1])) && p == end)
        return true;
    memset(out, 0, sizeof(*out));
    return false;
}

// ---------------------------------------------------------------------------
// The pool. Blocks are added at its end; when that is reached, the ones that
// were given back are squeezed out. Pages share a block as long as they show
// the same drawing.

static uint32_t room_of(uint32_t n) { return TOP + up4(n); }

static void release(flip_t *b, uint16_t id)
{
    if (id == FLIP_NONE) return;
    flip_block_t *k = &b->block[id];
    if (--k->refs) return;
    uint16_t none = UNUSED;
    memcpy(b->pool + k->at - TOP, &none, 2);
    b->live -= room_of(k->size);
}

static void squeeze(flip_t *b)
{
    uint32_t to = 0;
    for (uint32_t at = 0; at < b->head->used;)
    {
        uint16_t top[2];
        memcpy(top, b->pool + at, TOP);
        const uint32_t n = room_of(top[1]);
        if (top[0] != UNUSED)
        {
            if (to != at) memmove(b->pool + to, b->pool + at, n);
            b->block[top[0]].at = to + TOP;
            to += n;
        }
        at += n;
    }
    b->head->used = to;
}

static void drop_step(flip_t *b, int i)
{
    if (b->step[i].block != FLIP_NONE) b->steps_live -= room_of(b->block[b->step[i].block].size);
    release(b, b->step[i].block);
    memmove(&b->step[i], &b->step[i + 1], sizeof(b->step[0]) * (--b->steps - i));
}

static void drop_steps(flip_t *b, uint32_t uid, bool undone_only)
{
    for (int i = b->steps - 1; i >= 0; i--)
        if (b->step[i].uid == uid && (!undone_only || b->step[i].undone)) drop_step(b, i);
}

static void drop_clip(flip_t *b)
{
    for (int i = 0; i < b->clips; i++) release(b, b->clip[i].block);
    b->clips = 0;
}

static void drop_area(flip_t *b)
{
    release(b, b->area);
    b->area = FLIP_NONE;
}

// Makes room for n bytes: first the oldest steps go, then what was copied.
static bool make_room(flip_t *b, uint32_t n, bool steps)
{
    n = room_of(n);
    while (b->cap - b->live < n)
    {
        if (steps && b->steps) drop_step(b, 0);
        else return false;
    }
    if (b->cap - b->head->used < n) squeeze(b);
    return true;
}

// A block of n bytes with one owner, or FLIP_NONE.
static uint16_t take(flip_t *b, uint32_t n, bool steps)
{
    if (!make_room(b, n, steps)) return FLIP_NONE;
    static int hint;
    for (int i = 0; i < FLIP_BLOCKS; i++, hint++)
    {
        if (hint >= FLIP_BLOCKS) hint = 0;
        flip_block_t *k = &b->block[hint];
        if (k->refs) continue;
        const uint16_t top[2] = {hint, n};
        memcpy(b->pool + b->head->used, top, TOP);
        *k = (flip_block_t){b->head->used + TOP, ++b->serial, n, 1};
        b->head->used += room_of(n);
        b->live += room_of(n);
        return hint;
    }
    return FLIP_NONE;
}

static uint16_t store(flip_t *b, const flip_bits_t *p, bool steps)
{
    int mode[2];
    const uint32_t n = page_size(p, mode);
    if (n == 1) return FLIP_NONE;           // blank pages take nothing
    const uint16_t id = take(b, n, steps);
    if (id != FLIP_NONE) page_encode(p, mode, b->pool + b->block[id].at);
    return id;
}

static uint16_t share(flip_t *b, uint16_t id)
{
    if (id != FLIP_NONE) b->block[id].refs++;
    return id;
}

static void read_block(const flip_t *b, uint16_t id, flip_bits_t *out)
{
    if (id == FLIP_NONE) memset(out, 0, sizeof(*out));
    else flip_unpack(b->pool + b->block[id].at, b->block[id].size, out);
}

uint32_t flip_free(const flip_t *b) { return b->cap - (b->live - b->steps_live); }
bool flip_room(const flip_t *b) { return flip_free(b) >= 2 * room_of(FLIP_PACKED); }

// What was copied gives way to drawing.
static bool spare_room(flip_t *b)
{
    if (flip_room(b)) return true;
    drop_clip(b);
    drop_area(b);
    return flip_room(b);
}

// ---------------------------------------------------------------------------
// The book

bool flip_look_valid(int look) { return !(look & ~31) && (look & 3) < FLIP_INKS && (look >> 2 & 3) < FLIP_INKS; }

size_t flip_bytes(size_t pool) { return sizeof(flip_head_t) + up4(pool) + 5 * sizeof(flip_bits_t); }

static void all_dirty(flip_t *b) { b->x0 = b->y0 = 0; b->x1 = FLIP_W; b->y1 = FLIP_H; }

void flip_reset(flip_t *b, int look)
{
    flip_head_t *h = b->head;
    const uint32_t uid = b->uid;
    memset(h, 0, sizeof(*h));
    memcpy(h->magic, "FLP1", 4);
    memset(b->block, 0, sizeof(b->block));
    memset(b->now, 0, sizeof(*b->now));
    b->live = b->steps_live = 0;
    b->steps = b->clips = 0;
    b->area = FLIP_NONE;
    b->touched = b->busy = b->lifted = false;
    b->uid = uid + 1;
    h->count = 1;
    h->speed = 80;
    h->loop = 1;
    h->leaf[0] = (flip_leaf_t){b->uid, FLIP_NONE, look, 0};
    all_dirty(b);
}

void flip_init(flip_t *b, void *memory, size_t pool, int look)
{
    memset(b, 0, sizeof(*b));
    uint8_t *m = memory;
    b->now = (flip_bits_t *)m;
    b->base = b->now + 1;
    b->temp = b->now + 2;
    b->lift = b->now + 3;
    b->rest = b->now + 4;
    b->head = (flip_head_t *)(b->now + 5);
    b->pool = (uint8_t *)(b->head + 1);
    b->cap = pool & ~3u;
    flip_reset(b, look);
}

static flip_leaf_t *leaf(flip_t *b) { return &b->head->leaf[b->head->open]; }

bool flip_commit(flip_t *b)
{
    if (b->lifted) flip_drop(b);
    if (b->busy) flip_end(b);
    if (!b->touched) return true;
    flip_leaf_t *l = leaf(b);
    // The old drawing goes first, so there is always room for the new one.
    release(b, l->block);
    l->block = FLIP_NONE;
    int mode[2];
    if (page_size(b->now, mode) > 1)
    {
        l->block = store(b, b->now, true);
        if (l->block == FLIP_NONE)
        {
            drop_clip(b);
            drop_area(b);
            l->block = store(b, b->now, true);
        }
        if (l->block == FLIP_NONE) return false;
    }
    b->touched = false;
    return true;
}

static void load(flip_t *b, int page)
{
    b->head->open = page;
    read_block(b, leaf(b)->block, b->now);
    b->touched = false;
    all_dirty(b);
}

bool flip_go(flip_t *b, int page)
{
    if ((unsigned)page >= b->head->count || !flip_commit(b)) return false;
    if (page != b->head->open) load(b, page);
    return true;
}

void flip_read(const flip_t *b, int page, flip_bits_t *out)
{
    if (page == b->head->open) *out = *b->now;
    else read_block(b, b->head->leaf[page].block, out);
}

uint32_t flip_serial(const flip_t *b, int page)
{
    const flip_leaf_t *l = &b->head->leaf[page];
    if (page == b->head->open && (b->touched || b->busy)) return 0;
    return l->block == FLIP_NONE ? 1 : b->block[l->block].serial + 1;
}

bool flip_blank(const flip_t *b, int page)
{
    if (page == b->head->open) return flip_layer_blank(b, 0) && flip_layer_blank(b, 1);
    return b->head->leaf[page].block == FLIP_NONE;
}

bool flip_empty(const flip_t *b)
{
    for (int i = 0; i < b->head->count; i++) if (!flip_blank(b, i)) return false;
    return true;
}

int flip_length(const flip_t *b)
{
    const int n = b->head->count;
    return n > 1 && b->head->leaf[n - 1].fresh && flip_blank(b, n - 1) ? n - 1 : n;
}

static void open_gap(flip_t *b, int at, int n)
{
    flip_head_t *h = b->head;
    memmove(&h->leaf[at + n], &h->leaf[at], sizeof(h->leaf[0]) * (h->count - at));
    h->count += n;
}

bool flip_insert(flip_t *b, int at, bool fresh)
{
    flip_head_t *h = b->head;
    if (h->count >= FLIP_PAGES || !flip_commit(b) || !spare_room(b)) return false;
    at = clamp(at, 0, h->count);
    const int look = h->leaf[at ? at - 1 : 0].look;
    open_gap(b, at, 1);
    h->leaf[at] = (flip_leaf_t){++b->uid, FLIP_NONE, look, fresh};
    load(b, at);
    return true;
}

bool flip_copy(flip_t *b, int from, int n)
{
    if (from < 0 || n < 1 || from + n > b->head->count || !flip_commit(b)) return false;
    drop_clip(b);
    memcpy(b->clip, &b->head->leaf[from], sizeof(b->clip[0]) * n);
    for (int i = 0; i < n; i++) share(b, b->clip[i].block);
    b->clips = n;
    return true;
}

int flip_paste(flip_t *b, int at)
{
    flip_head_t *h = b->head;
    int n = b->clips;
    if (n > FLIP_PAGES - h->count) n = FLIP_PAGES - h->count;
    if (n < 1 || !flip_commit(b)) return 0;
    at = clamp(at, 0, h->count);
    open_gap(b, at, n);
    for (int i = 0; i < n; i++)
    {
        h->leaf[at + i] = b->clip[i];
        h->leaf[at + i].uid = ++b->uid;
        h->leaf[at + i].fresh = 0;
        share(b, b->clip[i].block);
    }
    load(b, at);
    return n;
}

bool flip_repeat(flip_t *b, int from, int n)
{
    flip_head_t *h = b->head;
    if (from < 0 || n < 1 || from + n > h->count || h->count + n > FLIP_PAGES || !flip_commit(b)) return false;
    open_gap(b, from + n, n);
    for (int i = 0; i < n; i++)
    {
        flip_leaf_t *l = &h->leaf[from + n + i];
        *l = h->leaf[from + i];
        l->uid = ++b->uid;
        l->fresh = 0;
        share(b, l->block);
    }
    load(b, from + n);
    return true;
}

bool flip_delete(flip_t *b, int from, int n)
{
    flip_head_t *h = b->head;
    if (!flip_copy(b, from, n)) return false;
    for (int i = 0; i < n; i++)
    {
        drop_steps(b, h->leaf[from + i].uid, false);
        release(b, h->leaf[from + i].block);
    }
    const int look = h->leaf[from].look;
    h->count -= n;
    memmove(&h->leaf[from], &h->leaf[from + n], sizeof(h->leaf[0]) * (h->count - from));
    if (!h->count) { h->count = 1; h->leaf[0] = (flip_leaf_t){++b->uid, FLIP_NONE, look, 0}; }
    load(b, from < h->count ? from : h->count - 1);
    return true;
}

static void turn_round(flip_leaf_t *l, int n)
{
    for (int i = 0; i < n / 2; i++) { flip_leaf_t t = l[i]; l[i] = l[n - 1 - i]; l[n - 1 - i] = t; }
}

bool flip_move(flip_t *b, int from, int n, int to)
{
    flip_head_t *h = b->head;
    if (from < 0 || n < 1 || from + n > h->count || to < 0 || to + n > h->count || !flip_commit(b)) return false;
    const uint32_t open = leaf(b)->uid;
    // Three reversals change places without a second table.
    const int lo = from < to ? from : to, hi = (from > to ? from : to) + n;
    const int first = to > from ? n : from - to;
    turn_round(&h->leaf[lo], first);
    turn_round(&h->leaf[lo + first], hi - lo - first);
    turn_round(&h->leaf[lo], hi - lo);
    for (int i = 0; i < h->count; i++) if (h->leaf[i].uid == open) h->open = i;
    return true;
}

bool flip_add_packed(flip_t *b, const uint8_t *data, size_t n, int look)
{
    flip_head_t *h = b->head;
    if (h->count >= FLIP_PAGES || !flip_look_valid(look) || n > FLIP_PACKED || !flip_unpack(data, n, b->temp)) return false;
    uint16_t id = FLIP_NONE;
    if (n > 1)
    {
        if ((id = take(b, n, false)) == FLIP_NONE) return false;
        memcpy(b->pool + b->block[id].at, data, n);
    }
    h->leaf[h->count++] = (flip_leaf_t){++b->uid, id, look, 0};
    return true;
}

bool flip_add_bits(flip_t *b, const flip_bits_t *p, int look)
{
    flip_head_t *h = b->head;
    int mode[2];
    if (h->count >= FLIP_PAGES || !flip_look_valid(look)) return false;
    uint16_t id = FLIP_NONE;
    if (page_size(p, mode) > 1 && (id = store(b, p, false)) == FLIP_NONE) return false;
    h->leaf[h->count++] = (flip_leaf_t){++b->uid, id, look, 0};
    return true;
}

bool flip_add_same(flip_t *b, int page, int look)
{
    flip_head_t *h = b->head;
    if (h->count >= FLIP_PAGES || !flip_look_valid(look) || (unsigned)page >= h->count) return false;
    h->leaf[h->count] = (flip_leaf_t){++b->uid, share(b, h->leaf[page].block), look, 0};
    h->count++;
    return true;
}

bool flip_opened(flip_t *b)
{
    if (!b->head->count) return false;
    load(b, 0);
    return true;
}

const uint8_t *flip_packed(const flip_t *b, int page, size_t *n)
{
    static const uint8_t blank;
    const uint16_t id = b->head->leaf[page].block;
    *n = id == FLIP_NONE ? 1 : b->block[id].size;
    return id == FLIP_NONE ? &blank : b->pool + b->block[id].at;
}

// ---------------------------------------------------------------------------
// Steps

static void dirty(flip_t *b, int x0, int y0, int x1, int y1)
{
    x0 = clamp(x0, 0, FLIP_W); x1 = clamp(x1, 0, FLIP_W);
    y0 = clamp(y0, 0, FLIP_H); y1 = clamp(y1, 0, FLIP_H);
    if (x1 <= x0 || y1 <= y0) return;
    if (b->x1 <= b->x0) { b->x0 = x0; b->y0 = y0; b->x1 = x1; b->y1 = y1; return; }
    if (x0 < b->x0) b->x0 = x0;
    if (y0 < b->y0) b->y0 = y0;
    if (x1 > b->x1) b->x1 = x1;
    if (y1 > b->y1) b->y1 = y1;
}

bool flip_take_dirty(flip_t *b, int *x0, int *y0, int *x1, int *y1)
{
    if (b->x1 <= b->x0) return false;
    *x0 = b->x0; *y0 = b->y0; *x1 = b->x1; *y1 = b->y1;
    b->x0 = b->x1 = 0;
    return true;
}

bool flip_begin(flip_t *b)
{
    if (b->lifted) flip_drop(b);
    if (b->busy) flip_end(b);
    if (!spare_room(b)) return false;
    *b->base = *b->now;
    b->base_look = leaf(b)->look;
    b->busy = true;
    return true;
}

bool flip_end(flip_t *b)
{
    if (!b->busy) return false;
    b->busy = false;
    flip_leaf_t *l = leaf(b);
    uint32_t any = 0;
    const uint32_t *p = &b->now->layer[0][0][0], *q = &b->base->layer[0][0][0];
    uint32_t *d = &b->temp->layer[0][0][0];
    for (int i = 0; i < FLIP_RAW / 4; i++) any |= d[i] = p[i] ^ q[i];
    if (!any && l->look == b->base_look) return false;
    drop_steps(b, l->uid, true);
    if (b->steps == FLIP_STEPS) drop_step(b, 0);
    flip_step_t s = {l->uid, any ? store(b, b->temp, true) : FLIP_NONE, b->base_look, l->look, 0};
    // A step that cannot be kept also makes the older ones worthless.
    if (any && s.block == FLIP_NONE) drop_steps(b, l->uid, false);
    else
    {
        b->step[b->steps++] = s;
        if (any) b->steps_live += room_of(b->block[s.block].size);
    }
    if (any) b->touched = true;
    l->fresh = 0;
    return true;
}

static int find_step(const flip_t *b, bool undone)
{
    const uint32_t uid = b->head->leaf[b->head->open].uid;
    if (undone)
    {
        for (int i = 0; i < b->steps; i++) if (b->step[i].uid == uid && b->step[i].undone) return i;
        return -1;
    }
    for (int i = b->steps - 1; i >= 0; i--) if (b->step[i].uid == uid && !b->step[i].undone) return i;
    return -1;
}

static bool walk(flip_t *b, bool redo)
{
    if (b->lifted) flip_drop(b);
    if (b->busy) flip_end(b);
    const int i = find_step(b, redo);
    if (i < 0) return false;
    flip_step_t *s = &b->step[i];
    flip_leaf_t *l = leaf(b);
    if (s->block != FLIP_NONE)
    {
        read_block(b, s->block, b->temp);
        const uint32_t *d = &b->temp->layer[0][0][0];
        uint32_t *p = &b->now->layer[0][0][0];
        for (int n = 0; n < 2; n++)
            for (int y = 0; y < FLIP_H; y++)
                for (int x = 0; x < FLIP_WORDS; x++, d++, p++)
                    if (*d) { *p ^= *d; dirty(b, x * 32, y, x * 32 + 32, y + 1); }
        b->touched = true;
    }
    if (s->before != s->after) all_dirty(b);
    l->look = redo ? s->after : s->before;
    s->undone = !redo;
    return true;
}

bool flip_undo(flip_t *b) { return walk(b, false); }
bool flip_redo(flip_t *b) { return walk(b, true); }
bool flip_can_undo(const flip_t *b) { return b->busy || find_step(b, false) >= 0; }
bool flip_can_redo(const flip_t *b) { return !b->busy && find_step(b, true) >= 0; }

bool flip_layer_blank(const flip_t *b, int layer)
{
    const uint32_t *p = b->now->layer[layer][0];
    for (int i = 0; i < FLIP_LAYER / 4; i += 4) if (p[i] | p[i + 1] | p[i + 2] | p[i + 3]) return false;
    return true;
}

bool flip_set_look(flip_t *b, int look)
{
    if (!flip_look_valid(look) || look == leaf(b)->look || !flip_begin(b)) return false;
    leaf(b)->look = look;
    all_dirty(b);
    return flip_end(b);
}

void flip_paper_all(flip_t *b, bool dark)
{
    const int bit = dark << 4;
    if (b->lifted) flip_drop(b);
    if (b->busy) flip_end(b);
    for (int i = 0; i < b->head->count; i++) b->head->leaf[i].look = (b->head->leaf[i].look & 15) | bit;
    // What is taken back later stays on this paper too.
    for (int i = 0; i < b->steps; i++)
    {
        b->step[i].before = (b->step[i].before & 15) | bit;
        b->step[i].after = (b->step[i].after & 15) | bit;
    }
    all_dirty(b);
}

bool flip_clear(flip_t *b)
{
    if (!flip_begin(b)) return false;
    memset(b->now, 0, sizeof(*b->now));
    all_dirty(b);
    return flip_end(b);
}

// ---------------------------------------------------------------------------
// Pen

static uint32_t tone_row(int tone, int y)
{
    if (tone == FLIP_HALF) return y & 1 ? 0xaaaaaaaau : 0x55555555u;
    if (tone == FLIP_LIGHT) return y & 1 ? 0 : y & 2 ? 0x44444444u : 0x11111111u;
    return 0xffffffffu;
}

static void run(flip_t *b, int y, int x0, int x1)
{
    if ((unsigned)y >= FLIP_H) return;
    if (x0 < 0) x0 = 0;
    if (x1 > FLIP_W) x1 = FLIP_W;
    if (x0 >= x1) return;
    uint32_t *r = b->now->layer[b->pen.layer][y];
    const uint32_t tone = tone_row(b->pen.tone, y);
    for (int i = x0 >> 5; i <= (x1 - 1) >> 5; i++)
    {
        uint32_t m = 0xffffffffu;
        if (i == x0 >> 5) m &= 0xffffffffu << (x0 & 31);
        if (i == (x1 - 1) >> 5) m &= 0xffffffffu >> (31 - ((x1 - 1) & 31));
        if (b->pen.clear) r[i] &= ~m;
        else r[i] |= m & tone;
    }
}

static void dab(flip_t *b, int x, int y)
{
    const int d = b->pen.size;
    x -= d / 2;
    y -= d / 2;
    dirty(b, x, y, x + d, y + d);
    for (int i = 0; i < d; i++)
    {
        const int in = (d - b->span[i]) / 2;
        run(b, y + i, x + in, x + d - in);
    }
}

// Thin lines leave out the pixel in an L, which would look like a knot.
static void step_to(flip_t *b, int x, int y)
{
    if (b->pen.size > 2) { dab(b, x, y); return; }
    if (b->corner == 2 && abs(x - b->last[0]) == 1 && abs(y - b->last[1]) == 1) {}     // held is the corner
    else if (b->corner)
    {
        dab(b, b->held[0], b->held[1]);
        b->last[0] = b->held[0]; b->last[1] = b->held[1];
        b->corner = 2;
    }
    else b->corner = 1;
    b->held[0] = x; b->held[1] = y;
}

static void line_to(flip_t *b, int x, int y)
{
    int dx = abs(x - b->cx), dy = -abs(y - b->cy), sx = x > b->cx ? 1 : -1, sy = y > b->cy ? 1 : -1, e = dx + dy;
    while (b->cx != x || b->cy != y)
    {
        const int e2 = 2 * e;
        if (e2 >= dy) { e += dy; b->cx += sx; }
        if (e2 <= dx) { e += dx; b->cy += sy; }
        step_to(b, b->cx, b->cy);
    }
}

// Pens of an even size have their middle between two pixels.
static int whole(const flip_t *b, int q4) { return (q4 + (b->pen.size & 1 ? 0 : 8)) >> 4; }

// A curve from the last midpoint to the next, bent towards the point between.
static void curve(flip_t *b, int x1, int y1)
{
    const int x0 = b->mx, y0 = b->my, cx = b->px, cy = b->py;
    const int far = (abs(cx - x0) + abs(cy - y0) + abs(x1 - cx) + abs(y1 - cy)) >> 4;
    int k = 0;
    while (k < 5 && far > 3 << k) k++;
    const int n = 1 << k, half = k ? 1 << (2 * k - 1) : 0;
    for (int i = 1; i <= n; i++)
    {
        const int a = (n - i) * (n - i), m = 2 * i * (n - i), z = i * i;
        line_to(b, whole(b, (a * x0 + m * cx + z * x1 + half) >> 2 * k), whole(b, (a * y0 + m * cy + z * y1 + half) >> 2 * k));
    }
    b->mx = x1;
    b->my = y1;
}

static int near_page(int q4, int size) { return clamp(q4, -64 * 16, (size + 64) * 16); }

void flip_pen_down(flip_t *b, const flip_pen_t *pen, int x, int y)
{
    if (!flip_begin(b)) return;
    b->pen = *pen;
    const int d = b->pen.size = clamp(pen->size, 1, 24);
    b->pen.layer &= 1;
    for (int i = 0; i < d; i++)
    {
        // The widest run with both ends inside the circle.
        const int v = 2 * i + 1 - d;
        int w = d;
        while (w > 1 && (w - 1) * (w - 1) + v * v > d * d) w -= 2;
        b->span[i] = w;
    }
    x = near_page(x, FLIP_W); y = near_page(y, FLIP_H);
    b->px = b->mx = x; b->py = b->my = y;
    b->cx = whole(b, x); b->cy = whole(b, y);
    b->corner = 0;
    step_to(b, b->cx, b->cy);
}

void flip_pen_move(flip_t *b, int x, int y)
{
    if (!b->busy) return;
    x = near_page(x, FLIP_W); y = near_page(y, FLIP_H);
    if (x == b->px && y == b->py) return;
    curve(b, (b->px + x) >> 1, (b->py + y) >> 1);
    b->px = x; b->py = y;
}

bool flip_pen_up(flip_t *b)
{
    if (!b->busy) return false;
    line_to(b, whole(b, b->px), whole(b, b->py));
    if (b->corner) dab(b, b->held[0], b->held[1]);
    b->corner = 0;
    return flip_end(b);
}

// ---------------------------------------------------------------------------
// Fill. Whole rows at a time: what is reached spreads along the open pixels
// of its row, and a row that grew passes it on to the rows beside it. This
// needs no stack, and every turn but the last adds at least one pixel.

static bool spread(uint32_t *r, const uint32_t *open, const uint32_t *from)
{
    uint32_t now[FLIP_WORDS], grown = 0, carry = 0;
    for (int i = 0; i < FLIP_WORDS; i++)
    {
        uint32_t m = open[i], g = (r[i] | from[i] | carry) & m;
        if (g)
        {
            g |= m & g << 1; m &= m << 1;
            g |= m & g << 2; m &= m << 2;
            g |= m & g << 4; m &= m << 4;
            g |= m & g << 8; m &= m << 8;
            g |= m & g << 16;
        }
        carry = g >> 31;
        now[i] = g;
    }
    carry = 0;
    for (int i = FLIP_WORDS - 1; i >= 0; i--)
    {
        uint32_t m = open[i], g = now[i] | (carry & m);
        if (g)
        {
            g |= m & g >> 1; m &= m >> 1;
            g |= m & g >> 2; m &= m >> 2;
            g |= m & g >> 4; m &= m >> 4;
            g |= m & g >> 8; m &= m >> 8;
            g |= m & g >> 16;
        }
        carry = g << 31;
        grown |= g ^ r[i];
        r[i] = g;
    }
    return grown;
}

bool flip_fill(flip_t *b, int x, int y, int layer, int tone)
{
    if ((unsigned)x >= FLIP_W || (unsigned)y >= FLIP_H || !flip_begin(b)) return false;
    // Pixels that look like the one below the pen: 0 paper, 1 front, 2 rear.
    flip_row_t *open = b->temp->layer[0], *got = b->temp->layer[1];
    const int w = x >> 5, s = x & 31;
    const int kind = b->now->layer[0][y][w] >> s & 1 ? 1 : b->now->layer[1][y][w] >> s & 1 ? 2 : 0;
    for (int j = 0; j < FLIP_H; j++)
        for (int i = 0; i < FLIP_WORDS; i++)
        {
            const uint32_t f = b->now->layer[0][j][i], r = b->now->layer[1][j][i];
            open[j][i] = kind == 1 ? f : kind == 2 ? r & ~f : ~(f | r);
            got[j][i] = 0;
        }
    static const flip_row_t none;
    uint8_t todo[FLIP_H] = {0};
    flip_row_t seed = {0};
    seed[w] = 1u << s;
    spread(got[y], open[y], seed);
    if (y) todo[y - 1] = 1;
    if (y < FLIP_H - 1) todo[y + 1] = 1;
    // Sweeps, in turn down and up, over the rows that wait.
    for (bool more = true, down = true; more; down = !down)
    {
        more = false;
        for (int k = 0; k < FLIP_H; k++)
        {
            const int j = down ? k : FLIP_H - 1 - k;
            if (!todo[j]) continue;
            todo[j] = 0;
            flip_row_t from;
            const uint32_t *above = j ? got[j - 1] : none, *below = j < FLIP_H - 1 ? got[j + 1] : none;
            for (int i = 0; i < FLIP_WORDS; i++) from[i] = above[i] | below[i];
            if (!spread(got[j], open[j], from)) continue;
            if (j) todo[j - 1] = 1;
            if (j < FLIP_H - 1) todo[j + 1] = 1;
            more = true;
        }
    }
    for (int j = 0; j < FLIP_H; j++)
    {
        uint32_t *r = b->now->layer[layer & 1][j], p = tone_row(tone, j);
        for (int i = 0; i < FLIP_WORDS; i++)
        {
            if (!got[j][i]) continue;
            r[i] = (r[i] & ~got[j][i]) | (got[j][i] & p);
            dirty(b, i * 32, j, i * 32 + 32, j + 1);
        }
    }
    return flip_end(b);
}

// ---------------------------------------------------------------------------
// Pieces of a page

static void mask_row(int x0, int x1, flip_row_t m)
{
    for (int i = 0; i < FLIP_WORDS; i++)
    {
        const int a = clamp(x0 - i * 32, 0, 32), z = clamp(x1 - i * 32, 0, 32);
        m[i] = z <= a ? 0 : (a ? 0xffffffffu << a : 0xffffffffu) & 0xffffffffu >> (32 - z);
    }
}

static void put_lift(flip_t *b)
{
    *b->now = *b->rest;
    const int words = b->dx >> 5, bits = b->dx & 31;
    for (int l = 0; l < 2; l++)
        for (int y = b->ly; y < b->ly + b->lh; y++)
        {
            if ((unsigned)(y + b->dy) >= FLIP_H) continue;
            const uint32_t *s = b->lift->layer[l][y];
            uint32_t *d = b->now->layer[l][y + b->dy];
            for (int i = 0; i < FLIP_WORDS; i++)
            {
                const int a = i - words;
                uint32_t v = (unsigned)a < FLIP_WORDS ? s[a] << bits : 0;
                if (bits && (unsigned)(a - 1) < FLIP_WORDS) v |= s[a - 1] >> (32 - bits);
                d[i] |= v;
            }
        }
}

static void lift_dirty(flip_t *b)
{
    dirty(b, b->lx + b->dx, b->ly + b->dy, b->lx + b->dx + b->lw, b->ly + b->dy + b->lh);
}

static bool fit_area(int *x, int *y, int *w, int *h)
{
    const int x1 = clamp(*x + *w, 0, FLIP_W), y1 = clamp(*y + *h, 0, FLIP_H);
    *x = clamp(*x, 0, FLIP_W);
    *y = clamp(*y, 0, FLIP_H);
    *w = x1 - *x;
    *h = y1 - *y;
    return *w > 0 && *h > 0;
}

static void cut_out(const flip_bits_t *from, flip_bits_t *out, flip_bits_t *rest, int x, int y, int w, int h)
{
    flip_row_t m;
    mask_row(x, x + w, m);
    memset(out, 0, sizeof(*out));
    if (rest) *rest = *from;
    for (int l = 0; l < 2; l++)
        for (int j = y; j < y + h; j++)
            for (int i = 0; i < FLIP_WORDS; i++)
            {
                out->layer[l][j][i] = from->layer[l][j][i] & m[i];
                if (rest) rest->layer[l][j][i] &= ~m[i];
            }
}

bool flip_lift(flip_t *b, int x, int y, int w, int h)
{
    if (!fit_area(&x, &y, &w, &h) || !flip_begin(b)) return false;
    cut_out(b->now, b->lift, b->rest, x, y, w, h);
    b->lx = x; b->ly = y; b->lw = w; b->lh = h;
    b->dx = b->dy = 0;
    b->lifted = true;
    return true;
}

void flip_shift(flip_t *b, int dx, int dy)
{
    if (!b->lifted) return;
    // A corner of it always stays on the page.
    dx = clamp(dx, 4 - b->lw - b->lx, FLIP_W - 4 - b->lx);
    dy = clamp(dy, 4 - b->lh - b->ly, FLIP_H - 4 - b->ly);
    if (dx == b->dx && dy == b->dy) return;
    lift_dirty(b);
    b->dx = dx;
    b->dy = dy;
    put_lift(b);
    lift_dirty(b);
}

bool flip_drop(flip_t *b)
{
    if (!b->lifted) return false;
    b->lifted = false;
    return flip_end(b);
}

void flip_lift_clear(flip_t *b)
{
    if (!b->lifted) return;
    lift_dirty(b);
    *b->now = *b->rest;
    flip_drop(b);
}

bool flip_area_copy(flip_t *b, int x, int y, int w, int h)
{
    if (!b->lifted && !fit_area(&x, &y, &w, &h)) return false;
    drop_area(b);
    if (!b->lifted) cut_out(b->now, b->temp, NULL, x, y, w, h);
    else { *b->temp = *b->lift; x = b->lx; y = b->ly; w = b->lw; h = b->lh; }
    if (flip_free(b) < 3 * room_of(FLIP_PACKED)) return false;      // drawing comes first
    b->area = store(b, b->temp, true);
    b->area_look = leaf(b)->look;
    b->ax = x; b->ay = y; b->aw = w; b->ah = h;
    b->adx = b->lifted ? b->dx : 0;
    b->ady = b->lifted ? b->dy : 0;
    return b->area != FLIP_NONE;
}

bool flip_area_paste(flip_t *b)
{
    if (b->area == FLIP_NONE) return false;
    if (b->lifted) flip_drop(b);
    const bool blank = flip_blank(b, b->head->open);
    if (!flip_begin(b)) return false;
    if (b->area == FLIP_NONE) { flip_end(b); return false; }
    if (blank && leaf(b)->look != b->area_look) { leaf(b)->look = b->area_look; all_dirty(b); }
    *b->rest = *b->now;
    read_block(b, b->area, b->lift);
    b->lx = b->ax; b->ly = b->ay; b->lw = b->aw; b->lh = b->ah;
    b->dx = b->adx;
    b->dy = b->ady;
    b->lifted = true;
    put_lift(b);
    lift_dirty(b);
    return true;
}

// ---------------------------------------------------------------------------
// Drafts: the head, the table of pages and the pool lie in one piece.

const void *flip_draft(flip_t *b, const void *more, size_t m, size_t *n)
{
    if (b->busy || b->lifted || !flip_commit(b) || !make_room(b, m, true)) return NULL;
    squeeze(b);
    // Behind the last block; the next drawing goes over it.
    memcpy(b->pool + b->head->used, more, m);
    *n = sizeof(*b->head) + b->head->used + m;
    return b->head;
}

static bool restore(flip_t *b, size_t n)
{
    flip_head_t *h = b->head;
    if (memcmp(h->magic, "FLP1", 4) || h->used != n - sizeof(*h) || (h->used & 3) || !h->count || h->count > FLIP_PAGES ||
        h->open >= h->count || h->speed < flip_speeds[0] || h->speed > flip_speeds[10]) return false;
    for (uint32_t at = 0; at < h->used;)
    {
        uint16_t top[2];
        if (h->used - at < TOP) return false;
        memcpy(top, b->pool + at, TOP);
        const uint32_t room = room_of(top[1]);
        if (room > h->used - at || !top[1] || top[1] > FLIP_PACKED) return false;
        if (top[0] != UNUSED)
        {
            if (top[0] >= FLIP_BLOCKS || b->block[top[0]].size) return false;
            b->block[top[0]] = (flip_block_t){at + TOP, ++b->serial, top[1], 0};
        }
        at += room;
    }
    for (int i = 0; i < h->count; i++)
    {
        flip_leaf_t *l = &h->leaf[i];
        if (!flip_look_valid(l->look) || l->fresh > 1) return false;
        l->uid = ++b->uid;
        if (l->block == FLIP_NONE) continue;
        if (l->block >= FLIP_BLOCKS || !b->block[l->block].size) return false;
        flip_block_t *k = &b->block[l->block];
        if (!k->refs++)
        {
            if (!flip_unpack(b->pool + k->at, k->size, b->temp)) return false;
            b->live += room_of(k->size);
        }
    }
    // Steps and copies of the old session belong to nobody now.
    for (int i = 0; i < FLIP_BLOCKS; i++)
    {
        flip_block_t *k = &b->block[i];
        const uint16_t none = UNUSED;
        if (k->size && !k->refs) { memcpy(b->pool + k->at - TOP, &none, 2); k->size = 0; }
    }
    squeeze(b);
    h->speed = flip_speeds[flip_speed_index(h->speed)];
    h->loop = h->loop != 0;
    load(b, h->open);
    return true;
}

bool flip_restore(flip_t *b, const void *data, size_t n)
{
    flip_reset(b, 0);
    if (n < sizeof(flip_head_t) || n - sizeof(flip_head_t) > b->cap) return false;
    memcpy(b->head, data, n);
    if (restore(b, n)) return true;
    flip_reset(b, 0);
    return false;
}

// ---------------------------------------------------------------------------
// Time

const uint16_t flip_speeds[11] = {5, 10, 20, 40, 60, 80, 120, 150, 200, 240, 300};

int flip_speed_index(int speed)
{
    int best = 0;
    for (int i = 1; i < 11; i++) if (abs(flip_speeds[i] - speed) < abs(flip_speeds[best] - speed)) best = i;
    return best;
}

int flip_frame_at(uint32_t ms, int speed, int start, int length, bool loop)
{
    if (length < 1) return -1;
    const uint32_t n = (uint32_t)((uint64_t)ms * (uint32_t)speed / 10000) + (uint32_t)start;
    if (n < (uint32_t)length) return (int)n;
    return loop ? (int)(n % (uint32_t)length) : -1;
}
