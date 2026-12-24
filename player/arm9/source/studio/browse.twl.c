// Everything in the drawer, newest first: by kind, by words, or the bin.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "list.h"
#include "cards.h"
#include "files.h"
#include "desk.h"
#include "wall.h"
#include "photo_page.h"

enum { ROWS = 6, KINDS = 7, B_KIND = 0, B_BIN = 7, B_OPEN = 10, B_PLAY, B_DROP, B_WALL };
static int kind = -1;
static char words[64];
static uint32_t day;                // days since the clock's start, 0 = any
static uint16_t *found;
static int scanned, was_count;
static uint32_t revision, turned_at;
static struct { int note; char text[90]; } names[ROWS + 2];
static void draw_row(int i, int x, int y, int w, bool on);
static uint32_t row_key(int i);
static list_t list = {.y = 48, .rows = ROWS, .row = draw_row, .key = row_key};

void browse_kind(int k) { kind = k; words[0] = 0; day = 0; list.cursor = list.top = 0; }
void browse_find(const char *t) { browse_kind(-1); clip_text(words, sizeof(words), t); }
void browse_day(int y, int m, int d) { browse_kind(-1); day = notes_minutes(y, m, d, 0, 0) / 1440; }

static const char *name_of(int note)
{
    for (int i = 0; i < ROWS + 2; i++) if (names[i].note == note) return names[i].text;
    return NULL;
}

static bool contains(const char *text, const char *what)
{
    size_t n = strlen(what);
    for (; *text; text++) if (!strncasecmp(text, what, n)) return true;
    return false;
}

static bool match(const note_rec_t *r)
{
    const bool bin = r->flags & NOTE_TRASHED;
    if (bin != (kind == -2)) return false;
    if (kind >= 0 && r->kind != kind && !(kind == NOTE_TEXT && r->kind == NOTE_STICKY)) return false;
    if (day && r->date / 1440 != day) return false;
    if (!*words) return true;
    static note_t n;
    if (notes_info(notes_name(r), &n) && (contains(n.title, words) || contains(n.artist, words))) return true;
    static char path[NOTE_PATH + 16];
    notes_path(r, path, sizeof(path));
    char *dot = strrchr(path, '.');
    if (!dot || (strcasecmp(dot, ".txt") && r->kind != NOTE_DIARY)) return false;
    strcpy(dot, ".txt");
    size_t size;
    text_form_t form;
    char *t = text_read(path, &size, &form);
    bool hit = t && contains(t, words);
    free(t);
    return hit;
}

static void restart(void)
{
    scanned = list.count = 0;
    was_count = notes_count();
    for (int i = 0; i < ROWS + 2; i++) names[i].note = -1;
    revision++;
}

static bool page_open(const char *arg)
{
    if (!found) found = malloc(NOTES_MAX * sizeof(*found));
    if (!found) return false;
    card_clear();
    restart();
    return true;
}

static void page_close(void) { free(found); found = NULL; card_free(); floor_free(); }

static uint32_t row_key(int i)
{
    const char *t = name_of(found[i]);
    return hs(hi(found[i] + 9, revision), t ? t : "?");
}

static void draw_row(int i, int x, int y, int w, bool on)
{
    const note_rec_t *r = notes_at(found[i]);
    if (!r) return;
    uint16_t ink = on ? T->sel_text : T->text;
    // A small coloured tab tells the kinds apart.
    static const uint8_t tab[] = {10, 6, 4, 9, 12, 5, 7, 2};
    uint16_t c = r->kind == NOTE_STICKY ? note_colors[r->color % 5] : palette16[tab[r->kind % NOTE_KINDS]];
    rect(BOT, x, y, 9, 12, blend(c, RGB(0, 0, 0), 60));
    rect(BOT, x + 1, y + 1, 7, 10, c);
    char date[24] = "";
    if (r->date)
    {
        int yy, m, d, h, mi, ty, tm, td, th, tmi, ts;
        notes_date(r->date, &yy, &m, &d, &h, &mi);
        clock_now(&ty, &tm, &td, &th, &tmi, &ts);
        if (ty == yy && tm == m && td == d) snprintf(date, sizeof(date), "%d:%02d", h, mi);
        else if (ty == yy) snprintf(date, sizeof(date), "%d.%d", m, d);
        else snprintf(date, sizeof(date), "%d.%d.%d", yy, m, d);
    }
    int dw = utext_width(date);
    label(BOT, x + w - dw, y, dw, date, on ? ink : T->sub, LEFT);
    const char *t = name_of(found[i]);
    label(BOT, x + 16, y, w - dw - 24, t ? t : kind_name(r->kind), t ? ink : T->sub, LEFT);
}

// The place a note belongs to, besides a song.
static const char *place_label(const note_rec_t *r)
{
    switch (r && !(r->flags & NOTE_TRASHED) ? r->pin : PIN_NONE)
    {
    case PIN_PAGE: return TX("그 쪽 펴기", "Open page");
    case PIN_PHOTO: return TX("사진 보기", "See picture");
    case PIN_LIST: return TX("목록 보기", "See list");
    default: return NULL;
    }
}

static bool wall_kind(const note_rec_t *r)
{
    return r && !(r->flags & NOTE_TRASHED) && (r->kind == NOTE_PAINT || r->kind == NOTE_PHOTO || r->kind == NOTE_DIARY);
}

// Behind the player, cut to the shape of the screen; again: down.
static void hang(const note_rec_t *r)
{
    static char path[NOTE_PATH + 16];
    notes_path(r, path, sizeof(path));
    const uint32_t what = hs(3, path);
    if (wall_is(what)) { wall_off(); toast(TX("테마의 배경으로 돌렸어요", "Back to the theme's own")); return; }
    const char *dot = strrchr(path, '.');
    uint16_t *px = malloc(256 * 192 * 2);
    bool ok = false;
    drawing_t p;
    if (px && dot && !strcasecmp(dot, ".jpg")) ok = photo_thumb(path, px, 256, 192);
    else if (px && drawing_read(path, &p, false))
    {
        const int w = p.h * 4 / 3 < p.w ? p.h * 4 / 3 : p.w, h = p.w * 3 / 4 < p.h ? p.w * 3 / 4 : p.h;
        // The upper part of a long sheet, else the middle.
        const uint16_t *from = p.px + (p.h > p.w ? 0 : (p.h - h) / 2 * p.w) + (p.w - w) / 2;
        uint16_t *cut = w == p.w ? NULL : malloc(w * h * 2);
        if (cut) for (int y = 0; y < h; y++) memcpy(cut + y * w, from + y * p.w, w * 2);
        if (cut || w == p.w) { shrink(cut ? cut : from, w, h, px, 256, 192, RGB(255, 255, 255)); ok = true; }
        free(cut);
        drawing_free(&p);
    }
    if (ok) ok = wall_set(px, what);
    free(px);
    if (ok) toast(TX("배경으로 걸었어요", "Behind the player now"));
    else save_failed_notice();
}

static void draw(bool all)
{
    static const char *const ko[KINDS] = {"모두", "글", "그림", "일기", "영상", "소리", "사진"};
    static const char *const en[KINDS] = {"All", "Text", "Art", "Diary", "Flip", "Voice", "Photo"};
    static const int8_t kinds[KINDS] = {-1, NOTE_TEXT, NOTE_PAINT, NOTE_DIARY, NOTE_FLIP, NOTE_VOICE, NOTE_PHOTO};
    char head[96];
    if (kind == -2) snprintf(head, sizeof(head), "%s", TX("휴지통", "The bin"));
    else if (*words) snprintf(head, sizeof(head), TX("‘%s’ 찾기", "Find \"%s\""), words);
    else if (day) date_text(day * 1440, false, head, sizeof(head));
    else snprintf(head, sizeof(head), "%s", TX("서랍에 든 것", "In the drawer"));
    char right[32];
    snprintf(right, sizeof(right), scanned < notes_count() || !notes_ready() ? TX("찾는 중 %d", "Looking %d") : TX("%d장", "%d"), list.count);
    heading(head, right);
    title(kind == -2 ? TX("휴지통", "Bin") : TX("꺼내 보기", "Browse"));
    if (all) floor_draw();
    for (int i = 0; i < KINDS; i++) btn(i, 4 + 31 * i, 25, 30, 18, kind == kinds[i] && !day, language_en ? en[i] : ko[i]);
    btn_icon(B_BIN, 222, 25, 30, 18, kind == -2, NULL, IC_TRASH);
    list_draw(&list, all, scanned < notes_count() || !notes_ready() ? TX("찾는 중", "Looking") : kind == -2 ?
              TX("휴지통이 비어 있어요", "The bin is empty") : TX("여기에는 아직 없어요", "Nothing here yet"));
    const note_rec_t *r = list.count ? notes_at(found[list.cursor]) : NULL;
    action(kind != -2 && r && card_index() == found[list.cursor] && card_making() ? TX("그린 과정", "Replay") : "");
    const bool four = kind != -2 && wall_kind(r);
    if (kind == -2)
    {
        btn(B_OPEN, 6, 171, 119, 18, false, TX("되살리기", "Put back"));
        btn(B_DROP, 131, 171, 119, 18, false, TX("완전히 지우기", "Delete for good"));
    }
    else
    {
        const char *place = place_label(r);
        if (!place) place = TX("노래 듣기", "Play song");
        if (four)
        {
            static char path[NOTE_PATH + 16];
            notes_path(r, path, sizeof(path));
            const bool up = wall_is(hs(3, path));
            btn(B_OPEN, 6, 171, 50, 18, false, TX("열기", "Open"));
            btn(B_PLAY, 60, 171, 66, 18, false, place);
            btn(B_WALL, 130, 171, 66, 18, up, up ? TX("배경 떼기", "Take off") : TX("배경으로", "Backdrop"));
            btn(B_DROP, 200, 171, 50, 18, false, TX("버리기", "Bin it"));
        }
        else
        {
            btn(B_OPEN, 6, 171, 78, 18, false, TX("열기", "Open"));
            btn(B_PLAY, 89, 171, 78, 18, false, place);
            btn(B_DROP, 172, 171, 78, 18, false, TX("버리기", "Bin it"));
        }
    }
    // The row changes with the kind of what is chosen, and in the bin.
    static uint8_t was;
    const uint8_t row = kind == -2 ? 2 : four;
    if (was != row && !all) redraw_all();
    was = row;
    if (r && card_index() == found[list.cursor])
    {
        char date[40];
        date_text(r->date, false, date, sizeof(date));
        card_draw(date, 'X', all);
    }
    else if (!r && part(28, revision))
    {
        fill(TOP, 0, 38, 256, 154, T->bg);
        panel(TOP, 8, 40, 240, 146);
    }
}

static void gone(int choice)
{
    if (choice != 0 || !list.count) return;
    const note_rec_t *r = notes_at(found[list.cursor]);
    char file[NOTE_PATH];
    snprintf(file, sizeof(file), "%s", notes_name(r));
    card_clear();
    bool ok = kind == -2 ? notes_erase(file) : notes_trash(file, clock_minutes());
    if (!ok) save_failed_notice();
    else toast(kind == -2 ? TX("지웠어요", "Deleted") : TX("휴지통에 넣었어요", "Moved to the bin"));
    int at = list.cursor;
    restart();
    list.cursor = at;
}

static void chosen(int id)
{
    if (!list.count) return;
    const note_rec_t *r = notes_at(found[list.cursor]);
    if (!r) return;
    if (id == B_OPEN && kind == -2)
    {
        char file[NOTE_PATH];
        snprintf(file, sizeof(file), "%s", notes_name(r));
        card_clear();
        if (notes_restore(file)) toast(TX("제자리에 돌려놓았어요", "Back in its place"));
        else save_failed_notice();
        restart();
    }
    else if (id == B_OPEN) open_note(found[list.cursor]);
    else if (id == B_WALL) hang(r);
    else if (id == B_PLAY)
    {
        static note_t n;
        if (!notes_info(notes_name(r), &n)) n.song[0] = 0;
        note_follow(&n);
    }
    else if (id == B_DROP)
    {
        if (kind != -2) { gone(0); return; }        // it can be taken back
        static const char *items[2];
        items[0] = TX("지우기", "Delete");
        items[1] = TX("그만두기", "Keep");
        ask(TX("되돌릴 수 없어요", "This cannot be undone"), items, 2, gone);
    }
}

static void event(int id)
{
    static const int8_t kinds[KINDS] = {-1, NOTE_TEXT, NOTE_PAINT, NOTE_DIARY, NOTE_FLIP, NOTE_VOICE, NOTE_PHOTO};
    if (id >= 0 && id < KINDS) { browse_kind(kinds[id]); card_clear(); restart(); }
    else if (id == EV_ACTION)
    {
        static char path[NOTE_PATH + 16];
        const note_rec_t *r = list.count ? notes_at(found[list.cursor]) : NULL;
        if (!r || !card_making()) return;
        notes_path(r, path, sizeof(path));
        go(STUDIO_REPLAY, path);
    }
    else if (id == B_BIN) { browse_kind(-2); card_clear(); restart(); }
    else chosen(id);
}

static bool input(const pad_t *p)
{
    if (p->down & KEY_X) { chosen(B_PLAY); return true; }
    if (p->down & KEY_Y) { chosen(B_DROP); return true; }
    int r = list_input(&list, p);
    if (r >= 0) chosen(B_OPEN);
    return r != -1;
}

static bool tick(void)
{
    bool dirty = false;
    if (notes_count() != was_count) { int at = list.cursor; restart(); list.cursor = at; dirty = true; }
    if (scanned < notes_count())
    {
        // Without words this only looks at the list; with words at files.
        for (int n = *words ? 1 : 200; n && scanned < notes_count(); n--, scanned++)
            if (match(notes_at(scanned))) found[list.count++] = scanned;
        if (scanned == notes_count() && list.cursor >= list.count) list_at(&list, list.cursor);
        return true;
    }
    if (!list.count || list.touch) return dirty;
    for (int i = 0; i < ROWS && list.top + i < list.count; i++)
    {
        int note = found[list.top + i];
        if (name_of(note)) continue;
        static int slot;
        // Not one of the rows on screen.
        for (int k = 0; k < ROWS + 2; k++, slot++)
        {
            bool used = false;
            for (int j = 0; j < ROWS && list.top + j < list.count; j++) used |= names[slot % (ROWS + 2)].note == found[list.top + j];
            if (!used) break;
        }
        const int s = slot++ % (ROWS + 2);
        note_label(notes_at(note), names[s].text, sizeof(names[s].text));
        names[s].note = note;
        return true;
    }
    if (card_index() != found[list.cursor]) { card_show(found[list.cursor]); turned_at = ms(); return true; }
    // A picture is only made once the cursor rests.
    return (!(card_waits() && ms() - turned_at < 150) && card_tick()) || dirty;
}

const page_t page_browse = {.ko = "꺼내 보기", .en = "Browse", .open = page_open, .close = page_close, .draw = draw, .event = event,
                            .input = input, .tick = tick};
