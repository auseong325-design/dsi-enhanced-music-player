#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shell.h"
#include "tape_art.h"
#include "tape_list.h"

// The inner reel is 12 pixels, the full one 24.
enum { HUB = 12, FULL = 24 };

typedef struct { uint16_t shell, lit, dark, paper, stripe[3], ink; } set_t;
static const set_t sets[TAPE_COLORS] = {
    // black with a cream label, clear blue, white and green, wine red
    {RGB(43,45,48), RGB(82,84,87), RGB(26,27,30), RGB(242,232,201), {RGB(183,53,35), RGB(234,109,40), RGB(239,172,50)}, RGB(24,58,150)},
    {RGB(58,84,122), RGB(110,140,176), RGB(36,54,84), RGB(236,240,240), {RGB(30,74,130), RGB(82,148,190), RGB(166,208,220)}, RGB(24,40,104)},
    {RGB(208,204,190), RGB(240,238,226), RGB(160,154,138), RGB(250,248,238), {RGB(46,110,84), RGB(112,168,104), RGB(214,206,110)}, RGB(30,30,36)},
    {RGB(122,42,58), RGB(176,86,100), RGB(80,24,38), RGB(248,234,226), {RGB(150,38,70), RGB(222,110,130), RGB(244,186,176)}, RGB(110,26,50)},
};
#define BLACK RGB(13,14,16)
#define METAL RGB(164,162,149)
#define BROWN RGB(68,46,35)
#define BROWN2 RGB(88,62,48)
#define RED_INK RGB(200,44,44)

uint16_t tape_song_color(int i)
{
    static const uint16_t c[] = {RGB(214,86,52), RGB(236,168,70), RGB(70,120,130), RGB(150,180,120), RGB(200,110,120), RGB(120,112,164)};
    return c[(unsigned)i % 6];
}

// Rows first..last of a disc.
static void disc_part(int s, int x, int y, int radius, uint16_t c)
{
    int w = radius;
    for (int j = 0; j <= radius; j++)
    {
        while (w * w + j * j > radius * radius + radius / 2) --w;
        rect(s, x - w, y + j, w * 2 + 1, 1, c);
        if (j) rect(s, x - w, y - j, w * 2 + 1, 1, c);
    }
}

// sin of n * 3.75 degrees, Q8, n = 0..95
static int sine(unsigned n)
{
    static const uint16_t q[25] = {0,17,33,50,66,82,98,113,128,142,156,169,181,192,203,212,221,229,236,242,247,251,254,255,256};
    n %= 96;
    const int half = n >= 48 ? -1 : 1;
    n %= 48;
    return half * q[n > 24 ? 48 - n : n];
}

static void screw(int s, int x, int y, const set_t *c, bool turned)
{
    disc_part(s, x, y, 4, BLACK);
    disc_part(s, x, y, 3, METAL);
    for (int i = -1; i <= 1; i++) rect(s, x + i, y + (turned ? i : -i), 1, 1, c->dark);
    rect(s, x - 1, y - 3, 3, 1, RGB(222,220,208));
}

static unsigned root(unsigned v)
{
    unsigned r = 0;
    while ((r + 1) * (r + 1) <= v) r++;
    return r;
}

static void reel(int s, int x, int y, unsigned part, unsigned turn, uint16_t paper)
{
    // The tape's area, not its thickness, runs evenly.
    const int r = root(HUB * HUB + (FULL * FULL - HUB * HUB) * part / 256);
    disc_part(s, x, y, r, BLACK);
    if (r > HUB + 1)
    {
        disc_part(s, x, y, r - 1, BROWN);
        // Light on the wound tape, the same whichever way it turns.
        for (int i = HUB + 2; i < r - 1; i += 3) { rect(s, x - i + i / 4, y - i / 2, 2, 1, BROWN2); rect(s, x + i - i / 4 - 1, y + i / 2, 2, 1, BROWN2); }
    }
    disc_part(s, x, y, HUB - 1, BLACK);
    disc_part(s, x, y, HUB - 2, paper);
    disc_part(s, x, y, 7, BLACK);
    for (int i = 0; i < 6; i++)
    {
        const unsigned a = turn + i * 16;
        const int u = sine(a + 24), v = sine(a);
        for (int k = 5; k <= 8; k++)
        {
            const int px = x + (u * k + (u < 0 ? -128 : 128)) / 256, py = y + (v * k + (v < 0 ? -128 : 128)) / 256;
            rect(s, px, py, 2, 2, paper);
        }
    }
}

static void reels(int s, int x, int y, const tape_look_t *k)
{
    const set_t *c = sets + k->color % TAPE_COLORS;
    const uint16_t paper = sets[0].paper;
    rrect(s, x + 42, y + 42, 132, 52, BLACK);
    rect(s, x + 48, y + 48, 120, 40, RGB(103,96,84));
    rect(s, x + 48, y + 48, 120, 1, RGB(74,68,60));
    // The scale in the middle of the window.
    for (int i = -3; i <= 3; i++) rect(s, x + 108 + 5 * i, y + (i ? 80 : 77), 1, i ? 4 : 7, c->paper);
    reel(s, x + 69, y + 68, 256 - k->wound, k->turn, paper);
    reel(s, x + 147, y + 68, k->wound, k->turn, paper);
}

static int pen_width(int font, const char *text) { return utext_width_font(font, text) + 5; }
// Small letters where the large ones do not fit.
static int pen_font(const char *text, int w) { return pen_width(FONT_16, text) <= w ? FONT_16 : FONT_12; }
int pen_room(const char *text, int w)
{
    const int n = pen_width(pen_font(text, w), text);
    return !*text ? 0 : n < w ? n : w;
}

static int pen_write(int s, int font, int x, int y, int w, const char *text, uint16_t ink, uint16_t paper)
{
    uint16_t *cell = malloc(256 * 24 * 2);
    if (font == FONT_12) y += 2;
    if (!cell) { kit_text(s, font, x, y, w, text, ink, LEFT, false); return w; }
    int at = 0;
    unsigned n = 0;
    const uint16_t soft = blend(paper, ink, 150);
    gfx_clip(x, y - 3, w, 24);
    while (*text)
    {
        char one[8];
        int k = 1;
        while ((text[k] & 0xc0) == 0x80 && k < 6) k++;
        memcpy(one, text, k);
        one[k] = 0;
        const int cw = utext_width_font(font, one);
        if (at + cw + (text[k] ? 7 : 2) > w && utext_width_font(font, text) + at + 2 > w)
        {
            const int dot = font == FONT_16 ? 13 : 10;
            rect(s, x + at + 1, y + dot, 1, 1, ink);
            rect(s, x + at + 4, y + dot, 1, 1, ink);
            break;
        }
        for (int i = 0; i < 256 * 24; i++) cell[i] = paper;
        utext_offscreen(cell);
        utext_draw(UTEXT_OFFSCREEN, font, 2, 3, 40, one, ink);
        // Each letter sits a little differently and all lean to the right.
        const unsigned h = (uint8_t)one[k - 1] * 7 + (uint8_t)one[0] + n * 5;
        const int up = font == FONT_16 ? (int)(h % 3) - 1 : (int)(h % 2);
        for (int j = 0; j < 22; j++)
            for (int i = 0; i < cw + 4; i++)
            {
                const uint16_t p = cell[j * 256 + i];
                if (p == paper) continue;
                const int px = x + at + i - 2 + (18 - j) / 5, py = y + j - 3 + up;
                rect(s, px, py, 1, 1, p);
                // The felt tip is wider than a pixel.
                if (font == FONT_16 && cell[j * 256 + i + 1] == paper) rect(s, px + 1, py, 1, 1, soft);
            }
        at += cw;
        text += k;
        n++;
    }
    gfx_noclip();
    free(cell);
    return at;
}

static void cassette(int s, int x, int y, const tape_look_t *k)
{
    const set_t *c = sets + k->color % TAPE_COLORS;
    rrect(s, x, y, CASSETTE_W, CASSETTE_H, BLACK);
    rrect(s, x + 1, y + 1, CASSETTE_W - 2, CASSETTE_H - 3, c->shell);
    rect(s, x + 3, y + 1, CASSETTE_W - 6, 1, c->lit);
    rect(s, x + 1, y + 3, 1, CASSETTE_H - 8, c->lit);
    rect(s, x + CASSETTE_W - 2, y + 3, 1, CASSETTE_H - 8, c->dark);
    rect(s, x + 3, y + CASSETTE_H - 3, CASSETTE_W - 6, 1, c->dark);

    // The label with its stripes and the window cut out of it.
    rrect(s, x + 8, y + 7, 200, 94, c->dark);
    rrect(s, x + 9, y + 8, 198, 92, c->paper);
    rect(s, x + 14, y + 13, 17, 17, BLACK);
    char side[2] = {'A' + k->side, 0};
    kit_text(s, FONT_12, x + 14, y + 15, 17, side, c->paper, CENTER, false);
    for (int i = 0; i < 3; i++) rect(s, x + 9, y + 35 + (i ? 1 + 6 * i : 0), 198, i ? 6 : 7, c->stripe[i]);
    rect(s, x + 36, y + 30, 166, 1, blend(c->paper, BLACK, 60));
    kit_text(s, FONT_12, x + 13, y + 78, 27, tape_mark(k->kind), BLACK, LEFT, false);
    kit_text(s, FONT_12, x + 179, y + 78, 25, "NR", BLACK, RIGHT, false);
    rrect(s, x + 39, y + 39, 138, 58, c->dark);

    const char *title = k->title ? k->title : "", *date = k->date ? k->date : "";
    // The date gives way first.
    int room = 167, w = pen_width(FONT_16, date);
    if (w > 74 || w + 3 + pen_width(FONT_16, title) > room) w = pen_width(FONT_12, date);
    if (w > 74) w = 74;
    if (*date)
    {
        pen_text(s, x + 203 - w, y + 12, w, date, RED_INK, c->paper);
        room -= w + 3;
    }
    pen_text(s, x + 36, y + 11, room, title, c->ink, c->paper);

    // Below: the thicker part over the heads, with its holes.
    for (int i = 0; i < 23; i++)
        rect(s, x + 46 - i / 4, y + 102 + i, 124 + i / 4 * 2, 1, i ? c->shell : c->lit);
    for (int i = 0; i < 23; i++)
    {
        rect(s, x + 45 - i / 4, y + 102 + i, 1, 1, c->dark);
        rect(s, x + 170 + i / 4, y + 102 + i, 1, 1, c->dark);
    }
    for (int i = -1; i <= 1; i += 2)
    {
        const int mid = x + 108;
        disc_part(s, mid + i * 48, y + 114, 5, c->dark);
        disc_part(s, mid + i * 48, y + 114, 4, BLACK);
        rect(s, mid + i * 27 - 3, y + 112, 7, 7, c->dark);
        rect(s, mid + i * 27 - 2, y + 113, 5, 5, BLACK);
        for (int j = 0; j < 5; j++) rect(s, mid + i * 83 - 12, y + 106 + j * 3, 24, 1, c->dark);
        screw(s, mid + i * 102, y + 6, c, i > 0);
        screw(s, mid + i * 102, y + 119, c, i < 0);
    }
    screw(s, x + 108, y + 110, c, true);
}

int pen_text(int s, int x, int y, int w, const char *text, uint16_t ink, uint16_t paper)
{
    return pen_write(s, pen_font(text, w), x, y, w, text, ink, paper);
}

// A disc with the title in felt pen. Only the two rings show that it turns.
static void ring_light(int s, int x, int y, unsigned turn, int r0, int r1, uint16_t c)
{
    for (int half = 0; half < 2; half++)
        for (int a = 0; a < 5; a++)
        {
            const unsigned n = turn + half * 48 + a;
            const int u = sine(n + 24), v = sine(n);
            for (int r = r0; r <= r1; r++) rect(s, x + u * r / 256 - 1, y + v * r / 256 - 1, 3, 3, c);
        }
}

static void written_disc(int s, int x, int y, const tape_look_t *k, bool all)
{
    static const uint16_t dyes[TAPE_COLORS] = {RGB(196,200,208), RGB(176,200,220), RGB(196,212,188), RGB(222,196,204)};
    const uint16_t face = RGB(224,226,230), edge = RGB(70,74,84), ring = dyes[k->color % TAPE_COLORS];
    const int cx = x + CASSETTE_W / 2, cy = y + 63;
    if (all)
    {
        disc_part(s, cx, cy, 63, edge);
        disc_part(s, cx, cy, 62, ring);
        disc_part(s, cx, cy, 54, blend(face, edge, 90));
        disc_part(s, cx, cy, 53, face);
        const char *title = k->title ? k->title : "", *date = k->date ? k->date : "";
        const uint16_t ink = sets[k->color % TAPE_COLORS].ink;
        int w = pen_room(title, 82), cut = 0;
        char top[96];
        // A long one takes two lines: as many words as go on the narrow upper one.
        if (pen_width(FONT_12, title) > 82)
            for (int i = 1; title[i] && i < (int)sizeof(top); i++)
            {
                if (title[i] != ' ') continue;
                snprintf(top, sizeof(top), "%.*s", i, title);
                if (pen_width(FONT_12, top) > 66) break;
                cut = i;
            }
        if (cut)
        {
            snprintf(top, sizeof(top), "%.*s", cut, title);
            w = pen_width(FONT_12, top);
            pen_write(s, FONT_12, cx - w / 2, cy - 49, w, top, ink, face);
            title += cut + 1;
            w = pen_width(FONT_12, title);
            if (w > 86) w = 86;
            pen_write(s, FONT_12, cx - w / 2, cy - 35, w, title, ink, face);
        }
        else pen_text(s, cx - w / 2, cy - 39, w, title, ink, face);
        w = pen_room(date, 72);
        if (*date) pen_text(s, cx - w / 2, cy + 23, w, date, RED_INK, face);
        kit_text(s, FONT_12, cx - 50, cy - 6, 26, "80", edge, CENTER, false);
        kit_text(s, FONT_12, cx + 22, cy - 6, 30, "CD-R", edge, CENTER, false);
    }
    // The rim: again only where the light was.
    static int was = -1;
    if (!all && was >= 0) { ring_light(s, cx, cy, was, 57, 60, ring); }
    ring_light(s, cx, cy, k->turn, 57, 60, 0xffff);
    was = k->turn;
    disc_part(s, cx, cy, 19, edge);
    disc_part(s, cx, cy, 18, ring);
    ring_light(s, cx, cy, k->turn, 11, 16, 0xffff);
    disc_part(s, cx, cy, 9, edge);
    disc_part(s, cx, cy, 8, T->panel);
}

void tape_draw(int s, int x, int y, const tape_look_t *k, bool all)
{
    if (k->kind == TAPE_CD) { written_disc(s, x, y, k, all); return; }
    if (all) cassette(s, x, y, k);
    reels(s, x, y, k);
}

void tape_spine(int s, int x, int y, int w, const tape_look_t *k)
{
    const set_t *c = sets + k->color % TAPE_COLORS;
    const bool cd = k->kind == TAPE_CD;
    rrect(s, x, y, w, 18, BLACK);
    rect(s, x + 1, y + 1, w - 2, 16, cd ? RGB(196,200,206) : c->shell);
    rect(s, x + 1, y + 1, w - 2, 1, cd ? 0xffff : c->lit);
    rect(s, x + 5, y + 2, w - 10, 14, c->paper);
    if (!cd) for (int i = 0; i < 3; i++) rect(s, x + 5 + i * 3, y + 2, 3, 14, c->stripe[i]);
    else rect(s, x + 5, y + 2, 9, 14, c->stripe[1]);
    kit_text(s, FONT_12, x + w - 34, y + 3, 26, cd ? "CD" : tape_mark(k->kind), BLACK, RIGHT, false);
    int right = x + w - 38;
    if (k->date && *k->date)
    {
        int dw = utext_width_font(FONT_12, k->date);
        if (dw > 60) dw = 60;
        kit_text(s, FONT_12, right - dw, y + 3, dw, k->date, RED_INK, LEFT, false);
        right -= dw + 6;
    }
    kit_text(s, FONT_12, x + 19, y + 3, right - x - 19, k->title ? k->title : "", c->ink, LEFT, false);
}
