// The picture diary: a picture above, squared paper below for the pen or for
// typed words, the weather, and the teacher's stamp. A page is one PNG of
// both halves with its layers inside, and the typed words in a text file of
// the same name. The paper looks the same in every theme.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "icons.h"
#include "cards.h"
#include "stamp.h"
#include "paint.h"
#include "snap.h"

enum { PIC_X = 12, PIC_Y = 41, PIC_W = 232, PIC_H = 128 };
enum { CELL = 20, COLS = 12, ROWS = 6, LEFT_X = 8, FIRST = 25, PITCH = 24, SHEET_END = 169, WORDS = 400 };
enum { B_PEN = 1, B_WIPE, B_UNDO, B_WORDS, B_PICTURE, B_WEATHER, B_OLDER, B_NEWER, B_BOXPAGE = 20, B_TIMES, B_BOX = 200 };

static canvas_t *cv;                // 256 x 384, both screens; the pen writes on 0, stamps go on 1
static void *room, *ring;
static uint16_t *base;              // the lower screen without ink
static note_t note;
static char file[NOTE_PATH], words[WORDS + 4];
static type_edit_t edit;
static int picture_paper;
static bool dirty, keep, typing, erasing, stamping, box_open, box_more, base_old, picture_old, written_ink;
static int stamp_times = 1;
static uint32_t drafted, touched_at;
static stamp_box_t box = {.x = 4, .y = 103, .cols = 7, .rows = 2, .cell = 32, .chosen = -1};
enum { M_NONE, M_WRITE, M_STAMP, M_SWALLOW };
static int mode;

#define PAPER RGB(255, 251, 236)
#define RULE RGB(234, 160, 146)
#define INK RGB(46, 40, 46)
#define SOFT RGB(176, 158, 146)
#define RED RGB(220, 46, 58)

// ---------------------------------------------------------------------------
// Words in squares. Two small letters or digits share one; without Korean the
// paper has lines.

static bool squared(void)
{
    if (!*words) return !language_en;
    for (const char *p = words; *p; p++) if ((uint8_t)*p >= 0xe3) return true;
    return false;
}

static bool narrow(uint32_t c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

// Goes over the text; s < 0 only measures. Returns the rows used and the
// place of the caret.
static int set_words(int s, int caret, int *cx, int *cy)
{
    const char *p = words, *end = words + strlen(words);
    int row = 0, half = 0;
    *cx = LEFT_X; *cy = FIRST;
    if (squared())
    {
        while (1)
        {
            if (p - words == caret) { *cx = LEFT_X + (half < COLS * 2 ? half : COLS * 2) * CELL / 2; *cy = FIRST + row * PITCH; }
            if (p >= end) break;
            const char *at = p;
            uint32_t c = next_char(&p, end);
            if (c == '\n') { row++; half = 0; continue; }
            const bool small = narrow(c);
            if (!small && (half & 1)) half++;
            if (half + (small ? 1 : 2) > COLS * 2)
            {
                // A blank or a full stop does not begin a row.
                if (c == ' ') { row++; half = 0; if (p - words == caret) { *cx = LEFT_X; *cy = FIRST + row * PITCH; } continue; }
                row++;
                half = 0;
            }
            if (s >= 0 && c != ' ' && row < ROWS)
            {
                char one[8] = "";
                memcpy(one, at, p - at < 7 ? p - at : 7);
                label16(s, LEFT_X + half * CELL / 2 - 2, FIRST + 2 + row * PITCH, (small ? CELL / 2 : CELL) + 4, one, INK, CENTER);
            }
            half += small ? 1 : 2;
        }
        return row + 1;
    }
    while (1)
    {
        char line[200];
        int n = (int)strcspn(p, "\n");
        if (n > (int)sizeof(line) - 1) n = sizeof(line) - 1;
        memcpy(line, p, n);
        line[n] = 0;
        int fit = utext_fit(FONT_16, line, 236);
        if (fit < n)
        {
            int k = fit;
            while (k > 0 && line[k] != ' ') k--;
            if (k > 0) fit = k + 1;
        }
        if (fit < 1) fit = n;
        line[fit] = 0;
        if (s >= 0 && row < ROWS) label16(s, LEFT_X + 2, FIRST + 3 + row * PITCH, 238, line, INK, LEFT);
        if (caret >= p - words && caret <= p - words + fit)
        {
            line[caret - (p - words)] = 0;
            *cx = LEFT_X + 2 + utext_width_font(FONT_16, line); *cy = FIRST + row * PITCH;
        }
        p += fit;
        if (*p == '\n') { p++; row++; continue; }
        if (!*p) return row + 1;
        row++;
    }
}

static bool page_blank(void)
{
    if (*words) return false;
    for (int i = 0; i < 256 * 384; i++) if ((cv->layer[0][i] | cv->layer[1][i]) & 0x8000) return false;
    return true;
}

static bool area_blank(int y0, int y1)
{
    for (int i = y0 * 256; i < y1 * 256; i++) if (cv->flat[i] & 0x8000) return false;
    return true;
}

static void sheet_base(int s, bool hint)
{
    int x, y;
    rect(s, 0, STRIP, 256, SHEET_END - STRIP, PAPER);
    for (int r = 0; r < ROWS; r++)
    {
        const int top = FIRST + r * PITCH;
        if (!squared()) { rect(s, LEFT_X, top + CELL, COLS * CELL, 1, RULE); continue; }
        rect(s, LEFT_X, top, COLS * CELL + 1, 1, RULE);
        rect(s, LEFT_X, top + CELL, COLS * CELL + 1, 1, RULE);
        for (int c = 0; c <= COLS; c++) rect(s, LEFT_X + c * CELL, top, 1, CELL, RULE);
    }
    set_words(s, -1, &x, &y);
    if (hint) label(s, LEFT_X, FIRST + PITCH * 2 + 5, COLS * CELL, TX("펜으로 바로 써 보세요", "Write here with the stylus"), SOFT, CENTER);
}

// ---------------------------------------------------------------------------
// The upper half

static void ring_around(int s, int cx, int cy)      // a red pencil, not a perfect circle
{
    static const int8_t at[][2] = {{0, -9}, {4, -8}, {7, -6}, {9, -2}, {9, 2}, {7, 6}, {3, 8}, {-1, 9}, {-5, 8}, {-8, 5}, {-9, 1}, {-9, -3}, {-7, -6},
                                   {-4, -8}, {0, -9}, {5, -10}};
    for (int i = 0; i + 1 < (int)(sizeof(at) / sizeof(*at)); i++)
        for (int k = 0; k <= 8; k++)
        {
            int x = cx * 8 + at[i][0] * (8 - k) + at[i + 1][0] * k, y = cy * 8 + at[i][1] * (8 - k) + at[i + 1][1] * k;
            rect(s, (x + 4) >> 3, (y + 4) >> 3, i & 3 ? 2 : 1, 1, RED);
        }
}

static void day_text(char *out, size_t size)
{
    static const char *const ko[] = {"일", "월", "화", "수", "목", "금", "토"};
    int y, m, d, h, mi, ty, tm, td, th, tmi, ts;
    if (!note.date) { snprintf(out, size, "%s", TX("    월    일    요일", "Date:")); return; }
    if (language_en) { date_text(note.date, false, out, size); return; }
    notes_date(note.date, &y, &m, &d, &h, &mi);
    clock_now(&ty, &tm, &td, &th, &tmi, &ts);
    if (ty == y) snprintf(out, size, "%d월 %d일 %s요일", m, d, ko[notes_weekday(y, m, d)]);
    else snprintf(out, size, "%d년 %d월 %d일", y, m, d);
}

static void upper(bool print)
{
    static const uint8_t sky[] = {IC_SUN, IC_CLOUD, IC_RAIN, IC_SNOW, IC_WIND};
    char line[180];
    rect(TOP, 0, print ? 0 : 16, 256, print ? 192 : 176, PAPER);
    day_text(line, sizeof(line));
    label(TOP, 10, 21, 120, line, INK, LEFT);
    for (int i = 0; i < 5; i++)
    {
        int w, h;
        icon_size(sky[i], &w, &h);
        const int cx = 160 + i * 21, cy = 27;
        icon_draw(TOP, sky[i], cx - w / 2, cy - h / 2, 0);
        if (note.weather == i + 1) ring_around(TOP, cx, cy);
    }
    label(TOP, 100, 21, 46, TX("날씨", "Weather"), INK, RIGHT);
    const uint16_t frame = RGB(150, 104, 84);
    rect(TOP, PIC_X - 4, PIC_Y - 4, PIC_W + 8, PIC_H + 8, frame);
    rect(TOP, PIC_X - 3, PIC_Y - 3, PIC_W + 6, PIC_H + 6, RGB(255, 255, 255));
    uint16_t *fb = utext_fb(TOP);
    for (int y = 0; y < PIC_H; y++)
        for (int x = 0; x < PIC_W; x++)
        {
            const uint16_t v = cv->flat[(PIC_Y + y) * 256 + PIC_X + x];
            fb[(PIC_Y + y) * 256 + PIC_X + x] = v & 0x8000 ? v : canvas_paper_at(picture_paper, x, y);
        }
    if (!print && area_blank(PIC_Y, PIC_Y + PIC_H))
        label(TOP, PIC_X, PIC_Y + PIC_H / 2 - 6, PIC_W, TX("붓을 누르면 여기에 그려요", "Tap the brush to draw here"), SOFT, CENTER);
}

static void song_line(bool print)
{
    char line[180];
    const char *say = print ? NULL : saying();
    if (!print && !part(1, hs(hs(hi(4, say != NULL), say ? say : ""), note.title))) return;
    rect(TOP, 0, 174, 256, 18, PAPER);
    if (say) { label(TOP, 12, 176, 232, say, RED, LEFT); return; }
    if (!*note.title) return;
    snprintf(line, sizeof(line), *note.artist ? "%s · %s" : "%s", note.title, note.artist);
    sprite_draw(TOP, &icons[IC_NOTE], 12, 176, RED);
    label(TOP, 25, 176, 220, line, INK, LEFT);
}

// ---------------------------------------------------------------------------
// The card

static void release(void)
{
    free(cv); free(room); free(ring); free(base);
    cv = NULL;
    room = ring = NULL;
    base = NULL;
}

static void page_close(void)
{
    pen_stop();
    if (keep) return;
    release();
    stamps_free();
}

// The drawer closes while the paint page is open.
static void draft(void);
static bool save(void);
static void forget(void)
{
    keep = false;
    if (cv && !save()) draft();
    release();
    paint_job_free();
}

static bool blank_page(void)
{
    if (!cv)
    {
        cv = calloc(1, sizeof(*cv));
        room = big_alloc(canvas_bytes(256, 384, 2));
        ring = big_alloc(192 * 1024);
        base = big_alloc(256 * 192 * 2);
        if (!cv || !room || !ring || !base) { release(); return false; }
    }
    if (!canvas_init(cv, room, 256, 384, 2, ring, 192 * 1024)) { release(); return false; }
    canvas_wipe(cv, PAPER_CLEAR);
    cv->active = 0;
    note_begin(&note, NOTE_DIARY);
    file[0] = words[0] = 0;
    edit = (type_edit_t){words, WORDS, 0, false};
    picture_paper = PAPER_WHITE;
    dirty = typing = erasing = stamping = box_open = written_ink = false;
    base_old = picture_old = true;
    mode = M_NONE;
    drafted = touched_at = ms();
    return true;
}

static void words_path(const char *of, char *out, size_t size)
{
    full_path(of, out, size);
    char *dot = strrchr(out, '.');
    if (dot && dot + 5 < out + size) strcpy(dot, ".txt");
}

static void take_layers(const drawing_t *p)
{
    if (p->layers == 2 && p->w == 256 && p->h == 384)
    {
        memcpy(cv->layer[0], p->px, 256 * 384 * 2);
        memcpy(cv->layer[1], p->px + 256 * 384, 256 * 384 * 2);
        picture_paper = p->paper % PAPER_CLEAR;
    }
    else
    {
        // A picture from somewhere else, made a page of the diary.
        uint16_t *small = malloc(PIC_W * PIC_H * 2);
        if (!small) return;
        shrink(p->px, p->w, p->h * PIC_W > p->w * PIC_H && p->h > p->w ? p->w * PIC_H / PIC_W : p->h, small, PIC_W, PIC_H, RGB(255, 255, 255));
        for (int y = 0; y < PIC_H; y++) memcpy(cv->layer[0] + (PIC_Y + y) * 256 + PIC_X, small + y * PIC_W, PIC_W * 2);
        free(small);
    }
    canvas_flatten(cv, 0, 0, 256, 384);
}

static bool load(const char *below)
{
    char path[NOTE_PATH + 16];
    if (!blank_page()) return false;
    full_path(below, path, sizeof(path));
    drawing_t p;
    errno = 0;
    if (!drawing_read(path, &p, true) && (errno == ENOMEM || !drawing_read(path, &p, false)))
    {
        toast(errno == ENOMEM ? TX("메모리가 모자라요", "Not enough memory") : TX("이 장을 열 수 없어요", "Cannot open this page"));
        return false;
    }
    take_layers(&p);
    drawing_free(&p);
    notes_info(below, &note);
    note.kind = NOTE_DIARY;
    snprintf(file, sizeof(file), "%s", below);
    words_path(below, path, sizeof(path));
    size_t n;
    text_form_t form;
    char *t = text_read(path, &n, &form);
    if (t) clip_text(words, WORDS, t);
    free(t);
    type_seek(&edit, strlen(words));
    return true;
}

static bool page_open(const char *arg)
{
    if (keep)
    {
        // Back from the paint page.
        keep = false;
        on_leaving(NULL);
        paint_job_free();
        base_old = picture_old = true;
        title(NULL);
        pen_start();
        return cv != NULL;
    }
    if (box.chosen < 0) box.chosen = language_en ? ST_WELL : ST_GOOD;
    bool ok = false;
    if (arg && !strcmp(arg, "@draft"))
    {
        size_t n;
        char name[NOTE_PATH];
        uint8_t *d = draft_get(name, &n);
        const size_t head = sizeof(note_t) + sizeof(words);
        drawing_t p;
        if (!d || n <= head || !blank_page()) return false;
        if (!drawing_unpack(d + head, n - head, &p, true)) { release(); return false; }
        take_layers(&p);
        drawing_free(&p);
        memcpy(&note, d, sizeof(note));
        note.title[sizeof(note.title) - 1] = note.artist[sizeof(note.artist) - 1] = note.song[sizeof(note.song) - 1] = 0;
        clip_text(words, WORDS, (const char *)d + sizeof(note));
        type_seek(&edit, strlen(words));
        clip_text(file, sizeof(file), name);
        dirty = ok = true;
    }
    else if (arg)
    {
        const char *below = drawer_file(arg);
        ok = below && load(below);
    }
    else
    {
        // The page of today, if there is one.
        const uint32_t today = clock_minutes() / 1440;
        for (int i = 0; i < notes_count() && !ok && today; i++)
        {
            const note_rec_t *r = notes_at(i);
            if (r->kind != NOTE_DIARY || (r->flags & NOTE_TRASHED) || r->date / 1440 != today) continue;
            char name[NOTE_PATH];
            snprintf(name, sizeof(name), "%s", notes_name(r));
            ok = load(name);
            break;
        }
        if (!ok) ok = blank_page();
    }
    if (!ok) { release(); return false; }
    pen_start();
    return true;
}

static bool save(void)
{
    if (keep) return true;          // only on a visit to the paint page
    type_commit(&edit);
    if (!dirty) return true;
    if (page_blank() && !*file) { dirty = false; draft_clear(); return true; }
    static note_t n;
    n = note;
    static char path[NOTE_PATH + 16], text[NOTE_PATH + 16];
    if (*file) strcpy(n.file, file);
    else if (!notes_name_new(n.date, "png", n.file)) return save_failed_notice();
    full_path(n.file, path, sizeof(path));
    words_path(n.file, text, sizeof(text));
    uint16_t *px = big_alloc(256 * 384 * 2);
    if (!px) { errno = ENOMEM; return save_failed_notice(); }
    // The page as it would lie on the table: both halves on one sheet.
    static gfx_surface_t a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    a.px = px; b.px = px + 256 * 192;
    gfx_bind(TOP, &a);
    gfx_bind(BOT, &b);
    upper(true);
    song_line(true);
    rect(BOT, 0, 0, 256, 192, PAPER);
    sheet_base(BOT, false);
    gfx_bind(TOP, NULL);
    gfx_bind(BOT, NULL);
    for (int i = 256 * 192; i < 256 * 384; i++) if (cv->flat[i] & 0x8000) px[i] = cv->flat[i];
    bool ok = true;
    if (*words)
    {
        text_form_t form = {TEXT_UTF8, false};
        ok = text_write(text, words, strlen(words), &form);
    }
    else if (file_there(text)) ok = !remove(text);
    png_page_t p = {.w = 256, .h = 384, .px = px, .layer = {cv->layer[0], cv->layer[1]}, .count = 2, .active = 0, .paper = picture_paper};
    ok = ok && drawing_write(path, &p) && notes_put(&n);
    free(px);
    if (!ok) return save_failed_notice();
    strcpy(file, n.file);
    note = n;
    dirty = false;
    draft_clear();
    return true;
}

static void draft(void)
{
    const size_t head = sizeof(note_t) + sizeof(words);
    png_page_t p = {.w = 256, .h = 384, .px = cv->flat, .layer = {cv->layer[0], cv->layer[1]}, .count = 2, .paper = picture_paper};
    size_t n;
    uint8_t *d = drawing_pack(&p, head, &n);
    if (!d) return;
    memcpy(d, &note, sizeof(note));
    memcpy(d + sizeof(note), words, sizeof(words));
    draft_put(STUDIO_DIARY, file, d, n);
    free(d);
}

// ---------------------------------------------------------------------------
// To the paint page and back

static void swap_picture(void)
{
    for (int l = 0; l < 2; l++)
        for (int y = 0; y < PIC_H && paint_job.layer[l]; y++)
        {
            uint16_t *a = cv->layer[l] + (PIC_Y + y) * 256 + PIC_X, *b = paint_job.layer[l] + y * PIC_W;
            for (int x = 0; x < PIC_W; x++) { const uint16_t c = a[x]; a[x] = b[x]; b[x] = c; }
        }
}

// The page with the picture as it is so far; it may still be thrown away.
static void half_painted(void)
{
    if (!cv) return;
    const int paper = picture_paper;
    picture_paper = paint_job.paper % PAPER_CLEAR;
    swap_picture();
    draft();
    swap_picture();
    picture_paper = paper;
}

static bool painted(void)
{
    if (!cv) return false;
    swap_picture();
    canvas_flatten(cv, PIC_X, PIC_Y, PIC_W, PIC_H);
    picture_paper = paint_job.paper % PAPER_CLEAR;
    dirty = picture_old = true;
    touched_at = ms();
    keep = false;
    const bool ok = save();
    keep = true;
    return ok;
}

static void draw_picture(void)
{
    paint_job_free();
    paint_job.kind = JOB_PAGE;
    paint_job.w = PIC_W; paint_job.h = PIC_H;
    paint_job.paper = picture_paper;
    paint_job.done = painted;
    paint_job.draft = half_painted;
    for (int l = 0; l < 2; l++)
    {
        paint_job.layer[l] = malloc(PIC_W * PIC_H * 2);
        if (!paint_job.layer[l]) { paint_job_free(); toast(TX("메모리가 모자라요", "Not enough memory")); return; }
        for (int y = 0; y < PIC_H; y++)
            memcpy(paint_job.layer[l] + y * PIC_W, cv->layer[l] + (PIC_Y + y) * 256 + PIC_X, PIC_W * 2);
    }
    keep = true;
    on_leaving(forget);
    go(STUDIO_PAINT, "@job");
}

// ---------------------------------------------------------------------------
// A photo: as the picture, below whatever is drawn, or a small print on it

static void lay_photo(const uint16_t *px, int w, int h, int x, int y, int layer)
{
    canvas_begin(cv);
    cv->active = layer;
    canvas_paste(cv, px, w, h, PIC_X + x, PIC_Y + y, 1);
    cv->active = 0;
    canvas_end(cv);
    dirty = true;
    touched_at = ms();
}

static bool photo_right;
enum { SMALL_PHOTO_W = 100, SMALL_PHOTO_H = 75 };

static void photo_whole(uint16_t *px)
{
    base_old = picture_old = true;
    if (px) lay_photo(px, PIC_W, PIC_H, 0, 0, 0);
    free(px);
}

static void photo_small_one(uint16_t *px)
{
    base_old = picture_old = true;
    uint16_t *print = px ? snap_print(px, SMALL_PHOTO_W, SMALL_PHOTO_H) : NULL;
    const int w = SMALL_PHOTO_W + PRINT_MORE_W, h = SMALL_PHOTO_H + PRINT_MORE_H;
    if (print) lay_photo(print, w, h, photo_right ? PIC_W - w - 6 : 6, (PIC_H - h) / 2, 1);
    else if (px) toast(TX("메모리가 모자라요", "Not enough memory"));
    free(print);
    free(px);
}

static void photo_place(int i)
{
    if (i < 0) return;
    const snap_want_t want = {TX("그림일기에 넣을 사진", "A photo for the diary"), i ? SMALL_PHOTO_W : PIC_W, i ? SMALL_PHOTO_H : PIC_H, true};
    photo_right = i == 2;
    ask_photo(&want, i ? photo_small_one : photo_whole);
}

// ---------------------------------------------------------------------------
// Other pages. The list has the newest first.

static int neighbour(int step)
{
    int at = -1, n = 0, before = -1;
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        if (r->kind != NOTE_DIARY || (r->flags & NOTE_TRASHED)) continue;
        if (*file && !strcasecmp(notes_name(r), file)) { at = n; if (step > 0) return before; }
        else if (at >= 0 && step < 0) return i;
        else if (!*file && step < 0) return i;      // from a new page to the latest
        before = i;
        n++;
    }
    return -1;
}

static void turn_to(int step)
{
    if (!save()) return;
    const int i = neighbour(step);
    if (i < 0)
    {
        if (step < 0) toast(TX("첫 장이에요", "This is the first page"));
        else if (*file) { blank_page(); redraw_all(); }
        else toast(TX("새 장이에요", "This page is new"));
        return;
    }
    char name[NOTE_PATH];
    snprintf(name, sizeof(name), "%s", notes_name(notes_at(i)));
    if (!load(name)) blank_page();
    redraw_all();
}

// ---------------------------------------------------------------------------
// Drawing

static void compose(int s, int x, int y, int w, int h)      // of the lower screen
{
    if (y < STRIP) { h -= STRIP - y; y = STRIP; }
    if (y + h > SHEET_END) h = SHEET_END - y;
    if (w <= 0 || h <= 0) return;
    const gfx_clip_t *c = &gfx_clip_rect;
    gfx_dirty(s, x, y, w, h);
    uint16_t *fb = utext_fb(s);
    for (int j = y < c->y0 ? c->y0 : y; j < y + h && j < c->y1; j++)
        for (int i = x; i < x + w; i++)
        {
            const uint16_t v = cv->flat[(192 + j) * 256 + i];
            fb[j * 256 + i] = v & 0x8000 ? v : base[j * 256 + i];
        }
}

static void typing_draw(bool all)
{
    int from = edit.caret;
    while (from > 0 && words[from - 1] != '\n') from--;
    const uint32_t key = hs(hi(hi(8, edit.caret), edit.composing), words);
    if (part(2, key) || all)
    {
        int x, y;
        if (all) rect(TOP, 0, 16, 256, 176, PAPER);
        compose(TOP, 0, STRIP, 256, SHEET_END - STRIP);
        set_words(-1, edit.caret, &x, &y);
        rect(TOP, x, y + 2, 2, 17, RED);
        char line[260];
        clip_line(line, sizeof(line), words + from);
        keys_line(line, edit.caret - from, edit.composing, TX("오늘은", "Today"));
    }
    song_line(false);
    keys_draw(all, TX("줄", "Line"));
}

static void draw(bool all)
{
    if (base_old)
    {
        static gfx_surface_t b;
        base_old = false;
        memset(&b, 0, sizeof(b));
        b.px = base;
        gfx_bind(BOT, &b);
        sheet_base(BOT, !typing && !*words && area_blank(192, 384));
        gfx_bind(BOT, NULL);
        written_ink = !area_blank(192, 384);
        if (!all && !typing) compose(BOT, 0, STRIP, 256, box_open ? box.y - 4 - STRIP : SHEET_END - STRIP);
    }
    action(typing ? TX("완료", "Done") : TX("도장", "Stamp"));
    if (typing) { typing_draw(all); return; }
    int x, y, w, h;
    const bool some = canvas_take_dirty(cv, &x, &y, &w, &h);
    if (some && y < 192) picture_old = true;
    if (part(3, hi(hi(note.weather, note.date), picture_old)) || all) { upper(false); part(1, 0); picture_old = false; part(3, hi(hi(note.weather, note.date), false)); }
    song_line(false);
    const int end = box_open ? box.y - 4 : SHEET_END;
    gfx_clip(0, 0, 256, end);
    if (all) compose(BOT, 0, STRIP, 256, SHEET_END - STRIP);
    else if (some && y + h > 192) compose(BOT, x, y < 192 ? 0 : y - 192, w, y < 192 ? y + h - 192 : h);
    gfx_noclip();
    if (box_open)
    {
        if (all) { fill(BOT, 0, end, 256, SHEET_END - end, T->bg); rect(BOT, 0, end, 256, 1, blend(T->line, T->text, 90)); }
        box_more = stamp_box_draw(&box, B_BOX);
        char t[12];
        snprintf(t, sizeof(t), "%d/%d", box.page + 1, stamp_box_pages(&box));
        btn(B_BOXPAGE, 231, box.y, 21, 30, false, t);
        snprintf(t, sizeof(t), "×%d", stamp_times);
        btn(B_TIMES, 231, box.y + 33, 21, 30, stamp_times > 1, t);
    }
    if (all) fill(BOT, 0, SHEET_END, 256, 192 - SHEET_END, T->bg);
    static const uint8_t sky[] = {IC_SUN, IC_SUN, IC_CLOUD, IC_RAIN, IC_SNOW, IC_WIND};
    btn_icon(B_PEN, 4, 171, 23, 19, !erasing && !stamping, NULL, IC_T_PENCIL);
    btn_icon(B_WIPE, 28, 171, 23, 19, erasing, NULL, IC_T_ERASER);
    btn_icon(B_UNDO, 52, 171, 23, 19, false, NULL, IC_T_UNDO);
    btn_icon(B_WORDS, 76, 171, 23, 19, false, NULL, IC_T_TEXT);
    btn_icon(B_PICTURE, 100, 171, 23, 19, false, NULL, IC_T_BRUSH);
    btn_icon(B_WEATHER, 124, 171, 23, 19, false, NULL, sky[note.weather < 6 ? note.weather : 0]);
    btn(B_OLDER, 151, 171, 48, 19, false, TX("앞 장", "Older"));
    btn(B_NEWER, 202, 171, 50, 19, false, *file && neighbour(1) < 0 ? TX("새 장", "New") : TX("뒷 장", "Newer"));
}

// ---------------------------------------------------------------------------
// Input

static void set_box(bool open)
{
    if (open && !stamps_open()) return;
    box_open = open;
    redraw_all();
}

static void set_typing(bool on)
{
    type_commit(&edit);
    typing = on;
    base_old = picture_old = true;
    if (on) { keys_reset(sp.phone); stamping = false; if (box_open) box_open = false; }
    redraw_all();
}

static void thrown(int i)
{
    if (i != 0) return;
    dirty = false;
    back();
}

static void chosen(int i)
{
    static const char *items[3];
    if (!ON_DSI && i >= 2) i++;             // no photo in that menu
    switch (i)
    {
    case 0: back(); break;
    case 1: if (save()) { blank_page(); redraw_all(); } break;
    case 2:
        items[0] = TX("그림 자리에 가득", "Fill the picture"); items[1] = TX("왼쪽에 작게", "Small, left"); items[2] = TX("오른쪽에 작게", "Small, right");
        if (ON_DSI) ask(TX("사진 붙이기", "Add a photo"), items, 3, photo_place);
        break;
    case 3:
        canvas_begin(cv);
        for (int l = 0; l < 2; l++) { cv->active = l; canvas_cut(cv, NULL, 0, 192, 256, 192, true); }
        cv->active = 0;
        canvas_end(cv);
        dirty = base_old = true;
        break;
    case 4: if (save()) go(STUDIO_DESK, NULL); break;
    case 5: sp.phone = !sp.phone; prefs_changed(); break;
    case 6:
        if (!dirty) { back(); break; }
        items[0] = TX("버리기", "Throw away"); items[1] = TX("더 쓰기", "Keep writing");
        ask(TX("저장하지 않고 닫을까요?", "Close without saving?"), items, 2, thrown);
        break;
    }
}

static void event(int id)
{
    if (id == EV_ACTION)
    {
        if (typing) set_typing(false);
        else { stamping = false; set_box(!box_open); }
    }
    else if (id == EV_MENU)
    {
        static const char *items[7];
        if (typing) { set_typing(false); return; }
        if (box_open) set_box(false);
        items[0] = TX("저장하고 닫기", "Save and close");
        items[1] = TX("새 장 쓰기", "New page");
        int n = 2;
        if (ON_DSI) items[n++] = TX("사진 붙이기", "Add a photo");
        items[n++] = TX("손글씨 지우기", "Clear writing");
        items[n++] = TX("달력 보기", "Calendar");
        items[n++] = sp.phone ? TX("글자판: 휴대폰", "Keys: phone") : TX("글자판: 두벌식", "Keys: full");
        items[n++] = TX("그냥 닫기", "Just close");
        ask(TX("그림일기", "Diary"), items, n, chosen);
    }
    else if (id == B_PEN) erasing = stamping = false;
    else if (id == B_WIPE) { erasing = true; stamping = false; }
    else if (id == B_UNDO) { if (canvas_undo(cv)) dirty = true; }
    else if (id == B_WORDS) set_typing(true);
    else if (id == B_PICTURE) draw_picture();
    else if (id == B_WEATHER) { note.weather = (note.weather + 1) % 6; dirty = true; }
    else if (id == B_OLDER) turn_to(-1);
    else if (id == B_NEWER) turn_to(1);
    else if (id == B_BOXPAGE) box.page = (box.page + 1) % stamp_box_pages(&box);
    else if (id == B_TIMES) stamp_times = stamp_times % 3 + 1;
    else if (id >= B_BOX && stamp_box_event(&box, id - B_BOX))
    {
        stamping = true;
        erasing = false;
        set_box(false);
        toast(TX("찍을 자리를 누르세요", "Tap where to stamp"));
    }
}

static void press(int x, int y)
{
    stamp_t p;
    canvas_revert(cv);
    if (stamps_get(box.chosen, &p, true))
        canvas_paste(cv, p.px, p.w, p.h, x - p.w * stamp_times / 2, y - p.h * stamp_times / 2, stamp_times);
}

static void type_key(int what, const char *text)
{
    char before[sizeof(words)];
    const type_edit_t was = edit;
    memcpy(before, words, sizeof(words));
    if (what == KEYS_ENTER) { what = KEYS_TEXT; text = "\n"; }
    if (!keys_apply(&edit, what, text) && what != KEYS_CLOSE) return;
    int x, y;
    if (set_words(-1, 0, &x, &y) > ROWS && strlen(words) > strlen(before))
    {
        memcpy(words, before, sizeof(words));
        edit = was;
        toast(TX("한 장이 다 찼어요", "The page is full"));
        return;
    }
    if (strcmp(before, words)) dirty = base_old = true;
    touched_at = ms();
}

static bool input(const pad_t *p)
{
    pen_frame(p);
    pen_sample_t s;
    if (typing)
    {
        while (pen_next(&s)) {}
        if ((p->down & KEY_B) || (p->tap && p->y < STRIP && p->x < 55)) { set_typing(false); return true; }
        if ((p->tap && p->y < STRIP) || (p->down & KEY_START)) return false;
        const char *text = NULL;
        int what = keys_input(p, &text);
        if (what != KEYS_NONE) type_key(what, text);
        return true;
    }
    int lx = 0, ly = 0;
    bool moved = false;
    while (pen_next(&s))
    {
        const int x = s.x, y = s.y + 192 * 16, sy = s.y >> 4;
        if (s.start)
        {
            touched_at = ms();
            mode = M_NONE;
            if (sy < STRIP || sy >= (box_open ? box.y - 4 : SHEET_END)) continue;
            if (box_open) { set_box(false); mode = M_SWALLOW; }
            else if (stamping)
            {
                mode = M_STAMP;
                canvas_begin(cv);
                cv->active = 1;
                press(x >> 4, y >> 4);
                dirty = true;
                toast(NULL);
            }
            else
            {
                const pen_t pen = {.ink = erasing ? INK_ERASER : INK_PEN, .size = erasing ? 12 : 2, .color = INK, .seed = 3};
                const int at = (y >> 4) * 256 + (x >> 4);
                // A stamp comes off with the eraser that starts on it.
                cv->active = erasing && at < 256 * 384 && (cv->layer[1][at] & 0x8000);
                mode = M_WRITE;
                canvas_pen_down(cv, &pen, x, y);
                dirty = true;
                if (!written_ink) { written_ink = true; base_old = true; }
            }
        }
        else if (s.down)
        {
            if (mode == M_WRITE) canvas_pen_move(cv, x, y < 192 * 16 ? 192 * 16 : y);
            if (mode == M_STAMP) { moved = true; lx = x >> 4; ly = y >> 4; }
        }
        if (!s.down && mode != M_NONE)
        {
            if (mode == M_WRITE) canvas_pen_up(cv);
            if (mode == M_STAMP)
            {
                if (moved) press(lx, ly);
                moved = false;
                canvas_end(cv);
                stamping = false;       // one press, then the pen again
            }
            cv->active = 0;
            mode = M_NONE;
            touched_at = ms();
            return true;
        }
    }
    if (moved) press(lx, ly);
    if (mode != M_NONE) return true;
    if (p->touch && p->y >= STRIP && p->y < (box_open ? box.y - 4 : SHEET_END)) return true;
    const uint32_t less = sp.left ? KEY_Y : KEY_LEFT, more = sp.left ? KEY_A : KEY_RIGHT;
    if (box_open)
    {
        if (p->down & KEY_B) { set_box(false); return true; }
        return false;
    }
    if (focus() >= 0) return false;
    if (p->rep & less) { if (canvas_undo(cv)) dirty = true; return true; }
    if (p->rep & more) { if (canvas_redo(cv)) dirty = true; return true; }
    if (p->down & (sp.left ? KEY_RIGHT : KEY_A)) { set_typing(true); return true; }
    if (p->down & (sp.left ? KEY_LEFT : KEY_X)) { set_box(true); return true; }
    if (p->down & (sp.left ? KEY_DOWN : KEY_Y)) { event(B_WEATHER); return true; }
    return false;
}

static bool tick(void)
{
    if (dirty && mode == M_NONE && ms() - touched_at > 1500 && ms() - drafted > 20000 && touched_at > drafted && player_ready())
    {
        drafted = ms();
        draft();
    }
    return box_open && box_more;
}

const page_t page_diary = {.ko = "그림일기", .en = "Diary", .action_ko = "도장", .action_en = "Stamp", .open = page_open, .leave = save,
                           .close = page_close, .draw = draw, .event = event, .input = input, .tick = tick, .draft = draft};
