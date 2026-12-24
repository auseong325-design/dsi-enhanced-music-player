#include "trail.h"
#include <string.h>

// step: u32 bytes, u8 sheet (paper, layers shown << 4), events, u32 bytes.
// Both lengths count the whole step, for the way forth and back.
// event: 0x80 | layer << 6 | what, then its numbers, little endian. A byte
// below 0x80 is a move of the pen: dx + 64, dy, in sixteenths of a pixel.
enum { HEAD = 5, TAIL = 4, MANY = 24 };

static void put(trail_t *t, const void *data, uint32_t n)
{
    if (t->bad || t->at + n + TAIL > t->cap) { t->bad = true; return; }
    memcpy(t->data + t->at, data, n);
    t->at += n;
}
static void put8(trail_t *t, int v) { uint8_t b = v; put(t, &b, 1); }
static void put16(trail_t *t, int v) { uint8_t b[2] = {v, v >> 8}; put(t, b, 2); }
static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void put_pen(trail_t *t, const pen_t *p)
{
    put8(t, p->ink | (p->mirror != 0) << 7);
    put8(t, p->size);
    put16(t, p->color);
    put16(t, p->seed);
}

static void put_what(trail_t *t, const canvas_step_t *s, int layer)
{
    put8(t, 0x80 | layer << 6 | s->what);
}

// Runs in a row: n clear pixels, or n of one colour. None crosses a line.
static void put_held(trail_t *t)
{
    const canvas_step_t s = t->held;
    t->held.px = NULL;
    if (!s.px) return;
    put_what(t, &s, s.layer);
    put16(t, s.w); put16(t, s.h); put16(t, s.x); put16(t, s.y);
    put8(t, s.n);
    for (int y = 0; y < s.h && !t->bad; y++)
    {
        const uint16_t *p = s.px + y * s.w;
        for (int x = 0, n; x < s.w; x += n)
        {
            const uint16_t v = p[x];
            for (n = 1; n < 128 && x + n < s.w && (v & 0x8000 ? p[x + n] == v : !(p[x + n] & 0x8000)); n++) {}
            put8(t, (v & 0x8000 ? 0x80 : 0) | (n - 1));
            if (v & 0x8000) put16(t, v);
        }
    }
}

static void note(void *ctx, canvas_t *c, const canvas_step_t *s)
{
    trail_t *t = ctx;
    switch (s->what)
    {
    case CS_BEGIN:
        t->held.px = NULL;
        t->start = t->at;
        t->missed_redo = 0;
        t->open = true;
        t->bad = t->missed > 0;     // no holes: once full, nothing more until that is undone
        put(t, "\0\0\0\0", 4);
        put8(t, c->paper | c->visible << 4);
        return;
    case CS_REVERT:
        t->held.px = NULL;
        if (t->missed || t->start + HEAD + TAIL > t->cap) return;
        t->at = t->start + HEAD;
        t->bad = false;
        return;
    case CS_END:
        if (!t->open) return;
        t->open = false;
        if (!s->n) { t->at = t->end = t->start; t->bad = false; return; }
        put_held(t);
        if (t->bad)
        {
            t->at = t->end = t->start;
            t->bad = false;
            t->missed++;
            return;
        }
        wr32(t->data + t->start, t->at + TAIL - t->start);
        wr32(t->data + t->at, t->at + TAIL - t->start);
        t->end = t->at += TAIL;
        return;
    case CS_UNDO:
        if (t->missed) { t->missed--; t->missed_redo++; }
        else if (t->at) t->at -= rd32(t->data + t->at - TAIL);
        return;
    case CS_REDO:
        if (t->at < t->end) t->at += rd32(t->data + t->at);
        else if (t->missed_redo) { t->missed_redo--; t->missed++; }
        return;
    }
    if (!t->open) return;
    put_held(t);
    if (s->what == CS_MOVE)
    {
        const int dx = s->x - t->x, dy = s->y - t->y;
        if (dx >= -63 && dx <= 63 && dy >= -128 && dy <= 127) { put8(t, dx + 64); put8(t, dy); }
        else { put_what(t, s, c->active); put16(t, s->x); put16(t, s->y); }
        t->x = s->x; t->y = s->y;
        return;
    }
    if (s->what == CS_PASTE) { t->held = *s; t->held.layer = c->active; return; }
    put_what(t, s, c->active);
    switch (s->what)
    {
    case CS_DOWN: put_pen(t, s->pen); put16(t, s->x); put16(t, s->y); t->x = s->x; t->y = s->y; break;
    case CS_SHAPE: put_pen(t, s->pen); put8(t, s->n); put16(t, s->x); put16(t, s->y); put16(t, s->w); put16(t, s->h); break;
    case CS_FILL: put16(t, s->x); put16(t, s->y); put16(t, s->n); break;
    case CS_CUT: put16(t, s->x); put16(t, s->y); put16(t, s->w); put16(t, s->h); break;
    case CS_FLIP: put8(t, s->n); break;
    }
}

void trail_start(trail_t *t, canvas_t *c, void *data, uint32_t cap, uint32_t used)
{
    memset(t, 0, sizeof(*t));
    t->data = data;
    t->cap = cap;
    t->at = t->end = used;
    c->log = data && cap > 64 ? note : NULL;
    c->log_ctx = t;
}

// ---------------------------------------------------------------------------
// Again

typedef struct { const uint8_t *p, *end; bool bad; } reader_t;
static int get8(reader_t *r) { if (r->p < r->end) return *r->p++; r->bad = true; return 0; }
static int get16(reader_t *r)
{
    if (r->end - r->p < 2) { r->bad = true; return 0; }
    r->p += 2;
    return (int16_t)rd16(r->p - 2);
}
// Far from any sheet: only in a damaged file. Keeps a line from taking minutes.
static int place(reader_t *r, int one)
{
    const int v = get16(r);
    if (v < -512 * one || v > 1024 * one) r->bad = true;
    return v;
}
static pen_t get_pen(reader_t *r)
{
    const int ink = get8(r), size = get8(r), color = get16(r), seed = get16(r);
    return (pen_t){.ink = ink & 0x7f, .size = size, .mirror = ink >> 7, .color = color, .seed = seed};
}

// One event. c NULL: only look whether it is whole. Returns its cost.
static int event(replay_t *r, reader_t *in, canvas_t *c, void (*pump)(void))
{
    const int b = get8(in);
    if (b < 0x80)
    {
        r->x += b - 64;
        r->y += (int8_t)get8(in);
        if (!r->down) in->bad = true;
        if (c && !in->bad) canvas_pen_move(c, r->x, r->y);
        return 1;
    }
    const int what = b & 0x3f;
    if (c) c->active = (b >> 6 & 1) % c->layers;
    if (r->down != (what == CS_MOVE || what == CS_REST || what == CS_UP)) { in->bad = true; return 0; }
    switch (what)
    {
    case CS_DOWN:
    {
        const pen_t p = r->pen = get_pen(in);
        r->x = place(in, 16); r->y = place(in, 16);
        r->down = true;
        if (c && !in->bad) canvas_pen_down(c, &p, r->x, r->y);
        return 1;
    }
    case CS_MOVE:
        r->x = place(in, 16); r->y = place(in, 16);
        if (c && !in->bad) canvas_pen_move(c, r->x, r->y);
        return 1;
    case CS_REST: if (c) canvas_pen_rest(c); return 1;
    case CS_UP: r->down = false; if (c) canvas_pen_up(c); return MANY / 4;
    }
    if (c && !canvas_begin(c)) { in->bad = true; return 0; }
    switch (what)
    {
    case CS_SHAPE:
    {
        const pen_t p = r->pen = get_pen(in);
        const int shape = get8(in), x0 = place(in, 1), y0 = place(in, 1), x1 = place(in, 1), y1 = place(in, 1);
        if (shape >= SHAPE_COUNT) in->bad = true;
        if (c && !in->bad) canvas_shape(c, &p, shape, x0, y0, x1, y1);
        break;
    }
    case CS_FILL:
    {
        const int x = get16(in), y = get16(in), color = get16(in);
        r->pen.ink = INK_COUNT;
        r->pen.color = color;
        r->x = x * 16;
        r->y = y * 16;
        if (c && !in->bad) canvas_fill(c, x, y, color, pump);
        break;
    }
    case CS_PASTE:
    {
        const int w = get16(in), h = get16(in), x = place(in, 1), y = place(in, 1), scale = get8(in);
        if (w < 1 || h < 1 || w > 1024 || h > 1024 || scale < 1 || scale > 4) in->bad = true;
        for (int j = 0; j < h && !in->bad; j++)
        {
            for (int i = 0; i < w && !in->bad; )
            {
                const int k = get8(in), n = (k & 0x7f) + 1;
                const uint16_t v = k & 0x80 ? get16(in) | 0x8000 : 0;
                if (n > w - i) { in->bad = true; break; }
                for (int q = 0; q < n; q++) r->line[i++] = v;
            }
            if (c && !in->bad) canvas_paste(c, r->line, w, 1, x, y + j * scale, scale);
        }
        break;
    }
    case CS_CUT:
    {
        const int x = place(in, 1), y = place(in, 1), w = get16(in), h = get16(in);
        if (c && !in->bad) canvas_cut(c, NULL, x, y, w, h, true);
        break;
    }
    case CS_FLIP: { const int v = get8(in); if (c && !in->bad) canvas_flip(c, v); break; }
    case CS_MERGE: if (c) canvas_merge(c); break;
    case CS_ERASE: if (c) canvas_erase(c); break;
    default: in->bad = true;
    }
    if (c) canvas_end(c);
    return MANY;
}

void replay_rewind(replay_t *r)
{
    r->at = r->step_end = r->cost = r->step = 0;
    r->x = r->y = 0;
    r->down = false;
}

static bool walk(replay_t *r, canvas_t *c, uint32_t until, void (*pump)(void))
{
    while (r->at < r->size && r->cost < until)
    {
        if (r->at == r->step_end)       // the next step
        {
            if (r->size - r->at < HEAD + TAIL) return false;
            const uint32_t n = rd32(r->data + r->at);
            if (n < HEAD + TAIL || n > r->size - r->at || rd32(r->data + r->at + n - TAIL) != n) return false;
            const int state = r->data[r->at + 4];
            if (c && (c->paper != (state & 15) || c->visible != (state >> 4 & 3)))
            {
                c->visible = state >> 4 & 3;
                canvas_paper(c, state & 15);
            }
            r->step++;
            r->step_end = r->at + n;
            r->at += HEAD;
        }
        reader_t in = {r->data + r->at, r->data + r->step_end - TAIL, false};
        if (in.p < in.end) r->cost += event(r, &in, c, pump);
        if (in.bad) { if (c && r->down) { canvas_pen_up(c); r->down = false; } return false; }
        r->at = in.p - r->data;
        if (in.p == in.end) { if (r->down) return false; r->at = r->step_end; }
    }
    return r->at < r->size;
}

bool replay_open(replay_t *r, const void *data, uint32_t size)
{
    r->data = data;
    r->size = size;
    r->total = 0;
    replay_rewind(r);
    if (!size) return false;
    walk(r, NULL, UINT32_MAX, NULL);
    const bool whole = r->at == size && !r->down;
    r->total = r->cost;
    r->steps = r->step;
    replay_rewind(r);
    return whole;
}

bool replay_run(replay_t *r, canvas_t *c, uint32_t cost, void (*pump)(void))
{
    const bool more = walk(r, c, r->cost + cost, pump);
    if (!more) r->at = r->size;
    return more;
}
