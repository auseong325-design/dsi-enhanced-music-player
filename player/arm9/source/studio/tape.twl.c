// Mixtapes: a shelf, the tape on its two sides, and choosing songs for it.
// A side plays through the player's own queue; the reels follow what is heard.
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <nds.h>
#include "shell.h"
#include "icons.h"
#include "list.h"
#include "tape_art.h"
#include "tape_list.h"
#include "../player.h"
#include "../session.h"
#include "../storage.h"

#define FOLDER "Mixtapes/"
enum { SHELF, SIDE, PICK };
enum { B_NEW = 1, B_OPEN, B_DROP, B_A = 10, B_B, B_LONG, B_MEDIUM, B_BAR, B_ADD, B_LABEL, B_QUEUE = 20, B_FOLDER, B_ALL, B_UP };
enum { SHELF_ROWS = 7, SIDE_ROWS = 5, PICK_ROWS = 6, TAPES = 500, FLIP = 12 };
enum { ART_X = 20, ART_Y = 25 };
enum { WARM = RGB(214, 40, 52) };

typedef struct { char *file; char title[TAPE_TITLE], date[TAPE_DATE]; uint8_t kind, color; bool read; } spine_t;

static struct {
    int view;
    // The shelf
    spine_t *tape;
    int tapes, room;
    list_t shelf, songs, choice;
    // The tape on the table. shown: which one of the shelf it is, -1 = new
    tape_t t;
    int shown;
    bool loaded, renamed;       // loaded: its songs are here
    bool timed;                 // lengths were asked of the songs: written with the next save
    uint8_t side;               // the one in the file
    char file[160];             // below Mixtapes/, "" = not saved yet
    uint32_t revision, edited;  // edited: when, for saving by itself
    int look;                   // the next song to look for on the card
    // Playing
    bool deck, ended, was_playing;
    int deck_side, repeat;
    uint32_t queue, turn;
    // Moving a row with its handle
    bool drag, carry;           // carry: over the other side's button
    int drag_from, drag_at;
    uint32_t drag_time;
    int refused;                // the song that asks for the other side
    // Choosing
    browser_t folder;
    uint16_t *visible;          // rows of the folder that are music or folders
    int visible_count;
    bool from_folder;
    int bulk, bulk_added, bulk_left;    // -1 = not running
    // Turning over
    uint16_t *old, *new;
    int flip;
    bool play_after;
    bool strip_back, shift;     // shift: the shoulder that moves songs is held
} *p;
static char path_a[512], path_b[512];
static track_info_t info;

static bool cd(void) { return p->t.kind == TAPE_CD; }
static void changed_now(void) { p->t.changed = true; p->revision++; p->edited = ms(); }

static void minutes(char *out, size_t size, uint32_t sec)
{
    snprintf(out, size, "%lu:%02lu", (unsigned long)(sec / 60), (unsigned long)(sec % 60));
}

static void spoken(char *out, size_t size, uint32_t sec)
{
    const unsigned long m = sec / 60, s = sec % 60;
    if (!language_en && m && s) snprintf(out, size, "%lu분 %lu초", m, s);
    else if (!language_en) snprintf(out, size, m ? "%lu분" : "%lu초", m ? m : s);
    else snprintf(out, size, "%lu:%02lu", m, s);
}

// Red that reads on this sheet.
static uint16_t warning(void)
{
    return kit_ink(T->panel) == 0xffff ? RGB(255, 124, 112) : WARM;
}

static void list_folder(char *out, size_t size) { full_path(FOLDER, out, size); }

// ---------------------------------------------------------------------------
// The player

static bool present(int i) { return !(p->t.song[i].flags & TAPE_GONE); }

static bool on_deck(void) { return p->deck && player_queue_revision() == p->queue; }

// The song of the tape that is heard, or -1.
static int heard(void)
{
    if (!on_deck() || now()->np.state == PS_STOPPED) return -1;
    int at = now()->np.valid ? now()->np.index : -1;
    if (at < 0) return -1;
    for (int i = tape_from(&p->t, p->deck_side); i < tape_to(&p->t, p->deck_side); i++)
        if (present(i) && !at--) return i;
    return -1;
}

static int deck_place(int i)
{
    int n = 0;
    for (int k = tape_from(&p->t, p->deck_side); k < i; k++) n += present(k);
    return n;
}

static bool song_of(int i, song_t *s, char path[512], char album[TAPE_TITLE])
{
    static char dir[160];
    list_folder(dir, sizeof(dir));
    if (!tape_full(dir, tape_str(&p->t, p->t.song[i].path), path)) return false;
    tape_clip(&p->t, i, s, album);
    s->path = path;
    return true;
}

static void play_from(int first)
{
    static char album[TAPE_TITLE];
    song_list_t list = {0};
    const int side = p->t.side, to = tape_to(&p->t, side);
    int start = 0, n = 0;
    bool ok = true;
    for (int i = tape_from(&p->t, side); i < to && ok; i++)
    {
        song_t s;
        if (!present(i) || !song_of(i, &s, path_a, album)) continue;
        if (i < first) start++;
        ok = song_add(&list, &s);
        if (!(++n & 63)) pump();
    }
    if (start >= n) start = 0;
    music_queue_t q = {0};
    if (!n) { song_free(&list); toast(TX("들을 곡이 없어요", "Nothing to play")); return; }
    ok = ok && song_finish(&list, &q);
    song_free(&list);
    if (!ok) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    if (!player_open_queue(&q, start, 0, false, true)) { free(q.slots); toast(TX("재생하지 못했어요", "Could not play")); return; }
    // The side has an end, whatever the player repeats otherwise.
    if (p->repeat < 0) p->repeat = player_get_repeat();
    player_set_repeat(REPEAT_OFF);
    p->deck = true;
    p->ended = p->was_playing = false;
    p->deck_side = side;
    p->queue = player_queue_revision();
}

static void deck_off(void)
{
    if (p->repeat >= 0) player_set_repeat(p->repeat);
    p->repeat = -1;
    p->deck = false;
}

static void play_or_pause(void)
{
    const int at = heard();
    if (at >= 0 && p->deck_side == p->t.side) { player_toggle_pause(); return; }
    int first = p->songs.count ? tape_from(&p->t, p->t.side) + p->songs.cursor : 0;
    if (p->ended && p->deck_side == p->t.side) first = 0;
    play_from(first);
}

// ---------------------------------------------------------------------------
// Files

static bool put_piece(void *to, const void *data, size_t n) { return store_append(to, data, n); }
static bool generate(store_stream_t *s, const void *t) { return tape_write(t, put_piece, s); }

// A name that is not taken.
static bool fresh_name(char out[160])
{
    static char base[132], full[220];
    if (!session_name(p->t.title, base, sizeof(base) - 4)) snprintf(base, sizeof(base), "%s", "Mixtape.m3u8");
    char *dot = strrchr(base, '.');
    if (dot) *dot = 0;
    for (int n = 1; n < 1000; n++)
    {
        if (n == 1) snprintf(out, 160, "%s.m3u8", base);
        else snprintf(out, 160, "%s %d.m3u8", base, n);
        if (!strcasecmp(out, p->file)) return true;
        list_folder(full, sizeof(full));
        snprintf(full + strlen(full), sizeof(full) - strlen(full), "%s", out);
        if (!file_there(full)) return true;
    }
    return false;
}

static bool save(bool last)
{
    static char name[160], full[330], old[330];
    // Which side is up and the lengths are only worth writing with something
    // else, or when a tape that was out goes back.
    const bool more = last && p->view != SHELF && p->t.marked && *p->file && (p->timed || p->side != p->t.side);
    if (!p->loaded || (!p->t.changed && !more)) return true;
    if (!p->t.count && !*p->t.title && !*p->file) return true;     // nobody wrote on it
    snprintf(name, sizeof(name), "%s", p->file);
    if ((!*p->file || (last && p->renamed)) && !fresh_name(name)) { errno = EEXIST; return save_failed_notice(); }
    full_path("", full, sizeof(full));
    full[strlen(full) - 1] = 0;
    mkdir(full, 0777);
    list_folder(full, sizeof(full));
    full[strlen(full) - 1] = 0;
    mkdir(full, 0777);
    list_folder(full, sizeof(full));
    snprintf(old, sizeof(old), "%s%s", full, p->file);
    const size_t folder = strlen(full);
    if (snprintf(full + folder, sizeof(full) - folder, "%s", name) >= (int)(sizeof(full) - folder)) { errno = EINVAL; return save_failed_notice(); }
    pump();
    if (!store_replace_generated(full, generate, &p->t)) { p->edited = ms(); return save_failed_notice(); }
    if (*p->file && strcasecmp(name, p->file)) remove(old);
    snprintf(p->file, sizeof(p->file), "%s", name);
    p->t.changed = p->timed = false;
    p->t.marked = true;
    p->side = p->t.side;
    if (last) p->renamed = false;
    p->revision++;
    return true;
}

static void table_clear(void)
{
    tape_free(&p->t);
    p->loaded = false;
    p->shown = -1;
    p->file[0] = 0;
    p->renamed = false;
    p->look = 0;
    p->songs.count = p->songs.cursor = p->songs.top = 0;
    p->revision++;
}

static void show_side(int side)
{
    p->t.side = side;
    p->songs.count = tape_to(&p->t, side) - tape_from(&p->t, side);
    list_at(&p->songs, 0);
    p->songs.top = 0;
    p->revision++;
}

static void shelf_clear(void)
{
    for (int i = 0; i < p->tapes; i++) free(p->tape[i].file);
    free(p->tape);
    p->tape = NULL;
    p->tapes = p->room = p->shelf.count = 0;
}

static int by_name(const void *a, const void *b) { return strcasecmp(((const spine_t *)a)->file, ((const spine_t *)b)->file); }

static void shelf_scan(const char *select)
{
    static char dir[160];
    shelf_clear();
    list_folder(dir, sizeof(dir));
    DIR *d = opendir(dir);
    const struct dirent *e;
    int seen = 0;
    while (d && p->tapes < TAPES && (e = readdir(d)))
    {
        if (!(++seen & 31)) pump();
        if (e->d_name[0] == '.' || music_list_format(e->d_name) != 1 || strlen(e->d_name) >= sizeof(p->file)) continue;
        if (p->tapes == p->room)
        {
            const int room = p->room ? p->room * 2 : 16;
            spine_t *more = realloc(p->tape, room * sizeof(*more));
            if (!more) break;
            p->tape = more;
            p->room = room;
        }
        spine_t *t = p->tape + p->tapes;
        memset(t, 0, sizeof(*t));
        t->file = strdup(e->d_name);
        if (!t->file) break;
        p->tapes++;
    }
    if (d) closedir(d);
    if (p->tapes) qsort(p->tape, p->tapes, sizeof(*p->tape), by_name);
    p->shelf.count = p->tapes;
    for (int i = 0; i < p->tapes; i++) if (select && !strcasecmp(p->tape[i].file, select)) list_at(&p->shelf, i);
    list_at(&p->shelf, p->shelf.cursor);
}

// Reads the label of one tape of the shelf.
static void shelf_read(spine_t *t)
{
    static uint8_t head[1024] __attribute__((aligned(32)));
    tape_t label;
    list_folder(path_a, sizeof(path_a));
    snprintf(path_a + strlen(path_a), sizeof(path_a) - strlen(path_a), "%s", t->file);
    store_recover(path_a);
    FILE *f = fopen(path_a, "rb");
    size_t n = 0;
    if (f) { setvbuf(f, NULL, _IONBF, 0); n = fread(head, 1, sizeof(head), f); fclose(f); }
    tape_peek(&label, (const char *)head, n);
    t->kind = label.kind;
    t->color = label.color;
    memcpy(t->date, label.date, sizeof(t->date));
    memcpy(t->title, label.title, sizeof(t->title));
    if (!*t->title)
    {
        clip_text(t->title, sizeof(t->title), t->file);
        char *dot = strrchr(t->title, '.');
        if (dot) *dot = 0;
    }
    t->read = true;
}

static bool table_load(int i)
{
    spine_t *s = p->tape + i;
    size_t n;
    table_clear();
    if (!s->read) shelf_read(s);
    list_folder(path_a, sizeof(path_a));
    snprintf(path_a + strlen(path_a), sizeof(path_a) - strlen(path_a), "%s", s->file);
    char *data = store_read_file(path_a, TAPE_BYTES, &n);
    bool ok = data && tape_read(&p->t, data, n, pump);
    free(data);
    p->shown = i;
    if (!ok) return false;
    if (!*p->t.title) snprintf(p->t.title, sizeof(p->t.title), "%s", s->title);
    snprintf(p->file, sizeof(p->file), "%s", s->file);
    p->loaded = true;
    p->timed = false;
    p->side = p->t.side;
    show_side(p->t.side);
    return true;
}

// ---------------------------------------------------------------------------
// Songs on and off

static int find_on_tape(const char *full, uint32_t first, uint32_t end)
{
    static char dir[160], album[TAPE_TITLE];
    list_folder(dir, sizeof(dir));
    if (!tape_relative(dir, full, path_b)) return -1;
    for (int i = 0; i < p->t.count; i++)
    {
        if (strcmp(tape_str(&p->t, p->t.song[i].path), path_b))
        {
            // The same file, written by hand in another way.
            if (strcasecmp(strrchr(full, '/') + 1, tape_str(&p->t, p->t.song[i].path) +
                (strrchr(tape_str(&p->t, p->t.song[i].path), '/') ? strrchr(tape_str(&p->t, p->t.song[i].path), '/') + 1 - tape_str(&p->t, p->t.song[i].path) : 0)))
                continue;
            static char mine[512];
            if (!tape_full(dir, tape_str(&p->t, p->t.song[i].path), mine) || strcasecmp(mine, full)) continue;
        }
        song_t s;
        tape_clip(&p->t, i, &s, album);
        if (s.first == first && s.end == end) return i;
    }
    return -1;
}

static uint32_t seconds(const track_info_t *t, uint32_t first, uint32_t end)
{
    uint32_t all = t->rate > 0 ? (t->total_frames + t->rate / 2) / t->rate : 0;
    if (end > first) return (end - first + 37) / 75;
    first /= 75;
    return all > first ? all - first : 0;
}

static void take_off(int i)
{
    if (i < 0 || i >= p->t.count) return;
    const bool mine = on_deck() && i >= tape_from(&p->t, p->deck_side) && i < tape_to(&p->t, p->deck_side);
    const int place = mine ? deck_place(i) : 0;
    const bool there = present(i);
    tape_remove(&p->t, i);
    changed_now();
    if (i < p->look) p->look--;
    if (mine && there) { if (player_remove(place)) p->queue = player_queue_revision(); else p->deck = false; }
    const int at = p->songs.cursor;
    p->songs.count = tape_to(&p->t, p->t.side) - tape_from(&p->t, p->t.side);
    list_at(&p->songs, at);
}

enum { ADDED, NO_ROOM, NO_ROOM_OTHER, FAILED };

// s->path is a full path. other: may go to the other side by itself.
static int put_on(const song_t *s, bool other)
{
    static char title[TAPE_TITLE], artist[TAPE_TITLE], album[TAPE_TITLE], file[512];
    static char dir[160];
    snprintf(file, sizeof(file), "%s", s->path);
    pump();
    memset(&info, 0, sizeof(info));
    if (!decoder_probe(file, &info)) return FAILED;
    pump();
    song_t n = *s;
    n.path = file;
    const char *name = strrchr(file, '/');
    clip_text(title, sizeof(title), s->title && *s->title ? s->title : *info.tags.title ? info.tags.title : name ? name + 1 : file);
    if (!(s->title && *s->title) && !*info.tags.title) { char *dot = strrchr(title, '.'); if (dot && dot > title) *dot = 0; }
    clip_text(artist, sizeof(artist), s->artist && *s->artist ? s->artist : info.tags.artist);
    clip_text(album, sizeof(album), s->album && *s->album ? s->album : info.tags.album);
    n.title = title; n.artist = artist; n.album = album;
    const uint32_t sec = seconds(&info, s->first, s->end);
    int side = p->t.side;
    if (!tape_fits(&p->t, side, sec))
    {
        if (cd() || !tape_fits(&p->t, !side, sec)) return NO_ROOM;
        if (!other) return NO_ROOM_OTHER;
        side = !side;
    }
    list_folder(dir, sizeof(dir));
    if (!tape_relative(dir, file, path_b)) return FAILED;
    const int at = tape_add(&p->t, side, path_b, &n, sec);
    if (at < 0) return FAILED;
    changed_now();
    if (at < p->look) p->look++;
    if (on_deck() && side == p->deck_side && !p->ended)
    {
        if (player_add_song(&n, false)) p->queue = player_queue_revision();
        else p->deck = false;
    }
    if (side == p->t.side) p->songs.count++;
    return ADDED;
}

static void to_other_side(int i)
{
    if (cd() || i < 0 || i >= p->t.count) return;
    const int to = i < p->t.split;
    // Songs that are already over the end may leave, but not arrive.
    if (!tape_fits(&p->t, to, p->t.song[i].sec)) { toast(to ? TX("B면에 자리가 없어요", "No room on side B") : TX("A면에 자리가 없어요", "No room on side A")); return; }
    const bool out = on_deck() && (i >= p->t.split) == p->deck_side, in = on_deck() && to == p->deck_side && !p->ended;
    const int place = out ? deck_place(i) : 0;
    const int at = tape_other_side(&p->t, i);
    changed_now();
    p->look = 0;
    if (present(at) && out) { if (player_remove(place)) p->queue = player_queue_revision(); else p->deck = false; }
    if (present(at) && in)
    {
        static char album[TAPE_TITLE];
        song_t s;
        if (song_of(at, &s, path_a, album) && player_add_song(&s, false)) p->queue = player_queue_revision();
        else p->deck = false;
    }
    const int row = p->songs.cursor;
    p->songs.count = tape_to(&p->t, p->t.side) - tape_from(&p->t, p->t.side);
    list_at(&p->songs, row);
    toast(to ? TX("B면으로 옮겼어요", "Moved to side B") : TX("A면으로 옮겼어요", "Moved to side A"));
}

static void moved(int from, int to)
{
    if (from == to || !on_deck() || p->deck_side != p->t.side) return;
    // The tape is in its new order already: count without the moved one.
    const int first = tape_from(&p->t, p->t.side);
    if (!present(first + to)) return;
    int new_place = 0, old_place = 0;
    for (int k = 0; k < p->songs.count; k++)
    {
        if (!present(first + k)) continue;
        if (k < to) new_place++;
        const int was = k == to ? from : k > to && k <= from ? k - 1 : k < to && k >= from ? k + 1 : k;
        if (was < from) old_place++;
    }
    if (player_move(old_place, new_place)) p->queue = player_queue_revision();
    else p->deck = false;
}

static void shift(int step)
{
    const int first = tape_from(&p->t, p->t.side), at = p->songs.cursor, to = at + step;
    if (to < 0 || to >= p->songs.count) return;
    tape_move(&p->t, first + at, first + to);
    changed_now();
    moved(at, to);
    list_at(&p->songs, to);
}

// ---------------------------------------------------------------------------
// Drawing

static void sheet(bool all)
{
    if (!all) return;
    panel(TOP, 8, 19, 240, 170);
}

static void look_now(tape_look_t *k)
{
    const int at = heard();
    uint32_t pos = 0, limit = tape_limit(p->t.kind);
    if (at >= 0 && p->deck_side == p->t.side)
    {
        for (int i = tape_from(&p->t, p->t.side); i < at; i++) if (present(i)) pos += p->t.song[i].sec;
        pos += now()->np.pos_ms / 1000;
    }
    else if (p->ended && p->deck_side == p->t.side) pos = tape_time(&p->t, p->t.side, NULL);
    *k = (tape_look_t){p->t.kind, p->t.color, p->t.side, p->t.title, p->t.date, pos >= limit ? 256 : pos * 256 / limit, p->turn};
}

static void grab(uint16_t *to)
{
    const uint16_t *fb = utext_fb(TOP);
    for (int j = 0; j < CASSETTE_H; j++) memcpy(to + j * CASSETTE_W, fb + (ART_Y + j) * 256 + ART_X, CASSETTE_W * 2);
}

static void flip_start(int side, bool play)
{
    if (cd() || p->flip) return;
    free(p->old);
    p->old = big_alloc(CASSETTE_W * CASSETTE_H * 2 * 2);
    p->new = p->old ? p->old + CASSETTE_W * CASSETTE_H : NULL;
    if (p->old) { gfx_compose(TOP, true); grab(p->old); gfx_compose(TOP, false); }
    show_side(side);
    p->flip = 1;
    p->play_after = play;
}

// One picture of the tape turning about its middle.
static void flip_draw(const tape_look_t *k)
{
    static const uint8_t width[FLIP + 1] = {216, 209, 187, 153, 108, 56, 8, 56, 108, 153, 187, 209, 216};
    if (p->old && p->flip == 1)
    {
        tape_draw(TOP, ART_X, ART_Y, k, true);
        grab(p->new);
    }
    if (!p->old || p->flip >= FLIP) { tape_draw(TOP, ART_X, ART_Y, k, true); return; }
    const int w = width[p->flip], x0 = ART_X + (CASSETTE_W - w) / 2;
    const uint16_t *from = p->flip < FLIP / 2 ? p->old : p->new;
    uint8_t column[CASSETTE_W];
    for (int i = 0; i < w; i++) column[i] = i * CASSETTE_W / w;
    rect(TOP, ART_X, ART_Y, CASSETTE_W, CASSETTE_H, T->panel);
    uint16_t *fb = utext_fb(TOP);
    for (int j = 0; j < CASSETTE_H; j++)
    {
        uint16_t *d = fb + (ART_Y + j) * 256 + x0;
        const uint16_t *s = from + j * CASSETTE_W;
        for (int i = 0; i < w; i++) d[i] = s[column[i]];
    }
    // The edge that comes to the front.
    if (w < 60) { rect(TOP, x0 - 4, ART_Y + 2, 4, CASSETTE_H - 4, RGB(26,27,30)); rect(TOP, x0 + w, ART_Y + 2, 4, CASSETTE_H - 4, RGB(26,27,30)); }
}

static void below_tape(const char *left, const char *right, const char *hint, bool all)
{
    const char *say = saying();
    uint32_t key = hs(hs(hi(9, all), left), right ? right : "");
    if (part(0, key))
    {
        fill(TOP, 12, 154, 232, 15, T->panel);
        rect(TOP, 12, 154, 232, 15, T->panel);
        if (right && *right)
        {
            label(TOP, 22, 156, 140, left, T->text, LEFT);
            label(TOP, 164, 156, 70, right, T->accent_dark, RIGHT);
        }
        else label(TOP, 14, 156, 228, left, T->text, CENTER);
    }
    if (part(1, hs(hi(say != NULL, 3), say ? say : hint)))
    {
        rect(TOP, 12, 170, 232, 16, T->panel);
        label(TOP, 14, 172, 228, say ? say : hint, say ? T->accent_dark : T->sub, CENTER);
    }
}

static void draw_tape(bool all)
{
    tape_look_t k;
    look_now(&k);
    sheet(all);
    const uint32_t key = hi(hi(hi(hi(p->revision, k.kind), k.color), k.side), p->loaded);
    const uint32_t still = hi(k.wound, k.turn);
    if (p->flip)
    {
        flip_draw(&k);
        if (++p->flip > FLIP)
        {
            p->flip = 0;
            free(p->old);
            p->old = p->new = NULL;
            part(2, key); part(3, still);
            if (p->play_after) play_from(0);
        }
        return;
    }
    if (part(2, key))
    {
        rect(TOP, ART_X, ART_Y, CASSETTE_W, CASSETTE_H, T->panel);
        tape_draw(TOP, ART_X, ART_Y, &k, true);
        part(3, still);
    }
    else if (part(3, still)) tape_draw(TOP, ART_X, ART_Y, &k, false);
}

static void side_text(char *out, size_t size)
{
    char used[12], limit[12];
    minutes(used, sizeof(used), tape_time(&p->t, p->t.side, NULL));
    minutes(limit, sizeof(limit), tape_limit(p->t.kind));
    if (cd()) snprintf(out, size, "%s / %s", used, limit);
    else snprintf(out, size, language_en ? "Side %c  %s / %s" : "%c면  %s / %s", 'A' + p->t.side, used, limit);
}

static void draw_hands(const char *hint, bool all)
{
    char left[48], right[24] = "";
    side_text(left, sizeof(left));
    if (heard() >= 0 && p->deck_side == p->t.side)
    {
        char at[12];
        minutes(at, sizeof(at), now()->np.pos_ms / 1000);
        snprintf(right, sizeof(right), "%s %s", now()->np.state == PS_PLAYING ? "▶" : "Ⅱ", at);
    }
    below_tape(left, right, hint, all);
}

static void draw_shelf(bool all)
{
    title(TX("믹스테이프", "Mixtapes"));
    inside(false);
    action(p->tapes ? TX("열기", "Open") : "");
    if (all) floor_draw();
    list_draw(&p->shelf, all, TX("테이프가 아직 없어요", "No tapes yet"));
    btn(B_NEW, 6, 171, 119, 18, false, TX("새 테이프", "New tape"));
    btn(B_DROP, 131, 171, 119, 18, false, TX("버리기", "Bin it"));
    draw_tape(all);
    char left[48];
    if (p->loaded && p->shown >= 0)
    {
        char used[12];
        minutes(used, sizeof(used), tape_time(&p->t, 0, NULL) + tape_time(&p->t, 1, NULL));
        snprintf(left, sizeof(left), language_en ? p->t.count == 1 ? "%d song  %s" : "%d songs  %s" : "%d곡  %s", p->t.count, used);
    }
    else snprintf(left, sizeof(left), "%s", p->tapes ? "" : TX("빈 테이프", "A blank tape"));
    below_tape(left, NULL, p->tapes ? TX("A 꺼내기   X 새 테이프   Y 버리기", "A Take out   X New   Y Bin") : TX("X 새 테이프", "X New tape"), all);
}

static uint32_t shelf_key(int i)
{
    const spine_t *t = p->tape + i;
    return hs(hs(hi(hi(t->kind, t->color), t->read), t->read ? t->title : t->file), t->date);
}

static void shelf_row(int i, int x, int y, int w, bool on)
{
    const spine_t *t = p->tape + i;
    const tape_look_t k = {.kind = t->kind, .color = t->color, .title = t->read ? t->title : "", .date = t->date};
    // The chosen one is pulled out a little.
    tape_spine(BOT, x + (on ? 0 : 6), y - 3, w - 8, &k);
}

static uint32_t song_key(int i)
{
    const tape_song_t *s = p->t.song + tape_from(&p->t, p->t.side) + i;
    return hs(hs(hi(hi(s->sec, s->flags), hi(i, heard() == s - p->t.song)), tape_str(&p->t, s->title)), tape_str(&p->t, s->path));
}

static void song_name(int i, char *out, size_t size)
{
    const tape_song_t *s = p->t.song + i;
    const char *title = tape_str(&p->t, s->title);
    if (*title) { clip_text(out, size, title); return; }
    const char *path = tape_str(&p->t, s->path), *name = strrchr(path, '/');
    clip_text(out, size, name ? name + 1 : path);
    char *dot = strrchr(out, '.');
    if (dot && dot > out) *dot = 0;
}

static void song_row(int i, int x, int y, int w, bool on)
{
    const int at = tape_from(&p->t, p->t.side) + i;
    const tape_song_t *s = p->t.song + at;
    const bool gone = s->flags & TAPE_GONE, heard_now = heard() == at;
    const uint16_t ink = on ? T->sel_text : gone ? T->sub : T->text;
    const uint16_t c = gone ? T->line : tape_song_color(i);
    char name[TAPE_TITLE], time[12] = "--:--";
    rect(BOT, x + 1, y, 8, 12, blend(c, RGB(0, 0, 0), 90));
    rect(BOT, x + 2, y + 1, 6, 10, c);
    if (heard_now) kit_triangle(BOT, x + 14, y + 2, 5, 8, 1, ink);
    if (gone) snprintf(time, sizeof(time), "%s", TX("없음", "Gone"));
    else if (s->flags & TAPE_TIMED) minutes(time, sizeof(time), s->sec);
    song_name(at, name, sizeof(name));
    const int from = x + (heard_now ? 23 : 14);
    label(BOT, from, y, x + 170 - from, name, ink, LEFT);
    label(BOT, x + 172, y, 32, time, on ? ink : T->sub, RIGHT);
    for (int k = 0; k < 3; k++) rect(BOT, x + 214, y + 2 + k * 4, 10, 1, on ? T->sel_text : T->sub);
}

static void draw_bar(bool all)
{
    const int side = p->t.side, first = tape_from(&p->t, side), to = tape_to(&p->t, side), at = heard();
    const uint32_t used = tape_time(&p->t, side, NULL), limit = tape_limit(p->t.kind), whole = used > limit ? used : limit;
    tape_look_t k;
    look_now(&k);
    const int mark = at >= 0 && p->deck_side == side ? (int)((uint64_t)k.wound * limit * 242 / whole / 256) : -1;
    if (!part(4, hi(hi(p->revision, mark), all))) return;
    fill(BOT, 4, 48, 248, 15, T->panel);
    rect(BOT, 6, 50, 244, 11, blend(T->line, T->text, 120));
    rect(BOT, 7, 51, 242, 9, blend(T->line, T->text, 40));
    uint32_t sum = 0;
    int x = 0;
    for (int i = first; i < to; i++)
    {
        sum += p->t.song[i].sec;
        const int next = (uint64_t)sum * 242 / whole;
        if (next > x)
        {
            rect(BOT, 7 + x, 51, next - x, 9, p->t.song[i].flags & TAPE_GONE ? T->line : tape_song_color(i - first));
            if (next - x > 2) rect(BOT, 7 + next - 1, 51, 1, 9, blend(tape_song_color(i - first), RGB(0,0,0), 90));
        }
        x = next;
    }
    // Where the tape would have ended.
    if (used > limit) rect(BOT, 7 + (uint64_t)limit * 242 / whole, 49, 1, 13, warning());
    if (mark >= 0)
    {
        rect(BOT, 6 + mark, 48, 3, 15, T->panel);
        rect(BOT, 7 + mark, 48, 1, 15, T->text);
    }
}

static void room_text(char *out, size_t size, bool *over)
{
    const uint32_t used = tape_time(&p->t, p->t.side, NULL), limit = tape_limit(p->t.kind);
    char t[32];
    *over = used > limit;
    spoken(t, sizeof(t), *over ? used - limit : limit - used);
    if (*over) snprintf(out, size, TX("%s 넘쳤어요", "Over by %s"), t);
    else if (used == limit) snprintf(out, size, "%s", TX("꽉 찼어요", "Full"));
    else snprintf(out, size, TX("남은 자리 %s", "Room left %s"), t);
}

static void draw_room(int slot, int y, int w)
{
    char t[48];
    bool over;
    room_text(t, sizeof(t), &over);
    if (!part(slot, hs(hi(over, w), t))) return;
    fill(BOT, 4, y, w, 18, T->panel);
    label(BOT, 7, y + 3, w - 4, t, over ? warning() : T->accent_dark, LEFT);
}

static bool side_playing(void) { return heard() >= 0 && now()->np.state == PS_PLAYING && p->deck_side == p->t.side; }

static void draw_side(bool all)
{
    static char name[16];
    title(TX("믹스테이프", "Mixtape"));
    inside(true);
    action(p->t.changed ? TX("저장", "Save") : side_playing() ? TX("멈춤", "Pause") : TX("듣기", "Play"));
    if (all) floor_draw();
    if (!cd())
    {
        // While a song is carried there, the other side lights up instead.
        btn(B_A, 6, 26, 60, 20, !p->t.side != p->carry, TX("A면", "Side A"));
        btn(B_B, 69, 26, 60, 20, p->t.side != p->carry, TX("B면", "Side B"));
    }
    else
    {
        snprintf(name, sizeof(name), language_en ? p->t.count == 1 ? "%d song" : "%d songs" : "모두 %d곡", p->t.count);
        if (part(5, hs(3, name))) { fill(BOT, 4, 26, 125, 20, T->panel); label(BOT, 8, 30, 118, name, T->text, LEFT); }
    }
    static const char *const ko[] = {"60분", "90분", "80분"}, *const en[] = {"60 min", "90 min", "80 min"};
    btn(B_LONG, 152, 26, 48, 20, false, language_en ? en[p->t.kind] : ko[p->t.kind]);
    btn(B_MEDIUM, 203, 26, 47, 20, false, cd() ? "CD" : TX("테이프", "Tape"));
    draw_bar(all);
    zone(B_BAR, 6, 48, 244, 14);
    list_draw(&p->songs, all, TX("아직 빈 면이에요", "This side is empty"));
    draw_room(6, 169, 126);
    btn(B_ADD, 134, 168, 52, 20, false, TX("곡 넣기", "Add"));
    btn(B_LABEL, 190, 168, 60, 20, false, TX("속지 쓰기", "Label"));
    draw_tape(all);
    const char *hint = cd() ? side_playing() ? TX("A 멈춤   X 속지 쓰기", "A Pause   X Label") : TX("A 재생   X 속지 쓰기", "A Play   X Label") :
        side_playing() ? TX("A 멈춤   Y 뒤집기   X 속지 쓰기", "A Pause   Y Turn over   X Label") : TX("A 재생   Y 뒤집기   X 속지 쓰기", "A Play   Y Turn over   X Label");
    if (p->shift) hint = cd() ? TX("위아래로 옮기기", "Up, down: move the song") : TX("위아래로 옮기기   ← → 다른 면", "Up, down: move   ← → other side");
    else if (p->ended && p->deck_side == p->t.side && !cd() && tape_time(&p->t, !p->t.side, NULL))
        hint = p->t.side ? TX("B면이 끝났어요   Y 뒤집어 듣기", "Side B is over   Y Turn over") : TX("A면이 끝났어요   Y 뒤집어 듣기", "Side A is over   Y Turn over");
    draw_hands(hint, all);
}

// ---- Choosing songs

static int pick_count(void) { return p->from_folder ? p->visible_count : player_queue_len(); }

static bool pick_song(int i, song_t *s, char path[512])
{
    memset(s, 0, sizeof(*s));
    if (i < 0 || i >= pick_count()) return false;
    if (!p->from_folder) return player_queue_song(i, s, path);
    const int e = p->visible[i];
    if (p->folder.entries[e].dir) return false;
    snprintf(path, 512, "%s", browser_path(&p->folder, e));
    s->path = path;
    return true;
}

static bool pick_dir(int i) { return p->from_folder && i < p->visible_count && p->folder.entries[p->visible[i]].dir; }

// Whether a row is on the tape already; remembered for the rows on screen.
static int pick_on_tape(int i)
{
    static struct { int row, at; uint32_t key; } seen[PICK_ROWS];
    const uint32_t key = hi(hi(p->revision, p->from_folder ? p->folder.revision : player_queue_revision()), p->from_folder);
    const int n = i % PICK_ROWS;
    if (seen[n].row != i || seen[n].key != key)
    {
        song_t s;
        seen[n].row = i;
        seen[n].key = key;
        seen[n].at = pick_song(i, &s, path_a) ? find_on_tape(s.path, s.first, s.end) : -1;
    }
    return seen[n].at;
}

static uint32_t pick_key(int i)
{
    return hi(hi(pick_on_tape(i) + 1, p->from_folder ? p->folder.revision : player_queue_revision()), i * 2 + p->from_folder);
}

static void pick_row(int i, int x, int y, int w, bool on)
{
    const uint16_t ink = on ? T->sel_text : T->text;
    char name[TAPE_TITLE], time[12] = "";
    if (pick_dir(i))
    {
        const uint16_t c = RGB(236,168,70);
        rect(BOT, x + 1, y + 1, 5, 2, blend(c, 0x8000, 90));
        rect(BOT, x + 1, y + 2, 11, 9, blend(c, 0x8000, 90));
        rect(BOT, x + 2, y + 4, 9, 6, c);
        clip_text(name, sizeof(name), p->folder.entries[p->visible[i]].name);
        const size_t n = strlen(name);
        if (n && name[n - 1] == '/') name[n - 1] = 0;
        label(BOT, x + 18, y, w - 22, name, ink, LEFT);
        return;
    }
    const int at = pick_on_tape(i);
    song_t s;
    if (!pick_song(i, &s, path_a)) return;
    if (s.title && *s.title) clip_text(name, sizeof(name), s.title);
    else
    {
        const char *slash = strrchr(s.path, '/');
        clip_text(name, sizeof(name), slash ? slash + 1 : s.path);
        char *dot = strrchr(name, '.');
        if (dot && dot > name) *dot = 0;
    }
    rect(BOT, x + 1, y + 1, 9, 1, ink); rect(BOT, x + 1, y + 9, 9, 1, ink);
    rect(BOT, x + 1, y + 1, 1, 9, ink); rect(BOT, x + 9, y + 1, 1, 9, ink);
    if (at >= 0) rect(BOT, x + 3, y + 3, 5, 5, ink);
    if (at >= 0)
    {
        if (p->t.song[at].flags & TAPE_TIMED) minutes(time, sizeof(time), p->t.song[at].sec);
        if (!cd())
        {
            char side[8];
            snprintf(side, sizeof(side), language_en ? "%c" : "%c면", at < p->t.split ? 'A' : 'B');
            label(BOT, x + w - 62, y, 26, side, on ? ink : T->sub, LEFT);
        }
        label(BOT, x + w - 36, y, 32, time, on ? ink : T->sub, RIGHT);
    }
    label(BOT, x + 18, y, w - 84, name, ink, LEFT);
}

static void draw_pick(bool all)
{
    title(TX("곡 넣기", "Add songs"));
    inside(true);
    action(TX("완료", "Done"));
    if (all) floor_draw();
    btn(B_QUEUE, 6, 25, 60, 18, !p->from_folder, TX("대기열", "Queue"));
    btn(B_FOLDER, 69, 25, 60, 18, p->from_folder, TX("폴더", "Folder"));
    p->choice.count = pick_count();
    if (p->from_folder)
    {
        btn(B_UP, 203, 25, 47, 18, false, TX("위로", "Up"));
        static char where[64];
        size_t n = strlen(p->folder.cwd);
        const char *from = p->folder.cwd + (n ? n - 1 : 0);
        while (from > p->folder.cwd && from[-1] != '/') from--;
        clip_text(where, sizeof(where), n ? from : TX("카드", "Cards"));
        if (part(7, hs(1, where))) { fill(BOT, 132, 25, 70, 18, T->panel); label(BOT, 134, 28, 66, where, T->sub, RIGHT); }
    }
    else if (part(7, 2)) fill(BOT, 132, 25, 120, 18, T->panel);
    list_draw(&p->choice, all, p->from_folder ? TX("여기에는 곡이 없어요", "No songs here") : TX("대기열이 비어 있어요", "The queue is empty"));
    draw_room(6, 170, 150);
    btn(B_ALL, 172, 171, 78, 18, p->bulk >= 0, p->bulk >= 0 ? TX("그만", "Stop") : TX("모두 넣기", "Add all"));
    draw_tape(all);
    draw_hands(TX("A 넣기   Y 폴더   X 모두 넣기", "A Add   Y Folder   X Add all"), all);
}

static void draw(bool all)
{
    if (p->view == SHELF) draw_shelf(all);
    else if (p->view == SIDE) draw_side(all);
    else draw_pick(all);
}

// ---------------------------------------------------------------------------
// What is chosen

static void show(int view)
{
    p->view = view;
    p->bulk = -1;
    p->drag = false;
    redraw_all();
}

static bool folder_filter(void)
{
    free(p->visible);
    p->visible_count = 0;
    p->visible = malloc((p->folder.count + 1) * sizeof(*p->visible));
    if (!p->visible) return false;
    for (int i = 0; i < p->folder.count && i < 65535; i++)
        if (p->folder.entries[i].dir || (music_view_kind(p->folder.entries[i].name) == FILE_MUSIC && decoder_supported(p->folder.entries[i].name)))
            p->visible[p->visible_count++] = i;
    p->choice.count = p->visible_count;
    list_at(&p->choice, 0);
    p->choice.top = 0;
    p->revision++;
    return true;
}

static void folder_open(void)
{
    if (!p->folder.entries)
    {
        // Where the music that plays comes from, or the music folder.
        const now_playing_t *np = &now()->np;
        path_a[0] = 0;
        if (np->valid) snprintf(path_a, sizeof(path_a), "%s", np->path);
        char *slash = strrchr(path_a, '/');
        if (slash) slash[1] = 0;
        if (!*path_a || strlen(path_a) > 200 || !browser_open(&p->folder, path_a))
        {
            snprintf(path_a, sizeof(path_a), "%sMusic/", card());
            if (!browser_open(&p->folder, path_a)) browser_open(&p->folder, card());
        }
    }
    folder_filter();
}

static void folder_up(void)
{
    browser_up(&p->folder);
    const int at = p->folder.cursor;
    folder_filter();
    for (int i = 0; i < p->visible_count; i++) if (p->visible[i] == at) list_at(&p->choice, i);
}

static void pick_source(bool folder)
{
    if (p->bulk >= 0) p->bulk = -1;
    p->from_folder = folder;
    if (folder) folder_open();
    p->choice.count = pick_count();
    list_at(&p->choice, folder ? 0 : player_queue_pos());
    p->revision++;
}

static void step_back(void)
{
    if (p->view == PICK)
    {
        show(SIDE);
        p->songs.count = tape_to(&p->t, p->t.side) - tape_from(&p->t, p->t.side);
        return;
    }
    if (!save(true)) return;
    static char keep[160];
    snprintf(keep, sizeof(keep), "%s", p->file);
    shelf_scan(keep);
    show(SHELF);
    if (p->tapes) { p->shown = p->shelf.cursor; shelf_read(p->tape + p->shelf.cursor); }
    else { table_clear(); }
}

static void other_side_answer(int choice)
{
    song_t s;
    if (choice != 0 || !pick_song(p->refused, &s, path_a)) return;
    if (put_on(&s, true) == ADDED) toast(p->t.side ? TX("A면에 넣었어요", "On side A") : TX("B면에 넣었어요", "On side B"));
}

static void refused(int why)
{
    toast(why == NO_ROOM ? TX("자리가 모자라요", "No room for it") : TX("읽을 수 없는 곡이에요", "Cannot read this song"));
}

static void pick_toggle(int i)
{
    if (pick_dir(i))
    {
        p->folder.cursor = p->visible[i];
        if (browser_enter(&p->folder)) folder_filter();
        return;
    }
    song_t s;
    const int at = pick_on_tape(i);
    if (at >= 0) { take_off(at); return; }
    if (!pick_song(i, &s, path_a)) return;
    const int r = put_on(&s, false);
    if (r == NO_ROOM_OTHER)
    {
        static const char *items[2];
        p->refused = i;
        items[0] = p->t.side ? TX("A면에 넣기", "Put on side A") : TX("B면에 넣기", "Put on side B");
        items[1] = TX("그만두기", "Leave it");
        ask(p->t.side ? TX("B면에는 자리가 모자라요", "No room on side B") : TX("A면에는 자리가 모자라요", "No room on side A"), items, 2, other_side_answer);
    }
    else if (r != ADDED) refused(r);
}

static void bulk_start(void)
{
    if (p->bulk >= 0) { p->bulk = -1; return; }
    p->bulk = 0;
    p->bulk_added = p->bulk_left = 0;
}

static void add_answer(int choice)
{
    if (choice < 0) return;
    if (choice == 0)
    {
        const now_playing_t *np = &now()->np;
        song_t s;
        if (!np->valid || !player_queue_song(player_queue_pos(), &s, path_a)) { toast(TX("지금 듣는 곡이 없어요", "Nothing is playing")); return; }
        if (find_on_tape(s.path, s.first, s.end) >= 0) { toast(TX("이미 들어 있는 곡이에요", "Already on this tape")); return; }
        const int side = p->t.side, r = put_on(&s, true);
        if (r != ADDED) { refused(r); return; }
        if (tape_to(&p->t, side) - tape_from(&p->t, side) != p->songs.count) return;
        p->songs.count = tape_to(&p->t, side) - tape_from(&p->t, side);
        list_at(&p->songs, p->songs.count - 1);
        return;
    }
    show(PICK);
    pick_source(choice == 3);
    if (choice == 2) bulk_start();
}

static void add_songs(void)
{
    static const char *items[4];
    items[0] = TX("지금 듣는 곡", "Song playing now");
    items[1] = TX("대기열에서 고르기", "Pick from the queue");
    items[2] = TX("대기열 모두", "The whole queue");
    items[3] = TX("폴더에서 고르기", "Pick from a folder");
    ask(TX("곡 넣기", "Add songs"), items, 4, add_answer);
}

static void today(char *out, size_t size)
{
    int y, m, d, h, mi, s;
    clock_now(&y, &m, &d, &h, &mi, &s);
    out[0] = 0;
    if (y > 2000) snprintf(out, size, "'%02d. %d. %d", y % 100, m, d);
}

static void new_written(const char *text)
{
    if (!text) return;
    char title[TAPE_TITLE];
    clip_text(title, sizeof(title), text);
    table_clear();
    tape_new(&p->t, sp.tape & 3 ? (sp.tape & 3) - 1 : TAPE_C60);
    p->t.color = p->tapes % TAPE_COLORS;
    snprintf(p->t.title, sizeof(p->t.title), "%s", title);
    today(p->t.date, sizeof(p->t.date));
    p->loaded = true;
    p->t.changed = *title != 0;
    p->edited = ms();
    show_side(0);
    show(SIDE);
}

static void new_tape(void)
{
    ask_text(TX("새 테이프", "New tape"), "", TAPE_TITLE - 1, TX("테이프 제목", "A title for the tape"), new_written);
}

static void open_tape(void)
{
    if (!p->tapes) { new_tape(); return; }
    if (p->shown != p->shelf.cursor || !p->loaded)
        if (!table_load(p->shelf.cursor)) { toast(TX("이 테이프를 읽지 못했어요", "Could not read this tape")); return; }
    p->edited = ms();
    show(SIDE);
}

static void bin_answer(int choice)
{
    if (choice != 0 || !p->tapes) return;
    static char file[220];
    snprintf(file, sizeof(file), "%s", p->tape[p->shelf.cursor].file);
    if (p->deck && p->shown == p->shelf.cursor) deck_off();
    table_clear();
    snprintf(path_a, sizeof(path_a), DRAWER FOLDER "%s", file);
    if (!notes_trash_file(path_a, clock_minutes())) save_failed_notice();
    else toast(TX("휴지통에 넣었어요", "Moved to the bin"));
    shelf_scan(NULL);
    show(SHELF);
}

static void bin_tape(void)
{
    static const char *items[2];
    static char question[64];
    if (!p->tapes) return;
    items[0] = TX("휴지통에 넣기", "Move to the bin");
    items[1] = TX("그만두기", "Keep it");
    clip_text(question, sizeof(question), p->tape[p->shelf.cursor].title);
    ask(question, items, 2, bin_answer);
}

static void title_written(const char *text)
{
    if (!text || !strcmp(text, p->t.title)) return;
    clip_text(p->t.title, sizeof(p->t.title), text);
    p->renamed = true;
    changed_now();
}

static void date_written(const char *text)
{
    if (!text) return;
    clip_text(p->t.date, sizeof(p->t.date), text);
    changed_now();
}

static void color_answer(int choice)
{
    if (choice < 0) return;
    p->t.color = choice;
    changed_now();
}

static void label_answer(int choice)
{
    static const char *items[TAPE_COLORS];
    if (choice == 0) ask_text(TX("제목", "Title"), p->t.title, TAPE_TITLE - 1, TX("테이프 제목", "A title for the tape"), title_written);
    else if (choice == 1) ask_text(TX("날짜나 이름", "Date or name"), p->t.date, TAPE_DATE - 1, TX("날짜, 받는 사람", "A date, or who it is for"), date_written);
    else if (choice == 2)
    {
        items[0] = TX("검정", "Black"); items[1] = TX("파랑", "Blue"); items[2] = TX("흰색", "White"); items[3] = TX("자주", "Wine");
        ask(TX("색", "Colour"), items, TAPE_COLORS, color_answer);
    }
}

static void write_label(void)
{
    static const char *items[3];
    items[0] = TX("제목", "Title"); items[1] = TX("날짜나 이름", "Date or name"); items[2] = TX("색", "Colour");
    ask(TX("속지 쓰기", "The label"), items, 3, label_answer);
}

static void set_kind(int kind)
{
    tape_set_kind(&p->t, kind);
    sp.tape = (sp.tape & ~3) | (kind + 1);
    prefs_changed();
    p->deck = false;
    p->look = 0;
    changed_now();
    show_side(p->t.side);
    redraw_all();
}

static void turn_over(int side)
{
    if (cd() || p->flip) return;
    const bool on = p->ended && p->deck_side != side;
    if (side == p->t.side) return;
    flip_start(side, on);
}

static void song_answer(int choice)
{
    const int i = tape_from(&p->t, p->t.side) + p->songs.cursor;
    if (choice < 0 || !p->songs.count) return;
    if (choice == 0) play_from(i);
    else if (choice == 1) take_off(i);
    else to_other_side(i);
}

static void song_menu(void)
{
    static const char *items[3];
    static char name[TAPE_TITLE];
    song_name(tape_from(&p->t, p->t.side) + p->songs.cursor, name, sizeof(name));
    items[0] = TX("여기부터 듣기", "Play from here");
    items[1] = TX("빼기", "Take off");
    items[2] = p->t.side ? TX("A면으로 옮기기", "Move to side A") : TX("B면으로 옮기기", "Move to side B");
    ask(name, items, cd() ? 2 : 3, song_answer);
}

static void menu_answer(int choice)
{
    if (choice >= 0 && !p->songs.count) choice += 2;
    const int i = tape_from(&p->t, p->t.side) + p->songs.cursor;
    switch (choice)
    {
    case 0: take_off(i); break;
    case 1: if (cd()) toast(TX("한 면뿐이에요", "It has only one side")); else to_other_side(i); break;
    case 2: add_songs(); break;
    case 3: write_label(); break;
    case 4: set_kind(p->t.kind == TAPE_C60 ? TAPE_C90 : TAPE_C60); break;
    case 5: set_kind(cd() ? TAPE_C60 : TAPE_CD); break;
    }
}

static void menu(void)
{
    static const char *items[6];
    items[0] = TX("이 곡 빼기", "Take this off");
    items[1] = p->t.side ? TX("A면으로 옮기기", "Move to side A") : TX("B면으로 옮기기", "Move to side B");
    items[2] = TX("곡 넣기", "Add songs");
    items[3] = TX("속지 쓰기", "The label");
    items[4] = p->t.kind == TAPE_C60 ? TX("90분으로 바꾸기", "Make it 90 min") : TX("60분으로 바꾸기", "Make it 60 min");
    items[5] = cd() ? TX("테이프로 바꾸기", "Make it a tape") : TX("CD로 바꾸기", "Make it a CD");
    const int skip = p->songs.count ? 0 : 2;
    ask(TX("믹스테이프", "Mixtape"), items + skip, 6 - skip, menu_answer);
}

static void play_at(int x)
{
    const int first = tape_from(&p->t, p->t.side), to = tape_to(&p->t, p->t.side);
    const uint32_t used = tape_time(&p->t, p->t.side, NULL), limit = tape_limit(p->t.kind), whole = used > limit ? used : limit;
    uint32_t want = x <= 7 ? 0 : (uint64_t)(x - 7) * whole / 242, sum = 0;
    for (int i = first; i < to; i++)
    {
        if (want < sum + p->t.song[i].sec)
        {
            list_at(&p->songs, i - first);
            if (heard() == i) player_seek_ms((want - sum) * 1000);
            else play_from(i);
            return;
        }
        sum += p->t.song[i].sec;
    }
}

static int bar_x;
static void event(int id)
{
    if (p->view == SHELF)
    {
        if (id == B_NEW || id == EV_MENU) new_tape();
        else if (id == B_DROP) bin_tape();
        else if (id == EV_ACTION) open_tape();
        return;
    }
    if (p->view == PICK)
    {
        if (id == EV_ACTION || id == EV_MENU) step_back();
        else if (id == B_QUEUE || id == B_FOLDER) pick_source(id == B_FOLDER);
        else if (id == B_UP) folder_up();
        else if (id == B_ALL) bulk_start();
        return;
    }
    switch (id)
    {
    case EV_ACTION: if (p->t.changed) { if (save(true)) toast(TX("저장했어요", "Saved")); } else play_or_pause(); break;
    case EV_MENU: menu(); break;
    case B_A: case B_B: turn_over(id - B_A); break;
    case B_LONG: if (!cd()) set_kind(p->t.kind == TAPE_C60 ? TAPE_C90 : TAPE_C60); break;
    case B_MEDIUM: set_kind(cd() ? TAPE_C60 : TAPE_CD); break;
    case B_BAR: play_at(bar_x); break;
    case B_ADD: add_songs(); break;
    case B_LABEL: write_label(); break;
    }
}

// ---------------------------------------------------------------------------
// Keys and stylus

static bool drag_row(const pad_t *k)
{
    list_t *l = &p->songs;
    if (k->tap && k->x >= 208 && k->x < 242 && k->y >= l->y && k->y < l->y + SIDE_ROWS * LIST_ROW)
    {
        const int at = l->top + (k->y - l->y) / LIST_ROW;
        if (at >= l->count) return false;
        p->drag = true;
        p->drag_from = p->drag_at = at;
        l->cursor = at;
        p->drag_time = ms();
        return true;
    }
    if (!p->drag) return false;
    const bool over = !cd() && k->y >= 24 && k->y < 48 && k->x >= (p->t.side ? 6 : 69) && k->x < (p->t.side ? 66 : 129);
    p->carry = over && k->touch;
    if (k->touch)
    {
        // Beyond the edges the list moves on.
        if (ms() - p->drag_time > 120)
        {
            if (k->y < l->y && l->top) { l->top--; p->drag_time = ms(); }
            if (k->y >= l->y + SIDE_ROWS * LIST_ROW && l->top + SIDE_ROWS < l->count) { l->top++; p->drag_time = ms(); }
        }
        int y = k->y < l->y ? l->y : k->y, to = l->top + (y - l->y) / LIST_ROW;
        if (to >= l->top + SIDE_ROWS) to = l->top + SIDE_ROWS - 1;
        if (to >= l->count) to = l->count - 1;
        if (to != p->drag_at)
        {
            const int first = tape_from(&p->t, p->t.side);
            tape_move(&p->t, first + p->drag_at, first + to);
            p->drag_at = l->cursor = to;
            changed_now();
        }
        return true;
    }
    p->drag = false;
    moved(p->drag_from, p->drag_at);
    // Let go over the other side's button: it moves there.
    if (k->lift && over) to_other_side(tape_from(&p->t, p->t.side) + p->drag_at);
    return true;
}

static bool input(const pad_t *k)
{
    p->shift = k->held & (sp.left ? KEY_R : KEY_L);
    if (p->flip) return true;
    if (k->tap) p->strip_back = k->y < STRIP && k->x < 55;
    if (k->tap || k->touch) bar_x = k->x;
    if (p->view != SHELF && (k->down & KEY_B)) { step_back(); return true; }
    if (p->view == SHELF)
    {
        if (k->down & KEY_X) { new_tape(); return true; }
        if (k->down & KEY_Y) { bin_tape(); return true; }
        const int r = list_input(&p->shelf, k);
        if (r >= 0) open_tape();
        return r != -1;
    }
    if (p->view == PICK)
    {
        if (k->down & KEY_X) { bulk_start(); return true; }
        if (k->down & KEY_Y) { pick_source(!p->from_folder); return true; }
        if (p->from_folder && (k->down & KEY_LEFT)) { folder_up(); return true; }
        p->choice.count = pick_count();
        const int r = list_input(&p->choice, k);
        if (r >= 0) pick_toggle(r);
        return r != -1;
    }
    if (drag_row(k)) return true;
    if (p->shift)
    {
        if (k->rep & KEY_UP) shift(-1);
        else if (k->rep & KEY_DOWN) shift(1);
        else if ((k->down & (KEY_LEFT | KEY_RIGHT)) && p->songs.count) to_other_side(tape_from(&p->t, p->t.side) + p->songs.cursor);
        return !(k->tap || k->touch || k->lift);
    }
    if (k->down & KEY_Y) { if (!cd()) turn_over(!p->t.side); return true; }
    if (k->down & KEY_X) { write_label(); return true; }
    if (k->down & KEY_A) { play_or_pause(); return true; }
    const int r = list_input(&p->songs, k);
    if (r >= 0) song_menu();
    return r != -1;
}

static bool bulk_step(void)
{
    song_t s;
    if (p->bulk >= pick_count())
    {
        static char done[64];
        if (p->bulk_left) snprintf(done, sizeof(done), TX("%d곡 넣었어요, %d곡은 자리가 없어요", "%d added, no room for %d"), p->bulk_added, p->bulk_left);
        else snprintf(done, sizeof(done), TX("%d곡 넣었어요", "%d added"), p->bulk_added);
        toast(done);
        p->bulk = -1;
        return true;
    }
    const int i = p->bulk++;
    if (!pick_song(i, &s, path_a) || find_on_tape(s.path, s.first, s.end) >= 0) return true;
    const int r = put_on(&s, true);
    if (r == ADDED) p->bulk_added++;
    else if (r == NO_ROOM) p->bulk_left++;
    list_at(&p->choice, i);
    return true;
}

// Looks for one song on the card and asks its length.
static bool look_step(void)
{
    static char album[TAPE_TITLE];
    while (p->look < p->t.count)
    {
        tape_song_t *t = p->t.song + p->look;
        if ((t->flags & TAPE_LOOKED) && (t->flags & (TAPE_TIMED | TAPE_MEASURED | TAPE_GONE))) { p->look++; continue; }
        song_t s;
        const bool ok = song_of(p->look, &s, path_a, album);
        if (!(t->flags & TAPE_LOOKED))
        {
            char *star = ok ? strrchr(path_a, '*') : NULL;
            if (star) *star = 0;
            t->flags |= TAPE_LOOKED;
            if (!ok || !file_there(path_a)) t->flags |= TAPE_GONE;
            else if (t->flags & TAPE_TIMED) { p->look++; return false; }
            return true;
        }
        memset(&info, 0, sizeof(info));
        pump();
        const uint32_t sec = decoder_probe(path_a, &info) ? seconds(&info, s.first, s.end) : 0;
        const bool was = p->t.changed;
        tape_set_length(&p->t, p->look, sec);
        if (p->t.changed && !was) { p->timed = true; p->t.changed = false; }
        p->revision++;
        p->look++;
        return true;
    }
    return false;
}

static bool tick(void)
{
    static uint32_t turned;
    bool dirty = false;
    if (!pressed(EV_BACK)) p->strip_back = false;
    if (p->flip) return true;
    // The side is over when the player has stopped by itself.
    if (p->deck)
    {
        if (!on_deck()) { p->deck = false; dirty = true; }
        else if (player_playing()) p->was_playing = true;
        else if (p->was_playing && now()->np.state == PS_STOPPED) { p->was_playing = false; p->ended = true; p->revision++; dirty = true; }
    }
    if (side_playing() && ms() - turned >= 80)
    {
        turned = ms();
        p->turn = (p->turn + 2) % 96;
        dirty = true;
    }
    if (p->drag || !player_ready()) return dirty;
    if (p->view == PICK && p->bulk >= 0) return bulk_step();
    if (p->view == SHELF)
    {
        for (int i = p->shelf.top; i < p->shelf.top + SHELF_ROWS && i < p->tapes; i++)
            if (!p->tape[i].read) { shelf_read(p->tape + i); return true; }
        if (p->tapes && p->shown != p->shelf.cursor && !p->shelf.touch)
        {
            table_load(p->shelf.cursor);
            return true;
        }
        if (p->loaded && !p->shelf.touch && look_step()) return true;
        return dirty;
    }
    if (p->loaded && look_step()) return true;
    if (p->t.changed && ms() - p->edited > 15000) { save(false); return true; }
    return dirty;
}

// ---------------------------------------------------------------------------

static bool page_open(const char *arg)
{
    if (!p && !(p = calloc(1, sizeof(*p)))) return false;
    p->shelf = (list_t){.y = 26, .rows = SHELF_ROWS, .row = shelf_row, .key = shelf_key};
    p->songs = (list_t){.y = 65, .rows = SIDE_ROWS, .row = song_row, .key = song_key};
    p->choice = (list_t){.y = 47, .rows = PICK_ROWS, .row = pick_row, .key = pick_key};
    p->repeat = p->bulk = p->shown = -1;
    const char *name = arg ? strrchr(arg, '/') : NULL;
    shelf_scan(name ? name + 1 : NULL);
    if (name && p->tapes && !strcasecmp(p->tape[p->shelf.cursor].file, name + 1)) open_tape();
    return true;
}

static bool page_leave(void)
{
    if (p->strip_back && p->view != SHELF) { p->strip_back = false; step_back(); return false; }
    return save(true);
}

static void page_close(void)
{
    if (!p) return;
    if (p->repeat >= 0) deck_off();
    table_clear();
    shelf_clear();
    browser_close(&p->folder);
    free(p->visible);
    free(p->old);
    free(p);
    p = NULL;
    floor_free();
}

const page_t page_tape = {.ko = "믹스테이프", .en = "Mixtape", .open = page_open, .leave = page_leave, .close = page_close, .draw = draw,
                          .event = event, .input = input, .tick = tick};
