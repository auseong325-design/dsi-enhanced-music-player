// Pictures of the card and of the drawer that may show a code.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "scan.h"
#include "cards.h"
#include "list.h"
#include "../browser.h"
#include "../picture.h"
#include "../audio_out.h"
#include "../player.h"

enum { B_DRAWER = B_PICK, B_CARD, B_READ, ROWS = 6 };

static browser_t folder;
static uint16_t *rows;              // entries of the folder, or notes
static bool own = true, chosen;
static uint32_t revision;
static char last_dir[256];
static void draw_row(int i, int x, int y, int w, bool on);
static uint32_t row_key(int i) { return hi(hi(hi(1, rows[i]), own), revision); }
static list_t list = {.y = 48, .rows = ROWS, .row = draw_row, .key = row_key};

// ---------------------------------------------------------------------------

static bool stopped;
#ifndef MUSIC_UI_TEST
static bool b_down(void) { return !(REG_KEYINPUT & KEY_B); }        // scanKeys() would take other presses from the page
#else
static bool b_down(void) { return false; }
#endif

// A row of a large JPEG takes longer than one pump() gives back: go on until
// most of the second of sound is there again.
static bool b_rest(void)
{
    pump();
    if (b_down()) stopped = true;
    for (int i = 0; i < 40 && !stopped && player_playing() && audio_fifo_level() < 36000 && player_pump(); i++) if (b_down()) stopped = true;
    return !stopped;
}
static void b_pump(void) { if (!b_rest()) view_set_cancelled(true); }

// Grey takes the place of the pixels, k x k of them for one.
static void grey_of(uint16_t *px, int w, int h, int k, int *gw, int *gh)
{
    uint8_t *o = (uint8_t *)px;         // never overtakes what is still to be read
    const int nw = w / k, nh = h / k, share = 65536 / (k * k);
    for (int y = 0; y < nh; y++)
    {
        for (int x = 0; x < nw; x++)
        {
            int sum = 0;
            for (int j = 0; j < k; j++)
                for (int i = 0; i < k; i++)
                {
                    const unsigned c = px[(y * k + j) * w + x * k + i];
                    sum += (c & 31) * 2 + (c >> 5 & 31) * 5 + (c >> 10 & 31);
                }
            *o++ = sum * share >> 16;
        }
        if ((y & 15) == 15) b_rest();
    }
    *gw = nw; *gh = nh;
}

static void halve(uint8_t *g, int *w, int *h)
{
    const int nw = *w / 2, nh = *h / 2;
    uint8_t *o = g;
    for (int y = 0; y < nh; y++)
    {
        const uint8_t *a = g + 2 * y * *w, *b = a + *w;
        for (int x = 0; x < nw; x++, a += 2, b += 2) *o++ = (a[0] + a[1] + b[0] + b[1]) >> 2;
        if ((y & 15) == 15) b_rest();
    }
    *w = nw; *h = nh;
}

qr_state_t scan_picture(const char *path, qr_code_t *code, char *text, bool *opened)
{
    static view_stream_t in;
    static picture_t p;
    qr_state_t state = QR_NOTHING;
    *opened = false;
    view_set_cancelled(false);
    stopped = false;
    if (!view_open(&in, path, b_pump)) return state;
    const char *name = strrchr(path, '/');
    if (picture_load(&p, &in, name ? name + 1 : path, false) && p.pixels.w && p.pixels.h && p.pixels.w <= 4096 && p.pixels.h <= 4096)
    {
        *opened = true;
        const int big = p.pixels.w > p.pixels.h ? p.pixels.w : p.pixels.h;
        uint8_t *const grey = (uint8_t *)p.pixels.px;
        int w, h;
        grey_of(p.pixels.px, p.pixels.w, p.pixels.h, (big + QR_READ_SIDE - 1) / QR_READ_SIDE, &w, &h);
        void *room = qr_read_room(w, h) ? big_alloc(qr_read_room(w, h)) : NULL;
        // As it is, then smaller: that takes the grain out of a photo.
        for (int again = 0; room && again < 3 && state < QR_READ && qr_read_room(w, h); again++)
        {
            const qr_state_t is = qr_read(room, grey, w, h, code, b_rest);
            if (is > state) state = is;
            if (is != QR_READ) halve(grey, &w, &h);
        }
        if (state == QR_READ) memcpy(text, code->text, code->size + 1);
        code->text = text;
        free(room);
    }
    picture_dispose(&p);
    view_close(&in);
    if (!stopped) return state;
#ifndef MUSIC_UI_TEST
    scanKeys();                     // this B is used up: it does not leave the folder too
#endif
    return QR_STOPPED;
}

// ---------------------------------------------------------------------------

static bool is_dir(int i) { return !own && folder.entries[rows[i]].dir; }

static bool picture_name(const char *name)
{
    const char *d = strrchr(name, '.');
    return d && (!strcasecmp(d, ".png") || !strcasecmp(d, ".jpg"));
}

static void list_rows(void)
{
    free(rows);
    const int n = own ? notes_count() : folder.count;
    rows = malloc((n + 1) * sizeof(*rows));
    list.count = 0;
    for (int i = 0; rows && i < n; i++)
    {
        const note_rec_t *r = own ? notes_at(i) : NULL;
        if (own ? !(r->flags & NOTE_TRASHED) && picture_name(notes_name(r)) :
            folder.entries[i].dir || music_view_kind(folder.entries[i].name) == FILE_PICTURE) rows[list.count++] = i;
    }
    list.cursor = list.top = 0;
    revision++;
}

static void show_folder(void)
{
    if (!own && !folder.entries && !*folder.cwd && !(*last_dir && browser_open(&folder, last_dir))) browser_open(&folder, card());
    list_rows();
    for (int i = 0; !own && i < list.count; i++) if (rows[i] == folder.cursor) list_at(&list, i);
}

bool pick_up(void)
{
    if (own || !*folder.cwd || !strcmp(folder.cwd, card())) return false;
    browser_up(&folder);
    show_folder();
    redraw_all();
    return true;
}

bool pick_open(void)
{
    chosen = false;
    show_folder();
    if (own && !list.count) { own = false; show_folder(); }     // nothing in the drawer: the card
    return rows != NULL;
}

void pick_close(void)
{
    if (*folder.cwd) snprintf(last_dir, sizeof(last_dir), "%s", folder.cwd);
    browser_close(&folder);
    free(rows);
    rows = NULL;
}

const char *pick_chosen(void)
{
    if (!chosen) return NULL;
    chosen = false;
    if (list.cursor >= list.count) return NULL;
    if (!own) return browser_path(&folder, rows[list.cursor]);
    static char path[NOTE_PATH + 16];
    const note_rec_t *r = notes_at(rows[list.cursor]);
    if (!r) return NULL;
    notes_path(r, path, sizeof(path));
    return path;
}

static void take(void)
{
    if (list.cursor >= list.count) return;
    if (!is_dir(list.cursor)) { chosen = true; return; }
    folder.cursor = rows[list.cursor];
    if (!browser_enter(&folder)) toast(TX("폴더를 열 수 없어요", "Cannot open the folder"));
    folder.cursor = 0;
    show_folder();
    redraw_all();
}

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
        const uint16_t line = blend(T->accent, RGB(0, 0, 0), 60);
        rect(BOT, x, y + 1, 6, 2, line);
        rect(BOT, x, y + 2, 13, 9, line);
        rect(BOT, x + 1, y + 4, 11, 6, T->accent_light);
    }
    label(BOT, x + 18, y, w - 20, e->name, ink, LEFT);
}

void pick_draw(bool all)
{
    const char *cwd = folder.cwd + strlen(card());
    char where[80];
    if (own) snprintf(where, sizeof(where), "%s", TX("서랍 속 그림", "From the drawer"));
    else if (strlen(folder.cwd) <= strlen(card())) snprintf(where, sizeof(where), "%s", TX("카드", "The card"));
    else clip_text(where, sizeof(where), cwd);
    btn(B_DRAWER, 4, 25, 60, 19, own, TX("서랍", "Drawer"));
    btn(B_CARD, 67, 25, 60, 19, !own, TX("카드", "Card"));
    if (part(20, hs(3, where)) || all)
    {
        fill(BOT, 132, 25, 120, 19, T->bg);
        label(BOT, 132, 28, 120, where, T->sub, RIGHT);
    }
    if (all) fill(BOT, 0, 48, 256, ROWS * LIST_ROW, T->panel);
    list_draw(&list, all, own ? TX("서랍에 그림이 없어요", "No pictures in the drawer") : TX("사진이 없는 폴더예요", "No pictures in this folder"));
    if (list.count) btn(B_READ, 192, 171, 60, 19, false, is_dir(list.cursor) ? TX("열기", "Open") : TX("읽기", "Read"));
}

void pick_event(int id)
{
    if (id == B_READ) take();
    else if (id == B_DRAWER || id == B_CARD)
    {
        if (id == B_CARD && !own) browser_open(&folder, card());        // back to the top
        own = id == B_DRAWER;
        show_folder();
        redraw_all();
    }
}

bool pick_input(const pad_t *p)
{
    if (focus() >= 0 && !(p->tap && p->y >= 48 && p->y < 168)) return false;
    const int r = list_input(&list, p);
    if (r >= 0) { take(); return true; }
    if (r == -2) { set_focus(-1); return true; }
    if (p->down & KEY_X) { pick_event(own ? B_CARD : B_DRAWER); return true; }
    return false;
}
