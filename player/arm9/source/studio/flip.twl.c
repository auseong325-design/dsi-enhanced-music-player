// The flipbook page: an animation drawn by hand, page by page. The paper is
// below with the last pages shining through, the film above. The core is in
// studio.twl/flip.h.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "flip_ui.h"
#include "cards.h"
#include "icons.h"
#include "../storage.h"
#include "../view_stream.h"

enum { M_NONE, M_STROKE, M_FRAME, M_PIECE, M_SWALLOW };

flip_ui_t *fu;
static note_t note, other;      // other: only inside one call
static char old_file[NOTE_PATH];
static bool dirty;
static uint32_t touched_at, drafted, draft_gap, draft_done_at;
static int mode, hx, hy, hdx, hdy;                  // where a drag began
typedef struct { int x, y, w, h; } area_t;
static area_t mark, framed;                         // the chosen piece, and its frame on screen
static struct { int x0, y0, x1, y1; } late;         // of the upper picture, not drawn yet
static uint32_t key_at, key_tapped;
static bool key_used;

static const uint8_t pen_size[K_COUNT][3] = {{1, 2, 4}, {6, 10, 16}, {6, 10, 16}, {4, 10, 20}};

// ---------------------------------------------------------------------------
// The book

void flip_changed(void)
{
    dirty = true;
    touched_at = ms();
    fu->edits++;
    fu->one_ink = flip_layer_blank(book(), 0) || flip_layer_blank(book(), 1);
}

static void keep_ink(int ink)
{
    const int look = flip_look(book(), flip_at(book()));
    for (int i = 0; i < 2; i++) if (flip_ink(look, i) == ink) { fu->layer = i; return; }
}

void flip_turned(void)
{
    fu->edits++;
    fu->one_ink = flip_layer_blank(book(), 0) || flip_layer_blank(book(), 1);
    look_ghosts();
    fu->below = fu->above = true;
}

void flip_full(void)
{
    toast(flip_count(book()) >= FLIP_PAGES ? TX("300장까지예요", "300 pages at most") : TX("더 그릴 자리가 없어요", "No room for more"));
}

static int ink(void) { return flip_ink(flip_look(book(), flip_at(book())), fu->layer); }

static void put_down(void)
{
    if (!book()->lifted) return;
    if (flip_drop(book())) flip_changed();
    redraw_all();
}

static void finish(void)
{
    flip_t *b = book();
    const int was = mode;
    mode = M_NONE;
    if (was == M_STROKE && flip_pen_up(b)) flip_changed();
    if (was != M_FRAME) return;
    if (mark.w >= 4 && mark.h >= 4)
    {
        if (flip_lift(b, mark.x, mark.y, mark.w, mark.h)) redraw_all();
        else flip_full();
    }
    mark.w = 0;
}

static void settle(void) { finish(); put_down(); }

static void turn_to(int page)
{
    settle();
    if (page < 0 || page >= flip_count(book()) || page == flip_at(book())) return;
    const int with = ink();
    if (!flip_go(book(), page)) { flip_full(); return; }
    keep_ink(with);
    flip_turned();
}

static void add_page(int at, bool fresh)
{
    settle();
    const int with = ink();
    if (!flip_insert(book(), at, fresh)) { flip_full(); return; }
    keep_ink(with);
    if (!fresh) flip_changed();
    flip_turned();
}

static void turn_on(bool again)
{
    settle();
    const int at = flip_at(book());
    if (at + 1 < flip_count(book())) turn_to(at + 1);
    else if (!again && !flip_blank(book(), at)) add_page(at + 1, true);
}

static void twice(void)
{
    settle();
    if (!flip_repeat(book(), flip_at(book()), 1)) { flip_full(); return; }
    flip_changed();
    flip_turned();
}

static void step(bool forth)
{
    flip_t *b = book();
    finish();
    const bool lifted = b->lifted;
    const int with = ink();
    if (lifted)
    {
        const bool some = flip_drop(b);
        redraw_all();
        if (!some) return;
    }
    if (!(forth ? flip_redo(b) : flip_undo(b))) return;
    keep_ink(with);
    flip_changed();
}

static void pick_ink(int i)
{
    flip_t *b = book();
    const int look = flip_look(b, flip_at(b)), other = fu->layer ^ 1;
    if (fu->kind == K_ERASER || fu->kind == K_SELECT) { put_down(); fu->kind = K_PEN; if (fu->tray) redraw_all(); }
    if (flip_ink(look, fu->layer) == i) return;
    if (flip_ink(look, other) == i) { fu->layer = other; return; }
    // The third one needs a layer without a drawing.
    if (!flip_layer_blank(b, fu->layer))
    {
        if (!flip_layer_blank(b, other)) { toast(TX("한 장에 두 색까지예요", "Two inks a page")); return; }
        fu->layer = other;
    }
    if (flip_set_look(b, fu->layer ? FLIP_LOOK(flip_ink(look, 0), i, flip_dark(look)) : FLIP_LOOK(i, flip_ink(look, 1), flip_dark(look)))) flip_changed();
}

static void say_tool(void)
{
    static const char *const ko[] = {"펜", "무늬 펜 50%", "무늬 펜 25%", "지우개", "채우기", "고르기"};
    static const char *const en[] = {"Pen", "Dots 50%", "Dots 25%", "Eraser", "Fill", "Select"};
    static const char *const part[] = {"100%", "50%", "25%"};
    const int k = fu->kind, i = fu->size[k];
    char t[40];
    if (k == K_FILL) snprintf(t, sizeof(t), "%s %s", language_en ? en[k] : ko[k], part[i]);
    else if (k == K_SELECT) snprintf(t, sizeof(t), "%s", language_en ? en[k] : ko[k]);
    else snprintf(t, sizeof(t), "%s · %d", language_en ? en[k] : ko[k], pen_size[k][i]);
    toast(t);
}

static void wider(int by)
{
    if (fu->kind == K_SELECT) return;
    uint8_t *s = &fu->size[fu->kind];
    if ((int)*s + by < 0 || *s + by > 2) return;
    *s += by;
    say_tool();
}

static void hide(bool on, bool handle)
{
    fu->hidden = on;
    fu->handle = handle;
    fu->tray = false;
    redraw_all();
}

static void trace(void)
{
    sp.onion = (sp.onion + 1) & 3;
    prefs_changed();
    look_ghosts();
    fu->below = true;
}

void flip_view_set(int view)
{
    if (view == fu->view) return;
    settle();
    if (view == VIEW_SHOOT && !shoot_open()) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    if (view != VIEW_SHOOT) shoot_close();
    set_focus(-1);
    fu->tray = false;
    fu->view = view;
    title(view == VIEW_SHEET ? NULL : view == VIEW_SHOOT ? TX("카메라로 찍기", "Camera") : "");
    inside(view == VIEW_SHEET || view == VIEW_SHOOT);
    if (view == VIEW_SHEET) sheet_open();
    redraw_all();
}

// ---------------------------------------------------------------------------
// The film

static void film_from(int page)
{
    fu->film = page;
    fu->film_at = ms();
}
static int film_start;
static bool film_of_camera;             // the film was started from the camera

static void film_play(void)
{
    settle();
    const int n = flip_length(book()), at = flip_at(book());
    if (n < 2) { toast(TX("두 장부터 움직여요", "It takes two pages")); return; }
    if (!flip_commit(book())) { flip_full(); return; }
    fu->film_from = at;
    film_start = at >= n - 1 ? 0 : at;
    film_from(film_start);
    film_of_camera = fu->view == VIEW_SHOOT;
    flip_view_set(VIEW_PLAY);
}

static void film_stop(bool here)
{
    const int page = here ? fu->film : fu->film_from;
    flip_view_set(VIEW_DRAW);
    turn_to(page);
    if (film_of_camera && !studio_done()) flip_view_set(VIEW_SHOOT);
    film_of_camera = false;
    flip_turned();
}

static void film_speed(int by)
{
    flip_head_t *h = book()->head;
    int i = flip_speed_index(h->speed) + by;
    if (i < 0 || i > 10) return;
    h->speed = flip_speeds[i];
    sp.fps = h->speed > 255 ? 255 : h->speed;       // 255 stands for 30 a second
    prefs_changed();
    film_start = fu->film;
    film_from(film_start);
    flip_changed();
}

static void film_loop(void)
{
    book()->head->loop ^= 1;
    film_start = fu->film;
    film_from(film_start);
    flip_changed();
}

// ---------------------------------------------------------------------------
// Files

static bool sink(void *ctx, const void *data, size_t n) { return store_append(ctx, data, n); }

static void saving(int done, int all)
{
    pump();
    look_saving(done, all);
}

static bool generate(store_stream_t *s, const void *context)
{
    (void)context;
    return flip_write(book(), fu->work, sink, s, saving);
}

static bool save(void)
{
    if (!fu) return true;
    if (fu->view == VIEW_PLAY) film_stop(false);
    settle();
    if (!dirty) return true;
    if (flip_empty(book()) && !*old_file) { dirty = false; draft_clear(); return true; }
    char path[NOTE_PATH + 16];
    other = note;
    if (*old_file) strcpy(other.file, old_file);
    else if (!notes_name_new(other.date, "gif", other.file)) return save_failed_notice();
    full_path(other.file, path, sizeof(path));
    if (!store_replace_generated(path, generate, NULL) || !notes_put(&other))
    {
        redraw_all();
        return save_failed_notice();
    }
    strcpy(old_file, other.file);
    note = other;
    dirty = false;
    draft_clear();
    return true;
}

static void draft(void)
{
    size_t n;
    const void *d = flip_draft(book(), &note, sizeof(note), &n);
    if (!d) return;
    draft_put(STUDIO_FLIP, old_file, d, n);
    draft_gap = 20000 + n / 8;      // a long film takes the card longer
}

static bool draft_open(void)
{
    char name[NOTE_PATH];
    size_t n;
    const uint8_t *d = draft_get(name, &n);
    if (!d || n <= sizeof(note) || !flip_restore(book(), d, n - sizeof(note))) return false;
    memcpy(&note, d + n - sizeof(note), sizeof(note));
    note.file[sizeof(note.file) - 1] = note.song[sizeof(note.song) - 1] = note.title[sizeof(note.title) - 1] = 0;
    note.artist[sizeof(note.artist) - 1] = note.from[sizeof(note.from) - 1] = 0;
    note.kind = NOTE_FLIP;
    clip_text(old_file, sizeof(old_file), name);
    dirty = true;
    return true;
}

static bool read_part(void *ctx, uint32_t at, void *out, uint32_t n) { return view_read(ctx, at, out, n); }

static bool file_open(const char *path)
{
    view_stream_t s;
    int got = FLIP_BAD;
    uint32_t size = 0;
    if (view_open(&s, path, pump))
    {
        size = s.size;
        got = flip_load(book(), size, read_part, &s, false, pump);
        view_close(&s);
    }
    if (got == FLIP_FRAMES && size <= 1024 * 1024)
    {
        // Another program's film: its pictures become pages.
        size_t n = 0;
        look_opening();
        void *work = big_alloc(FLIP_FRAMES_WORK);
        uint8_t *file = work ? store_read_file(path, 1024 * 1024, &n) : NULL;
        if (!file || !flip_load_frames(book(), file, n, work, false, pump)) got = FLIP_BAD;
        free(file);
        free(work);
    }
    else if (got == FLIP_FRAMES) got = FLIP_BAD;
    if (got == FLIP_BAD) { toast(TX("플립북으로 열 수 없어요", "Not a flipbook")); return false; }
    const char *below = drawer_file(path);
    if (!below || !notes_info(below, &other)) return true;
    if (got == FLIP_OK)
    {
        note = other;
        clip_text(old_file, sizeof(old_file), below);
        return true;
    }
    // Saved as a new file, so that nothing of the old one is lost.
    memcpy(note.song, other.song, sizeof(note.song));
    memcpy(note.title, other.title, sizeof(note.title));
    memcpy(note.artist, other.artist, sizeof(note.artist));
    note.len = other.len;
    return true;
}

static void page_close(void)
{
    pen_stop();
    shoot_close();
    free(fu);
    fu = NULL;
}

static void page_left(void)
{
    toast(NULL);                        // the pen's size means nothing on another page
    page_close();
}

static bool page_open(const char *arg)
{
    page_close();
    static const uint16_t pools[] = {896, 640, 384, 192};
    const size_t head = (sizeof(flip_ui_t) + 31) & ~(size_t)31;
    size_t pool = 0;
    for (unsigned i = 0; i < 4 && !fu; i++)
    {
        pool = pools[i] * 1024;
        fu = big_alloc(head + flip_bytes(pool));
    }
    if (!fu) return false;
    memset(fu, 0, sizeof(*fu));
    flip_init(book(), (uint8_t *)fu + head, pool, FLIP_LOOK(FLIP_BLACK, FLIP_RED, 0));
    book()->head->speed = flip_speeds[flip_speed_index(sp.fps == 255 ? 300 : sp.fps)];
    sp.onion &= 3;
    fu->size[K_PEN] = fu->size[K_ERASER] = fu->size[K_HALF] = fu->size[K_LIGHT] = 1;
    old_file[0] = 0;
    dirty = false;
    mode = M_NONE;
    mark.w = framed.w = late.x1 = 0;
    key_at = key_tapped = 0;
    touched_at = drafted = ms();
    draft_done_at = touched_at;
    draft_gap = 20000;
    title("");
    action("");
    note_begin(&note, NOTE_FLIP);
    if (arg && !(strcmp(arg, "@draft") ? file_open(arg) : draft_open())) { page_close(); return false; }
    flip_turned();
    pen_start();
    return true;
}

// ---------------------------------------------------------------------------
// Drawing

static void words(void)
{
    const flip_t *b = book();
    const int at = fu->view == VIEW_PLAY ? fu->film : flip_at(b), speed = b->head->speed;
    int n = flip_length(b);
    if (at >= n) n = at + 1;
    const int len = n * 100 / speed;            // tenths of a second
    char left[128], right[64], a[12], c[12];
    snprintf(a, sizeof(a), speed % 10 ? "%d.%d" : "%d", speed / 10, speed % 10);
    snprintf(c, sizeof(c), len < 100 && len % 10 ? "%d.%d" : "%d", len / 10, len % 10);
    if (*note.title) { snprintf(left, sizeof(left), "♪ "); clip_text(left + strlen(left), sizeof(left) - 8, note.title); }
    else date_text(note.date, false, left, sizeof(left));
    if (fu->view == VIEW_SHOOT) snprintf(right, sizeof(right), TX("%d번 / %d장 · %d장 더", "%d of %d · %d more"), at + 1, n, shoot_more());
    else snprintf(right, sizeof(right), TX("%d번 / %d장 · %s장/초 · %s초", "%d of %d · %s/s · %s s"), at + 1, n, a, c);
    heading(left, right);
}

static void dashes(const area_t *f)
{
    const uint16_t dark = RGB(28, 28, 34), pale = RGB(252, 250, 246);
    const int floor = look_floor();
    uint16_t *fb = utext_fb(BOT);
    for (int side = 0; side < 4; side++)
    {
        const bool flat = side < 2;
        const int n = flat ? f->w : f->h;
        for (int i = 0; i < n; i++)
        {
            const int x = flat ? f->x + i : side == 2 ? f->x : f->x + f->w - 1, y = flat ? (side ? f->y + f->h - 1 : f->y) : f->y + i;
            if ((unsigned)x < 256 && (unsigned)y < (unsigned)floor) fb[y * 256 + x] = (x + y) & 4 ? dark : pale;
        }
    }
    gfx_dirty(BOT, f->x < 0 ? 0 : f->x, f->y < 0 ? 0 : f->y, f->w, f->h);
}

static void widen(int x0, int y0, int x1, int y1)
{
    if (!late.x1) { late.x0 = x0; late.y0 = y0; late.x1 = x1; late.y1 = y1; return; }
    if (x0 < late.x0) late.x0 = x0;
    if (y0 < late.y0) late.y0 = y0;
    if (x1 > late.x1) late.x1 = x1;
    if (y1 > late.y1) late.y1 = y1;
}

static void paper(void)
{
    const flip_t *b = book();
    int x0, y0, x1, y1;
    const bool some = flip_take_dirty(book(), &x0, &y0, &x1, &y1);
    if (some) widen(x0, y0, x1, y1);
    area_t f = {0};
    if (b->lifted) f = (area_t){b->lx + b->dx, b->ly + b->dy, b->lw, b->lh};
    else if (mode == M_FRAME) f = mark;
    const bool same = !memcmp(&f, &framed, sizeof(f));
    if (fu->below) look_paper(0, 0, 256, 192);
    else
    {
        if (framed.w && !same)
        {
            look_paper(framed.x, framed.y, framed.x + framed.w, framed.y + 1);
            look_paper(framed.x, framed.y + framed.h - 1, framed.x + framed.w, framed.y + framed.h);
            look_paper(framed.x, framed.y, framed.x + 1, framed.y + framed.h);
            look_paper(framed.x + framed.w - 1, framed.y, framed.x + framed.w, framed.y + framed.h);
        }
        if (some) look_paper(x0, y0, x1, y1);
    }
    if (f.w && (some || fu->below || !same)) dashes(&f);
    framed = f;
    fu->below = false;
}

static void upper(void)
{
    static unsigned turn;
    turn++;
    const flip_t *b = book();
    const int look = flip_look(b, flip_at(b));
    if (fu->above) look_show(b->now, look, 0, 0, 256, 192);
    // A stroke in progress follows a little later.
    else if (late.x1 && (mode == M_NONE || !(turn & 1))) look_show(b->now, look, late.x0, late.y0, late.x1, late.y1);
    else return;
    fu->above = false;
    late.x1 = 0;
}

static void film(void)
{
    flip_t *b = book();
    static int look;
    int y0 = 0, y1 = FLIP_H;
    flip_read(b, fu->film, &fu->page);
    const bool other = flip_look(b, fu->film) != look || fu->below;
    if (!flip_differ(&fu->page, &fu->shown, &y0, &y1) && !other) return;
    look = flip_look(b, fu->film);
    if (other) { y0 = 0; y1 = FLIP_H; }
    fu->shown = fu->page;
    fu->below = fu->above = false;
    look_paper(0, y0, 256, y1);
    look_show(&fu->shown, look, 0, y0, 256, y1);
}

static void draw(bool all)
{
    fu->waiting = false;
    fu->budget = fu->view == VIEW_PLAY ? 1 : 3;
    if (all)
    {
        look_frame();
        fu->below = fu->above = true;
    }
    words();
    if (fu->view == VIEW_PLAY) film();
    else
    {
        if (fu->view == VIEW_DRAW) paper();
        upper();
    }
    if (mode == M_NONE) look_strip();
    if (fu->view == VIEW_SHEET) sheet_draw(all);
    else if (fu->view == VIEW_SHOOT) shoot_draw(all);
    else look_bar(all);
}

// ---------------------------------------------------------------------------
// Buttons

static void thrown(int i)
{
    if (i != 0) return;
    dirty = false;
    back();
}

static void colored(int i)
{
    flip_t *b = book();
    const int look = flip_look(b, flip_at(b)), mine = ink(), other = flip_ink(look, fu->layer ^ 1);
    if (i < 0) return;
    if (i == 0) { if (flip_set_look(b, look ^ 16)) flip_changed(); }
    else if (i == 1) { flip_paper_all(b, !flip_dark(look)); flip_changed(); }
    else
    {
        // The other two inks in their order; if the other layer has it, both change places.
        const int to = i == 2 ? (mine == 0 ? 1 : 0) : (mine == 2 ? 1 : 2), rest = other == to ? mine : other;
        if (flip_set_look(b, fu->layer ? FLIP_LOOK(rest, to, flip_dark(look)) : FLIP_LOOK(to, rest, flip_dark(look)))) flip_changed();
    }
    flip_turned();
}

static void new_book(void)
{
    if (!save()) return;
    const int speed = book()->head->speed, look = flip_look(book(), flip_at(book())) & 16;
    flip_reset(book(), look | FLIP_LOOK(FLIP_BLACK, FLIP_RED, 0));
    book()->head->speed = speed;
    fu->layer = 0;
    old_file[0] = 0;
    dirty = false;
    note_begin(&note, NOTE_FLIP);
    flip_turned();
}

static void page_done(int i)
{
    if (i == 0) twice();
    if (i == 1 && flip_clear(book())) flip_changed();
}

static void chosen(int i)
{
    static const char *items[4];
    flip_t *b = book();
    const int look = flip_look(b, flip_at(b));
    const bool dark = flip_dark(look);
    switch (i)
    {
    case 0: back(); break;
    case 1: flip_view_set(VIEW_SHEET); break;
    case 2: flip_view_set(VIEW_SHOOT); break;
    case 3:
    {
        const char *const name[3] = {dark ? TX("지금 색을 흰색으로", "This ink: white") : TX("지금 색을 검정으로", "This ink: black"),
                                     TX("지금 색을 빨강으로", "This ink: red"), TX("지금 색을 파랑으로", "This ink: blue")};
        items[0] = dark ? TX("이 장만 흰 종이", "White paper") : TX("이 장만 검은 종이", "Black paper");
        items[1] = dark ? TX("모두 흰 종이", "All white") : TX("모두 검은 종이", "All black");
        items[2] = name[ink() == 0 ? 1 : 0];
        items[3] = name[ink() == 2 ? 1 : 2];
        ask(TX("종이와 색", "Paper and ink"), items, 4, colored);
        break;
    }
    case 4:
        items[0] = TX("똑같은 장 추가", "Double it"); items[1] = TX("비우기", "Clear it");
        ask(TX("이 장", "This page"), items, 2, page_done);
        break;
    case 5: hide(!fu->hidden, true); break;
    case 6: new_book(); break;
    case 7:
        items[0] = TX("버리기", "Throw away"); items[1] = TX("더 그리기", "Keep drawing");
        if (!dirty) back();
        else ask(TX("저장하지 않고 닫을까요?", "Close without saving?"), items, 2, thrown);
        break;
    }
}

static void menu(void)
{
    static const char *items[8];
    settle();
    fu->tray = false;
    items[0] = TX("저장하고 닫기", "Save and close");
    items[1] = TX("장 모아 보기", "All pages");
    items[2] = TX("카메라로 찍기", "Use the camera");
    items[3] = TX("종이와 색", "Paper and ink");
    items[4] = TX("이 장 복사, 비우기", "Double or clear");
    items[5] = fu->hidden ? TX("도구 보이기", "Show tools") : TX("도구 숨기기", "Hide tools");
    items[6] = TX("새 플립북", "New flipbook");
    items[7] = TX("그냥 닫기", "Just close");
    ask(TX("플립북", "Flipbook"), items, 8, chosen);
}

static void event(int id)
{
    flip_t *b = book();
    if (fu->view == VIEW_SHEET) { if (id == EV_MENU) sheet_menu(); else sheet_event(id); return; }
    if (fu->view == VIEW_SHOOT) { if (shoot_event(id)) film_play(); return; }
    if (fu->view == VIEW_PLAY)
    {
        if (id == B_PLAY || id == EV_MENU) film_stop(false);
        else if (id == B_SLOW) film_speed(-1);
        else if (id == B_FAST) film_speed(1);
        else if (id == B_LOOP) film_loop();
        return;
    }
    if (id == EV_MENU || id == B_MENU) menu();
    else if (id == B_HANDLE) hide(false, false);
    else if (id == B_PREV) turn_to(flip_at(b) - 1);
    else if (id == B_NEXT) turn_on(false);
    else if (id == B_PLAY) film_play();
    else if (id == B_ADD) add_page(flip_at(b) + 1, false);
    else if (id == B_ONION) trace();
    else if (id == B_UNDO) step(false);
    else if (id == B_REDO) step(true);
    else if (id >= B_INK && id < B_INK + FLIP_INKS) pick_ink(id - B_INK);
    else if (id >= B_TOOL && id < B_TOOL + K_COUNT) { fu->tray = !fu->tray; redraw_all(); }
    else if (id >= B_KIND && id < B_KIND + K_COUNT)
    {
        const bool other = (fu->kind == K_SELECT) != (id - B_KIND == K_SELECT);
        fu->kind = id - B_KIND;
        if (other) redraw_all();
    }
    else if (id >= B_SIZE && id < B_SIZE + 3 * K_COUNT) fu->size[(id - B_SIZE) / 3] = (id - B_SIZE) % 3;
    else if (id == B_PASTE)
    {
        if (!flip_has_area(b)) { toast(TX("복사한 그림이 없어요", "Nothing copied")); return; }
        fu->tray = false;
        if (!flip_area_paste(b)) flip_full();
        redraw_all();
    }
    else if (id == B_WHOLE)
    {
        fu->tray = false;
        if (!flip_lift(b, 0, 0, FLIP_W, FLIP_H)) flip_full();
        redraw_all();
    }
    else if (id == B_COPY || id == B_CUT)
    {
        if (!flip_area_copy(b, 0, 0, 0, 0)) { flip_full(); return; }
        if (id == B_COPY) { toast(TX("복사했어요", "Copied")); return; }
        flip_lift_clear(b);
        flip_changed();
        redraw_all();
    }
    else if (id == B_WIPE) { flip_lift_clear(b); flip_changed(); redraw_all(); }
    else if (id == B_PUT) put_down();
}

// ---------------------------------------------------------------------------
// The stylus and the keys

static void start(int sx, int sy)
{
    flip_t *b = book();
    const int x = sx >> 4, y = sy >> 4;
    hx = sx; hy = sy;
    if (b->lifted)
    {
        const int px = b->lx + b->dx, py = b->ly + b->dy;
        if (x >= px - 2 && x < px + b->lw + 2 && y >= py - 2 && y < py + b->lh + 2) { mode = M_PIECE; hdx = b->dx; hdy = b->dy; return; }
        put_down();
    }
    if (fu->tray) { fu->tray = false; redraw_all(); }
    if (fu->kind == K_SELECT) { mode = M_FRAME; mark = (area_t){x, y, 0, 0}; return; }
    if (fu->kind == K_FILL)
    {
        mode = M_SWALLOW;
        if (!flip_room(b)) flip_full();
        else if (flip_fill(b, x, y, fu->layer, fu->size[K_FILL])) flip_changed();
        return;
    }
    const flip_pen_t pen = {pen_size[fu->kind][fu->size[fu->kind]], fu->kind == K_HALF ? FLIP_HALF : fu->kind == K_LIGHT ? FLIP_LIGHT : FLIP_SOLID,
                            fu->layer, fu->kind == K_ERASER};
    flip_pen_down(b, &pen, sx, sy);
    mode = b->busy ? M_STROKE : M_SWALLOW;
    if (mode == M_SWALLOW) flip_full();
}

static void move(int sx, int sy)
{
    if (mode == M_STROKE) flip_pen_move(book(), sx, sy);
    else if (mode == M_FRAME)
    {
        int x0 = hx >> 4, y0 = hy >> 4, x1 = sx >> 4, y1 = sy >> 4, t;
        if (x1 < x0) { t = x0; x0 = x1; x1 = t; }
        if (y1 < y0) { t = y0; y0 = y1; y1 = t; }
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        mark = (area_t){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    }
}

// The shoulder beside the free hand: twice puts the tools away.
static void free_key(const pad_t *p, uint32_t key)
{
    if (p->down & key) { key_at = ms() | 1; key_used = false; }
    if (!key_at || (p->held & key)) return;
    if (!key_used && ms() - key_at < 350)
    {
        if (key_tapped && ms() - key_tapped < 500) { hide(!fu->hidden, false); key_tapped = 0; }
        else key_tapped = ms() | 1;
    }
    key_at = 0;
}

static bool input(const pad_t *p)
{
    const bool left = sp.left;
    const uint32_t hold = left ? KEY_R : KEY_L;
    const uint32_t less = left ? KEY_Y : KEY_LEFT, more = left ? KEY_A : KEY_RIGHT, up = left ? KEY_X : KEY_UP, low = left ? KEY_B : KEY_DOWN,
                   go_key = left ? KEY_RIGHT : KEY_A, undo_key = left ? KEY_UP : KEY_X, swap = left ? KEY_LEFT : KEY_Y;
    pen_sample_t s;
    pen_frame(p);
    if (fu->view != VIEW_DRAW)
    {
        while (pen_next(&s)) {}
        if (fu->view == VIEW_SHEET) return sheet_input(p);
        if (fu->view == VIEW_SHOOT) return shoot_input(p);
        if (p->tap && p->y < look_floor()) { film_stop(false); mode = M_SWALLOW; return true; }
        if (p->down & (less | more)) { film_stop(true); return true; }
        if (p->down & go_key || (p->down & KEY_B && !left)) { film_stop(false); return true; }
        if (p->rep & up) { film_speed(1); return true; }
        if (p->rep & low) { film_speed(-1); return true; }
        if (p->down & swap) { film_loop(); return true; }
        return p->touch && p->y < look_floor();
    }
    free_key(p, hold);
    int lx = 0, ly = 0;
    bool moved = false;
    while (pen_next(&s))
    {
        if (s.start && mode != M_SWALLOW)
        {
            if (mode != M_NONE) finish();
            const int x = s.x >> 4, y = s.y >> 4;
            const bool tools = y >= look_floor() || (fu->hidden && fu->handle && !fu->book.lifted && y >= 168 && x >= flip_side(232, 24) && x < flip_side(232, 24) + 24);
            if (!tools) start(s.x, s.y);
        }
        else if (s.down) move(s.x, s.y);
        if (s.down) { lx = s.x; ly = s.y; moved = true; }
        if (!s.down && mode != M_NONE)
        {
            if (moved && mode == M_PIECE) flip_shift(book(), hdx + ((lx - hx) >> 4), hdy + ((ly - hy) >> 4));
            finish();
            return true;
        }
    }
    if (moved && mode == M_PIECE) flip_shift(book(), hdx + ((lx - hx) >> 4), hdy + ((ly - hy) >> 4));
    if (mode == M_SWALLOW && !p->touch) mode = M_NONE;
    if (mode != M_NONE) return true;
    // The first frames of a stroke have no sample yet; keep them from the buttons.
    if (p->touch && p->y < look_floor() && !(fu->hidden && fu->handle && p->y >= 168 && p->x >= flip_side(232, 24) && p->x < flip_side(232, 24) + 24)) return true;
    if (fu->book.lifted)
    {
        const int dx = ((p->rep & more) != 0) - ((p->rep & less) != 0), dy = ((p->rep & low) != 0) - ((p->rep & up) != 0);
        if (dx || dy) { flip_shift(book(), fu->book.dx + dx, fu->book.dy + dy); return true; }
        if (p->down & (go_key | KEY_B)) { put_down(); return true; }
        if (p->down & undo_key) { step(false); return true; }
        return false;
    }
    if (key_at)
    {
        if (p->down & more) { key_used = true; twice(); return true; }
        if (p->down & undo_key) { key_used = true; step(true); return true; }
        if (p->down & swap) { key_used = true; trace(); return true; }
        if (p->down & (less | up | low | go_key)) { key_used = true; return true; }
        return (p->down & hold) != 0;
    }
    if (p->down & KEY_B && fu->tray) { fu->tray = false; redraw_all(); return true; }
    if (p->rep & less) { turn_to(flip_at(book()) - 1); return true; }
    if (p->rep & more) { turn_on(!(p->down & more)); return true; }
    if (p->down & up) { wider(1); return true; }
    if (p->down & low) { wider(-1); return true; }
    if (p->down & go_key) { film_play(); return true; }
    if (p->rep & undo_key) { step(false); return true; }
    if (p->down & swap) { fu->layer ^= 1; return true; }
    // The keys on the pen's side of a left-hander do nothing else.
    return left && (p->down & KEY_DOWN);
}

static bool tick(void)
{
    flip_t *b = book();
    if (fu->view == VIEW_PLAY)
    {
        const int page = flip_frame_at(ms() - fu->film_at, b->head->speed, film_start, flip_length(b), b->head->loop);
        if (page < 0) { film_stop(false); return true; }
        if (page == fu->film) return fu->waiting;
        fu->film = page;
        return true;
    }
    const bool shot = fu->view == VIEW_SHOOT && shoot_tick();
    if (dirty && mode == M_NONE && !b->lifted && ms() - touched_at > 1500 && ms() - drafted > draft_gap && draft_done_at != touched_at && player_ready())
    {
        drafted = ms();
        draft_done_at = touched_at;
        draft();
    }
    return shot || fu->waiting || (late.x1 && mode == M_NONE);
}

const page_t page_flip = {.ko = "플립북", .en = "Flipbook", .open = page_open, .leave = save, .close = page_left, .draw = draw,
                          .event = event, .input = input, .tick = tick, .draft = draft};
