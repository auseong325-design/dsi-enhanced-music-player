#include <stdio.h>
#include <string.h>
#include "film_text.h"
#include "subtitle.h"
#include "ui.h"
#include "utext.h"

enum { LINE = 16, SHADE = 1, EDGE, INK };
static struct {
    int cue;                                            // number + 1, 0 = none
    bool off, drawn;
    uint8_t dot[FILM_TEXT_ROWS][256];
    uint8_t from[FILM_TEXT_ROWS], to[FILM_TEXT_ROWS];   // columns with a dot, from > to: none
} film;
static uint16_t line[LINE * 256] __attribute__((aligned(4)));

static void wipe(void)
{
    memset(film.dot, 0, sizeof(film.dot));
    memset(film.from, 255, sizeof(film.from));
    memset(film.to, 0, sizeof(film.to));
    film.drawn = false;
}

void film_text_open(const char *path, void (*pump)(void))
{
    film_text_close();
    subtitle_open(path, pump);
}

void film_text_close(void)
{
    subtitle_close();
    film.cue = 0;
    wipe();
}

bool film_text_any(void) { return subtitle_languages() > 0; }
bool film_text_shown(void) { return film.drawn; }

void film_text_next(void)
{
    const int n = subtitle_current() + 1;
    if (film.off) { film.off = false; subtitle_language(0); }
    else if (n < subtitle_languages()) subtitle_language(n);
    else film.off = true;
}

void film_text_shift(int ms) { subtitle_shift(ms); }

void film_text_label(char *out, int size)
{
    const char *name = subtitle_language_name(subtitle_current());
    const int by = subtitle_offset(), tenth = (by < 0 ? -by : by) / 100;
    if (film.off) snprintf(out, size, "%s", TX("자막 끔", "Subtitles off"));
    else if (by) snprintf(out, size, TX("자막 %c%d.%d초", "Subtitles %c%d.%d s"), by < 0 ? '-' : '+', tenth / 10, tenth % 10);
    else if (subtitle_languages() > 1 && *name) snprintf(out, size, "%s", name);
    else snprintf(out, size, "%s", TX("자막 켬", "Subtitles on"));
}

// One line of white letters with a black edge on a darker strip of the
// picture: at 12 pixels an edge alone is hard to read on snow or paper.
// top: its row in the band.
static void letters(const char *text, int top)
{
    memset(line, 0, sizeof(line));
    utext_offscreen(line);
    int w = utext_width_font(FONT_12, text);
    if (w > SUBTITLE_WIDTH) w = SUBTITLE_WIDTH;
    const int x0 = (256 - w) / 2;
    utext_draw(UTEXT_OFFSCREEN, FONT_12, x0, 2, SUBTITLE_WIDTH + 2, text, UTEXT_WHITE);
    for (int row = top; row < top + 15 && row < FILM_TEXT_ROWS; row++)
    {
        memset(film.dot[row] + x0 - 4, SHADE, w + 8);
        film.from[row] = x0 - 4;
        film.to[row] = x0 + w + 3;
    }
    for (int y = 0; y < LINE; y++)
        for (int x = 1; x < 255; x++)
        {
            // A theme's own font may have grey edges.
            if ((line[y * 256 + x] >> 5 & 31) < 14) continue;
            for (int j = -1; j <= 1; j++)
            {
                const int row = top + y + j;
                if (row < 0 || row >= FILM_TEXT_ROWS) continue;
                uint8_t *d = film.dot[row] + x;
                for (int i = -1; i <= 1; i++) if (d[i] < EDGE) d[i] = EDGE;
                if (!j) *d = INK;
                if (film.from[row] > x - 1) film.from[row] = x - 1;
                if (film.to[row] < x + 1) film.to[row] = x + 1;
            }
        }
}

bool film_text_at(uint32_t ms)
{
    const int cue = film.off ? -1 : subtitle_find(ms);
    if (cue + 1 == film.cue) return false;
    film.cue = cue + 1;
    const bool before = film.drawn;
    wipe();
    char text[512];
    snprintf(text, sizeof(text), "%s", cue < 0 ? "" : subtitle_text(cue));
    char *second = strchr(text, '\n');
    if (second) *second++ = 0;
    if (second && *second) { letters(text, 3); letters(second, 18); }
    else if (*text) letters(text, 18);
    film.drawn = *text != 0;
    return before || film.drawn;
}

void film_text_blit(uint16_t *screen, const view_image_t *im)
{
    const int w = im->w < 256 ? im->w : 256, left = (256 - w) / 2, above = (192 - (int)im->h) / 2;
    for (int i = 0; i < FILM_TEXT_ROWS; i++)
    {
        const int y = FILM_TEXT_Y + i - above;
        const bool inside = im->px && y >= 0 && y < (int)im->h;
        if (!inside || w < 256) for (int x = 0; x < 256; x++) line[x] = 0x8000;
        if (inside) memcpy(line + left, im->px + y * im->w, w * 2);
        const uint8_t *dot = film.dot[i];
        for (int x = film.from[i]; x <= film.to[i]; x++)
            if (dot[x]) line[x] = dot[x] == INK ? 0xffff : dot[x] == EDGE ? 0x8000 : 0x8000 | ((line[x] >> 2 & 0x1ce7) + (line[x] >> 3 & 0x0c63));
        memcpy(screen + (FILM_TEXT_Y + i) * 256, line, sizeof(line) / LINE);
    }
}
