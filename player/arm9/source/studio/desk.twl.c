// The desk page: the row of tools, the month sheet with what the drawer holds
// on each day, the to-dos (Drawer/Todo.txt) and days to wait for or count
// from (Drawer/Days.txt). Both files are plain text for any PC.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <nds.h>
#include "cards.h"
#include "desk_tools.h"
#include "files.h"
#include "../pc_sound.h"
#include "../storage.h"

static const tool_t *const tools[TOOLS] = {&tool_days, &tool_timer, &tool_watch, &tool_calc, &tool_alarm};
static const char *const names[2][TOOLS] = {{"달력", "타이머", "초시계", "계산기", "알람"}, {"Days", "Timer", "Watch", "Calc", "Alarm"}};
static uint8_t tool;                // stays as it was left

// ---------------------------------------------------------------------------
// The two lists

enum { TODO, DDAY, LISTS };
static const char *const files[LISTS] = {"Todo.txt", "Days.txt"};
static struct { lines_t l; text_form_t form; bool dirty, locked; uint32_t at; } *list;

static void list_free(void)
{
    if (list) for (int i = 0; i < LISTS; i++) free(list[i].l.text);
    free(list);
    list = NULL;
}

static bool list_load(int32_t today)
{
    char path[128];
    if (list) return true;
    if (!(list = calloc(LISTS, sizeof(*list)))) return false;
    for (int i = 0; i < LISTS; i++)
    {
        size_t n = 0;
        full_path(files[i], path, sizeof(path));
        const bool away = pico_usb_shut();      // the card is the PC's cartridge now: from memory, to read only
        if (!away) store_recover(path);
        char *room = big_alloc(LIST_BYTES + 1), *t = room ? text_read(path, &n, &list[i].form) : NULL;
        if (!room) { list_free(); return false; }
        list[i].locked = away;
        if (t && n <= LIST_BYTES) memcpy(room, t, n);
        else
        {
            // A file that cannot be read is shown as empty and never written.
            if (!away) list[i].locked = file_there(path);
            n = 0;
        }
        free(t);
        lines_open(&list[i].l, room, LIST_BYTES + 1, n, i == TODO ? LIST_TODO : LIST_DAYS, today);
        pump();
    }
    return true;
}

static bool list_save(void)
{
    char path[128];
    if (list) for (int i = 0; i < LISTS; i++)
    {
        if (!list[i].dirty) continue;
        full_path("", path, sizeof(path));
        path[strlen(path) - 1] = 0;
        mkdir(path, 0777);
        full_path(files[i], path, sizeof(path));
        const bool none = !list[i].l.len;       // a file is never cut to nothing
        if (!text_write(path, none ? "\n" : list[i].l.text, none ? 1 : list[i].l.len, &list[i].form)) return save_failed_notice();
        list[i].dirty = false;
    }
    return true;
}

static bool writable(int i)
{
    if (!list[i].locked) return true;
    toast(pico_usb_shut() ? pico_usb_closed(STUDIO_MEMO) : TX("파일을 읽을 수 없어요", "Cannot read the file"));
    return false;
}

static void wrote(int i)
{
    list[i].dirty = true;
    list[i].at = ms();
    redraw_all();
}

// ---------------------------------------------------------------------------
// The month

enum { SHEET_X = 8, SHEET_Y = 19, SHEET_W = 240, SHEET_H = 169, GRID_X = 13, GRID_Y = 59, CELL = 22 };
enum { B_TAB = 0, B_TAB_END = 3, B_PREV = 10, B_NEXT, B_OPEN, B_TODO, B_NONE, B_READ, B_DAY = 20 };
enum { TAB_TODO, TAB_DDAY, TAB_DATE };

static int32_t today = NO_DAY, cursor;
static int year, month;             // on the sheet
static uint8_t kinds[32], due[32];  // of each day: note kinds, 1 = to-do, 2 = D-day
static int tab, row = -1, top[LISTS];
static bool shown_cursor;
static char *code_text;             // shown as a QR code
static int code_count;
static enum { PICK_NOT, PICK_MOVE, PICK_NEW } pick;    // a day for entry `row`, or for a new D-day
static int pick_tab, pick_row;
static char pick_name[256];
static int notes_seen;
static bool notes_done;

static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static int first_cell(void) { return desk_weekday(desk_day(year, month, 1)); }
static int weeks(void) { return (first_cell() + desk_month_days(year, month) + 6) / 7; }
static int pitch(void) { return weeks() > 5 ? 21 : 25; }

static void survey(void)
{
    memset(kinds, 0, sizeof(kinds));
    memset(due, 0, sizeof(due));
    const int32_t first = desk_day(year, month, 1), end = first + desk_month_days(year, month);
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        if (!r->date || r->flags & NOTE_TRASHED) continue;
        const int32_t day = r->date / 1440;
        if (day >= first && day < end) kinds[day - first + 1] |= 1 << r->kind;
    }
    line_entry_t e;
    for (int k = 0; k < LISTS; k++)
        for (int i = 0; lines_get(&list[k].l, i, &e); i++)
        {
            if (e.done || e.day == NO_DAY) continue;
            int32_t day = e.day;
            if (e.yearly)           // the one in the month on the sheet
            {
                int y, m, d;
                desk_date(day, &y, &m, &d);
                if (m != month) continue;
                if (d > desk_month_days(year, m)) d = desk_month_days(year, m);
                day = desk_day(year, month, d);
            }
            if (day >= first && day < end) due[day - first + 1] |= 1 << k;
        }
    notes_seen = notes_count();
    notes_done = notes_ready();
}

static void show_day(int32_t day)
{
    const int32_t first = desk_day(1950, 1, 1), last = desk_day(2150, 12, 31);
    cursor = day < first ? first : day > last ? last : day;
    int y, m, d;
    desk_date(cursor, &y, &m, &d);
    if (y == year && m == month) return;
    year = y; month = m;
    survey();
    redraw_all();
}

static void turn_month(int by)
{
    int y, m, d;
    desk_date(cursor, &y, &m, &d);
    m += by;
    if (m < 1) { m = 12; y--; }
    if (m > 12) { m = 1; y++; }
    if (d > desk_month_days(y, m)) d = desk_month_days(y, m);
    show_day(desk_day(y, m, d));
}

static uint16_t day_ink(int32_t day)
{
    int y, m, d, w = desk_weekday(day);
    desk_date(day, &y, &m, &d);
    if (!w || desk_holiday(y, m, d, false)) return desk_day_inks()[0];
    return w == 6 ? desk_day_inks()[1] : T->text;
}

static void one_day(int d, bool on)
{
    static const uint8_t tabs[] = {6, 5, 4, 8, 12, 10, 7, 2};     // palette16 by kind
    const int cell = first_cell() + d - 1, h = pitch(), x = GRID_X + cell % 7 * CELL, y = GRID_Y + cell / 7 * h;
    const int32_t day = desk_day(year, month, d);
    char t[4];
    rect(TOP, x, y, CELL, h, T->panel);
    if (day == today) rrect(TOP, x + 2, y + 2, CELL - 4, 15, T->accent);
    if (on)
    {
        const uint16_t c = T->accent;
        rect(TOP, x + 1, y, CELL - 2, 1, c); rect(TOP, x + 1, y + h - 1, CELL - 2, 1, c);
        rect(TOP, x, y + 1, 1, h - 2, c); rect(TOP, x + CELL - 1, y + 1, 1, h - 2, c);
    }
    snprintf(t, sizeof(t), "%d", d);
    label(TOP, x, y + 3, CELL, t, day == today ? T->on_accent : day_ink(day), CENTER);
    if (due[d])         // a corner folded over
        for (int i = 0; i < 4; i++) rect(TOP, x + CELL - 6 + i, y + 2 + i, 4 - i, 1, due[d] & 2 ? RGB(232, 84, 140) : T->accent_dark);
    int n = 0, at;
    for (int k = 0; k < NOTE_KINDS; k++) n += kinds[d] >> k & 1;
    if (n > 3) n = 3;
    at = x + CELL / 2 - (n * 5 - 1) / 2;
    for (int k = 0; k < NOTE_KINDS && n; k++)
        if (kinds[d] >> k & 1) { rect(TOP, at, y + 17, 4, 2, palette16[tabs[k]]); at += 5; n--; }
}

static void day_words(char *out, size_t size)
{
    // What day it is, and what the drawer holds from it.
    static const char *const ko[] = {"일", "월", "화", "수", "목", "금", "토"}, *const en[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const uint8_t group[NOTE_KINDS] = {0, 0, 1, 2, 3, 4, 5, 0};
    static const char *const kinds_ko[] = {"메모", "그림", "일기", "영상", "소리", "사진"}, *const kinds_en[] = {"Notes", "Art", "Diary", "Flip", "Voice", "Photo"};
    int y, m, d, count[6] = {0};
    desk_date(cursor, &y, &m, &d);
    const char *off = desk_holiday(y, m, d, language_en);
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        if (r->date && !(r->flags & NOTE_TRASHED) && (int32_t)(r->date / 1440) == cursor) count[group[r->kind % NOTE_KINDS]]++;
    }
    size_t n = 0;
    *out = 0;
    if (off) n = snprintf(out, size, "%s", off);
    for (int i = 0; i < 6; i++)
    {
        if (!count[i]) continue;
        char part[24];
        snprintf(part, sizeof(part), "%s%s %d", n ? " · " : "", language_en ? kinds_en[i] : kinds_ko[i], count[i]);
        if (n + strlen(part) >= size) break;
        strcpy(out + n, part);
        if (utext_width(out) > 142) { out[n] = 0; break; }
        n += strlen(part);
    }
    if (n) return;
    if (language_en) snprintf(out, size, "%s %d", en[desk_weekday(cursor)], d);
    else snprintf(out, size, "%d일 %s요일", d, ko[desk_weekday(cursor)]);
}

static void entry_text(const line_entry_t *e, char *out, size_t size)
{
    size_t n = e->len;
    if (n > size - 1) for (n = size - 1; n && ((uint8_t)e->text[n] & 0xc0) == 0x80; ) n--;
    memcpy(out, e->text, n);
    out[n] = 0;
}

static int nearest(int which)       // what is due today, else late, else next
{
    int best = -1;
    int32_t least = INT32_MAX;
    line_entry_t e;
    for (int i = 0; lines_get(&list[which].l, i, &e); i++)
    {
        if (e.day == NO_DAY || e.done || (which == DDAY && e.day < today)) continue;
        const int32_t far = e.day >= today ? (e.day - today) * 1000 : today - e.day;
        if (far < least) { best = i; least = far; }
    }
    return best;
}

static void date_short(int32_t day, char *out, size_t size)
{
    int y, m, d, ty, tm, td;
    if (day == today) { snprintf(out, size, "%s", TX("오늘", "Today")); return; }
    if (day == today + 1) { snprintf(out, size, "%s", TX("내일", "Tomorrow")); return; }
    desk_date(day, &y, &m, &d);
    desk_date(today, &ty, &tm, &td);
    if (y == ty) snprintf(out, size, "%d.%d", m, d);
    else snprintf(out, size, "%d.%d.%d", y % 100, m, d);
}

static void side(bool all, bool set)
{
    // The clock, and two notes at most below it.
    static char was[12];
    static const seg_t face = {12, 23, 3, 3};
    int y, m, d, h, mi, s;
    clock_now(&y, &m, &d, &h, &mi, &s);
    char t[8];
    snprintf(t, sizeof(t), set ? "%2d%c%02d" : "--:--", h, ms() / 500 & 1 && set ? ';' : ':', mi);
    seg_update(&face, 175, 47, t, T->text, was, all);
    if (!part(3, today + (int32_t)hs(1, set ? "" : "?"))) return;
    if (!set) { desk_note(175, 88, 0, TX("시계 맞추기", "Set the clock"), NULL); return; }
    char name[96], big[16];
    line_entry_t e;
    int i = nearest(DDAY), at = 82;
    if (i >= 0)
    {
        lines_get(&list[DDAY].l, i, &e);
        entry_text(&e, name, sizeof(name));
        desk_until(e.day, today, big, sizeof(big));
        desk_note(173, at, 1, name, big);
        at += 53;
    }
    i = nearest(TODO);
    if (i >= 0)
    {
        lines_get(&list[TODO].l, i, &e);
        entry_text(&e, name, sizeof(name));
        date_short(e.day, big, sizeof(big));
        desk_note(175, at, 0, name, big);
        at += 53;
    }
    if (at > 82) return;
    // Nothing of one's own: the next public holiday.
    for (int32_t day = today; day < today + 366; day++)
    {
        desk_date(day, &y, &m, &d);
        const char *off = desk_holiday(y, m, d, language_en);
        if (!off || !desk_weekday(day)) continue;
        desk_until(day, today, big, sizeof(big));
        desk_note(173, at, 2, off, big);
        break;
    }
}

static void draw_sheet(bool all, bool set)
{
    static const char *const ko[] = {"일", "월", "화", "수", "목", "금", "토"}, *const en[] = {"S", "M", "T", "W", "T", "F", "S"};
    static int drawn;
    static bool drawn_on;
    int y, m, d;
    char t[64];
    desk_date(cursor, &y, &m, &d);
    const bool on = shown_cursor;
    if (part(0, hi(hi(year, month), today)))
    {
        // Two sheets below, the page on top, held by two rings.
        panel(TOP, SHEET_X, SHEET_Y, SHEET_W, SHEET_H);
        rect(TOP, SHEET_X + 3, SHEET_Y + SHEET_H, SHEET_W - 6, 1, blend(T->line, T->text, 60));
        rect(TOP, SHEET_X + 2, SHEET_Y + SHEET_H - 3, SHEET_W - 4, 1, T->line);
        for (int i = 0; i < 7; i++) label(TOP, GRID_X + i * CELL, 43, CELL, language_en ? en[i] : ko[i], !i ? desk_day_inks()[0] : i == 6 ? desk_day_inks()[1] : T->sub, CENTER);
        for (int i = 1; i <= desk_month_days(year, month); i++) one_day(i, on && i == d);
        drawn = d;
        drawn_on = on;
    }
    else if (drawn != d || drawn_on != on)
    {
        one_day(drawn, false);
        if (on) one_day(d, true);
        drawn = d;
        drawn_on = on;
    }
    side(all, set);
    const char *said = saying();
    if (said) snprintf(t, sizeof(t), "%s", said);
    else day_words(t, sizeof(t));
    if (!part(2, hs(hi(hi(year, month), 3), t))) return;
    rrect(TOP, SHEET_X + 2, SHEET_Y + 2, SHEET_W - 4, 19, T->accent);
    rect(TOP, SHEET_X + 2, SHEET_Y + 12, SHEET_W - 4, 9, T->accent);
    rect(TOP, SHEET_X + 2, SHEET_Y + 21, SHEET_W - 4, 1, T->accent_dark);
    int w = utext_width(t);
    if (w > 150) w = 150;
    label(TOP, 238 - w, SHEET_Y + 5, w, t, T->on_accent, RIGHT);
    if (language_en) snprintf(t, sizeof(t), "%s %d", months[month - 1], year);
    else snprintf(t, sizeof(t), "%d년 %d월", year, month);
    label(TOP, 17, SHEET_Y + 5, 216 - w, t, T->on_accent, LEFT);
}

// ---------------------------------------------------------------------------
// The lists on the lower screen

enum { PANEL_Y = 47, PANEL_H = 97, ROW_H = 24, ROWS = 4 };
static struct { bool on, drag; int y0, top0; } hand;

static lines_t *lines(void) { return &list[tab == TAB_DDAY ? DDAY : TODO].l; }

static void bounds(void)
{
    if (tab > TAB_DDAY) return;
    const int n = lines()->count;
    if (row >= n) row = n - 1;
    if (row >= 0 && row < top[tab]) top[tab] = row;
    if (row >= top[tab] + ROWS) top[tab] = row - ROWS + 1;
    if (top[tab] > n - ROWS) top[tab] = n - ROWS;
    if (top[tab] < 0) top[tab] = 0;
}

static void draw_row(int i)
{
    const int at = top[tab] + i, y = PANEL_Y + i * ROW_H;
    const bool on = at == row;
    line_entry_t e;
    if (!lines_get(lines(), at, &e))
    {
        if (!part(4 + i, hi(hi(5, tab), lines()->count))) return;
        rect(BOT, 8, y + 1, 234, ROW_H - 1, T->panel);
        return;
    }
    char t[256], date[16] = "", tag[16];
    entry_text(&e, t, sizeof(t));
    if (e.day != NO_DAY) date_short(e.day, date, sizeof(date));
    if (!part(4 + i, hs(hs(hi(hi(hi(hi(6, tab), on), e.done), e.day), t), date))) return;
    rect(BOT, 8, y + 1, 234, ROW_H - 1, T->panel);
    if (on) rrect(BOT, 8, y + 2, 234, ROW_H - 3, blend(T->panel, T->accent, 62));
    if (i < ROWS - 1) rect(BOT, 12, y + ROW_H, 226, 1, T->line);
    const uint16_t ink = T->text, pale = on ? T->text : T->sub;
    int x = 36;
    if (tab == TAB_TODO)
    {
        rrect(BOT, 14, y + 5, 15, 15, blend(T->sub, T->text, on ? 200 : 90));
        rrect(BOT, 15, y + 6, 13, 13, T->panel);
        if (e.done) sprite_draw(BOT, &desk_check, 15, y + 5, 0);
    }
    else
    {
        desk_until(e.day, today, tag, sizeof(tag));
        const bool near = e.day >= today && e.day < today + 7;
        rrect(BOT, 12, y + 4, 46, 17, near ? RGB(214, 40, 72) : T->accent);
        label(BOT, 12, y + 7, 46, tag, near ? 0xffff : T->on_accent, CENTER);
        x = 65;
    }
    int w = *date ? utext_width(date) : 0;
    label(BOT, 220 - w, y + 7, w, date, tab == TAB_TODO && !e.done && e.day != NO_DAY && e.day < today && !on ? desk_day_inks()[0] : pale, LEFT);
    sprite_draw(BOT, &desk_pencil, 227, y + 7, pale);
    w = 214 - w - x;
    label(BOT, x, y + 7, w, t, e.done ? pale : ink, LEFT);
    if (e.done)
    {
        int long_ = utext_width(t);
        rect(BOT, x - 2, y + 13, (long_ < w ? long_ : w) + 4, 1, pale);
    }
}

static void draw_list(bool all)
{
    if (all) panel(BOT, 6, PANEL_Y - 1, 244, PANEL_H + 1);
    bounds();
    for (int i = 0; i < ROWS; i++) draw_row(i);
    if (!lines()->count && part(8, tab))
        label(BOT, 8, PANEL_Y + 42, 240, tab == TAB_TODO ? TX("할 일이 없어요", "Nothing to do") : TX("기다리는 날이 없어요", "No days yet"), T->sub, CENTER);
    const int n = lines()->count, h = PANEL_H - 6, th = n > ROWS ? h * ROWS / n < 12 ? 12 : h * ROWS / n : 0;
    const int ty = th ? PANEL_Y + 2 + (h - th) * top[tab] / (n - ROWS) : 0;
    if (part(9, ty * 256 + th))
    {
        rect(BOT, 243, PANEL_Y + 2, 5, h, T->panel);
        if (th) rrect(BOT, 243, ty, 5, th, T->scroll);
    }
}

static void draw_dates(bool all)
{
    // The same month to touch.
    enum { X = 11, Y = 48, W = 23, H = 15 };
    const int tall = pick ? 138 : PANEL_H;      // no tools below while a day is picked
    if (all) panel(BOT, 6, PANEL_Y - 1, 168, tall + 1);
    int y, m, d;
    desk_date(cursor, &y, &m, &d);
    const int first = first_cell(), rows = weeks(), h = pick ? (rows > 5 ? 22 : 26) : rows > 5 ? 16 : 19, y0 = PANEL_Y + (tall - rows * h) / 2;
    const bool redo = part(10, hi(hi(hi(year, month), d), today));
    for (int i = 1; i <= desk_month_days(year, month); i++)
    {
        const int cell = first + i - 1, x = X + cell % 7 * W, cy = y0 + cell / 7 * h;
        const int32_t day = desk_day(year, month, i);
        zone(B_DAY + i, x, cy, W, h);
        if (!redo) continue;
        char t[4];
        snprintf(t, sizeof(t), "%d", i);
        rect(BOT, x, cy, W, h, T->panel);
        if (i == d) rrect(BOT, x + 1, cy + (h - 16) / 2, W - 2, 15, T->accent);
        label(BOT, x, cy + (h - 14) / 2, W, t, i == d ? T->on_accent : day_ink(day), CENTER);
        if (day == today && i != d) rect(BOT, x + 5, cy + (h - 16) / 2 + 14, W - 10, 1, T->accent);
        if (kinds[i] | due[i]) rect(BOT, x + W - 5, cy + (h - 16) / 2 + 1, 2, 2, i == d ? T->on_accent : T->accent);
    }
    btn(B_PREV, 180, 46, 22, 20, false, "◀");
    btn(B_NEXT, 228, 46, 22, 20, false, "▶");
    char t[40];
    if (language_en) snprintf(t, sizeof(t), "%.3s", months[month - 1]);
    else snprintf(t, sizeof(t), "%d월", month);
    if (part(11, hs(1, t))) { fill(BOT, 203, 46, 24, 20, T->bg); label(BOT, 203, 50, 24, t, T->text, CENTER); }
    int held = 0;
    for (int i = 0; i < notes_count(); i++)
        held += notes_at(i)->date && !(notes_at(i)->flags & NOTE_TRASHED) && (int32_t)(notes_at(i)->date / 1440) == cursor;
    const char *off = desk_holiday(y, m, d, language_en);
    if (held) snprintf(t, sizeof(t), held == 1 ? TX("1장 있어요", "1 note") : TX("%d장 있어요", "%d notes"), held);
    else snprintf(t, sizeof(t), "%s", off ? off : "");
    char date[24];
    date_text(cursor * 1440u + 1, false, date, sizeof(date));
    if (!language_en) snprintf(date, sizeof(date), "%d일 %.3s요일", d, &"일월화수목금토"[3 * desk_weekday(cursor)]);   // the month is right above
    if (part(12, hs(hs(2, date), t)))
    {
        fill(BOT, 178, 69, 74, 28, T->bg);
        label(BOT, 178, 70, 74, date, T->text, CENTER);
        label(BOT, 178, 84, 74, t, T->sub, CENTER);
    }
    if (pick)
    {
        if (pick_tab == TAB_TODO) btn(B_NONE, 180, 122, 70, 22, false, TX("날짜 없이", "No date"));
        return;
    }
    btn(B_OPEN, 180, 98, 70, 22, false, TX("꺼내 보기", "Open"));
    btn(B_TODO, 180, 122, 70, 22, false, TX("할 일 넣기", "Add to-do"));
}

static void days_draw(bool all)
{
    if (code_text)
    {
        desk_qr(code_text);
        title(TX("QR 코드", "QR code"));
        action("");
        char t[40];
        snprintf(t, sizeof(t), TX("할 일 %d개를 담았어요", "%d to-dos in it"), code_count);
        if (part(1, 1)) label(BOT, 8, 62, 240, t, heading_ink(), CENTER);
        btn(B_NONE, 24, 86, 100, 32, false, TX("닫기", "Close"));
        btn(B_READ, 132, 86, 100, 32, false, TX("읽기", "Read"));
        return;
    }
    draw_sheet(all, clock_minutes() != 0);
    if (pick)
    {
        title(TX("날짜 고르기", "Pick a day"));
        action(TX("오늘", "Today"));
        if (part(13, hs(3, pick_name)))
        {
            fill(BOT, 6, 25, 244, 18, T->bg);
            label(BOT, 10, 28, 236, pick_name, T->text, LEFT);
        }
        draw_dates(all);
        return;
    }
    title(tab == TAB_TODO ? TX("할 일", "To-do") : tab == TAB_DDAY ? "D-day" : TX("날짜", "Date"));
    action(tab == TAB_DATE ? TX("오늘", "Today") : TX("새로", "New"));
    btn(B_TAB, 6, 25, 58, 18, tab == TAB_TODO, TX("할 일", "To-do"));
    btn(B_TAB + 1, 67, 25, 58, 18, tab == TAB_DDAY, "D-day");
    btn(B_TAB + 2, 128, 25, 58, 18, tab == TAB_DATE, TX("날짜", "Date"));
    char t[32] = "";
    int left = 0;
    line_entry_t e;
    for (int i = 0; lines_get(&list[TODO].l, i, &e); i++) left += !e.done;
    if (tab == TAB_TODO && left) snprintf(t, sizeof(t), TX("%d개 남음", "%d left"), left);
    if (part(14, hs(4, t))) { fill(BOT, 188, 25, 62, 18, T->bg); label(BOT, 188, 28, 60, t, T->sub, RIGHT); }
    if (tab == TAB_DATE) draw_dates(all);
    else draw_list(all);
}

// ---------------------------------------------------------------------------
// Doing

static void show_tab(int t)
{
    tab = t;
    row = -1;
    shown_cursor = t == TAB_DATE || shown_cursor;
    redraw_all();
}

static void added(const char *text)
{
    if (!text || !*text) return;
    if (!lines_add(&list[TODO].l, text, pick_row, false)) { toast(TX("더 넣을 수 없어요", "The list is full")); return; }
    show_tab(TAB_TODO);
    row = list[TODO].l.count - 1;
    survey();
    wrote(TODO);
}

static void new_todo(int32_t day)
{
    if (!writable(TODO)) return;
    if (list[TODO].l.count >= LIST_MAX) { toast(TX("200개까지 넣을 수 있어요", "200 at most")); return; }
    pick_row = day;             // kept until the words are there
    char name[48], date[16];
    if (day == NO_DAY) snprintf(name, sizeof(name), "%s", TX("할 일", "To-do"));
    else { date_short(day, date, sizeof(date)); snprintf(name, sizeof(name), TX("할 일 · %s", "To-do · %s"), date); }
    ask_text(name, "", 200, TX("12/24 치과처럼 날짜도 적을 수 있어요", "A date first is fine: 12/24 dentist"), added);
}

static void start_pick(int mode, int which, int entry, int32_t day)
{
    pick = mode;
    pick_tab = which;
    pick_row = entry;
    shown_cursor = true;
    set_focus(-1);
    show_day(day == NO_DAY ? today : day);
    redraw_all();
}

static void named(const char *text)
{
    if (!text || !*text) return;
    snprintf(pick_name, sizeof(pick_name), "%s", text);
    start_pick(PICK_NEW, TAB_DDAY, -1, today);
}

static void new_dday(void)
{
    if (!writable(DDAY)) return;
    if (list[DDAY].l.count >= 8) { toast(TX("여덟 개까지 넣을 수 있어요", "Eight at most")); return; }
    ask_text(TX("어떤 날인가요", "Which day"), "", 90, TX("이름", "Name"), named);
}

static void picked(int32_t day)
{
    line_entry_t e;
    const int which = pick_tab, entry = pick_row, mode = pick;
    pick = PICK_NOT;
    show_tab(which);
    lines_t *l = &list[which].l;
    bool ok;
    if (mode == PICK_NEW)
    {
        ok = lines_add(l, pick_name, day, false);
        row = l->count - 1;
    }
    else
    {
        char t[256];
        if (!lines_get(l, entry, &e)) return;
        entry_text(&e, t, sizeof(t));
        ok = lines_set(l, entry, t, day, e.yearly);
        row = entry;
    }
    if (!ok) { toast(TX("넣지 못했어요", "Could not add it")); return; }
    survey();
    wrote(which);
}

static void renamed(const char *text)
{
    line_entry_t e;
    if (!text || !*text || !lines_get(lines(), row, &e)) return;
    if (!lines_set(lines(), row, text, e.day, e.yearly)) { toast(TX("넣지 못했어요", "Could not change it")); return; }
    survey();
    wrote(tab);
}

static void entry_menu(int choice)
{
    line_entry_t e;
    char t[256];
    if (choice < 0 || !lines_get(lines(), row, &e)) return;
    entry_text(&e, t, sizeof(t));
    if (choice == 0) { ask_text(TX("고치기", "Edit"), t, 200, "", renamed); return; }
    if (choice == 1)
    {
        snprintf(pick_name, sizeof(pick_name), "%s", t);
        start_pick(PICK_MOVE, tab, row, e.day);
        return;
    }
    if (choice == 2 ? !lines_remove(lines(), row) : !lines_set(lines(), row, t, e.day, !e.yearly)) return;
    survey();
    wrote(tab);
}

static void open_menu(void)
{
    static const char *items[4];
    static char name[48];
    line_entry_t e;
    if (!writable(tab) || !lines_get(lines(), row, &e)) return;
    entry_text(&e, name, sizeof(name));
    items[0] = TX("고치기", "Edit");
    items[1] = TX("날짜", "Date");
    items[2] = TX("지우기", "Delete");
    items[3] = e.yearly ? TX("해마다: 켜짐", "Every year: on") : TX("해마다: 꺼짐", "Every year: off");
    ask(name, items, tab == TAB_DDAY ? 4 : 3, entry_menu);
}

static void toggle(void)
{
    line_entry_t e;
    if (tab == TAB_DDAY) { open_menu(); return; }
    if (!writable(TODO) || !lines_get(lines(), row, &e)) return;
    if (!lines_done(lines(), row, !e.done)) return;
    list[TODO].dirty = true;
    list[TODO].at = ms();
    survey();
    // The sheet only changes if the entry has a date.
    if (e.day != NO_DAY) redraw_all();
}

static uint16_t day_notes[8];
static void note_chosen(int i) { if (i >= 0) open_note(day_notes[i]); }

static void open_day(void)
{
    static const char *items[8];
    static char words[8][40], name[40];
    int n = 0;
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        if (!r->date || r->flags & NOTE_TRASHED || (int32_t)(r->date / 1440) != cursor) continue;
        if (n < 8)
        {
            int k = r->date % 1440;
            snprintf(words[n], sizeof(words[n]), "%s %d:%02d", kind_name(r->kind), k / 60, k % 60);
            items[n] = words[n];
            day_notes[n] = i;
        }
        n++;
    }
    if (!n) { if (notes_ready()) new_todo(cursor); return; }
    if (n == 1) { open_note(day_notes[0]); return; }
    if (browse_day)
    {
        int y, m, d;
        desk_date(cursor, &y, &m, &d);
        browse_day(y, m, d);
        go(STUDIO_BROWSE, NULL);
        return;
    }
    date_text(cursor * 1440u, false, name, sizeof(name));
    ask(name, items, n > 8 ? 8 : n, note_chosen);
}

static void show_code(void)
{
    // What is still to do, as far as a code can hold it.
    free(code_text);
    if (!(code_text = malloc(660))) return;
    size_t n = 0;
    line_entry_t e;
    char t[256], date[16];
    code_count = 0;
    for (int i = 0; lines_get(&list[TODO].l, i, &e); i++)
    {
        if (e.done) continue;
        entry_text(&e, t, sizeof(t));
        int y, m, d;
        *date = 0;
        if (e.day != NO_DAY) { desk_date(e.day, &y, &m, &d); snprintf(date, sizeof(date), "%d/%d ", m, d); }
        size_t need = strlen(t) + strlen(date) + 1;
        if (n + need > 640) break;
        n += sprintf(code_text + n, "%s%s%s", n ? "\n" : "", date, t);
        code_count++;
    }
    if (!n)
    {
        free(code_text);
        code_text = NULL;
        toast(TX("할 일이 없어요", "Nothing to do"));
    }
    redraw_all();
}

static void close_code(void)
{
    desk_qr(NULL);
    free(code_text);
    code_text = NULL;
    set_focus(-1);
    redraw_all();
}

static void list_menu(int choice)
{
    if (choice == 0) { show_code(); return; }
    if (choice == 2) { go(STUDIO_SCAN, NULL); return; }
    if (choice != 1 || !writable(TODO)) return;
    line_entry_t e;
    bool any = false;
    for (int i = list[TODO].l.count - 1; i >= 0; i--)
        if (lines_get(&list[TODO].l, i, &e) && e.done) any |= lines_remove(&list[TODO].l, i);
    if (any) { survey(); wrote(TODO); }
}

static void days_event(int id)
{
    if (code_text) { close_code(); if (id == B_READ) go(STUDIO_SCAN, NULL); return; }
    if (id == EV_ACTION)
    {
        if (pick || tab == TAB_DATE) { shown_cursor = true; show_day(today); }
        else if (tab == TAB_DDAY) new_dday();
        else new_todo(NO_DAY);
    }
    else if (id == EV_MENU)
    {
        static const char *items[3];
        items[0] = TX("QR로 보내기", "Send as QR");
        items[1] = TX("끝난 일 지우기", "Clear done");
        items[2] = TX("QR 읽기", "Read a QR code");
        if (!pick) ask(TX("할 일", "To-do"), items, 3, list_menu);
    }
    else if (id >= B_TAB && id < B_TAB_END) show_tab(id - B_TAB);
    else if (id == B_PREV || id == B_NEXT) { shown_cursor = true; turn_month(id == B_NEXT ? 1 : -1); }
    else if (id == B_OPEN) open_day();
    else if (id == B_TODO) new_todo(cursor);
    else if (id == B_NONE && pick) picked(NO_DAY);
    else if (id > B_DAY && id <= B_DAY + 31)
    {
        shown_cursor = true;
        show_day(desk_day(year, month, id - B_DAY));
        if (pick) picked(cursor);
    }
}

static bool list_touch(const pad_t *p)
{
    if (tab == TAB_DATE || pick) return false;
    if (p->tap && p->x >= 6 && p->x < 250 && p->y >= PANEL_Y && p->y < PANEL_Y + ROWS * ROW_H)
    {
        const int at = top[tab] + (p->y - PANEL_Y) / ROW_H;
        hand.on = true;
        hand.drag = false;
        hand.y0 = p->y;
        hand.top0 = top[tab];
        set_focus(-1);
        shown_cursor = false;
        row = at < lines()->count ? at : -1;
        if (row >= 0) app_tap();
        return true;
    }
    if (!hand.on) return false;
    if (p->touch)
    {
        if (abs(p->y - hand.y0) > 6 && lines()->count > ROWS) hand.drag = true;
        if (hand.drag)
        {
            row = -1;
            top[tab] = hand.top0 + (hand.y0 - p->y) / ROW_H;
            bounds();
        }
        return true;
    }
    hand.on = false;
    if (!hand.drag && p->lift && row >= 0 && top[tab] + (p->y - PANEL_Y) / ROW_H == row)
    {
        if (p->x >= 221) open_menu();
        else toggle();
    }
    return true;
}

static bool days_input(const pad_t *p)
{
    if (code_text)
    {
        if (p->down & (KEY_B | KEY_A | KEY_START | KEY_X | KEY_Y)) { close_code(); return true; }
        return false;
    }
    if (list_touch(p)) return true;
    if (pick && (p->down & KEY_B)) { pick = PICK_NOT; redraw_all(); return true; }
    if (p->down & KEY_X)
    {
        if (pick) return true;
        if (tab == TAB_DDAY && !shown_cursor) new_dday();
        else new_todo(shown_cursor && row < 0 && cursor != today ? cursor : NO_DAY);
        return true;
    }
    if (focus() >= 0)       // on the buttons, by keys
    {
        if (!(p->rep & KEY_UP) || focus() < TOOL_BUTTON) return false;
        set_focus(-1);
        if (tab <= TAB_DDAY && lines()->count) { row = lines()->count - 1; bounds(); }
        else shown_cursor = true;
        return true;
    }
    if (row >= 0 && tab <= TAB_DDAY)
    {
        if (p->rep & KEY_UP) { if (--row < 0) shown_cursor = true; }
        else if (p->rep & KEY_DOWN) { if (row + 1 < lines()->count) row++; else { row = -1; set_focus(TOOL_BUTTON); } }
        else if (p->down & (KEY_LEFT | KEY_RIGHT)) { tab ^= 1; row = lines()->count ? 0 : -1; if (row < 0) shown_cursor = true; redraw_all(); }
        else if (p->down & KEY_A) toggle();
        else if (p->down & KEY_Y) open_menu();
        else return false;
        return true;
    }
    if (!(p->rep & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) && !(p->down & KEY_A)) return false;
    if (!shown_cursor) { shown_cursor = true; return true; }
    if (p->down & KEY_A) { if (pick) picked(cursor); else open_day(); return true; }
    int y, m, d;
    desk_date(cursor, &y, &m, &d);
    if (p->rep & KEY_LEFT) show_day(cursor - 1);
    else if (p->rep & KEY_RIGHT) show_day(cursor + 1);
    else if (p->rep & KEY_UP) show_day(cursor - 7);
    else if (pick || d + 7 <= desk_month_days(y, m)) show_day(cursor + 7);
    else if (p->down & KEY_DOWN)        // from the last week down to the list
    {
        shown_cursor = false;
        if (tab <= TAB_DDAY && lines()->count) { row = 0; bounds(); }
        else set_focus(TOOL_BUTTON);
    }
    return true;
}

static void look_at_today(void)
{
    const uint32_t minutes = clock_minutes();
    int y, m, d, h, mi, s;
    clock_now(&y, &m, &d, &h, &mi, &s);
    const int32_t day = minutes ? (int32_t)(minutes / 1440) : desk_day(y, m, d);
    if (day == today) return;
    const bool follow = cursor == today || today == NO_DAY;
    today = day;
    if (!list) return;
    for (int i = 0; i < LISTS; i++) list[i].l.today = today;
    if (follow) show_day(today);
    survey();
    redraw_all();
}

static bool days_tick(void)
{
    static uint32_t half;
    bool dirty = ms() / 500 != half;
    half = ms() / 500;
    look_at_today();
    if (notes_count() != notes_seen || notes_ready() != notes_done) { survey(); redraw_all(); dirty = true; }
    return dirty;
}

static void days_enter(void)
{
    row = -1;
    pick = PICK_NOT;
    hand.on = false;
}

const tool_t tool_days = {days_enter, days_draw, days_event, days_input, days_tick};

// ---------------------------------------------------------------------------
// The page

void tool_go(int t)
{
    if (t == tool) return;
    if (code_text) close_code();
    tool = t;
    title(NULL);
    set_focus(-1);
    tools[tool]->enter();
    redraw_all();
}

static bool open_now;
bool desk_shown(void) { return open_now; }

static bool page_open(const char *arg)
{
    today = NO_DAY;
    year = month = 0;
    look_at_today();
    if (!list_load(today)) return false;
    cursor = NO_DAY;
    shown_cursor = false;
    show_day(today);
    tools[tool]->enter();
    open_now = true;
    return true;
}

static bool page_leave(void)
{
    if (code_text) { close_code(); return false; }
    if (pick) { pick = PICK_NOT; redraw_all(); return false; }
    if (desk_ringing()) ring_stop();
    if (!alarm_store()) return save_failed_notice();
    return list_save();
}

static void page_close(void)
{
    open_now = false;
    list_free();
    free(code_text);
    code_text = NULL;
    desk_qr(NULL);
}

static void draw_tools(void)
{
    for (int i = 0; i < TOOLS; i++)
    {
        const int id = TOOL_BUTTON + i, x = 5 + 50 * i, y = 148, w = 46, h = 40;
        const bool on = (i == tool) ^ (pressed(id) || focus() == id);
        zone(id, x, y, w, h);
        const char *t = names[language_en][i];
        if (!part(40 + i, hs(on, t))) continue;
        fill(BOT, x, y, w, h, T->bg);
        kit_button(BOT, x, y, w, h, on, NULL);
        sprite_draw(BOT, &desk_icons[i], x + (w - desk_icons[i].w) / 2, y + 4, 0);
        kit_text(BOT, FONT_12, x + 1, y + 23, w - 2, t, on ? T->btn_on_text : T->btn_text, CENTER, !on);
    }
}

static void page_draw(bool all)
{
    if (desk_ringing()) { ring_draw(all); return; }
    tools[tool]->draw(all);
    if (!pick && !code_text) draw_tools();
}

static void page_event(int id)
{
    if (desk_ringing()) ring_event(id);
    else if (id >= TOOL_BUTTON && id < TOOL_BUTTON + TOOLS)
    {
        const bool keys = focus() == id;
        tool_go(id - TOOL_BUTTON);
        if (keys) set_focus(id);
    }
    else tools[tool]->event(id);
}

static bool page_input(const pad_t *p)
{
    if (desk_ringing())
    {
        if (!(p->down & KEY_B)) return false;
        ring_stop();
        return true;
    }
    // The shoulder that is free of music goes round the tools.
    if (p->up & (sp.left ? KEY_R : KEY_L))
    {
        if (!pick) tool_go((tool + 1) % TOOLS);
        return true;
    }
    return tools[tool]->input && tools[tool]->input(p);
}

static bool page_tick(void)
{
    static bool rang;
    bool dirty = desk_beat();
    if (desk_ringing() != rang) { rang = desk_ringing(); title(NULL); action(NULL); set_focus(-1); redraw_all(); dirty = true; }
    if (!rang && tools[tool]->tick) dirty |= tools[tool]->tick();
    // Ten seconds after the last change, when the music has a moment.
    for (int i = 0; i < LISTS; i++)
        if (list && list[i].dirty && ms() - list[i].at > 10000 && player_ready())
        {
            list[i].at = ms();
            list_save();
            break;
        }
    return dirty;
}

const page_t page_desk = {.ko = "탁상", .en = "Desk", .action_ko = "새로", .action_en = "New", .open = page_open, .leave = page_leave,
                          .close = page_close, .draw = page_draw, .event = page_event, .input = page_input, .tick = page_tick};
