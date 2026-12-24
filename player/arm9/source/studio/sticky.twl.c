// A sticky note: written with the stylus or typed, stuck to the song that
// plays, to this very moment of it, to a page of a book, a picture or another
// file, or to the drawer.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "icons.h"
#include "snap.h"
#include "../media.h"
#include "../pc_sound.h"

enum { W = 192, H = 144, X = 6, Y = 25, FOLD = 26, SIDE = 204, ART = 96 };
enum { ON_SONG, ON_TIME, ON_HOME, ON_FILE };
enum { COLOR = 0, PEN = 10, WIPE, UNDO, WORDS, PEEL, PHOTO, PUT, DROP, TARGET = 20 };

static canvas_t *cv;
static void *room, *ring;
static uint16_t *under, *seen, *small;
static note_t note;
static char words[204], old_file[NOTE_PATH];
static int target, color;
static bool erasing, writing, dirty, small_old, audible;
static uint32_t pin_at;
static struct { uint16_t *px; int x, y, hx, hy; bool drag; } print;    // a photo in hand, still to be placed
enum { SHOT_W = 88, SHOT_H = 66, PRINT_W = SHOT_W + PRINT_MORE_W, PRINT_H = SHOT_H + PRINT_MORE_H };

static void compose(int x0, int y0, int w, int h)
{
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
        {
            int i = y * W + x;
            uint16_t p = cv->flat[i];
            seen[i] = under[i] && (p & 0x8000) ? p : under[i];
        }
}

static void repaper(void)
{
    sticky_paper(under, W, H, color, FOLD);
    compose(0, 0, W, H);
    small_old = true;
    redraw_all();
}

// Typed words lie on the lower layer, twice the size of the note's own font,
// so they look the same here and on the play page.
static void set_words(void)
{
    uint16_t *px = malloc(STICKY_W * STICKY_H * 2);
    if (!px) return;
    for (int i = 0; i < STICKY_W * STICKY_H; i++) px[i] = 1;
    sticky_text(px, STICKY_W, STICKY_H, words);
    for (int i = 0; i < STICKY_W * STICKY_H; i++) if (!(px[i] & 0x8000)) px[i] = 0;
    cv->active = 0;
    canvas_begin(cv);
    canvas_erase(cv);
    canvas_paste(cv, px, STICKY_W, STICKY_H, 0, 0, 2);
    canvas_end(cv);
    cv->active = 1;
    free(px);
}

static bool layer_empty(int l)
{
    for (int i = 0; i < W * H; i++) if (cv->layer[l][i] & 0x8000) return false;
    return true;
}

// ---------------------------------------------------------------------------
// A small photo on the note

static void print_lay(void)
{
    // It may hang over the edge of the note, but not leave it.
    enum { STAYS = 24 };
    print.x = print.x < STAYS - PRINT_W ? STAYS - PRINT_W : print.x > W - STAYS ? W - STAYS : print.x;
    print.y = print.y < STAYS - PRINT_H ? STAYS - PRINT_H : print.y > H - STAYS ? H - STAYS : print.y;
    canvas_revert(cv);
    canvas_paste(cv, print.px, PRINT_W, PRINT_H, print.x, print.y, 1);
}

static void print_end(bool stays)
{
    if (!print.px) return;
    if (!stays) canvas_revert(cv);
    canvas_end(cv);
    free(print.px);
    memset(&print, 0, sizeof(print));
    dirty |= stays;
    small_old = true;
    redraw_all();
}

static void photo_taken(uint16_t *px)
{
    if (px && !(print.px = snap_print(px, SHOT_W, SHOT_H))) toast(TX("메모리가 모자라요", "Not enough memory"));
    free(px);
    if (!print.px) return;
    print.x = (W - PRINT_W) / 2;
    print.y = (H - PRINT_H) / 2;
    canvas_begin(cv);
    print_lay();
}

static void page_close(void)
{
    pen_stop();
    free(print.px);
    memset(&print, 0, sizeof(print));
    free(cv); free(room); free(ring); free(under); free(seen); free(small);
    cv = NULL;
    room = ring = NULL;
    under = seen = small = NULL;
}

// A new note for the open page or picture, or for the file that was chosen
// in the list. Otherwise it stays with the song.
static bool stick_to(const char *file)
{
    static char path[256];
    uint32_t from = TIME_UNKNOWN, to;
    int pin;
    if (file)
    {
        const char *s = strchr(file, ':');
        s = s && s[1] == '/' ? s + 2 : file;
        if (strlen(s) >= sizeof(path)) return false;
        strcpy(path, s);
        pin = app_pin(file);
        if (now()->np.valid && pin == PIN_SONG && !strcmp(path, note.song)) return true;    // with its title
    }
    else if (!(pin = app_here(path, sizeof(path), &from, &to))) return true;
    const char *name = strrchr(path, '/');
    strcpy(note.song, path);
    clip_text(note.title, sizeof(note.title), name ? name + 1 : path);
    note.artist[0] = 0;
    note.len = 0;
    audible = false;
    note.pin = pin;
    note.at = from;
    target = pin == PIN_SONG ? ON_SONG : ON_FILE;
    return true;
}

static bool page_open(const char *arg)
{
    page_close();
    cv = calloc(1, sizeof(*cv));
    room = big_alloc(canvas_bytes(W, H, 2));
    ring = big_alloc(96 * 1024);
    under = big_alloc(W * H * 2);
    seen = big_alloc(W * H * 2);
    small = malloc(STICKY_W * STICKY_H * 2);
    if (!cv || !room || !ring || !under || !seen || !small || !canvas_init(cv, room, W, H, 2, ring, 96 * 1024))
    {
        page_close();
        return false;
    }
    canvas_wipe(cv, PAPER_CLEAR);
    cv->active = 1;
    words[0] = old_file[0] = 0;
    erasing = writing = dirty = false;
    note_begin(&note, NOTE_STICKY);
    color = sp.note_color % 5;
    pin_at = now()->np.valid ? now()->np.pos_ms : 0;
    target = now()->np.valid && *note.song ? ON_SONG : ON_HOME;
    audible = true;
    if (!arg) arg = page_note_file();       // the note that is there already
    const char *below = arg ? drawer_file(arg) : NULL;
    const bool old = below && notes_info(below, &note) && note.kind == NOTE_STICKY;
    if (!old && !stick_to(arg))
    {
        page_close();
        return false;
    }
    if (old)
    {
        snprintf(old_file, sizeof(old_file), "%s", below);
        color = note.color % 5;
        target = note.pin == PIN_SONG ? note.at == TIME_UNKNOWN ? ON_SONG : ON_TIME :
                 note.pin == PIN_PAGE || note.pin == PIN_PHOTO || note.pin == PIN_LIST ? ON_FILE : ON_HOME;
        if (target == ON_TIME) pin_at = note.at;
        const char *dot = strrchr(below, '.');
        if (dot && !strcasecmp(dot, ".png"))
        {
            drawing_t p;
            if (!drawing_read(arg, &p, true) || p.w != W || p.h != H || p.layers != 2)
            {
                drawing_free(&p);
                page_close();
                toast(TX("이 메모는 고칠 수 없어요", "This note cannot be edited"));
                return false;
            }
            memcpy(cv->layer[0], p.px, W * H * 2);
            memcpy(cv->layer[1], p.px + W * H, W * H * 2);
            drawing_free(&p);
            canvas_flatten(cv, 0, 0, W, H);
        }
        else
        {
            size_t n;
            text_form_t form;
            char *t = text_read(arg, &n, &form);
            if (t)
            {
                clip_text(words, sizeof(words), t);
                for (char *c = words; *c; c++) if (*c == '\n') *c = ' ';
                free(t);
                set_words();
            }
        }
    }
    pen_start();
    repaper();
    return true;
}

// The cartridge is the PC's now: the note waits in memory for it. A new one
// only, as no other opens meanwhile.
static bool save_later(note_t *n, const char *extension, png_page_t *p)
{
    size_t size = strlen(words);
    void *file = p ? drawing_pack(p, 0, &size) : words;
    const bool ok = file && pico_usb_write(n, extension, file, size);
    if (p) free(file);
    const char *line = TX("연결을 끝내면 서랍에 넣어요", "Goes into the drawer after the connection");
    if (ok) { toast(line); app_say(line); }
    return ok;
}

static bool save(void)
{
    print_end(true);
    if (!dirty) return true;
    const bool pen = !layer_empty(1), typed = !layer_empty(0);
    if (!pen && !typed) return true;
    if (pen && !typed) words[0] = 0;
    static note_t n;
    n = note;
    n.kind = NOTE_STICKY;
    n.color = color;
    if (target != ON_FILE) n.at = TIME_UNKNOWN;
    if (target == ON_SONG) n.pin = PIN_SONG;
    if (target == ON_TIME) { n.pin = PIN_SONG; n.at = pin_at; }
    if (target == ON_HOME) n.pin = PIN_HOME;
    const bool text = !pen && *words;
    const char *extension = text ? "txt" : "png", *dot = strrchr(old_file, '.');
    static char path[NOTE_PATH + 16];
    const bool later = pico_usb_shut();
    if (*old_file && dot && !strcasecmp(dot + 1, extension)) strcpy(n.file, old_file);
    else if (!later && !notes_name_new(n.date, extension, n.file)) return save_failed_notice();
    full_path(n.file, path, sizeof(path));
    bool ok;
    if (text)
    {
        text_form_t form = {TEXT_UTF8, false};
        ok = later ? save_later(&n, extension, NULL) : text_write(path, words, strlen(words), &form);
    }
    else
    {
        // The picture as it is seen, on its paper; the layers go with it.
        const uint16_t paper = note_colors[color];
        for (int i = 0; i < W * H; i++) seen[i] = cv->flat[i] & 0x8000 ? cv->flat[i] : paper;
        png_page_t p = {.w = W, .h = H, .px = seen, .layer = {cv->layer[0], cv->layer[1]}, .count = 2, .active = 1,
                        .paper = PAPER_CLEAR, .mark = color};
        ok = later ? save_later(&n, extension, &p) : drawing_write(path, &p);
        compose(0, 0, W, H);
    }
    if (!ok || (!later && !notes_put(&n))) return save_failed_notice();
    if (!later && *old_file && strcmp(old_file, n.file)) notes_trash(old_file, clock_minutes());
    if (!later) strcpy(old_file, n.file);
    note = n;
    dirty = false;
    if (sp.note_color != color) { sp.note_color = color; prefs_changed(); }
    draft_clear();
    return true;
}

// A hill and the sun, for a picture.
static void photo_sign(int x, int y)
{
    const uint16_t ink = blend(T->panel, T->text, 80);
    rrect(TOP, x + 55, y + 6, 11, 11, ink);
    for (int i = 0; i < 40; i++)
    {
        rect(TOP, x + 4 + i, y + 58 - (i < 22 ? i * 3 / 2 : 32 - (i - 22) * 5 / 4), 1, i < 22 ? i * 3 / 2 : 32 - (i - 22) * 5 / 4, ink);
        if (i < 34) rect(TOP, x + 36 + i, y + 58 - (i < 17 ? i : 34 - i), 1, i < 17 ? i : 34 - i, ink);
    }
    rect(TOP, x, y + 58, 78, 1, ink);
}

static void preview(void)
{
    panel(TOP, 8, 40, 240, 146);
    const int x = 18, y = 50;
    if (target == ON_SONG || target == ON_TIME)
    {
        if (media_np_ok && media_art_box() == ART && now()->np.valid && !*old_file && audible && !strcmp(media_np_key, now()->np.path))
        {
            rect(TOP, x - 1, y - 1, ART + 2, ART + 2, blend(T->line, T->text, 60));
            pixels_draw(TOP, media_np_art, ART, ART, ART, x, y);
        }
        else
        {
            rect(TOP, x, y, ART, ART, T->accent_light);
            label16(TOP, x, y + 40, ART, "♪", T->accent, CENTER);
        }
    }
    else
    {
        // A page of a book, or the drawer itself.
        rect(TOP, x, y, ART, ART, blend(T->panel, T->text, 60));
        rect(TOP, x + 1, y + 1, ART - 2, ART - 2, T->panel);
        if (note.pin == PIN_PHOTO) photo_sign(x + 9, y + 18);
        else for (int i = 0; i < 9; i++)
            rect(TOP, x + 9, y + 12 + i * 9, note.pin == PIN_PAGE ? 78 - (i % 4 == 3 ? 30 : i % 3 * 5) : 78, 1, blend(T->panel, T->text, 80));
    }
    const char *where = note.title;
    if (target == ON_HOME) where = TX("오늘의 서랍에 나와요", "Shown in the drawer");
    label16(TOP, 18, 153, 220, where, T->text, LEFT);
    if (target == ON_SONG || target == ON_TIME) label(TOP, 18, 170, 220, note.artist, T->sub, LEFT);
    small_old = true;
}

static void draw(bool all)
{
    char at[24], when[64];
    fmt_time(at, sizeof(at), pin_at);
    const char *later = pico_usb_shut() ? TX("연결 뒤에 저장", "Saved afterwards") : "";
    snprintf(when, sizeof(when), "%s%s%s", target == ON_TIME ? at : "", target == ON_TIME && *later ? " · " : "", later);
    heading(target == ON_SONG ? TX("이 노래에 붙여요", "Stuck to this song") : target == ON_TIME ? TX("이 순간에 붙여요", "Stuck to this moment") :
            target == ON_FILE ? note.pin == PIN_PHOTO ? TX("이 사진에 붙여요", "Stuck to this picture") :
                                note.pin == PIN_LIST ? TX("이 목록에 붙여요", "Stuck to this playlist") :
                                note.at == TIME_UNKNOWN ? TX("이 책에 붙여요", "Stuck to this book") : TX("이 쪽에 붙여요", "Stuck to this page") :
            TX("서랍에 붙여요", "Stuck in the drawer"),
            when);
    if (part(1, hi(target, *old_file)) || all) preview();
    // The note as it is now; the small one above is made from it.
    int x, y, w, h;
    bool some = canvas_take_dirty(cv, &x, &y, &w, &h);
    if (some) compose(x, y, w, h);
    if (small_old && !cv->drawing)
    {
        small_old = false;
        if (!layer_empty(1)) { sticky_small(seen, W, H, color, small); }
        else { sticky_paper(small, STICKY_W, STICKY_H, color, 13); sticky_text(small, STICKY_W, STICKY_H, words); }
        // Half on the picture, as it will be on the play page.
        fill(TOP, 128, 52, 112, 84, T->bg);
        rect(TOP, 128, 52, 112, 84, T->panel);
        rect(TOP, 141, 64, STICKY_W - 14, STICKY_H - 1, blend(T->panel, T->text, 50));
        pixels_draw(TOP, small, STICKY_W, STICKY_W, STICKY_H, 138, 60);
    }
    if (all)
    {
        rect(BOT, X + 4, Y + 6, W - 30, H - 2, blend(T->bg, T->text, 60));
        x = y = 0; w = W; h = H;
    }
    if (some || all) pixels_draw(BOT, seen + y * W + x, W, w, h, X + x, Y + y);
    for (int i = 0; i < 5; i++)
    {
        const int cx = SIDE + (i & 1) * 24, cy = 26 + i / 2 * 21;
        zone(COLOR + i, cx, cy, 22, 19);
        if (!part(4 + i, hi(color == i, focus() == COLOR + i))) continue;
        rect(BOT, cx, cy, 22, 19, T->bg);
        rrect(BOT, cx, cy, 22, 19, color == i || focus() == COLOR + i ? T->accent : blend(T->line, T->text, 80));
        rrect(BOT, cx + 2, cy + 2, 18, 15, note_colors[i]);
    }
    btn_icon(UNDO, SIDE + 24, 68, 22, 19, false, NULL, IC_T_UNDO);
    btn_icon(PEN, SIDE, 90, 46, 24, !erasing, NULL, IC_T_PEN);
    btn_icon(WIPE, SIDE, 117, 46, 24, erasing, NULL, IC_T_ERASER);
    btn_icon(WORDS, SIDE, 144, ON_DSI ? 22 : 46, 25, *words, NULL, IC_T_TEXT);
    if (ON_DSI) btn_icon(PHOTO, SIDE + 24, 144, 22, 25, print.px, NULL, IC_PHOTO);
    // Where it goes.
    char time[40];
    snprintf(time, sizeof(time), TX("%s에", "at %s"), at);
    const bool song = *note.song;
    if (print.px)
    {
        btn(DROP, 88, 173, 78, 17, false, TX("빼기", "Drop"));
        btn(PUT, 170, 173, 80, 17, true, TX("놓기", "Place"));
    }
    else if (target == ON_FILE)
    {
        if (part(12, 1)) label(BOT, 8, 176, 150, note.pin == PIN_PHOTO ? TX("이 사진을 볼 때 나와요", "Shown with this picture") :
                                                note.at == TIME_UNKNOWN ? TX("목록에서 고르면 나와요", "Shown in the file list") :
                                                TX("이 쪽을 펴면 나와요", "Shown on this page"), T->sub, LEFT);
        if (*old_file) btn(PEEL, 170, 173, 80, 17, false, TX("떼어 내기", "Peel off"));
    }
    else
    {
        btn(TARGET + ON_SONG, 6, 173, 78, 17, target == ON_SONG, song ? TX("노래 전체", "Whole song") : TX("노래 없음", "No song"));
        btn(TARGET + ON_TIME, 88, 173, 78, 17, target == ON_TIME, song ? time : "-");
        btn(TARGET + ON_HOME, 170, 173, 80, 17, target == ON_HOME, TX("서랍에", "Drawer"));
    }
}

static void typed(const char *text)
{
    if (!text || !strcmp(text, words)) return;
    clip_text(words, sizeof(words), text);
    set_words();
    dirty = small_old = true;
}

static void event(int id)
{
    print_end(id != DROP && id != PHOTO);
    if (id == PHOTO && ON_DSI)
    {
        const snap_want_t want = {TX("메모에 붙일 사진", "A photo for the note"), SHOT_W, SHOT_H, true};
        ask_photo(&want, photo_taken);
    }
    else if (id >= COLOR && id < COLOR + 5) { color = id; dirty |= !layer_empty(0) || !layer_empty(1); repaper(); }
    else if (id == PEN) erasing = false;
    else if (id == WIPE)
    {
        // A second tap on the eraser clears the drawing.
        if (erasing && !layer_empty(1)) { canvas_begin(cv); canvas_erase(cv); canvas_end(cv); dirty = small_old = true; erasing = false; }
        else erasing = !erasing;
    }
    else if (id == UNDO) { if (canvas_undo(cv)) dirty = small_old = true; }
    else if (id == WORDS) ask_text(TX("글자로 쓰기", "Type"), words, 200, TX("짧게 한마디", "A few words"), typed);
    else if (id == PEEL)
    {
        if (!notes_trash(old_file, clock_minutes())) { save_failed_notice(); return; }
        dirty = false;
        draft_clear();
        back();
    }
    else if (id >= TARGET && id < TARGET + ON_FILE)
    {
        int t = id - TARGET;
        if ((t == ON_SONG || t == ON_TIME) && !*note.song) toast(TX("노래를 틀면 붙일 수 있어요", "Play a song to stick it there"));
        else
        {
            // Tapping the time again takes the moment of now.
            if (t == ON_TIME && (target == ON_TIME || !pin_at) && now()->np.valid) pin_at = now()->np.pos_ms;
            target = t;
            dirty |= !layer_empty(0) || !layer_empty(1);
        }
    }
    else if (id == EV_ACTION)
    {
        if (layer_empty(0) && layer_empty(1)) toast(TX("한마디 적어 주세요", "Write something first"));
        else back();
    }
}

static bool input(const pad_t *p)
{
    pen_frame(p);
    const pen_t pen = {.ink = erasing ? INK_ERASER : INK_PEN, .size = erasing ? 14 : 3, .color = RGB(48, 38, 34), .seed = 1};
    pen_sample_t s;
    if (print.px)
    {
        bool moved = false;
        while (pen_next(&s))
        {
            const int x = (s.x >> 4) - X, y = (s.y >> 4) - Y;
            if (s.start)
            {
                if (x < 0 || y < 0 || x >= W || y >= H) continue;
                // Beside it: it stays where it is.
                if (x < print.x || y < print.y || x >= print.x + PRINT_W || y >= print.y + PRINT_H) { print_end(true); return true; }
                print.drag = true;
                print.hx = x - print.x; print.hy = y - print.y;
            }
            else if (print.drag && s.down) { print.x = x - print.hx; print.y = y - print.hy; moved = true; }
            if (!s.down) print.drag = false;
        }
        const int dx = ((p->rep & KEY_RIGHT) != 0) - ((p->rep & KEY_LEFT) != 0), dy = ((p->rep & KEY_DOWN) != 0) - ((p->rep & KEY_UP) != 0);
        if (dx || dy) { print.x += dx * 4; print.y += dy * 4; moved = true; }
        if (moved) print_lay();
        if (p->down & (KEY_A | KEY_B)) { print_end(p->down & KEY_A); return true; }
        return moved || (p->touch && p->x >= X && p->x < X + W && p->y >= Y && p->y < Y + H);
    }
    while (pen_next(&s))
    {
        int x = s.x - X * 16, y = s.y - Y * 16;
        if (s.start)
        {
            writing = x >= 0 && y >= 0 && x < W * 16 && y < H * 16 && p->y >= STRIP;
            if (writing) { canvas_pen_down(cv, &pen, x, y); dirty = true; }
        }
        else if (writing && s.down) canvas_pen_move(cv, x, y);
        if (!s.down && writing) { canvas_pen_up(cv); writing = false; small_old = true; }
    }
    // The first frames of a stroke have no sample yet; keep them from the buttons.
    if (p->touch && p->x >= X && p->x < X + W && p->y >= Y && p->y < Y + H) return true;
    const uint32_t less = sp.left ? KEY_Y : KEY_LEFT, more = sp.left ? KEY_A : KEY_RIGHT;
    if (focus() < 0 && (p->rep & less)) { if (canvas_undo(cv)) small_old = true; return true; }
    if (focus() < 0 && (p->rep & more)) { if (canvas_redo(cv)) small_old = true; return true; }
    return writing;
}

const page_t page_sticky = {.ko = "스티커 메모", .en = "Sticky note", .action_ko = "붙이기", .action_en = "Stick", .open = page_open,
                            .leave = save, .close = page_close, .draw = draw, .event = event, .input = input};
