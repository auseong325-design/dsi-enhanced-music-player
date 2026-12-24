#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "wall.h"
#include "../storage.h"
#include "../ui.h"

enum { W = 256, H = 192, CELL = 8, CW = W / CELL, CH = H / CELL };
static struct {
    uint16_t px[W * H];
    uint16_t out[W * H];
    uint8_t soft[CH][CW][3];                // the picture without its details
} *wall;

static const char *place(void)
{
    static char path[64];
    snprintf(path, sizeof(path), "%s_dsimusic/wall.dat", card());
    return path;
}

static uint32_t hung;
bool wall_on(void) { return wall != NULL; }
bool wall_is(uint32_t what) { return wall && hung == what; }

static void soften(void)
{
    for (int cy = 0; cy < CH; cy++)
        for (int cx = 0; cx < CW; cx++)
        {
            unsigned r = 0, g = 0, b = 0;
            for (int y = 0; y < CELL; y++)
            {
                const uint16_t *p = wall->px + (cy * CELL + y) * W + cx * CELL;
                for (int x = 0; x < CELL; x++, p++) { r += *p & 31; g += *p >> 5 & 31; b += *p >> 10 & 31; }
            }
            // 0..248: eight steps between two colours of the screen
            wall->soft[cy][cx][0] = r >> 3; wall->soft[cy][cx][1] = g >> 3; wall->soft[cy][cx][2] = b >> 3;
        }
}

void wall_load(void)
{
    if (wall || !(wall = aligned_alloc(32, (sizeof(*wall) + 31) & ~31u))) return;
    if (store_load(place(), wall->px, sizeof(wall->px), false) != sizeof(wall->px)) { free(wall); wall = NULL; return; }
    soften();
}

bool wall_set(const uint16_t *px, uint32_t what)
{
    if (!wall && !(wall = aligned_alloc(32, (sizeof(*wall) + 31) & ~31u))) return false;
    for (int i = 0; i < W * H; i++) wall->px[i] = px[i] | 0x8000;
    soften();
    hung = what;
    ui_wall_changed();
    return store_save(place(), wall->px, sizeof(wall->px));
}

void wall_off(void)
{
    free(wall);
    wall = NULL;
    // An empty record: the backups of a removed file would bring it back.
    store_save(place(), "off", 4);
    ui_wall_changed();
}

// How much of the picture is seen: 256 all of it. Below zero: softened.
static int amount(int x, int y, bool words)
{
    if (y < 16) return 0;
    if (words) return y < 18 ? -40 : -62;
    if (y >= 156 && y < 188 && x >= 6 && x < 250) return -56;
    if (y >= 21 && y < 121 && x >= 109 && x < 250) return -54;
    if (y >= 123 && y < 154 && x >= 5 && x < 251) return -68;
    return 232;
}

const uint16_t *wall_over(const uint16_t *theme, bool words)
{
    if (!wall || !theme) return theme;
    for (int y = 0; y < H; y++)
    {
        const uint16_t *t = theme + y * W, *p = wall->px + y * W;
        uint16_t *o = wall->out + y * W;
        // Between the middles of the cells.
        int v = y - CELL / 2, cy = v < 0 ? 0 : v / CELL, fy = v < 0 ? 0 : v % CELL;
        const int cy1 = cy + 1 < CH ? cy + 1 : cy;
        for (int x = 0; x < W; x++)
        {
            const int k = amount(x, y, words);
            if (!k) { o[x] = t[x]; continue; }
            if (k > 0) { o[x] = blend(t[x], p[x], k - 1) | 0x8000; continue; }
            const int u = x - CELL / 2, cx = u < 0 ? 0 : u / CELL, fx = u < 0 ? 0 : u % CELL, cx1 = cx + 1 < CW ? cx + 1 : cx;
            uint16_t c = 0x8000;
            for (int i = 0; i < 3; i++)
            {
                const int a = wall->soft[cy][cx][i] * (CELL - fx) + wall->soft[cy][cx1][i] * fx,
                          b = wall->soft[cy1][cx][i] * (CELL - fx) + wall->soft[cy1][cx1][i] * fx;
                const int s = (a * (CELL - fy) + b * fy) >> 6, from = (t[x] >> (5 * i) & 31) << 3;
                // The last three bits go into a fine pattern instead of bands.
                static const uint8_t grain[4] = {1, 5, 7, 3};
                const int m = from + ((s - from) * -k >> 8) + grain[(x & 1) | (y & 1) << 1];
                c |= (m > 255 ? 31 : m >> 3) << (5 * i);
            }
            o[x] = c;
        }
    }
    return wall->out;
}
