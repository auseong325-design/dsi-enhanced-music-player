// Pixels from rules and a small noise, a line at a time. The cloth and the
// paper of the drawer take the colours of the theme; the others are things
// of their own: a cutting mat, a desk, the oiled paper floor of a room, a
// quilt.
#include <stdint.h>
#include <stdlib.h>
#include "floor.h"
#include "../arm9/source/studio/shell.h"
#include "../arm9/source/studio/icons.h"

enum { W = 256, Y0 = STRIP, Y1 = 192 };

static uint32_t mash(uint32_t x, uint32_t y)
{
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ h >> 13) * 1274126177u;
    return h ^ h >> 16;
}

// Smooth noise, 0..255: cells of 1 << sx by 1 << sy pixels.
static int cloud(int x, int y, int sx, int sy, int seed)
{
    const int cx = x >> sx, cy = y >> sy, fx = (x & ((1 << sx) - 1)) << 8 >> sx, fy = (y & ((1 << sy) - 1)) << 8 >> sy;
    const int a = mash(cx + seed, cy) & 255, b = mash(cx + 1 + seed, cy) & 255, c = mash(cx + seed, cy + 1) & 255, d = mash(cx + 1 + seed, cy + 1) & 255;
    const int top = a + ((b - a) * fx >> 8), low = c + ((d - c) * fx >> 8);
    return top + ((low - top) * fy >> 8);
}

static int bright(uint16_t c) { return (c & 31) * 5 + (c >> 5 & 31) * 9 + (c >> 10 & 31) * 2; }   // 0..496

// ---- The theme's cloth: a plain weave with a small dot in every second square.
static uint16_t cloth_a, cloth_b, cloth_dot, cloth_thread;
static void cloth_mix(void)
{
    // Quiet, but far enough from the toys: neither white nor black.
    uint16_t base = blend(T->panel, T->accent, bright(T->panel) > 250 ? 84 : 46);
    if (bright(base) > 400) base = blend(base, T->accent, 60);
    const bool light = bright(base) > 210;
    cloth_a = base;
    cloth_b = shade(base, light ? -2 : 2);
    cloth_thread = shade(base, light ? 3 : 4);
    cloth_dot = blend(base, light ? T->accent_dark : T->accent_light, 120);
}
static uint16_t cloth(int x, int y)
{
    const int u = x & 15, v = y & 15;
    const int odd = (x >> 4 ^ y >> 4) & 1;
    if (odd && u >= 6 && u <= 9 && v >= 6 && v <= 9 && !((u == 6 || u == 9) && (v == 6 || v == 9))) return cloth_dot;
    if ((x + y) % 4 == 0 && ((x >> 1 ^ y >> 1) & 1)) return cloth_thread;
    return (x ^ y) & 1 ? cloth_a : cloth_b;
}

// ---- A cutting mat with centimetres
static uint16_t mat(int x, int y)
{
    static const uint8_t digit[10][5] = {{7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7}, {5,5,7,1,1}, {7,4,7,1,7}, {7,4,7,5,7}, {7,1,1,1,1}, {7,5,7,5,7}, {7,5,7,1,7}};
    const int gx = x - 6, gy = 184 - y;
    const uint16_t base = mash(x, y) % 9 ? RGB(40, 116, 96) : RGB(36, 108, 90);
    if (gx < 0 || gy < 0) return gy == -1 || gx == -1 ? RGB(30, 92, 76) : base;
    if (gx % 60 == 0 || gy % 60 == 0) return RGB(116, 178, 154);
    if (gx % 12 == 0 || gy % 12 == 0) return RGB(58, 136, 114);
    if (gy < 4 && gx % 6 == 0) return RGB(116, 178, 154);
    // 5, 10, 15 ... beside the thick lines
    const int n = gx / 60 * 5, dx = gx % 60 - 3, dy = 9 - gy + 0;
    if (dy >= 0 && dy < 5 && dx >= 0 && dx < 7 && dx != 3)
    {
        const int d = n < 10 ? (dx < 3 ? n : -1) : dx < 3 ? n / 10 : n % 10, c = dx % 4;
        if (d >= 0 && digit[d][dy] >> (2 - c) & 1) return RGB(150, 204, 182);
    }
    return base;
}

// ---- Boards of pine, 34 lines each
static uint16_t desk(int x, int y)
{
    const int b = (y - 22) / 34, v = (y - 22) % 34, seed = b * 71;
    if (!v) return RGB(140, 98, 62);
    if (v == 1) return RGB(222, 180, 130);
    const int bend = cloud(x, y, 6, 4, seed) >> 4, line = (v * 5 + bend * 3 + (cloud(x, y, 7, 5, seed + 9) >> 5)) % 17;
    int k = (cloud(x, y, 5, 1, seed + 3) - 128) / 40;
    if (line == 0) k -= 5;
    else if (line < 3) k -= 2;
    // a knot now and then
    const int kx = x - 40 - (int)(mash(b, 5) % 180), ky = v - 9 - (int)(mash(b, 7) % 16), r = kx * kx + ky * ky * 4;
    if (r < 90) k = r < 16 ? -9 : r < 40 ? -6 : -3;
    static const uint8_t tone[3][3] = {{206, 160, 110}, {200, 152, 102}, {210, 166, 118}};
    const uint8_t *t = tone[b % 3];
    return shade(RGB(t[0], t[1], t[2]), k);
}

// ---- The floor of a room: sheets of oiled paper, yellow with years, laid with an overlap
static uint16_t room(int x, int y)
{
    const int sx = (x + 40) % 116, sy = (y + 30) % 92, sheet = (x + 40) / 116 * 3 + (y + 30) / 92;
    if (!sx || !sy) return RGB(196, 154, 72);
    if (sx == 1 || sy == 1) return RGB(248, 220, 146);
    if (sx < 7 || sy < 7) return shade(RGB(228, 188, 104), (cloud(x, y, 3, 3, 5) - 128) / 90);
    int k = (cloud(x, y, 5, 5, sheet * 13) - 128) / 50 + (cloud(x, y, 2, 2, sheet) - 128) / 90;
    if (mash(x * 3 + 1, y) % 211 == 0) k -= 4;              // fibres
    if (mash(x >> 2, y * 5) % 173 == 0) k -= 2;
    return shade(RGB(238, 202, 120), k);
}

// ---- A quilt: two kinds of squares, a flower in the middle, stitches along the seams
static uint16_t quilt(int x, int y)
{
    const int px = x + 8, py = y + 6, u = px % 28, v = py % 28, odd = (px / 28 ^ py / 28) & 1;
    uint16_t base = odd ? RGB(250, 234, 226) : RGB(236, 168, 176);
    if (!u || !v) return RGB(214, 140, 150);
    if (u == 27 || v == 27) return shade(base, 3);
    if ((u == 3 || u == 25) && (py & 3) < 2 && v > 2 && v < 26) return odd ? RGB(236, 190, 186) : RGB(250, 214, 216);
    if ((v == 3 || v == 25) && (px & 3) < 2 && u > 2 && u < 26) return odd ? RGB(236, 190, 186) : RGB(250, 214, 216);
    const int cx = u - 14, cy = v - 14, r = cx * cx + cy * cy;
    if (r <= 3) return RGB(248, 200, 92);
    static const int8_t petal[5][2] = {{0, -4}, {4, -1}, {2, 4}, {-3, 4}, {-4, -1}};
    for (int i = 0; i < 5; i++)
    {
        const int dx = cx - petal[i][0], dy = cy - petal[i][1];
        if (dx * dx + dy * dy <= 5) return odd ? RGB(238, 150, 164) : RGB(255, 246, 240);
    }
    // the squares are padded: a little shade towards the seams
    const int e = u < v ? u : v, f = 27 - u < 27 - v ? 27 - u : 27 - v, d = e < f ? e : f;
    return d < 2 ? shade(base, -2) : (px ^ py) & 1 ? base : shade(base, -1) == base ? base : (px + py) % 6 ? base : shade(base, -1);
}

void floor_paint(int kind)
{
    static uint16_t line[W];
    cloth_mix();
    for (int y = Y0; y < Y1; y++)
    {
        for (int x = 0; x < W; x++)
        {
            uint16_t c;
            switch (kind)
            {
            case FLOOR_MAT: c = mat(x, y); break;
            case FLOOR_DESK: c = desk(x, y); break;
            case FLOOR_ROOM: c = room(x, y); break;
            case FLOOR_QUILT: c = quilt(x, y); break;
            default: c = cloth(x, y);
            }
            // The strip lies a little above it.
            line[x] = y < Y0 + 3 ? shade(c, y - Y0 - 5) : c;
        }
        pixels_draw(BOT, line, W, W, 1, 0, y);
        if (!(y & 7)) pump();
    }
}

static uint16_t wood(int x, int y, int seed, bool along)    // of the frame: along = the grain runs from left to right
{
    const int a = along ? x : y, b = along ? y : x, g = (b * 6 + (cloud(a, b, 5, 2, seed) >> 4)) % 13;
    return shade(RGB(170, 118, 72), (g == 0 ? -4 : g < 3 ? -2 : 0) + (cloud(a, b, 6, 1, seed + 5) - 128) / 60);
}

void floor_box(void)
{
    enum { SIDE = 7, BACK = 9, FRONT = 9 };     // the walls: the back one is seen from above, the front one from its top
    static uint16_t line[W];
    cloth_mix();
    for (int y = Y0; y < Y1; y++)
    {
        for (int x = 0; x < W; x++)
        {
            uint16_t c;
            const int l = x, r = W - 1 - x, t = y - Y0, b = Y1 - 1 - y, side = l < r ? l : r;
            if (b < FRONT) c = b == FRONT - 1 ? RGB(226, 176, 122) : wood(x, y, 40, true);
            else if (side < SIDE) c = side == SIDE - 1 ? RGB(118, 76, 44) : wood(x, y, l < r ? 10 : 20, false);
            else if (t < BACK) c = t == BACK - 1 ? RGB(92, 58, 34) : shade(wood(x, y, 30, true), -7);
            else
            {
                c = cloth(x, y);
                // Shade under the back wall and beside the walls; the paper is a little creased in the corners.
                const int d = t - BACK, s = side - SIDE;
                if (d < 5) c = shade(c, d - 7);
                else if (d < 9) c = shade(c, -2);
                if (s < 3) c = shade(c, s - 4);
            }
            line[x] = c;
        }
        pixels_draw(BOT, line, W, W, 1, 0, y);
        if (!(y & 7)) pump();
    }
    // The knob of the drawer, seen from above, and two nails
    rrect(BOT, 114, 186, 28, 6, RGB(84, 52, 30));
    rect(BOT, 116, 187, 24, 2, RGB(206, 156, 104));
    for (int i = 0; i < 2; i++) { rect(BOT, i ? 250 : 3, 186, 3, 3, RGB(96, 90, 86)); rect(BOT, i ? 250 : 3, 186, 1, 1, RGB(206, 200, 192)); }
}
