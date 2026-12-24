#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "icons.h"
#include "cards.h"
#include "photo_page.h"
#include "flip_play.h"
#include "../pc_sound.h"
#include "../storage.h"

enum { CARD_W = 104, CARD_H = 94, SEEN_W = CARD_W - 10, SEEN_H = 72 };
// What a print was made of: the name of its file, then what every new version
// of the file changes. One saved twice within two seconds still starts at
// another cluster.
typedef struct { uint32_t form, name, size, time, place; } made_of_t;
// A finished print, as it also lies on the card (kept_*).
typedef struct { made_of_t of; uint32_t making; uint16_t px[CARD_W * CARD_H]; } print_t;
enum { FORM = 1 };                  // of the record and of what is on it
static struct {
    int index;
    note_t note;
    print_t *print;
    char text[400], path[NOTE_PATH + 16];
    bool ok, film, waits, fresh;    // fresh: made just now, not on the card yet
    int8_t slot;                    // where it goes there, -1 = both places are taken
    uint32_t key, page;
} held = {.index = -1};

const char *kind_name(int kind)
{
    switch (kind)
    {
    case NOTE_TEXT: return TX("메모", "Note");
    case NOTE_STICKY: return TX("스티커 메모", "Sticky note");
    case NOTE_PAINT: return TX("그림", "Drawing");
    case NOTE_DIARY: return TX("그림일기", "Diary");
    case NOTE_FLIP: return TX("플립북", "Flipbook");
    case NOTE_VOICE: return TX("녹음", "Recording");
    case NOTE_PHOTO: return TX("사진", "Photo");
    }
    return TX("파일", "File");
}

int kind_icon(int kind)
{
    static const uint8_t icon[] = {IC_MEMO, IC_STICKY, IC_PAINT, IC_DIARY, IC_FLIP, IC_VOICE, IC_PHOTO, IC_MEMO};
    return icon[kind < NOTE_KINDS ? kind : NOTE_OTHER];
}

int kind_page(int kind)
{
    static const uint8_t page[] = {STUDIO_MEMO, STUDIO_STICKY, STUDIO_PAINT, STUDIO_DIARY, STUDIO_FLIP, STUDIO_VOICE, STUDIO_PHOTO, STUDIO_MEMO};
    return page[kind < NOTE_KINDS ? kind : NOTE_OTHER];
}

void date_text(uint32_t minutes, bool year, char *out, size_t size)
{
    static const char *const ko[] = {"일", "월", "화", "수", "목", "금", "토"};
    static const char *const en[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const month[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!minutes) { snprintf(out, size, "%s", TX("날짜 없음", "No date")); return; }
    int y, m, d, h, mi;
    notes_date(minutes, &y, &m, &d, &h, &mi);
    int w = notes_weekday(y, m, d);
    if (language_en && year) snprintf(out, size, "%d %s %d", d, month[m - 1], y);
    else if (language_en) snprintf(out, size, "%s, %d %s", en[w], d, month[m - 1]);
    else if (year) snprintf(out, size, "%d년 %d월 %d일", y, m, d);
    else snprintf(out, size, "%d월 %d일 (%s)", m, d, ko[w]);
}

static bool head_text(const char *path, char *out, size_t size)
{
    text_form_t form;
    size_t n;
    char *t = text_read(path, &n, &form);
    if (!t) return false;
    size_t len = n < size - 1 ? n : size - 1;
    while (len && len < n && ((uint8_t)t[len] & 0xc0) == 0x80) len--;
    memcpy(out, t, len);
    out[len] = 0;
    free(t);
    return true;
}

bool note_label(const note_rec_t *r, char *out, size_t size)
{
    static char path[NOTE_PATH + 16];
    notes_path(r, path, sizeof(path));
    const char *dot = strrchr(path, '.');
    if (dot && !strcasecmp(dot, ".txt"))
    {
        char head[200];
        if (!head_text(path, head, sizeof(head))) { *out = 0; return false; }
        const char *t = head;
        while (*t == '\n' || *t == ' ') t++;
        if (check_mark(t)) t += 4;
        clip_line(out, size, t);
        if (*out) return true;
    }
    static note_t n;
    if (!pico_usb_shut() && notes_info(notes_name(r), &n) && *n.title)
        snprintf(out, size, n.pin == PIN_NONE || n.pin == PIN_SONG || n.pin == PIN_COVER ? "♪ %s" : "%s", n.title);
    else snprintf(out, size, "%s", kind_name(r->kind));
    return true;
}

int card_index(void) { return held.index; }
const note_t *card_note(void) { return &held.note; }
bool card_making(void) { return held.index >= 0 && held.print && held.print->making; }
bool card_waits(void) { return held.waits; }
void card_clear(void)
{
    if (held.film) flip_play_close();
    held.film = held.waits = held.fresh = false;
    if (held.print) held.print->making = 0;
    held.index = -1;
    held.ok = false;
    held.key++;
}
void card_free(void) { card_clear(); free(held.print); held.print = NULL; }

// ---------------------------------------------------------------------------
// Prints that were made before

// _dsimusic/drawer/prints/00 .. ff: 20 KB each and never more than 256 of
// them, to be deleted at any time. A name has two places, so that two pictures
// seldom drive each other out.
static const char *kept_path(int i)
{
    static char path[64];
    const uint32_t n = held.print->of.name;
    snprintf(path, sizeof(path), "%s_dsimusic/drawer/prints/%02x", card(), (unsigned)(i ? n >> 8 ^ n >> 20 : n ^ n >> 16) & 255);
    return path;
}

static bool kept_load(void)
{
    struct stat st;
    if (stat(held.path, &st)) return false;
    const made_of_t of = {FORM, notes_hash(held.path), st.st_size, st.st_mtime, st.st_ino};
    held.slot = -1;
    for (int i = 0; i < 2; i++)
    {
        held.print->of = of;
        const bool taken = store_load_spare(kept_path(i), held.print, sizeof(*held.print)) == sizeof(*held.print);
        if (taken && !memcmp(&held.print->of, &of, sizeof(of))) return true;
        // Its own older version gives way first, then an empty place.
        if (taken ? held.print->of.name == of.name : held.slot < 0) held.slot = i;
    }
    held.print->of = of;
    held.print->making = 0;
    return false;
}

static void kept_save(void)
{
    static bool refused;            // a card that is full or locked: once is enough
    static uint8_t turn;
    if (refused || !held.print->of.form) return;
    const char *path = kept_path(held.slot < 0 ? turn++ & 1 : held.slot);
    if (store_save_spare(path, held.print, sizeof(*held.print))) return;
    static const char *const parts[] = {"", "/drawer", "/drawer/prints"};
    for (int i = 0; i < 3; i++)
    {
        char dir[64];
        snprintf(dir, sizeof(dir), "%s_dsimusic%s", card(), parts[i]);
        mkdir(dir, 0777);
    }
    refused = !store_save_spare(path, held.print, sizeof(*held.print));
}

// ---------------------------------------------------------------------------

static uint16_t *seen(int y) { return held.print->px + (y + 5) * CARD_W + 5; }

// A print with a white border, wider below; nothing on it yet.
static void blank(void)
{
    uint16_t *px = held.print->px;
    for (int i = 0; i < CARD_W * CARD_H; i++) px[i] = RGB(255, 255, 255);
    for (int y = 0; y < SEEN_H; y++) for (int x = 0; x < SEEN_W; x++) seen(y)[x] = RGB(232, 232, 230);
    for (int i = 0; i < CARD_W; i++) px[i] = px[(CARD_H - 1) * CARD_W + i] = RGB(206, 208, 214);
    for (int i = 0; i < CARD_H; i++) px[i * CARD_W] = px[i * CARD_W + CARD_W - 1] = RGB(206, 208, 214);
}

static bool film_page(void) { return flip_play_frame(ms(), seen(0), CARD_W, SEEN_W, SEEN_H); }

// 1: on the print, 0: cannot be read, -1: later.
static int develop(void)
{
    uint16_t *small = malloc(SEEN_W * SEEN_H * 2);
    const char *dot = strrchr(held.path, '.');
    int done = 0;
    drawing_t p;
    if (!small) return 0;
    if (!strcasecmp(dot, ".jpg")) done = photo_thumb_idle(held.path, small, SEEN_W, SEEN_H);
    else if (drawing_read(held.path, &p, false))
    {
        const int cut = p.w * SEEN_H / SEEN_W < p.h ? p.w * SEEN_H / SEEN_W : p.h;  // the top of a long page
        shrink(p.px, p.w, cut, small, SEEN_W, SEEN_H, RGB(255, 255, 255));
        held.print->making = p.trail_bytes > 0;
        drawing_free(&p);
        done = 1;
    }
    if (done > 0) for (int y = 0; y < SEEN_H; y++) memcpy(seen(y), small + y * SEEN_W, SEEN_W * 2);
    free(small);
    return done;
}

bool card_tick(void)
{
    if (pico_usb_shut()) return false;
    if (held.waits)
    {
        const int done = develop();
        if (done < 0) return false;
        held.waits = false;
        held.ok = held.fresh = done;
        held.key++;
        return true;
    }
    // The picture is on the screen before it goes to the card.
    if (held.fresh) { held.fresh = false; kept_save(); return false; }
    if (!held.film || !film_page()) return false;
    held.page++;
    return true;
}

bool card_show(int index)
{
    if (index == held.index) return held.ok;
    card_clear();
    const note_rec_t *r = notes_at(index);
    if (!r) return false;
    if (!held.print && !(held.print = malloc(sizeof(*held.print)))) return false;
    memset(held.print, 0, sizeof(*held.print));
    held.index = index;
    memset(&held.note, 0, sizeof(held.note));
    notes_info(notes_name(r), &held.note);
    held.note.kind = r->kind;
    held.text[0] = 0;
    char *path = held.path;
    notes_path(r, path, sizeof(held.path));
    const char *dot = strrchr(path, '.');
    const bool png = dot && !strcasecmp(dot, ".png"), jpg = dot && !strcasecmp(dot, ".jpg"), txt = dot && !strcasecmp(dot, ".txt");
    if (r->kind == NOTE_STICKY)
    {
        uint16_t *note = malloc(STICKY_W * STICKY_H * 2);
        held.ok = note && sticky_read(path, held.note.color, note);
        if (held.ok)
            for (int y = 0; y < STICKY_H; y++) memcpy(held.print->px + (y + 11) * CARD_W + 4, note + y * STICKY_W, STICKY_W * 2);
        free(note);
    }
    else if (png || jpg || r->kind == NOTE_FLIP)
    {
        const bool still = png || jpg, kept = still && kept_load();
        held.ok = true;
        held.waits = still && !kept;
        if (!kept) blank();
        if (!still && (held.film = flip_play_open(path))) film_page();
    }
    else if (txt) held.ok = head_text(path, held.text, sizeof(held.text));
    else held.ok = true;
    // The words of a diary page are in a text file beside the picture.
    if (r->kind == NOTE_DIARY && dot)
    {
        static char words[sizeof(held.path)];
        snprintf(words, sizeof(words), "%.*s.txt", (int)(dot - path), path);
        head_text(words, held.text, sizeof(held.text));
    }
    held.key++;
    return held.ok;
}

void open_note(int index)
{
    const note_rec_t *r = notes_at(index);
    if (!r) return;
    if (pico_usb_shut()) { toast(TX("그 메모는 PC 연결을 끝내면 열려요", "It opens after the PC connection")); return; }
    static char path[NOTE_PATH + 16];
    notes_path(r, path, sizeof(path));
    go(kind_page(r->kind), path);
}

static void wrapped(int x, int y, int w, const char *t, uint16_t c, int rows)
{
    for (int i = 0; i < rows && *t; i++)
    {
        char line[160];
        while (*t == '\n') t++;
        int n = (int)strcspn(t, "\n");
        if (n > (int)sizeof(line) - 1) n = sizeof(line) - 1;
        while (n && ((uint8_t)t[n] & 0xc0) == 0x80) n--;
        memcpy(line, t, n);
        line[n] = 0;
        int mark = check_mark(line) ? 4 : 0;
        int fit = i == rows - 1 ? n : mark + utext_fit(FONT_12, line + mark, w - (mark ? 13 : 0));
        if (fit < n && line[fit] != ' ' && (uint8_t)line[fit] < 0x80)
        {
            int k = fit;
            while (k > 0 && line[k - 1] != ' ' && (uint8_t)line[k - 1] < 0x80) k--;
            if (k > 0 && fit - k < 14) fit = k;
        }
        line[fit] = 0;
        if (mark) draw_check(TOP, x, y + 1, check_mark(t), c, T->panel);
        label(TOP, x + (mark ? 13 : 0), y, w - (mark ? 13 : 0), line + mark, c, LEFT);
        y += 15;
        t += fit;
        while (*t == ' ') t++;
    }
}

// The print, with its date in the wide border.
static void print_draw(void)
{
    char date[48];
    if (held.print) pixels_draw(TOP, held.print->px, CARD_W, CARD_W, CARD_H, 16, 47);
    date_text(held.note.date, true, date, sizeof(date));
    if (held.note.kind != NOTE_STICKY) label(TOP, 16 + 5, 47 + 79, CARD_W - 10, date, RGB(96, 92, 90), CENTER);
}

void note_follow(const note_t *n)
{
    if (!*n->song) toast(TX("노래가 적혀 있지 않아요", "No song with this one"));
    else if (n->pin != PIN_PAGE && n->pin != PIN_PHOTO && n->pin != PIN_LIST) play_song(n);
    else if (app_show(n->song, n->at)) leave_drawer();
    else toast(TX("그 파일이 없어요", "The file is gone"));
}

void card_draw(const char *caption, char key, bool all)
{
    const bool turned = part(31, held.page);
    if (!part(30, hi(hs(hi(7, held.index), caption), held.key)) && !all)
    {
        if (turned && held.film) print_draw();
        return;
    }
    fill(TOP, 0, 38, 256, 154, T->bg);
    panel(TOP, 8, 40, 240, 146);
    const int x = 16, y = 47;
    const note_t *n = &held.note;
    if (held.index < 0) return;
    const bool sheet = n->kind == NOTE_TEXT || n->kind == NOTE_OTHER;
    char date[48], line[180];
    if (sheet || n->kind == NOTE_VOICE)
    {
        rect(TOP, x + 2, y + 2, CARD_W, CARD_H, blend(T->panel, T->text, 40));
        rect(TOP, x, y, CARD_W, CARD_H, blend(T->panel, T->text, 70));
        rect(TOP, x + 1, y + 1, CARD_W - 2, CARD_H - 2, T->panel);
        if (sheet)
        {
            for (int i = 1; i < 6; i++) rect(TOP, x + 1, y + 2 + i * 15, CARD_W - 2, 1, blend(T->panel, T->accent, 70));
            wrapped(x + 6, y + 3, CARD_W - 11, held.text, T->text, 6);
        }
        else
        {
            const sprite_t *p = &icons[IC_VOICE];
            sprite_draw(TOP, p, x + (CARD_W - p->w) / 2, y + 22, 0);
            for (int i = 0; i < 17; i++)
            {
                int h = 3 + (hi(held.key, i) >> 7) % 17;
                rect(TOP, x + 10 + i * 5, y + 66 - h / 2, 3, h, T->accent);
            }
        }
    }
    else
    {
        // A soft edge below the print, drawn once.
        uint16_t dim = blend(T->panel, T->text, 40);
        if (n->kind != NOTE_STICKY) rect(TOP, x + 2, y + 2, CARD_W, CARD_H, dim);
        else rect(TOP, x + 7, y + 14, STICKY_W - 12, STICKY_H - 1, dim);
        print_draw();
    }
    const int tx = x + CARD_W + 12, tw = 248 - 8 - tx;
    label16(TOP, tx, y + 1, tw, caption, T->accent_dark, LEFT);
    label(TOP, tx, y + 21, tw, kind_name(n->kind), T->sub, LEFT);
    if (sheet || n->kind == NOTE_STICKY || n->kind == NOTE_VOICE)
    {
        date_text(n->date, true, date, sizeof(date));
        label(TOP, tx, y + 40, tw, date, T->text, LEFT);
        if (n->date)
        {
            int yy, m, d, h, mi;
            notes_date(n->date, &yy, &m, &d, &h, &mi);
            snprintf(line, sizeof(line), "%d:%02d", h, mi);
            label(TOP, tx, y + 55, tw, line, T->text, LEFT);
        }
    }
    else if (*held.text) wrapped(tx, y + 38, tw, held.text, T->text, 4);
    // The song that was playing.
    rect(TOP, 16, 152, 224, 1, blend(T->panel, T->text, 60));
    const bool page = n->pin == PIN_PAGE, photo = n->pin == PIN_PHOTO, list = n->pin == PIN_LIST;
    sprite_draw(TOP, &icons[page || photo || list ? IC_PIN : IC_NOTE], 17, 163, T->accent);
    if (*n->title)
    {
        char say[24];
        snprintf(say, sizeof(say), "%c %s", key, page ? TX("펴기", "Open") : photo || list ? TX("보기", "See") : TX("듣기", "Play"));
        int w = utext_width(say) + 14;
        kit_button(TOP, 240 - w, 160, w, 17, true, say);
        snprintf(line, sizeof(line), *n->artist ? "%s · %s" : "%s", n->title, n->artist);
        label(TOP, 31, 156, 240 - w - 36, page ? TX("붙여 둔 책", "Stuck to the book") : photo ? TX("붙여 둔 사진", "Stuck to the picture") :
              list ? TX("붙여 둔 목록", "Stuck to the list") : TX("그때 듣던 노래", "Playing back then"), T->sub, LEFT);
        label(TOP, 31, 170, 240 - w - 36, line, T->text, LEFT);
    }
    else label(TOP, 31, 163, 200, TX("노래 없이 조용할 때", "A quiet moment, no music"), T->sub, LEFT);
}
