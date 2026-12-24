// The songs of a month: the five heard most, and what was put into the drawer
// in the same month, on the paper of the diary. The counts are those of
// heard.h. Nothing is counted until the switch on this page is on.
#include <errno.h>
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
#include "flip_play.h"
#include "photo_page.h"
#include "tape_list.h"
#include "../heard_now.h"
#include "../storage.h"

enum { SONGS = 5, CARDS = 6, PIC_W = 70, PIC_H = 48, CARD_W = PIC_W + 6, CARD_H = 66, SHEET_END = 169 };
enum { B_OLDER = 1, B_NEWER, B_COUNT, B_CARD = 10 };
enum { WAITS, THERE, NOTHING };

#define PAPER RGB(255, 251, 236)
#define RULE RGB(234, 160, 146)
#define INK RGB(46, 40, 46)
#define SOFT RGB(150, 130, 120)
#define RED RGB(220, 46, 58)

typedef struct { char file[NOTE_PATH]; uint32_t date; uint8_t kind, color; } pick_t;
static struct {
    bool read, looked, scanned, last;
    int songs, picks, notes;
    uint32_t plays, here, days, revision;
    struct { heard_song_t s; uint32_t count; char path[HEARD_PATH], title[HEARD_TITLE], artist[HEARD_ARTIST]; } song[SONGS];
    pick_t pick[CARDS];
    struct { uint16_t *px; uint8_t state; char words[100]; } card[CARDS];
} *p;
static int year, month;             // stays while the player runs

static void this_month(int *y, int *m)
{
    int d, h, mi, s;
    clock_now(y, m, &d, &h, &mi, &s);
}

static bool latest(void)
{
    int y, m;
    this_month(&y, &m);
    return year * 12 + month >= y * 12 + m;
}

static const char *month_text(bool sheet)
{
    static const char *const en[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October",
                                     "November", "December"};
    static char out[48];
    if (language_en) snprintf(out, sizeof(out), sheet ? "%s %d" : "Songs of %s %d", en[month - 1], year);
    else snprintf(out, sizeof(out), "%d년 %d월의 노래", year, month);
    return out;
}

// ---------------------------------------------------------------------------
// Reading

static void drop_cards(void)
{
    for (int i = 0; i < CARDS; i++) { free(p->card[i].px); p->card[i].px = NULL; p->card[i].state = WAITS; }
}

// The path of a song that is on this card: of the row itself, or of another
// row with the same names.
static const char *on_card(const heard_month_t *m, const heard_row_t *r)
{
    static char full[HEARD_PATH + 16];
    for (int i = -1; i < m->count; i++)
    {
        const heard_row_t *o = i < 0 ? r : &m->row[i];
        if (!o->path || (i >= 0 && (o == r || o->title_hash != r->title_hash || o->artist_hash != r->artist_hash))) continue;
        snprintf(full, sizeof(full), "%s%s", card(), heard_str(m, o->path));
        pump();
        if (file_there(full)) return heard_str(m, o->path);
    }
    return heard_str(m, r->path);
}

static void read_songs(void)
{
    static heard_top_t top[SONGS];
    p->read = true;
    p->songs = 0;
    p->plays = p->here = p->days = 0;
    p->revision++;
    if (heard_on()) heard_flush();
    heard_month_t *m = big_alloc(sizeof(*m));
    if (!m) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    if (heard_load(card(), m, year, month, pump) == HEARD_OK)
    {
        const uint32_t me = heard_on() ? heard_me() : 0;
        for (int i = 0; i < m->count; i++)
        {
            p->plays += m->row[i].count;
            p->days |= m->row[i].days;
            if (m->row[i].me == me) p->here += m->row[i].count;
        }
        p->songs = heard_top(m, top, SONGS, pump);
        for (int i = 0; i < p->songs; i++)
        {
            const heard_row_t *r = &m->row[top[i].row];
            snprintf(p->song[i].path, HEARD_PATH, "%s", on_card(m, r));
            snprintf(p->song[i].title, HEARD_TITLE, "%s", heard_str(m, r->title));
            snprintf(p->song[i].artist, HEARD_ARTIST, "%s", heard_str(m, r->artist));
            p->song[i].count = top[i].count;
            p->song[i].s = (heard_song_t){p->song[i].path, p->song[i].title, p->song[i].artist, r->len, r->cue};
        }
    }
    free(m);
}

static bool drawn(int kind)
{
    return kind == NOTE_PAINT || kind == NOTE_DIARY || kind == NOTE_FLIP || kind == NOTE_PHOTO || kind == NOTE_STICKY;
}

// Pictures first, then words, the newest of each; laid down in the order of
// their days.
static void look(void)
{
    static pick_t next[CARDS];
    const uint32_t from = notes_minutes(year, month, 1, 0, 0), to = from + notes_days(year, month) * 1440u;
    int n = 0;
    p->looked = true;
    p->notes = notes_count();
    p->scanned = notes_ready();
    memset(next, 0, sizeof(next));
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < p->notes && n < CARDS; i++)
        {
            const note_rec_t *r = notes_at(i);
            if ((r->flags & NOTE_TRASHED) || r->date < from || r->date >= to || drawn(r->kind) != !pass) continue;
            int at = n++;
            for (; at && next[at - 1].date > r->date; at--) next[at] = next[at - 1];
            memset(&next[at], 0, sizeof(next[at]));
            snprintf(next[at].file, NOTE_PATH, "%s", notes_name(r));
            next[at].date = r->date;
            next[at].kind = r->kind;
            next[at].color = r->color;
        }
    if (n == p->picks && !memcmp(next, p->pick, sizeof(next))) return;
    drop_cards();
    memcpy(p->pick, next, sizeof(next));
    p->picks = n;
    p->revision++;
    redraw_all();
}

static bool thumb(const char *path, const pick_t *n, uint16_t *px)
{
    const char *dot = strrchr(path, '.');
    if (n->kind == NOTE_STICKY)
    {
        uint16_t *note = malloc(STICKY_W * STICKY_H * 2);
        const bool ok = note && sticky_read(path, n->color, note);
        if (ok) shrink(note, STICKY_W, STICKY_H, px, PIC_W, PIC_H, PAPER);
        free(note);
        return ok;
    }
    if (n->kind == NOTE_FLIP)
    {
        const bool ok = flip_play_open(path) && flip_play_frame(ms(), px, PIC_W, PIC_W, PIC_H);
        flip_play_close();
        return ok;
    }
    if (dot && !strcasecmp(dot, ".jpg")) return photo_thumb(path, px, PIC_W, PIC_H);
    drawing_t d;
    if (!dot || strcasecmp(dot, ".png") || !drawing_read(path, &d, false)) return false;
    const int cut = d.w * PIC_H / PIC_W;    // the top of a long page
    shrink(d.px, d.w, cut < d.h ? cut : d.h, px, PIC_W, PIC_H, RGB(255, 255, 255));
    drawing_free(&d);
    return true;
}

static void read_card(int i)
{
    static char path[NOTE_PATH + 16];
    const int at = notes_find(p->pick[i].file);
    p->card[i].state = NOTHING;
    p->card[i].words[0] = 0;
    if (at < 0) return;
    if (!drawn(p->pick[i].kind))
    {
        if (p->pick[i].kind == NOTE_TEXT && note_label(notes_at(at), p->card[i].words, sizeof(p->card[i].words))) p->card[i].state = THERE;
        return;
    }
    uint16_t *px = malloc(PIC_W * PIC_H * 2);
    if (!px) return;
    notes_path(notes_at(at), path, sizeof(path));
    if (!thumb(path, &p->pick[i], px)) { free(px); return; }
    p->card[i].px = px;
    p->card[i].state = THERE;
}

// ---------------------------------------------------------------------------
// The upper sheet

static void sheet(void)
{
    char line[120];
    rect(TOP, 0, 16, 256, 176, PAPER);
    label16(TOP, 10, 20, 172, month_text(true), INK, LEFT);
    rect(TOP, 8, 39, 240, 1, RULE);
    if (!p->read) return;
    if (!p->songs)
    {
        for (int i = 1; i <= SONGS; i++) rect(TOP, 8, 39 + i * 26, 240, 1, RULE);
        rect(TOP, 28, 84, 200, 42, PAPER);
        label16(TOP, 8, 87, 240, TX("아직 적힌 노래가 없어요", "No songs yet"), INK, CENTER);
        label(TOP, 8, 109, 240, heard_on() ? TX("30초 넘게 들은 곡이 적혀요", "A song counts after 30 seconds") :
              TX("노래 세기를 켜면 이 카드에 적혀요", "Turn on counting to begin"), SOFT, CENTER);
        return;
    }
    int days = 0;
    for (uint32_t d = p->days; d; d &= d - 1) days++;
    snprintf(line, sizeof(line), TX("%d일 동안 %lu번", "%d days, %lu plays"), days, (unsigned long)p->plays);
    label(TOP, 160, 23, 88, line, SOFT, RIGHT);
    for (int i = 0; i < SONGS; i++)
    {
        const int y = 40 + i * 26;
        rect(TOP, 8, y + 25, 240, 1, RULE);
        if (i >= p->songs) continue;
        snprintf(line, sizeof(line), "%d", i + 1);
        label16(TOP, 8, y + 5, 20, line, RED, CENTER);
        const char *name = strrchr(p->song[i].path, '/');
        label(TOP, 32, y + (*p->song[i].artist ? 1 : 7), 168, *p->song[i].title ? p->song[i].title : name ? name + 1 : p->song[i].path, INK, LEFT);
        label(TOP, 32, y + 13, 168, p->song[i].artist, SOFT, LEFT);
        snprintf(line, sizeof(line), TX("%lu번", "%lu×"), (unsigned long)p->song[i].count);
        label(TOP, 204, y + 7, 42, line, INK, RIGHT);
    }
}

static void bottom_line(bool all)
{
    char line[64] = "";
    const char *say = saying();
    if (!say && p->read && p->here && p->plays > p->here)
        snprintf(line, sizeof(line), "DSi %lu  ·  PC %lu", (unsigned long)p->here, (unsigned long)(p->plays - p->here));
    if (!part(1, hs(hi(3, say != NULL), say ? say : line)) && !all) return;
    rect(TOP, 0, 172, 256, 20, PAPER);
    label(TOP, 12, 175, 232, say ? say : line, say ? RED : SOFT, say ? LEFT : RIGHT);
}

// ---------------------------------------------------------------------------
// The lower sheet

static void words_draw(int x, int y, int w, const char *t)
{
    char line[100];
    for (int row = 0; row < 3 && *t; row++, y += 15)
    {
        snprintf(line, sizeof(line), "%s", t);
        const int n = (int)strlen(line);
        int fit = row == 2 ? n : utext_fit(FONT_12, line, w);
        if (fit < 1) fit = n;
        if (fit < n && (uint8_t)line[fit] < 0x80 && line[fit] != ' ')
        {
            int k = fit;
            while (k > 0 && line[k - 1] != ' ' && (uint8_t)line[k - 1] < 0x80) k--;
            if (k > 0) fit = k;
        }
        line[fit] = 0;
        label(BOT, x, y, w, line, INK, LEFT);
        for (t += fit; *t == ' '; t++) {}
    }
}

static void card_paint(int i, int x, int y, bool on)
{
    const pick_t *n = &p->pick[i];
    const uint16_t edge = on ? RED : RGB(206, 200, 190);
    char date[12] = "";
    int yy, m, d, h, mi;
    rect(BOT, x - 2, y - 4, CARD_W + 5, CARD_H + 7, PAPER);
    rect(BOT, x + 2, y + 2, CARD_W, CARD_H, RGB(232, 222, 204));
    rect(BOT, x, y, CARD_W, CARD_H, edge);
    const int b = on ? 2 : 1;
    rect(BOT, x + b, y + b, CARD_W - 2 * b, CARD_H - 2 * b, RGB(255, 255, 255));
    if (p->card[i].px) pixels_draw(BOT, p->card[i].px, PIC_W, PIC_W, PIC_H, x + 3, y + 3);
    else if (p->card[i].state != WAITS && n->kind == NOTE_TEXT)
    {
        for (int k = 1; k <= 3; k++) rect(BOT, x + 4, y + 4 + 15 * k, CARD_W - 8, 1, RGB(250, 222, 212));
        words_draw(x + 5, y + 5, CARD_W - 9, p->card[i].words);
    }
    else if (p->card[i].state != WAITS)
    {
        const sprite_t *s = &icons[kind_icon(n->kind)];
        sprite_draw(BOT, s, x + (CARD_W - s->w) / 2, y + 3 + (PIC_H - s->h) / 2, 0);
    }
    notes_date(n->date, &yy, &m, &d, &h, &mi);
    snprintf(date, sizeof(date), "%d. %d.", m, d);
    label(BOT, x + 4, y + CARD_H - 13, CARD_W - 8, date, SOFT, RIGHT);
    rect(BOT, x + CARD_W / 2 - 12, y - 3, 24, 7, note_colors[(n->date / 1440 + i) % 5]);
}

static void draw(bool all)
{
    if (part(0, hi(hi(hi(9, p->revision), heard_on()), year * 12 + month)) || all) { sheet(); part(1, 0); }
    bottom_line(false);
    action(p->songs ? TX("테이프로", "To tape") : "");
    if (all)
    {
        p->last = latest();
        rect(BOT, 0, STRIP, 256, SHEET_END - STRIP, PAPER);
        fill(BOT, 0, SHEET_END, 256, 192 - SHEET_END, T->bg);
        if (!p->picks && p->looked && p->scanned)
            label(BOT, 8, 90, 240, TX("이 달에 넣어 둔 것이 없어요", "Nothing in the drawer from this month"), SOFT, CENTER);
    }
    for (int i = 0; i < p->picks; i++)
    {
        const int x = 8 + 82 * (i % 3), y = 28 + 70 * (i / 3);
        const bool on = pressed(B_CARD + i) || focus() == B_CARD + i;
        zone(B_CARD + i, x, y, CARD_W, CARD_H);
        if (part(2 + i, hi(hi(p->revision, p->card[i].state), on)) || all) card_paint(i, x, y, on);
    }
    btn(B_OLDER, 4, 171, 48, 19, false, TX("지난달", "Earlier"));
    btn(B_COUNT, 56, 171, latest() ? 196 : 142, 19, heard_on(), heard_on() ? TX("노래 세기 켬", "Counting: on") : TX("노래 세기 끔", "Counting: off"));
    if (!latest()) btn(B_NEWER, 202, 171, 50, 19, false, TX("다음 달", "Later"));
}

// ---------------------------------------------------------------------------
// The mixtape

static bool put_piece(void *to, const void *data, size_t n) { return store_append(to, data, n); }
static bool generate(store_stream_t *s, const void *t) { return tape_write(t, put_piece, s); }

// 1 = the same songs, 0 = others, -1 = no such file.
static int same_tape(const char *path, const tape_t *t)
{
    struct stat st;
    if (stat(path, &st)) return -1;
    size_t n = 0;
    void *data = store_read_file(path, TAPE_BYTES, &n);
    tape_t old;
    int same = 0;
    if (data && tape_read(&old, data, n, pump))
    {
        same = old.count == t->count;
        for (int i = 0; i < t->count && same; i++)
            same = !strcmp(tape_str(&old, old.song[i].path), tape_str(t, t->song[i].path));
        tape_free(&old);
    }
    free(data);
    return same;
}

static void make_tape(void)
{
    static tape_t t;
    static char folder[160], full[HEARD_PATH + 16], name[HEARD_PATH], inside[512];
    static song_t s;
    int gone = 0;
    full_path("", folder, sizeof(folder));
    folder[strlen(folder) - 1] = 0;
    mkdir(folder, 0777);
    full_path("Mixtapes", folder, sizeof(folder));
    mkdir(folder, 0777);
    full_path("Mixtapes/", folder, sizeof(folder));
    tape_new(&t, TAPE_C60);
    snprintf(t.title, sizeof(t.title), "%s", month_text(false));
    t.color = month % TAPE_COLORS;
    for (int i = 0; i < p->songs; i++)
    {
        const heard_song_t *h = &p->song[i].s;
        snprintf(name, sizeof(name), "%s", h->path);
        snprintf(full, sizeof(full), "%s%s", card(), name);
        // A song of the PC may lie elsewhere on this card.
        if (!*name || !file_there(full))
        {
            if (!heard_find(name, h->title, h->artist)) { gone++; continue; }
            snprintf(full, sizeof(full), "%s%s", card(), name);
        }
        s = (song_t){.path = full, .title = h->title, .artist = h->artist, .album = "", .first = h->cue, .end = h->cue ? h->cue + h->len * 75 : 0};
        if (!tape_relative(folder, full, inside) || tape_add(&t, 0, inside, &s, h->len) < 0) gone++;
    }
    bool ok = t.count > 0;
    if (!ok) toast(TX("이 카드에 있는 노래가 없어요", "None of them is on this card"));
    else
    {
        tape_share_out(&t);
        // A tape of the same name stays, unless it is this one already.
        int same = -1;
        for (int n = 1; n < 100; n++)
        {
            if (n == 1) snprintf(full, sizeof(full), "%s%s.m3u8", folder, t.title);
            else snprintf(full, sizeof(full), "%s%s %d.m3u8", folder, t.title, n);
            if ((same = same_tape(full, &t))) break;
        }
        pump();
        if (!same) errno = EEXIST;
        if (same < 0) ok = store_replace_generated(full, generate, &t);
        if (!same || !ok) ok = save_failed_notice();
    }
    tape_free(&t);
    if (!ok || !go(STUDIO_TAPE, full)) return;
    if (gone)
    {
        snprintf(name, 60, TX("%d곡은 이 카드에 없어요", "%d not on this card"), gone);
        toast(name);
    }
}

// ---------------------------------------------------------------------------
// The page

static void turn_to(int by)
{
    if (by > 0 && latest()) return;
    const int n = year * 12 + month - 1 + by;
    if (n < 2000 * 12) return;
    year = n / 12;
    month = n % 12 + 1;
    p->read = p->looked = false;
    p->songs = p->picks = 0;
    p->plays = p->here = 0;
    memset(p->pick, 0, sizeof(p->pick));
    drop_cards();
    p->revision++;
    redraw_all();
}

static bool page_open(const char *arg)
{
    (void)arg;
    if (!p && !(p = calloc(1, sizeof(*p)))) return false;
    if (!month) this_month(&year, &month);
    return true;
}

static void page_close(void)
{
    if (!p) return;
    drop_cards();
    free(p);
    p = NULL;
}

static void event(int id)
{
    if (id == EV_ACTION) { if (p->songs) make_tape(); }
    else if (id == B_OLDER) turn_to(-1);
    else if (id == B_NEWER) turn_to(1);
    else if (id == B_COUNT)
    {
        if (!heard_set(!heard_on())) { save_failed_notice(); return; }
        if (heard_on()) toast(clock_minutes() ? TX("30초 넘게 들은 곡을 이 카드에 적어요", "Songs count after 30 seconds") :
                              TX("본체의 시계를 먼저 맞춰 주세요", "Set the console's clock first"));
        else toast(TX("이제 적지 않아요", "No longer counting"));
        p->read = false;
    }
    else if (id >= B_CARD && id < B_CARD + p->picks)
    {
        const int at = notes_find(p->pick[id - B_CARD].file);
        if (at >= 0) open_note(at);
    }
}

static bool input(const pad_t *k)
{
    if (focus() >= 0) return false;
    if (k->down & KEY_LEFT) { turn_to(-1); return true; }
    if (k->down & KEY_RIGHT) { turn_to(1); return true; }
    return false;
}

// One thing at a time, and only while there is sound enough.
static bool tick(void)
{
    if (!p->looked || p->notes != notes_count() || p->scanned != notes_ready())
    {
        const bool first = !p->looked, was = p->scanned;
        look();
        if (first || was != p->scanned) redraw_all();
        return true;
    }
    if (p->last != latest()) { redraw_all(); return true; }
    if (!player_ready()) return false;
    if (!p->read) { read_songs(); return true; }
    for (int i = 0; i < p->picks; i++)
        if (p->card[i].state == WAITS) { read_card(i); return true; }
    return false;
}

const page_t page_month = {.ko = "이달의 노래", .en = "Songs of the month", .open = page_open, .close = page_close, .draw = draw,
                           .event = event, .input = input, .tick = tick};
