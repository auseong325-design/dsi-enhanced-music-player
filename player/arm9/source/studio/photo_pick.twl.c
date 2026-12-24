// Pictures from the card, or from the drawer itself, for a sheet.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "photo_page.h"
#include "camera.h"
#include "cards.h"
#include "list.h"
#include "../browser.h"
#include "../picture.h"
#include "tjpgd.h"

enum { B_CARD = 1, B_DRAWER, B_CAMERA, B_TAKE, B_DROP, B_FOUR, B_ONE, ROWS = 6 };

static browser_t folder;
static uint16_t *rows;              // entries of the folder, or notes
static int looked = -1;             // the row whose picture is in the next place
static bool own, good;
static char last_dir[256];
static uint32_t moved_at, revision;
static void draw_row(int i, int x, int y, int w, bool on);
static uint32_t row_key(int i);
static list_t list = {.y = 48, .rows = ROWS, .row = draw_row, .key = row_key};

// ---------------------------------------------------------------------------

#ifndef MUSIC_UI_TEST
// The buttons themselves: scanKeys() here would take the press from the page.
static uint32_t held_keys;
static uint32_t buttons(void) { return ~REG_KEYINPUT & 0x3ff; }
static void key_pump(void) { pump_more(); if (buttons() & ~held_keys) view_set_cancelled(true); }
#else
static void key_pump(void) { pump_more(); }
#endif

bool photo_load(const char *path, uint8_t *rgb, bool keys)
{
    static view_stream_t s;
    static picture_t p;
    #ifndef MUSIC_UI_TEST
    held_keys = buttons();
    #endif
    view_set_cancelled(false);
    if (!view_open(&s, path, keys ? key_pump : pump_more)) return false;
    const char *name = strrchr(path, '/');
    bool ok = picture_load(&p, &s, name ? name + 1 : path, false);
    void *work = ok ? malloc(PHOTO_WORK) : NULL;
    if (work && p.pixels.w <= 2048 && p.pixels.h <= 2048)
        photo_from_pixels(rgb, p.pixels.px, p.pixels.w, p.pixels.h, p.turn & 3, p.mirror, work, pump_more);
    else ok = false;
    free(work);
    picture_dispose(&p);
    view_close(&s);
    return ok;
}

// A JPEG is made of blocks of 8 x 8, and an eighth or a quarter of its size
// comes straight from the lowest waves of each. For a small place that is all
// there is to see, and the time goes to the rest.
typedef struct { view_stream_t *s; uint32_t pos; uint8_t *rgb; int w, h; } near_t;

static size_t near_in(JDEC *jd, uint8_t *to, size_t n)
{
    near_t *t = jd->device;
    if (n > t->s->size - t->pos) n = t->s->size - t->pos;
    if (to && !view_read(t->s, t->pos, to, n)) return 0;
    t->pos += n;
    return n;
}

static int near_out(JDEC *jd, void *px, JRECT *r)
{
    near_t *t = jd->device;
    if (r->right >= t->w || r->bottom >= t->h) return 0;
    if (!r->left && t->s->pump) t->s->pump();
    if (view_cancelled()) return 0;
    const int n = (r->right - r->left + 1) * 3;
    const uint8_t *p = px;
    for (int y = r->top; y <= r->bottom; y++, p += n) memcpy(t->rgb + (y * t->w + r->left) * 3, p, n);
    return 1;
}

static bool near_thumb(const char *path, uint16_t *px, int w, int h, const film_t *f, void *work, void (*watch)(void))
{
    enum { POOL = 16384 };
    static view_stream_t s;
    picture_t p;
    bool ok = false;
    if (!view_open(&s, path, watch)) return false;
    if (picture_jpeg(&p, &s))
    {
        const int a = p.turn & 1 ? h : w, b = p.turn & 1 ? w : h;
        int scale = 3;
        while (scale > 1 && ((int)p.width >> scale < a || (int)p.height >> scale < b)) scale--;
        near_t t = {&s, 0, NULL, p.width >> scale, p.height >> scale};
        if (scale > 1 && t.w <= 2048 && t.h <= 2048)
        {
            void *pool = malloc(POOL);
            JDEC jd;
            t.rgb = big_alloc(t.w * t.h * 3);
            if (pool && t.rgb && jd_prepare(&jd, near_in, pool, POOL, &t) == JDR_OK && jd.width == p.width && jd.height == p.height)
            {
                jd.quick = true;
                ok = jd_decomp(&jd, near_out, scale) == JDR_OK;
            }
            free(pool);
            if (ok) photo_fit(px, w, h, t.rgb, t.w, t.h, p.turn & 3, p.mirror, f, work, pump_more);
            free(t.rgb);
        }
    }
    view_close(&s);
    return ok;
}

static int thumb(const char *path, uint16_t *px, int w, int h, bool keys)
{
    void *work = malloc(PHOTO_WORK);
    film_t *f = malloc(sizeof(*f));
    bool ok = false;
    view_set_cancelled(false);
    #ifndef MUSIC_UI_TEST
    held_keys = buttons();
    #endif
    if (work && f)
    {
        film_make(f, FILM_NONE);
        ok = near_thumb(path, px, w, h, f, work, keys ? key_pump : pump_more);
        if (!ok && !view_cancelled())
        {
            uint8_t *rgb = big_alloc(PHOTO_BYTES);
            uint16_t *sheet = malloc(PHOTO_W * PHOTO_H * 2);
            ok = rgb && sheet && photo_load(path, rgb, keys);
            if (ok)
            {
                const slot_t all = {0, 0, w, h};
                photo_put(sheet, &all, rgb, f, work);
                for (int y = 0; y < h; y++) memcpy(px + y * w, sheet + y * PHOTO_W, w * 2);
            }
            free(rgb); free(sheet);
        }
    }
    free(work); free(f);
    return ok ? 1 : view_cancelled() ? -1 : 0;
}

bool photo_thumb(const char *path, uint16_t *px, int w, int h) { return thumb(path, px, w, h, false) > 0; }
int photo_thumb_idle(const char *path, uint16_t *px, int w, int h) { return thumb(path, px, w, h, true); }

// ---------------------------------------------------------------------------

static bool is_dir(int i) { return !own && folder.entries[rows[i]].dir; }

static bool opens(const char *name)
{
    const char *d = strrchr(name, '.');
    return d && (!strcasecmp(d, ".png") || !strcasecmp(d, ".jpg"));
}

static void forget(void) { looked = -1; good = false; moved_at = ms(); }

static void list_rows(void)
{
    free(rows);
    const int n = own ? notes_count() : folder.count;
    rows = malloc((n + 1) * sizeof(*rows));
    list.count = 0;
    for (int i = 0; rows && i < n; i++)
    {
        const note_rec_t *r = own ? notes_at(i) : NULL;
        if (own ? !(r->flags & NOTE_TRASHED) && opens(notes_name(r)) :
            folder.entries[i].dir || music_view_kind(folder.entries[i].name) == FILE_PICTURE) rows[list.count++] = i;
    }
    list.cursor = list.top = 0;
    revision++;
    forget();
}

static void show_folder(void)
{
    if (!folder.entries && !*folder.cwd && !(*last_dir && browser_open(&folder, last_dir))) browser_open(&folder, card());
    list_rows();
    // Where one came from when going up.
    for (int i = 0; i < list.count; i++) if (rows[i] == folder.cursor) list_at(&list, i);
}

static bool up(void)
{
    if (own || !*folder.cwd || !strcmp(folder.cwd, card())) return false;
    browser_up(&folder);
    show_folder();
    return true;
}

static bool pick_open(void)
{
    own = false;
    show_folder();
    return rows != NULL;
}

static void pick_close(void)
{
    if (*folder.cwd) snprintf(last_dir, sizeof(last_dir), "%s", folder.cwd);
    browser_close(&folder);
    free(rows);
    rows = NULL;
    looked = -1;
}

static const char *path_of(int i)
{
    if (!own) return browser_path(&folder, rows[i]);
    static char path[NOTE_PATH + 16];
    const note_rec_t *r = notes_at(rows[i]);
    if (!r) return "";
    notes_path(r, path, sizeof(path));
    return path;
}

static int limit(void) { return b->four ? 4 : 1; }

static bool look(bool keys)
{
    if (list.cursor >= list.count || is_dir(list.cursor) || b->cuts >= 4 || !booth_cut()) return false;
    if (looked == list.cursor) return good;
    good = photo_load(path_of(list.cursor), b->cut[b->cuts], keys);
    if (!good && keys && view_cancelled()) { moved_at = ms(); return false; }
    looked = list.cursor;
    return good;
}

static void take(void)
{
    if (!list.count) return;
    if (is_dir(list.cursor))
    {
        folder.cursor = rows[list.cursor];
        if (!browser_enter(&folder)) toast(TX("폴더를 열 수 없어요", "Cannot open the folder"));
        folder.cursor = 0;
        show_folder();
        return;
    }
    if (b->cuts >= limit()) { booth_go(BOOTH_DECO); return; }
    if (!look(false)) { toast(TX("열 수 없는 사진이에요", "Cannot open this picture")); return; }
    b->film[b->cuts++] = FILM_NONE;
    looked = -1;
    if (b->cuts == limit()) booth_go(BOOTH_DECO);
    else booth_compose();
}

// ---------------------------------------------------------------------------

static uint32_t row_key(int i) { return hi(hi(rows[i], own), revision); }

static void draw_row(int i, int x, int y, int w, bool on)
{
    const uint16_t ink = on ? T->sel_text : T->text;
    if (own)
    {
        const note_rec_t *r = notes_at(rows[i]);
        if (!r) return;
        char day[24], text[100];
        int yy, m, d, h, mi;
        notes_date(r->date, &yy, &m, &d, &h, &mi);
        snprintf(day, sizeof(day), "%d.%d.%d", yy, m, d);
        const int dw = r->date ? utext_width(day) : 0;
        if (dw) label(BOT, x + w - dw, y, dw, day, on ? ink : T->sub, LEFT);
        note_label(r, text, sizeof(text));
        label(BOT, x + 4, y, w - dw - 12, text, ink, LEFT);
        return;
    }
    const entry_t *e = &folder.entries[rows[i]];
    if (e->dir)
    {
        // A folder, as in the player's own lists.
        const uint16_t line = blend(T->accent, RGB(0, 0, 0), 60);
        rect(BOT, x, y + 1, 6, 2, line);
        rect(BOT, x, y + 2, 13, 9, line);
        rect(BOT, x + 1, y + 4, 11, 6, T->accent_light);
    }
    label(BOT, x + 18, y, w - 20, e->name, ink, LEFT);
}

static void pick_draw(bool all)
{
    char n[16], where[80];
    snprintf(n, sizeof(n), "%d / %d", b->cuts < limit() ? b->cuts : limit(), limit());
    const char *cwd = folder.cwd + strlen(card());
    if (own) snprintf(where, sizeof(where), "%s", TX("서랍 속 그림", "From the drawer"));
    else if (strlen(folder.cwd) < strlen(card()) || !*cwd) snprintf(where, sizeof(where), "%s", TX("카드", "The card"));
    else clip_text(where, sizeof(where), cwd);
    heading(where, n);
    title(TX("사진 고르기", "Choose"));
    action(b->cuts ? TX("꾸미기", "Decorate") : "");
    btn(B_CARD, 4, 25, 60, 19, !own, TX("카드", "Card"));
    btn(B_DRAWER, 67, 25, 60, 19, own, TX("서랍", "Drawer"));
    if (camera_known() != 0) btn_icon(B_CAMERA, 192, 25, 60, 19, false, NULL, IC_PHOTO);
    if (all) fill(BOT, 0, 48, 256, ROWS * LIST_ROW, T->panel);
    list_draw(&list, all, own ? TX("서랍에 그림이 없어요", "No pictures in the drawer") : TX("사진이 없는 폴더예요", "No pictures in this folder"));
    const bool dir = list.count && is_dir(list.cursor);
    btn(B_TAKE, 4, 171, 60, 19, false, dir ? TX("열기", "Open") : TX("담기", "Take"));
    btn(B_DROP, 67, 171, 60, 19, false, TX("빼기", "Undo"));
    btn(B_FOUR, 130, 171, 60, 19, b->four, TX("네 컷", "Four"));
    btn(B_ONE, 192, 171, 60, 19, !b->four, TX("한 장", "Single"));
    // The picture itself above, or the sheet so far.
    const bool show = looked == list.cursor && good, bad = looked == list.cursor && !good;
    if (!part(2, hi(hi(show, bad), hi(show ? looked + 1 : 0, hi(revision, b->sheets)))) && !all) return;
    booth_table();
    if (bad)
    {
        rect(TOP, 32, 41, SMALL_W, SMALL_H, RGB(212, 220, 218));
        label(TOP, 32, 106, SMALL_W, TX("열 수 없는 사진이에요", "Cannot open this picture"), RGB(70, 72, 78), CENTER);
    }
    else if (show)
    {
        film_make(&b->curve, FILM_NONE);
        photo_small(b->small, b->cut[b->cuts], &b->curve);
        pixels_draw(TOP, b->small, SMALL_W, SMALL_W, SMALL_H, 32, 41);
    }
    else booth_print(0, 0, PHOTO_W, PHOTO_H);
}

static void pick_event(int id);
static void menu_done(int i)
{
    static const uint8_t to[3] = {0, B_ONE, B_CAMERA};
    if (i == 0) pick_event(EV_ACTION);
    else if (i > 0) pick_event(i == 1 && !b->four ? B_FOUR : to[i]);
}

static void pick_event(int id)
{
    if (id == B_CARD || id == B_DRAWER)
    {
        if (own == (id == B_DRAWER)) { if (id == B_CARD && *card()) { browser_open(&folder, card()); show_folder(); } return; }
        own = id == B_DRAWER;
        show_folder();
    }
    else if (id == B_CAMERA) booth_go(BOOTH_SHOOT);
    else if (id == B_TAKE) take();
    else if (id == B_DROP) { if (b->cuts) { booth_drop(); booth_compose(); forget(); } }
    else if (id == B_FOUR || id == B_ONE)
    {
        b->four = id == B_FOUR;
        booth_prefs();
        booth_compose();
    }
    else if (id == EV_MENU)
    {
        static const char *items[3];
        items[0] = TX("꾸미기", "Decorate");
        items[1] = b->four ? TX("한 장으로", "A single one") : TX("네 컷으로", "Four of them");
        items[2] = TX("카메라로 찍기", "Use the camera");
        ask(TX("사진 고르기", "Choose"), items, camera_known() ? 3 : 2, menu_done);
    }
    else if (id == EV_ACTION)
    {
        if (b->cuts) booth_go(BOOTH_DECO);
        else toast(TX("사진을 먼저 담아 주세요", "Take a picture first"));
    }
}

static bool pick_input(const pad_t *p)
{
    // B goes up first, then out.
    if ((p->down & KEY_B) && up()) return true;
    if (focus() >= 0 && !(p->tap && p->y >= 48 && p->y < 168)) return false;
    const int before = list.cursor, r = list_input(&list, p);
    if (list.cursor != before) moved_at = ms();
    if (r >= 0) { take(); return true; }
    if (r == -2) { set_focus(-1); return true; }
    if (p->down & KEY_X) { pick_event(own ? B_CARD : B_DRAWER); return true; }
    if (p->down & KEY_Y) { pick_event(B_DROP); return true; }
    return false;
}

static bool pick_tick(void)
{
    if (looked == list.cursor || ms() - moved_at < 300 || list.touch || !player_ready()) return false;
    if (!list.count || is_dir(list.cursor) || b->cuts >= limit()) return false;
    look(true);
    return true;
}

const booth_mode_t booth_pick = {pick_open, pick_close, pick_draw, pick_event, pick_input, pick_tick};
