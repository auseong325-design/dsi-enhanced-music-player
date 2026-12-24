// note.bin: the notes on songs, without the drawer.
#include "ds.h"
#include <stdlib.h>
#include <string.h>
#include "../../arm9/source/studio/shell.h"
#include "../../arm9/source/studio/files.h"
#include "../../arm9/source/storage.h"
#include "host.h"
#include "pins.h"
#include "port.h"

// The part of the shell that the files need (shell.twl.c).
studio_prefs_t sp;
const uint16_t note_colors[5] = {RGB(255, 236, 128), RGB(255, 196, 214), RGB(180, 224, 250), RGB(200, 236, 160), RGB(250, 206, 150)};
uint16_t shade(uint16_t c, int k) { return k < 0 ? blend(c, 0x8000, -k * 8) : blend(c, 0xffff, k * 8); }
void pump(void) { host_pump(); }
void *big_alloc(size_t n) { return malloc(n); }

static void begin(void)
{
    static bool begun;
    if (begun) return;
    begun = true;
    port_theme();
    store_set_pump(pump);
}

static bool scan(void)
{
    static bool open;
    begin();
    if (!open)
    {
        open = true;
        if (store_load("fat:/_dsimusic/drawer/drawer.dat", &sp, sizeof(sp), false) != sizeof(sp) || sp.version != 1) memset(&sp, 0, sizeof(sp));
        notes_open("fat:/");
    }
    return notes_scan();
}

// ---------------------------------------------------------------------------
// The note as sprites (song.twl.c)

enum { SMALL_W = 28, SMALL_H = 21 };
static uint16_t colors[256];
static int color_count;

static int color_find(uint16_t c)
{
    for (int i = 1; i < color_count; i++) if (colors[i] == c) return i;
    if (color_count < 256) { colors[color_count] = c; return color_count++; }
    int best = 1, least = 0x7fffffff;
    for (int i = 1; i < 256; i++)
    {
        int r = (c & 31) - (colors[i] & 31), g = (c >> 5 & 31) - (colors[i] >> 5 & 31), b = (c >> 10 & 31) - (colors[i] >> 10 & 31);
        int d = r * r + g * g * 2 + b * b;
        if (d < least) { least = d; best = i; }
    }
    return best;
}

static uint16_t last;
static int color_of(uint16_t c)
{
    static int found;
    if (!(c & 0x8000)) return 0;
    if (c == last) return found;
    last = c;
    return found = color_find(c & 0x7fff);
}

static uint16_t *tiles_put(uint16_t *d, const uint16_t *px, int stride, int w, int h, int tiles_w, int tiles_h)
{
    for (int ty = 0; ty < tiles_h; ty++)
    {
        for (int tx = 0; tx < tiles_w; tx++)
        {
            for (int y = ty * 8; y < ty * 8 + 8; y++)
                for (int x = tx * 8; x < tx * 8 + 8; x += 2)
                {
                    const int a = x < w && y < h ? color_of(px[y * stride + x]) : 0;
                    const int b = x + 1 < w && y < h ? color_of(px[y * stride + x + 1]) : 0;
                    *d++ = a | b << 8;
                }
        }
        pump();
    }
    return d;
}

static bool draw(const char *name, int color, uint16_t *tiles, uint16_t *palette)
{
    static const uint8_t piece[NOTE_PIECES][4] = {{0, 0, 8, 8}, {64, 0, 4, 8}, {0, 64, 4, 1}, {32, 64, 4, 1}, {64, 64, 4, 1}};
    char path[NOTE_PATH + 16];
    begin();
    snprintf(path, sizeof(path), "fat:/" DRAWER "%s", name);
    uint16_t *px = malloc((STICKY_W * STICKY_H + SMALL_W * SMALL_H) * 2), *small = px + STICKY_W * STICKY_H;
    if (!px || !sticky_read(path, color, px)) { free(px); return false; }
    sticky_paper(small, SMALL_W, SMALL_H, color, 7);
    // A few lines stand for the writing.
    for (int k = 0; k < 3; k++)
        for (int x = 4; x < (k == 2 ? 15 : 23); x++) small[(6 + k * 4) * SMALL_W + x] = shade(note_colors[color % 5], -14);
    color_count = 1;
    last = 0;
    for (int i = 0; i < NOTE_PIECES; i++)
    {
        const uint8_t *p = piece[i];
        tiles = tiles_put(tiles, px + p[1] * STICKY_W + p[0], STICKY_W, STICKY_W - p[0], STICKY_H - p[1], p[2], p[3]);
    }
    tiles_put(tiles, small, SMALL_W, SMALL_W, SMALL_H, 4, 4);
    for (int i = 1; i < color_count; i++) palette[i] = colors[i];
    free(px);
    return true;
}

// ---------------------------------------------------------------------------

typedef struct { uint8_t version, on, hour, minute, days, sound, spare[2]; uint32_t seconds; char song[256], title[96], artist[64]; } alarm_t;
static void alarm(host_away_t *a)       // as in desk_time.twl.c
{
    static alarm_t w;
    memset(a, 0, sizeof(*a));
    begin();
    if (store_load("fat:/_dsimusic/drawer/alarm.dat", &w, sizeof(w), false) != sizeof(w) || w.version != 1 || w.hour > 23 || w.minute > 59) return;
    a->alarm = w.on;
    a->minute = w.hour * 60 + w.minute;
    a->days = w.days & 127;
}

static const note_ops_t ops = {scan, pins_make, alarm, draw, notes_close};
__attribute__((section(".codec"), used)) const note_ops_t *const note_table[1] = {&ops};
