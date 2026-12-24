// A sticker out of a photo: cut along a line of the stylus or around a shape.
// Stands in for the page of stamps while it is open, like the viewfinder.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "icons.h"
#include "snap.h"
#include "stamp.h"
#include "photo_page.h"

enum { W = 192, H = 144, SHOT_W = W * 2, SHOT_H = H * 2, VX = 4, VY = 25, RX = 200, RW = 52 };
enum { BY_HAND, CIRCLE, SQUARE, HEART, STAR, SHAPES };
enum { B_SHAPE = 1, B_CUT = 10, B_LESS, B_MORE, B_AGAIN };
enum { POINTS = 512, LEAST = 14, MOST = 72, STEP = 4 };

// Hundredths of the size, around the middle.
static const int8_t circle[][2] = {{0, -100}, {20, -98}, {38, -92}, {56, -83}, {71, -71}, {83, -56}, {92, -38}, {98, -20}, {100, 0}, {98, 20},
    {92, 38}, {83, 56}, {71, 71}, {56, 83}, {38, 92}, {20, 98}, {0, 100}, {-20, 98}, {-38, 92}, {-56, 83}, {-71, 71}, {-83, 56}, {-92, 38},
    {-98, 20}, {-100, 0}, {-98, -20}, {-92, -38}, {-83, -56}, {-71, -71}, {-56, -83}, {-38, -92}, {-20, -98}};
static const int8_t square[][2] = {{62, -96}, {75, -93}, {86, -86}, {93, -75}, {96, -62}, {96, 62}, {93, 75}, {86, 86}, {75, 93}, {62, 96},
    {-62, 96}, {-75, 93}, {-86, 86}, {-93, 75}, {-96, 62}, {-96, -62}, {-93, -75}, {-86, -86}, {-75, -93}, {-62, -96}};
static const int8_t heart[][2] = {{0, -50}, {6, -68}, {17, -83}, {35, -94}, {57, -95}, {79, -86}, {94, -67}, {100, -43}, {94, -18}, {79, 5},
    {57, 27}, {35, 47}, {17, 66}, {6, 82}, {0, 97}, {-6, 82}, {-17, 66}, {-35, 47}, {-57, 27}, {-79, 5}, {-94, -18}, {-100, -43}, {-94, -67},
    {-79, -86}, {-57, -95}, {-35, -94}, {-17, -83}, {-6, -68}};
static const int8_t star[][2] = {{0, -103}, {33, -40}, {103, -28}, {53, 22}, {63, 92}, {0, 61}, {-63, 92}, {-53, 22}, {-103, -28}, {-33, -40}};
static const struct { const int8_t (*p)[2]; int n; } shapes[SHAPES] = {{NULL, 0}, {circle, 32}, {square, 20}, {heart, 28}, {star, 10}};

static const page_t page_cut;
static const page_t *host;
static int shape = CIRCLE;                      // as long as the program runs
static struct {
    uint16_t *px;                               // the photo, SHOT_W x SHOT_H
    uint16_t small[W * H], view[W * H];         // half of it, and what is shown
    uint8_t mask[W * H];
    uint16_t made[STAMP_SIZE * STAMP_SIZE];
    int made_w, made_h;                         // 0: nothing is cut out yet
    int16_t line[POINTS][2];
    int count;
    int x, y, size, hx, hy;                     // the shape, and where it is held
    bool drawing, dragging, stale;              // stale: the sticker is older than its outline
    uint32_t seen, made_count;
} *k;

static void look(void)
{
    const bool open = k->drawing || (shape == BY_HAND && k->count < 3);
    memcpy(k->view, k->small, sizeof(k->view));
    if (!open)
        for (int i = 0; i < W * H; i++) if (!k->mask[i]) k->view[i] = 0x8000 | (k->view[i] >> 2 & 0x1ce7);
    k->seen++;
}

static void outline(void)
{
    if (shape == BY_HAND) photo_outline(k->mask, W, H, (const int16_t (*)[2])k->line, k->count);
    else
    {
        int16_t p[32][2];
        for (int i = 0; i < shapes[shape].n; i++)
        {
            p[i][0] = k->x * 16 + shapes[shape].p[i][0] * k->size * 16 / 100;
            p[i][1] = k->y * 16 + shapes[shape].p[i][1] * k->size * 16 / 100;
        }
        photo_outline(k->mask, W, H, (const int16_t (*)[2])p, shapes[shape].n);
    }
    k->stale = true;
    look();
}

// A piece of the line as scissors would follow it, black and white by turns.
static void trace(int x0, int y0, int x1, int y1)
{
    const int dx = x1 - x0, dy = y1 - y0, n = (abs(dx) > abs(dy) ? abs(dx) : abs(dy)) / 16 + 1;
    for (int i = 0; i <= n; i++)
    {
        const int x = (x0 + dx * i / n) >> 4, y = (y0 + dy * i / n) >> 4;
        for (int j = 0; j < 4; j++)
        {
            const int a = x + (j & 1), b = y + (j >> 1);
            if ((unsigned)a < W && (unsigned)b < H) k->view[b * W + a] = (a + b) & 4 ? 0xffff : RGB(40, 36, 44);
        }
    }
    k->seen++;
}

static void add_point(int x, int y)
{
    if (k->count)
    {
        const int16_t *q = k->line[k->count - 1];
        const int dx = x - q[0], dy = y - q[1];
        if (dx * dx + dy * dy < 24 * 24) return;
        trace(q[0], q[1], x, y);
    }
    if (k->count == POINTS)
    {
        // A very long line: every other point is enough.
        k->count /= 2;
        for (int i = 0; i < k->count; i++) { k->line[i][0] = k->line[i * 2][0]; k->line[i][1] = k->line[i * 2][1]; }
    }
    k->line[k->count][0] = x;
    k->line[k->count++][1] = y;
}

static void finish(void)
{
    pen_stop();
    free(k->px);
    free(k);
    k = NULL;
    page_swap(host);
    host = NULL;
}

static bool cut_open(uint16_t *px)
{
    k = big_alloc(sizeof(*k));
    if (!k) { toast(TX("메모리가 모자라요", "Not enough memory")); return false; }
    memset(k, 0, sizeof(*k));
    k->px = px;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            const uint16_t *s = px + y * 2 * SHOT_W + x * 2;
            uint32_t r = 2, g = 2, b = 2;
            for (int i = 0; i < 4; i++)
            {
                const uint32_t c = s[(i & 1) + (i >> 1) * SHOT_W];
                r += c & 31; g += c >> 5 & 31; b += c >> 10 & 31;
            }
            k->small[y * W + x] = 0x8000 | r >> 2 | (g >> 2) << 5 | (b >> 2) << 10;
        }
    k->x = W / 2; k->y = H / 2; k->size = 52;
    host = page_swap(&page_cut);
    pen_start();
    outline();
    return true;
}

static void taken(uint16_t *px)
{
    if (px && !cut_open(px)) free(px);
}

void stamp_photo(void)
{
    const snap_want_t want = {TX("도장이 될 사진", "A photo for a stamp"), SHOT_W, SHOT_H, true};
    ask_photo(&want, taken);
}

static bool leave(void)
{
    const page_t *p = host;
    finish();
    return studio_done() && (!p->leave || p->leave());
}

static void page_close(void)
{
    const page_t *p = host;
    finish();
    if (p->close) p->close();
}

static bool tick(void)
{
    if (!k->stale || k->drawing || k->dragging) return false;
    k->stale = false;
    if (!photo_sticker(k->made, STAMP_SIZE, &k->made_w, &k->made_h, k->px, k->mask, W, H, 1, pump)) k->made_w = k->made_h = 0;
    k->made_count++;
    return true;
}

static void draw(bool all)
{
    static const char *const ko[] = {"선 따라", "원", "네모", "하트", "별"};
    static const char *const en[] = {"By hand", "Circle", "Square", "Heart", "Star"};
    heading(TX("도장이 될 사진", "A photo for a stamp"), NULL);
    title(TX("사진 오리기", "Cut out"));
    action("");
    inside(true);
    for (int i = 0; i < SHAPES; i++) btn(B_SHAPE + i, RX, 25 + i * 22, RW, 20, shape == i, language_en ? en[i] : ko[i]);
    btn(B_CUT, RX, 137, RW, 32, k->made_w > 0, TX("오리기", "Cut"));
    btn(B_AGAIN, VX, 172, 76, 18, false, TX("다시 찍기", "New photo"));
    if (part(3, shape == BY_HAND) || all) fill(BOT, 84, 172, 114, 18, T->bg);
    if (shape != BY_HAND)
    {
        btn(B_LESS, 84, 172, 54, 18, false, TX("작게", "Smaller"));
        btn(B_MORE, 142, 172, 54, 18, false, TX("크게", "Larger"));
    }
    if (part(2, k->seen) || all) pixels_draw(BOT, k->view, W, W, H, VX, VY);
    if (part(1, k->made_count) || all)
    {
        fill(TOP, 0, 38, 256, 154, T->bg);
        panel(TOP, 8, 40, 240, 146);
        const int w = k->made_w, h = k->made_h, x = 128 - w, y = 113 - h;
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++)
                if (k->made[j * w + i] & 0x8000) rect(TOP, x + i * 2, y + j * 2, 2, 2, k->made[j * w + i]);
    }
}

static void event(int id)
{
    if (id >= B_SHAPE && id < B_SHAPE + SHAPES)
    {
        shape = id - B_SHAPE;
        k->count = 0;
        outline();
    }
    else if (id == B_LESS || id == B_MORE)
    {
        k->size += id == B_MORE ? STEP : -STEP;
        k->size = k->size < LEAST ? LEAST : k->size > MOST ? MOST : k->size;
        outline();
    }
    else if (id == B_AGAIN) { finish(); stamp_photo(); }
    else if (id == B_CUT || id == EV_MENU)
    {
        if (k->stale) { k->drawing = k->dragging = false; tick(); }
        if (!k->made_w) { toast(TX("오릴 곳을 둘러 주세요", "Draw a line around it")); return; }
        if (!stamps_save(k->made, k->made_w, k->made_h, NULL)) { save_failed_notice(); return; }
        finish();
        stamp_made();
    }
}

static bool input(const pad_t *p)
{
    pen_frame(p);
    pen_sample_t s;
    bool moved = false;
    while (pen_next(&s))
    {
        const int x = s.x - VX * 16, y = s.y - VY * 16;
        if (s.start)
        {
            if (x < 0 || y < 0 || x >= W * 16 || y >= H * 16) continue;
            if (shape == BY_HAND) { k->drawing = true; k->count = 0; look(); add_point(x, y); }
            else { k->dragging = true; k->hx = k->x - (x >> 4); k->hy = k->y - (y >> 4); }
            moved = true;
        }
        else if (s.down && k->drawing) { add_point(x, y); moved = true; }
        else if (s.down && k->dragging) { k->x = (x >> 4) + k->hx; k->y = (y >> 4) + k->hy; moved = true; }
        if (!s.down && k->drawing) { k->drawing = false; outline(); moved = true; }
        if (!s.down) k->dragging = false;
    }
    if (shape != BY_HAND)
    {
        const int dx = ((p->rep & KEY_RIGHT) != 0) - ((p->rep & KEY_LEFT) != 0), dy = ((p->rep & KEY_DOWN) != 0) - ((p->rep & KEY_UP) != 0);
        if (focus() < 0 && (dx || dy)) { k->x += dx * STEP; k->y += dy * STEP; moved = true; }
        if (moved)
        {
            k->x = k->x < 0 ? 0 : k->x > W ? W : k->x;
            k->y = k->y < 0 ? 0 : k->y > H ? H : k->y;
            outline();
        }
        if (p->rep & KEY_X) { event(B_MORE); return true; }
        if (p->rep & KEY_Y) { event(B_LESS); return true; }
    }
    const uint32_t other = sp.left ? KEY_R : KEY_L;
    if (p->down & other) { event(B_SHAPE + (shape + 1) % SHAPES); return true; }
    if (focus() < 0 && (p->down & KEY_A)) { event(B_CUT); return true; }
    return moved || (p->touch && p->x >= VX && p->x < VX + W && p->y >= VY && p->y < VY + H);
}

static const page_t page_cut = {.ko = "사진 오리기", .en = "Cut out", .leave = leave, .close = page_close, .draw = draw, .event = event,
                                .input = input, .tick = tick};
