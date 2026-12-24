// The player's side of the drawer: a sticky note over the play page and over
// the pages of a book, pictures of the screens, and the trash.
//
// The note is a hardware sprite of the upper screen's engine. It lies above
// the bitmap, so nothing below it has to be drawn again when it moves.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "../pc_sound.h"
#include "../player.h"
#include "../reader.h"
#include "../ui.h"

enum { SMALL_W = 28, SMALL_H = 21, SHOW_MS = 5000, STEPS = 14 };
enum { AWAY, SLIDING, OPEN, CORNER };

// Where a note lies: the play page and the file list, the other views of the
// upper screen, a page with its title line, and a page of a console that is
// held upright, on either side. Pixels of the screen as it is wired.
enum { ON_PLAY, ON_PLAIN, ON_PAGE, ON_TURN1, ON_TURN2, VIEWS };
static const struct { int16_t open_x, open_y, x, y; int8_t from_x, from_y; } places[VIEWS] = {
    {156, 52, 222, 98, 100, 0}, {156, 52, 224, 19, 100, 0}, {152, 108, 226, -4, 104, 0},
    {158, 6, 239, 6, 0, -102}, {26, 90, -4, 158, 0, 102}
};
static uint8_t view;
static uint32_t song_key, page_from, page_to;
static uint8_t page_pin;
static int found[NOTES_PER_TARGET], count, showing = -1, wanted = -1;
static uint32_t at[NOTES_PER_TARGET];
static bool listed, ready_then, timed;
static int state, step;
static uint32_t since, last_pos;
static bool on_top;
static uint8_t turned;                // of the pixels in note_px
static uint16_t *note_px;           // 96 x 72, then the small one; kept while a note is up

// ---------------------------------------------------------------------------
// Sprites

#ifdef MUSIC_UI_TEST
void ui_test_note(const uint16_t *px, int w, int h, int x, int y);     // px NULL: nothing
#endif

typedef struct { uint8_t x, y, shape, size, w, h; } piece_t;     // w, h in tiles
// attr0 bits 14-15 shape, attr1 bits 14-15 size. 96 x 72, and 72 x 96.
__attribute__((unused)) static const piece_t pieces[2][5] = {
    {{0, 0, 0, 3, 8, 8}, {64, 0, 2, 3, 4, 8}, {0, 64, 1, 1, 4, 1}, {32, 64, 1, 1, 4, 1}, {64, 64, 1, 1, 4, 1}},
    {{0, 0, 0, 3, 8, 8}, {0, 64, 1, 3, 8, 4}, {64, 0, 2, 1, 1, 4}, {64, 32, 2, 1, 1, 4}, {64, 64, 2, 1, 1, 4}}
};
static int shown_x = 999, shown_y, shown_kind;

static void sprites_off(void)
{
    if (!shown_kind) return;
    shown_kind = 0;
#ifdef MUSIC_UI_TEST
    ui_test_note(NULL, 0, 0, 0, 0);
#else
    for (int i = 0; i < 6; i++) OAM_SUB[i * 4] = 0x0200;
#endif
}

static void sprites_at(int kind, int x, int y)     // 1 = open, 2 = small
{
    if (shown_kind == kind && shown_x == x && shown_y == y) return;
    shown_kind = kind; shown_x = x; shown_y = y;
#ifdef MUSIC_UI_TEST
    if (kind == 1) ui_test_note(note_px, turned ? STICKY_H : STICKY_W, turned ? STICKY_W : STICKY_H, x, y);
    else ui_test_note(note_px + STICKY_W * STICKY_H, turned ? SMALL_H : SMALL_W, turned ? SMALL_W : SMALL_H, x, y);
#else
    int tile = 0;
    for (int i = 0; i < 5; i++)
    {
        const piece_t *p = &pieces[turned != 0][i];
        const int px = x + p->x, py = y + p->y;
        volatile uint16_t *o = OAM_SUB + i * 4;
        if (kind != 1 || px > 255 || py > 191 || py <= -8 * p->h) o[0] = 0x0200;
        else
        {
            o[1] = (px & 511) | p->size << 14;
            o[2] = tile * 2;        // 256 colours count in steps of 32 bytes here
            o[0] = (py & 255) | 0x2000 | p->shape << 14;
        }
        tile += p->w * p->h;
    }
    volatile uint16_t *o = OAM_SUB + 5 * 4;
    if (kind == 2)
    {
        o[1] = (x & 511) | 2 << 14;     // 32 x 32
        o[2] = tile * 2;
        o[0] = (y & 255) | 0x2000;
    }
    else o[0] = 0x0200;
#endif
}

#ifndef MUSIC_UI_TEST
static uint16_t colors[256];
static int color_count;

static int color_of(uint16_t c)
{
    if (!(c & 0x8000)) return 0;
    c &= 0x7fff;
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

static void load_piece(const uint16_t *px, int stride, int w, int h, int tiles_w, int tiles_h, int *tile)
{
    for (int ty = 0; ty < tiles_h; ty++)
        for (int tx = 0; tx < tiles_w; tx++, ++*tile)
        {
            volatile uint16_t *d = (volatile uint16_t *)((uintptr_t)SPRITE_GFX_SUB + *tile * 64);
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x += 2)
                {
                    int sx = tx * 8 + x, sy = ty * 8 + y;
                    int a = sx < w && sy < h ? color_of(px[sy * stride + sx]) : 0;
                    int b = sx + 1 < w && sy < h ? color_of(px[sy * stride + sx + 1]) : 0;
                    *d++ = a | b << 8;
                }
        }
}

static void sprites_load(void)
{
    static bool set;
    if (!set)
    {
        set = true;
        vramSetBankI(VRAM_I_SUB_SPRITE);
        for (int i = 0; i < 128; i++) OAM_SUB[i * 4] = 0x0200;
        REG_DISPCNT_SUB = (REG_DISPCNT_SUB & ~(uint32_t)0x00300000) | DISPLAY_SPR_1D | DISPLAY_SPR_ACTIVE;
    }
    color_count = 1;
    int tile = 0;
    for (int i = 0; i < 5; i++)
    {
        const piece_t *p = &pieces[turned != 0][i];
        const int w = turned ? STICKY_H : STICKY_W, h = turned ? STICKY_W : STICKY_H;
        load_piece(note_px + p->y * w + p->x, w, w - p->x, h - p->y, p->w, p->h, &tile);
    }
    load_piece(note_px + STICKY_W * STICKY_H, turned ? SMALL_H : SMALL_W, turned ? SMALL_H : SMALL_W, turned ? SMALL_W : SMALL_H, 4, 4, &tile);
    for (int i = 1; i < color_count; i++) SPRITE_PALETTE_SUB[i] = colors[i];
}
#else
static void sprites_load(void) {}
#endif

// ---------------------------------------------------------------------------
// Which note

// For a console that is held upright, as in ui_reading.inc.
static bool turn_pixels(uint16_t *px, int w, int h, int turn)
{
    uint16_t *t = malloc(w * h * 2);
    if (!t) return false;
    memcpy(t, px, w * h * 2);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) px[turn == 1 ? (w - 1 - x) * h + y : x * h + h - 1 - y] = t[y * w + x];
    free(t);
    return true;
}

static bool load(int i)
{
    const note_rec_t *r = notes_at(found[i]);
    if (!r) return false;
    if (!note_px && !(note_px = malloc((STICKY_W * STICKY_H + SMALL_W * SMALL_H) * 2))) return false;
    static char path[NOTE_PATH + 16];
    notes_path(r, path, sizeof(path));
    if (!sticky_read(path, r->color, note_px)) return false;
    uint16_t *small = note_px + STICKY_W * STICKY_H;
    sticky_paper(small, SMALL_W, SMALL_H, r->color, 7);
    // A few lines stand for the writing.
    for (int k = 0; k < 3; k++)
        for (int x = 4; x < (k == 2 ? 15 : 23); x++) small[(6 + k * 4) * SMALL_W + x] = shade(note_colors[r->color % 5], -14);
    sprites_off();
    turned = view == ON_TURN1 ? 1 : view == ON_TURN2 ? 2 : 0;
    if (turned && (!turn_pixels(note_px, STICKY_W, STICKY_H, turned) || !turn_pixels(small, SMALL_W, SMALL_H, turned))) return false;
    sprites_load();
    return true;
}

static void drop(void)
{
    sprites_off();
    state = AWAY;
    showing = wanted = -1;
}

int studio_song_notes(void) { return song_key && !page_pin ? count : 0; }

static const note_rec_t *page_note(void)
{
    return page_pin && page_to && count ? notes_at(found[0]) : NULL;
}

uint16_t studio_page_note(void)
{
    const note_rec_t *r = page_note();
    return r ? note_colors[r->color % 5] | 0x8000 : 0;
}

const char *page_note_file(void)
{
    static char path[NOTE_PATH + 16];
    const note_rec_t *r = page_note();
    if (!r) return NULL;
    notes_path(r, path, sizeof(path));
    return path;
}

// A stat of nothing, one walk through the list in memory. The files of the
// notes are only read when one is shown.
void studio_song(const app_model_t *m)
{
    const bool play = m->mode == MODE_PLAYER || m->mode == MODE_QUEUE;
    uint32_t key = 0, tag = 0, from = TIME_UNKNOWN, to = 0;
    int pin = 0, look = ON_PLAY;
    bool stage = !m->menu_count && !m->saver;
    if (m->mode == MODE_READER || m->mode == MODE_BROWSER)
    {
        static char path[256];
        pin = app_here(path, sizeof(path), &from, &to);
        if (pin) key = notes_hash(path);
        if (m->mode == MODE_READER)
        {
            const reader_t *r = reader_state();
            look = pin == PIN_PHOTO || r->kind == FILE_COMIC || !r->turn ? ON_PAGE : r->turn == 1 ? ON_TURN1 : ON_TURN2;
            if (pin == PIN_PHOTO) to = 1;
            if (r->menu) stage = false;
        }
    }
    else if (play && m->np.valid && sp.note_show != 2)
    {
        const char *path = strchr(m->np.path, ':');
        path = path && path[1] == '/' ? path + 2 : m->np.path;
        key = notes_hash(path);
        const char *name = strrchr(path, '/');
        tag = notes_tag(m->np.info.tags.title[0] ? m->np.info.tags.title : name ? name + 1 : path, m->np.info.tags.artist, m->np.len_ms / 1000);
        if (m->pc) tag = pico_usb_tag(m);
        if (m->top_view) look = ON_PLAIN;
        if (m->top_view == 2) stage = false;
    }
    if (!key) stage = false;
    const bool ready = notes_ready();
    if (key != song_key || from != page_from || to != page_to || pin != page_pin || !listed || ready != ready_then)
    {
        const bool other = key != song_key || from != page_from || pin != page_pin;
        song_key = key;
        page_from = from;
        page_to = to;
        page_pin = pin;
        ready_then = ready;
        listed = true;
        if (other) { drop(); last_pos = 0; }
        count = key ? notes_pinned(key, tag, found, NOTES_PER_TARGET) : 0;
        int n = 0;
        for (int i = 0; i < count; i++)
        {
            const note_rec_t *k = notes_at(found[i]);
            // On a page only its own, in the list whatever the file has.
            if (m->mode == MODE_READER && (k->pin != pin || (pin == PIN_PAGE && (k->at < from || k->at >= to)))) continue;
            found[n] = found[i];
            at[n++] = k->at;
        }
        count = n;
        if (state == AWAY && wanted < 0 && sp.note_show != 2)
            for (int i = 0; i < count; i++)
                if (pin > PIN_SONG || at[i] == TIME_UNKNOWN) { wanted = i; timed = false; break; }
    }
    // A note for a moment of the song comes up when the song gets there.
    if (play && count)
    {
        const uint32_t pos = m->np.pos_ms;
        if (pos < last_pos || pos - last_pos > 3000) last_pos = pos;
        for (int i = 0; i < count; i++)
            if (at[i] != TIME_UNKNOWN && at[i] >= last_pos && at[i] < pos + 300 && (showing != i || state == CORNER) && wanted != i)
            { wanted = i; timed = true; }
        last_pos = pos + 300;
    }
    if (look != view)
    {
        const bool turn = (look >= ON_TURN1 || view >= ON_TURN1) && state != AWAY;
        view = look;
        if (turn) { wanted = showing; state = AWAY; sprites_off(); }
    }
    if (stage != on_top)
    {
        on_top = stage;
        if (!stage) sprites_off();
        else if (state != AWAY) { shown_x = 999; studio_frame(); }
    }
    if (stage && wanted >= 0 && player_background_ready())
    {
        const int i = wanted;
        wanted = -1;
        if (load(i))
        {
            showing = i;
            since = 0;
            step = 0;
            // In the list, a note of some page is only announced.
            const bool small = view == ON_PLAIN || (sp.note_show == 1 && !timed) || (m->mode == MODE_BROWSER && at[i] != TIME_UNKNOWN);
            state = small ? CORNER : m->prefs.still ? OPEN : SLIDING;
            studio_frame();
        }
    }
}

void studio_frame(void)
{
    if (state == AWAY || !on_top) return;
    static uint32_t last, rest;
    uint32_t t = cpuGetTiming();
    rest += t - last;
    last = t;
    if (rest > BUS_CLOCK / 10) rest = BUS_CLOCK / 60;
    uint32_t passed = rest / (BUS_CLOCK / 1000);
    rest %= BUS_CLOCK / 1000;
    since += passed;
    const int x = places[view].open_x, y = places[view].open_y;
    switch (state)
    {
    case SLIDING:
    {
        // Quick at first, then it settles.
        const int k = STEPS - ++step, far = k * k;
        sprites_at(1, x + far * places[view].from_x / (STEPS * STEPS), y + far * places[view].from_y / (STEPS * STEPS));
        if (step == STEPS) { state = OPEN; since = 0; }
        break;
    }
    case OPEN:
        sprites_at(1, x, y);
        if (since >= SHOW_MS)
        {
            // The next note of the song, or the corner.
            int next = -1;
            if (!timed && !page_pin) for (int i = showing + 1; i < count; i++) if (at[i] == TIME_UNKNOWN) { next = i; break; }
            state = CORNER;
            if (next >= 0) wanted = next;
        }
        break;
    default:
        sprites_at(2, places[view].x, places[view].y);
    }
}

// The list or a file changed: look again at the next redraw.
void studio_refresh(void) { listed = false; drop(); }

// ---------------------------------------------------------------------------
// Pictures of the screens

bool studio_screenshot(const app_model_t *m, char *name, int size)
{
    if (!*notes_root()) return false;
    now_model(m);
    const size_t half = 256 * 192;
    uint16_t *px = big_alloc(half * 4);
    if (!px) { errno = ENOMEM; return false; }
    memcpy(px, utext_own(TOP), half * 2);
    memcpy(px + half, utext_own(BOT), half * 2);
    if (shown_kind && on_top && note_px)
    {
        const bool open = shown_kind == 1;
        const uint16_t *s = open ? note_px : note_px + STICKY_W * STICKY_H;
        const int a = open ? STICKY_W : SMALL_W, b = open ? STICKY_H : SMALL_H, w = turned ? b : a, h = turned ? a : b;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if ((s[y * w + x] & 0x8000) && (unsigned)(shown_x + x) < 256 && (unsigned)(shown_y + y) < 192) px[(shown_y + y) * 256 + shown_x + x] = s[y * w + x];
    }
    for (size_t i = 0; i < half * 2; i++) if (!(px[i] & 0x8000)) px[i] = T->bg;     // the 3D stage
    static note_t n;
    note_begin(&n, NOTE_PHOTO);
    if (now()->np.valid) n.at = now()->np.pos_ms;
    static char path[NOTE_PATH + 16];
    png_page_t p = {.w = 256, .h = 384, .px = px};
    bool ok = notes_name_new(n.date, "png", n.file);
    if (ok)
    {
        full_path(n.file, path, sizeof(path));
        ok = drawing_write(path, &p) && notes_put(&n);
    }
    free(px);
    if (ok) snprintf(name, size, "%s", n.file);
    return ok;
}

bool studio_trash(const char *path)
{
    if (!*notes_root()) return false;
    const char *s = strchr(path, ':');
    s = s && s[1] == '/' ? s + 2 : path;
    const char *below = drawer_file(path);
    bool ok = below && notes_find(below) >= 0 ? notes_trash(below, clock_minutes()) : notes_trash_file(s, clock_minutes());
    if (ok) studio_refresh();
    return ok;
}

bool file_there(const char *path)
{
    struct stat st;
    return !stat(path, &st);
}

bool player_ready(void) { return player_background_ready(); }
