// The drawer's frame: which page is open, buttons, questions, the clock and
// the card. Pages draw into the back buffers of both screens; every frame
// reaches the LCD in one copy each (gfx.h).
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <nds.h>
#include "shell.h"
#include "camera.h"
#include "desk_tools.h"
#include "icons.h"
#include "letters.h"
#include "wall.h"
#include "../audio_out.h"
#include "../config.h"
#include "../cover_cache.h"
#include "../flow.h"
#include "../media.h"
#include "../pc_sound.h"
#include "../player.h"
#include "../storage.h"
#include "../ui.h"

const uint16_t note_colors[5] = {RGB(255, 236, 128), RGB(255, 196, 214), RGB(180, 224, 250), RGB(200, 236, 160),
                                 RGB(250, 206, 150)};
const uint16_t palette16[16] = {
    RGB(28, 28, 34), RGB(112, 112, 124), RGB(190, 190, 198), RGB(255, 255, 255), RGB(214, 40, 52), RGB(248, 128, 48),
    RGB(252, 208, 64), RGB(255, 178, 196), RGB(64, 160, 80), RGB(156, 212, 96), RGB(32, 96, 196), RGB(104, 188, 240),
    RGB(112, 72, 168), RGB(196, 128, 216), RGB(126, 78, 44), RGB(240, 206, 164)
};

static const page_t *pages[STUDIO_PAGES] = {
    [STUDIO_HOME] = &page_home, [STUDIO_MEMO] = &page_memo, [STUDIO_STICKY] = &page_sticky,
    [STUDIO_PAINT] = &page_paint, [STUDIO_DIARY] = &page_diary, [STUDIO_FLIP] = &page_flip, [STUDIO_TAPE] = &page_tape,
    [STUDIO_SYNC] = &page_sync, [STUDIO_VOICE] = &page_voice, [STUDIO_PHOTO] = &page_photo,
    [STUDIO_BROWSE] = &page_browse, [STUDIO_DESK] = &page_desk, [STUDIO_STAMP] = &page_stamp,
    [STUDIO_RENAME] = &page_rename, [STUDIO_REPLAY] = &page_replay,
#ifndef DRAWER_DS
    [STUDIO_TOYS] = &page_toys, [STUDIO_SCAN] = &page_scan, [STUDIO_MONTH] = &page_month
#endif
};

enum { DEPTH = 6, ZONES = 72, PARTS = 48 };
static int current = -1;
static uint8_t trail[DEPTH];
static int depth;
static const app_model_t *model;
static bool fresh = true, fresh_below, out_wanted, touching;
static uint16_t *top_buffer;
static uint32_t part_key[PARTS];
static uint64_t part_ok;
static struct { int16_t x, y, w, h; int id; uint32_t key; bool drawn; } zones[ZONES];
static int zone_count, zone_drawn, focused = -1, held_id = -1;
static char strip_title[48], strip_action[24], toast_text[64], head_left[96], head_right[64];
static bool own_title, own_action, own_toast, within;
static uint32_t toast_until, clock_ms, last_ticks;
static struct { const char *title, *about; const char *items[10]; int count, at; answer_t done; } question;
static struct { char title[48], hint[64], text[256]; type_edit_t e; written_t done; int max; bool on; } writing;

studio_prefs_t sp;
static bool prefs_dirty;

const app_model_t *now(void) { return model; }
void now_model(const app_model_t *m) { model = m; }
void redraw_all(void) { fresh = true; }
bool studio_active(void) { return current >= 0; }
bool studio_done(void) { return out_wanted; }
void leave_drawer(void) { out_wanted = true; }
static void (*leaving)(void);
static int opened_from;
static bool opened_file;                // with a file, which only the first page has
static bool save_failed, given_up;      // the card refused; and the user leaves the page nevertheless
void on_leaving(void (*f)(void)) { leaving = f; }
int focus(void) { return focused; }
void set_focus(int id) { focused = id; }
bool pressed(int id) { return held_id == id; }

// ---------------------------------------------------------------------------
// Clock, card, sound

void clock_now(int *y, int *mo, int *d, int *h, int *mi, int *s)
{
    time_t t = time(NULL);
    const struct tm *tm = t == (time_t)-1 ? NULL : localtime(&t);
    static const struct tm none = {.tm_year = 100, .tm_mday = 1};
    if (!tm || (unsigned)tm->tm_mon > 11 || (unsigned)tm->tm_hour > 23 || (unsigned)tm->tm_min > 59) tm = &none;
    *y = tm->tm_year + 1900; *mo = tm->tm_mon + 1; *d = tm->tm_mday;
    *h = tm->tm_hour; *mi = tm->tm_min; *s = tm->tm_sec;
}

uint32_t clock_minutes(void)
{
    int y, mo, d, h, mi, s;
    clock_now(&y, &mo, &d, &h, &mi, &s);
    return notes_minutes(y, mo, d, h, mi);
}

void pump(void)
{
    if (pico_usb_speaker()) pico_usb_pump();
    if (player_playing() && audio_fifo_level() < 48000)
        for (int i = 0; i < 6 && player_pump(); i++) {}
}

void pump_more(void)
{
    pump();
    for (int i = 0; i < 40 && player_playing() && audio_fifo_level() < 36000 && player_pump(); i++) {}
}

const char *card(void) { return config_root(); }
void full_path(const char *file, char *out, size_t size) { snprintf(out, size, "%s" DRAWER "%s", card(), file); }

void *big_alloc(size_t n)
{
    // The next song needs its buffers whatever is open here.
    void *reserve = malloc(512 * 1024), *p = NULL;
    if (reserve) p = aligned_alloc(32, (n + 31) & ~(size_t)31);
    free(reserve);
    return p;
}

static void clip(char *out, size_t size, const char *text, size_t n)
{
    if (n > size - 1)
        for (n = size - 1; n && ((uint8_t)text[n] & 0xc0) == 0x80; ) n--;
    memmove(out, text, n);
    out[n] = 0;
}

void clip_text(char *out, size_t size, const char *text) { clip(out, size, text, strlen(text)); }
void clip_line(char *out, size_t size, const char *text) { clip(out, size, text, strcspn(text, "\n")); }

static const char *below_root(const char *path)
{
    const char *s = strchr(path, ':');
    return s && s[1] == '/' ? s + 2 : path;
}

void note_begin(note_t *n, int kind)
{
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    n->at = TIME_UNKNOWN;
    n->date = clock_minutes();
    const now_playing_t *np = &model->np;
    if (!np->valid) return;
    snprintf(n->song, sizeof(n->song), "%s", below_root(np->path));
    if (strlen(below_root(np->path)) >= sizeof(n->song)) n->song[0] = 0;
    const char *name = strrchr(np->path, '/');
    clip_text(n->title, sizeof(n->title), np->info.tags.title[0] ? np->info.tags.title : name ? name + 1 : np->path);
    clip_text(n->artist, sizeof(n->artist), np->info.tags.artist);
    n->len = np->len_ms / 1000;
}

bool play_song(const note_t *n)
{
    static char path[512];
    struct stat st;
    snprintf(path, sizeof(path), "%s%s", card(), n->song);
    char *part = strrchr(path, '*');
    if (!*n->song) return false;
    if (pico_usb_speaker()) { toast(TX("PC 연결을 끝내면 들을 수 있어요", "Plays after the PC connection")); return false; }
    if (part) *part = 0;
    bool there = !stat(path, &st);
    if (part) *part = '*';
    if (!there)
    {
        toast(!strncmp(n->song, "pc:/", 4) ? TX("PC에서 들은 노래예요", "You heard it on the PC") : TX("그 노래 파일이 없어요", "The song is gone"));
        return false;
    }
    song_t s = {.path = path, .title = n->title, .artist = n->artist, .album = ""};
    int at = player_queue_pos();
    if (!player_add_song(&s, at >= 0)) { toast(TX("재생할 수 없어요", "Cannot play it")); return false; }
    player_play_queue(at >= 0 ? at + 1 : player_queue_len() - 1);
    if (n->pin == PIN_SONG && n->at != TIME_UNKNOWN && n->at) player_seek_ms(n->at);
    return true;
}

bool save_failed_notice(void)
{
    save_failed = true;
    toast(errno == ENOSPC ? TX("카드에 자리가 없어요", "The card is full") : TX("저장하지 못했어요", "Could not save"));
    return false;
}

// ---------------------------------------------------------------------------
// Settings and the draft

#define HOME_DIR "_dsimusic/drawer"

static const char *inner(const char *name)
{
    static char path[96];
    snprintf(path, sizeof(path), "%s" HOME_DIR "/%s", card(), name);
    return path;
}

static void make_inner(void)
{
    char path[64];
    snprintf(path, sizeof(path), "%s" HOME_DIR, card());
    mkdir(path, 0777);
}

void prefs_changed(void) { prefs_dirty = true; }

static void prefs_load(void)
{
    if (store_load(inner("drawer.dat"), &sp, sizeof(sp), false) != sizeof(sp) || sp.version != 1)
    {
        memset(&sp, 0, sizeof(sp));
        sp.version = 1;
        sp.onion = 1;
        sp.fps = 80;
        sp.color = palette16[0];
        sp.ink = 1;
        static const uint8_t sizes[] = {2, 3, 7, 12, 14, 8, 8, 24, 3, 6, 14};
        memcpy(sp.size, sizes, sizeof(sizes));
        static const uint8_t first[8] = {0, 4, 6, 8, 10, 7, 14, 3};
        for (int i = 0; i < 8; i++) sp.recent[i] = palette16[first[i]];
    }
}

static void prefs_save(void)
{
    if (!prefs_dirty || pico_usb_shut()) return;        // later, when the card is back
    make_inner();
    if (store_save(inner("drawer.dat"), &sp, sizeof(sp))) prefs_dirty = false;
}

// Every draft has a place of its own. One that a power cut left behind is not
// written over by the next page: it stays until somebody goes on with it and
// saves, or throws it away.
#ifndef DRAFT_NAME
#define DRAFT_NAME "draft"              // the DS has its own ones on the same card
#endif
enum { DRAFTS = 6, DRAFT_MAX = 4 << 20 };
typedef struct { char magic[4]; uint32_t page, size; char file[NOTE_PATH]; } draft_t;
static uint8_t draft_own[STUDIO_PAGES]; // the place of the draft of a page that is open, from 1
static uint8_t draft_left;              // a bit for each place with one that waits for an answer
static bool draft_known, draft_asked, draft_full;
static int draft_place, draft_page;     // the one in question
typedef struct { draft_t head; const void *data; } draft_job_t;
static bool draft_generate(store_stream_t *s, const void *context)
{
    const draft_job_t *j = context;
    return store_append(s, &j->head, sizeof(j->head)) && store_append(s, j->data, j->head.size);
}

static const char *draft_path(int i, const char *end)
{
    char name[24];
    if (i) snprintf(name, sizeof(name), DRAFT_NAME "%d.dat%s", i + 1, end);
    else snprintf(name, sizeof(name), DRAFT_NAME ".dat%s", end);
    return inner(name);
}

static void draft_remove(int i)
{
    static const char *const ends[] = {"", ".bak", ".tmp"};
    for (int k = 0; k < 3; k++) remove(draft_path(i, ends[k]));
}

static void draft_find(void)
{
    if (draft_known) return;
    draft_known = true;
    draft_left = 0;
    char path[64];
    snprintf(path, sizeof(path), "%s" HOME_DIR, card());
    DIR *dir = opendir(path);
    for (struct dirent *e; dir && (e = readdir(dir)); )
    {
        const char *end = e->d_name + strlen(DRAFT_NAME);
        if (strncasecmp(e->d_name, DRAFT_NAME, strlen(DRAFT_NAME))) continue;
        const unsigned i = *end == '.' ? 0 : *end - '1';
        if (i < DRAFTS) draft_left |= 1 << i;
    }
    if (dir) closedir(dir);
}

void draft_put(int page, const char *file, const void *data, size_t n)
{
    if (pico_usb_shut()) return;
    draft_find();
    int i = draft_own[page] - 1;
    if (i < 0)
    {
        unsigned taken = draft_left;
        for (int k = 0; k < STUDIO_PAGES; k++) if (draft_own[k]) taken |= 1 << (draft_own[k] - 1);
        for (i = 0; i < DRAFTS && taken >> i & 1; i++) {}
        if (i == DRAFTS)
        {
            if (!draft_full) toast(TX("남은 것이 많아 임시 저장을 못 해요", "No draft: too many are left"));
            draft_full = true;
            return;
        }
    }
    draft_job_t j = {{{'D', 'R', 'F', '1'}, page, n, ""}, data};
    snprintf(j.head.file, sizeof(j.head.file), "%s", file ? file : "");
    make_inner();
    if (store_save_generated(draft_path(i, ""), draft_generate, &j)) draft_own[page] = i + 1;
}

void draft_clear(void)
{
    if (pico_usb_shut()) return;
    for (int i = 0; i < STUDIO_PAGES; i++)
        if (draft_own[i]) { draft_remove(draft_own[i] - 1); draft_own[i] = 0; }
}

// The page goes and its draft stays, for the next time.
static void draft_leave(int page)
{
    if (draft_own[page]) draft_left |= 1 << (draft_own[page] - 1);
    draft_own[page] = 0;
}

static void *draft_data;
static size_t draft_size;
void *draft_get(char file[NOTE_PATH], size_t *n)
{
    if (!draft_data) return NULL;
    const draft_t *d = draft_data;
    snprintf(file, NOTE_PATH, "%s", d->file);
    *n = d->size;
    return (uint8_t *)draft_data + sizeof(*d);
}

void draft_done(void)
{
    free(draft_data);
    draft_data = NULL;
}

static bool draft_read(void)
{
    draft_done();
    draft_data = store_read(draft_path(draft_place, ""), DRAFT_MAX, &draft_size, 0);
    return draft_data != NULL;
}

static void draft_look(void);
static void draft_answer(int choice)
{
    if (choice == 0)
    {
        if (go(draft_page, "@draft"))
        {
            draft_left &= ~(1 << draft_place);
            draft_own[draft_page] = draft_place + 1;
            // The file that was to be opened is not known any more on the way back.
            if (opened_file && depth == 1) depth = 0;
        }
        draft_done();
    }
    if (choice == 1)
    {
        draft_remove(draft_place);
        draft_left &= ~(1 << draft_place);
        draft_asked = false;            // the next one
        draft_look();
    }
}

// Once each time the drawer is opened, on whatever page that is; on a later one
// if the first is busy: with an alarm, the camera, or work for another page.
static void draft_look(void)
{
    if (draft_asked || question.count || writing.on || leaving || desk_ringing() || pico_usb_shut() ||
        (ON_DSI && camera_state() != CAMERA_OFF)) return;
    draft_find();
    draft_asked = true;
    for (int i = 0; i < DRAFTS; i++)
    {
        if (!(draft_left >> i & 1)) continue;
        draft_place = i;
        errno = 0;
        if (!draft_read())
        {
            if (errno == ENOMEM) continue;          // another time
            draft_left &= ~(1 << i);                // cut off while it was written: nothing in it
            continue;
        }
        const draft_t *d = draft_data;
        const bool good = draft_size >= sizeof(*d) && !memcmp(d->magic, "DRF1", 4) && d->size == draft_size - sizeof(*d) &&
                          d->page < STUDIO_PAGES && pages[d->page] && memchr(d->file, 0, sizeof(d->file));
        draft_page = good ? d->page : 0;
        draft_done();                   // read again when it is wanted; the open page needs its memory
        if (!good) { draft_remove(i); draft_left &= ~(1 << i); continue; }
        static const char *items[2];
        items[0] = TX("이어서 하기", "Continue");
        items[1] = TX("버리기", "Throw away");
        ask(TX("쓰던 것이 남아 있어요", "Unfinished page found"), items, 2, draft_answer);
        question.about = language_en ? pages[draft_page]->en : pages[draft_page]->ko;
        return;
    }
}

// ---------------------------------------------------------------------------
// Pages

static void start_page(void)
{
    fresh = true;
    focused = held_id = -1;
    own_title = own_action = own_toast = within = false;
    head_left[0] = head_right[0] = 0;
    question.count = 0;
    writing.on = false;
    given_up = false;
}

const page_t *page_swap(const page_t *p) { const page_t *was = pages[current]; pages[current] = p; start_page(); return was; }

// The page saves itself. If the card refuses, the user says whether it is left
// in spite of that; again() then tries once more. False: it stays for now.
static void (*again)(void);
static void unsaved(int choice)
{
    if (choice < 0) return;
    if (choice == 1)
    {
        if (pages[current]->draft) pages[current]->draft();
        bool kept = false;              // by this page, or by the one that waits for it
        for (int i = 0; i < STUDIO_PAGES; i++) kept |= draft_own[i];
        if (kept) toast(TX("쓰던 것은 남겨 뒀어요", "Kept for the next time"));
        given_up = true;
    }
    again();
}

static bool put_away(void (*f)(void))
{
    if (given_up) return true;
    save_failed = false;
    if (!pages[current]->leave || pages[current]->leave())
    {
        if (!leaving) draft_clear();    // else the page that waits for this one is not saved yet
        return true;
    }
    if (!f || !save_failed || question.count) return false;
    static const char *items[2];
    items[0] = TX("다시 저장", "Save again");
    items[1] = TX("저장 없이 나가기", "Leave without saving");
    again = f;
    ask(TX("저장하지 못했어요", "Could not save"), items, 2, unsaved);
    return false;
}

// The page from before. Without room even for that: Home, which needs none.
static void return_to(int page)
{
    cover_drop();
    start_page();
    current = page;
    if (!pages[page]->open || pages[page]->open(NULL)) return;
    if (!toast_text[0] || clock_ms >= toast_until) toast(TX("메모리가 모자라요", "Not enough memory"));
    start_page();
    current = STUDIO_HOME;
    depth = 0;
    if (page == STUDIO_HOME || !pages[STUDIO_HOME] || (pages[STUDIO_HOME]->open && !pages[STUDIO_HOME]->open(NULL))) out_wanted = true;
}

bool go(int page, const char *arg)
{
    if ((unsigned)page >= STUDIO_PAGES || !pages[page]) return false;
    static char copy[512];
    const char *closed = pico_usb_closed(page);
    if (closed) { toast(closed); return false; }
    if (arg) { snprintf(copy, sizeof(copy), "%s", arg); arg = copy; }
    cover_drop();                       // its pages change files
    const int from = current;
    if (from >= 0)
    {
        if (!put_away(NULL)) return false;
        if (pages[from]->close) pages[from]->close();
    }
    start_page();
    current = page;
    if ((!arg || strcmp(arg, "@draft") || draft_read()) && (!pages[page]->open || pages[page]->open(arg)))
    {
        if (from >= 0 && from != page)
        {
            if (depth == DEPTH) memmove(trail, trail + 1, --depth);
            trail[depth++] = from;
        }
        draft_look();
        return true;
    }
    if (!toast_text[0] || clock_ms >= toast_until) toast(TX("메모리가 모자라요", "Not enough memory"));
    current = from;
    if (from >= 0) return_to(from); else start_page();
    return false;
}

void back(void)
{
    if (current < 0 || !put_away(back)) return;
    if (!depth) { out_wanted = true; return; }
    if (pages[current]->close) pages[current]->close();
    if (given_up) draft_leave(current);
    return_to(trail[--depth]);
    if (!out_wanted) draft_look();
}

static void clock_step(void)
{
    uint32_t t = cpuGetTiming();
    static uint32_t rest;
    rest += t - last_ticks;
    last_ticks = t;
    clock_ms += rest / (BUS_CLOCK / 1000);
    rest %= BUS_CLOCK / 1000;
}

uint32_t ms(void) { return clock_ms; }

bool studio_open(const app_model_t *m, int page, const char *arg)
{
    if (current >= 0) return go(page, arg);
    model = m;
    if (!top_buffer) top_buffer = aligned_alloc(32, 256 * 192 * 2);
    if (!top_buffer) return false;
    if (strcmp(notes_root(), card()) && !pico_usb_shut()) { notes_open(card()); draft_known = false; }
    last_ticks = cpuGetTiming();
    opened_from = m->mode;
    opened_file = arg != NULL;
    depth = 0;
    out_wanted = draft_full = false;
    draft_asked = true;     // not before the page is on the screen
    toast_text[0] = 0;
    toast_until = 0;
    keys_reset(sp.phone);
    if (!go(page, arg) || out_wanted)
    {
        current = -1;
        free(top_buffer);
        top_buffer = NULL;
        return false;
    }
    gfx_set_buffer(TOP, top_buffer);
    studio_refresh();       // no sticky note of the play page over these pages
    draft_asked = false;
    draft_look();
    return true;
}

// Covers drawn by hand. The state of all of them tells whether the player has
// to look for its pictures again.
static uint32_t covers, cover_edits;

static uint32_t cover_state(void)
{
    uint32_t h = cover_edits;
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        if (r->pin == PIN_COVER && !(r->flags & NOTE_TRASHED)) h = hi(hs(h, notes_name(r)), r->song);
    }
    return h;
}

void cover_edited(void) { cover_edits++; }

static void covers_check(void)
{
    const uint32_t h = cover_state();
    if (h == covers) return;
    covers = h;
    media_art_changed();
    flow_forget();
}

static bool cover_of(const char *path, const track_info_t *info, char *out, size_t size)
{
    static char folder[512];
    if (!covers || !notes_ready()) return false;
    const char *below = below_root(path), *name = strrchr(below, '/');
    const int n = name ? (int)(name + 1 - below) : 0;
    snprintf(folder, sizeof(folder), "%.*s", n, below);
    uint32_t tag = 0;
    if (info && info->rate > 0)
        tag = notes_tag(info->tags.title[0] ? info->tags.title : name ? name + 1 : below, info->tags.artist,
                        (uint32_t)(info->total_frames * 1000 / info->rate) / 1000);
    const int i = notes_cover(notes_hash(below), tag, n ? notes_hash(folder) : 0);
    if (i < 0) return false;
    full_path(notes_name(notes_at(i)), out, size);
    return true;
}

static void out_again(void) { if (put_away(out_again)) out_wanted = true; }

bool studio_close(bool anyway)
{
    if (current < 0) return true;
    if (!put_away(out_again))
    {
        if (!anyway) { out_wanted = false; return false; }
        if (save_failed && pages[current]->draft) pages[current]->draft();
    }
    if (pages[current]->close) pages[current]->close();
    if (leaving) leaving();
    leaving = NULL;
    current = -1;
    out_wanted = given_up = false;
    for (int i = 0; i < STUDIO_PAGES; i++) draft_leave(i);  // what is saved has none any more
    prefs_save();
    covers_check();
    gfx_set_buffer(TOP, NULL);
    gfx_compose(TOP, false);
    gfx_noclip();
    free(top_buffer);
    top_buffer = NULL;
    studio_refresh();
    return true;
}

void studio_rest(void) { held_id = -1; touching = false; }

// ---------------------------------------------------------------------------
// Drawing

bool part(int slot, uint32_t key)
{
    if ((unsigned)slot >= PARTS) return true;
    if ((part_ok >> slot & 1) && part_key[slot] == key) return false;
    part_ok |= (uint64_t)1 << slot;
    part_key[slot] = key;
    return true;
}

uint16_t shade(uint16_t c, int k) { return k < 0 ? blend(c, 0x8000, -k * 8) : blend(c, 0xffff, k * 8); }

void label(int s, int x, int y, int w, const char *t, uint16_t c, int align) { kit_text(s, FONT_12, x, y, w, t, c, align, false); }
void label16(int s, int x, int y, int w, const char *t, uint16_t c, int align) { kit_text(s, FONT_16, x, y, w, t, c, align, false); }

void panel(int s, int x, int y, int w, int h)
{
    rrect(s, x, y, w, h, blend(T->line, T->text, 60));
    rrect(s, x + 1, y + 1, w - 2, h - 2, T->panel);
}

void zone(int id, int x, int y, int w, int h)
{
    if (zone_count == ZONES) return;
    zones[zone_count].x = x; zones[zone_count].y = y;
    zones[zone_count].w = w; zones[zone_count].h = h;
    zones[zone_count++].id = id;
}

static bool button_part(int id, int x, int y, int w, int h, uint32_t key)
{
    if (zone_count == ZONES) return false;
    int i = zone_count;
    zone(id, x, y, w, h);
    key = hi(hi(key, id), x | y << 8 | w << 16 | (uint32_t)h << 24);
    if (zones[i].drawn && zones[i].key == key) return false;
    zones[i].drawn = true;
    zones[i].key = key;
    return true;
}

static bool dim;
void btn_dim(bool on) { dim = on; }

static void btn_veil(int x, int y, int w, int h)
{
    const uint16_t c = T->bg;
    for (int j = y; j < y + h; j++)
        for (uint16_t *p = utext_fb(BOT) + j * 256 + x, *end = p + w; p < end; p++) *p = blend(*p, c, 135);
}

static void btn_face(int x, int y, int w, int h, bool on, const char *text, int icon)
{
    fill(BOT, x, y, w, h, T->bg);
    if (!icon) { kit_button(BOT, x, y, w, h, on, text); return; }
    kit_button(BOT, x, y, w, h, on, NULL);
    uint16_t ink = on ? T->btn_on_text : T->btn_text;
    int iw, ih;
    icon_size(icon, &iw, &ih);
    if (!text || !*text) { icon_draw(BOT, icon, x + (w - iw) / 2, y + (h - ih) / 2, ink); return; }
    if (h >= ih + 14)
    {
        int gap = (h - ih - 12) / 3;
        icon_draw(BOT, icon, x + (w - iw) / 2, y + (gap < 3 ? 3 : gap), ink);
        kit_text(BOT, FONT_12, x + 1, y + h - (gap < 4 ? 15 : 16) - (gap > 4 ? gap - 4 : 0), w - 2, text, ink, CENTER, !on);
        return;
    }
    int tw = utext_width(text), left = x + (w - tw - iw - 3) / 2;
    if (left < x + 3) left = x + 3;
    icon_draw(BOT, icon, left, y + (h - ih) / 2, ink);
    kit_text(BOT, FONT_12, left + iw + 3, y + (h - 12) / 2 - (kit_skinned() && h > 20), x + w - left - iw - 4, text, ink, LEFT, !on);
}

void btn_icon(int id, int x, int y, int w, int h, bool on, const char *text, int icon)
{
    // The keys' place looks chosen, with a thin line inside: next to an option
    // that is really on, it stays clear which is which.
    const bool here = focused == id && !question.count;
    if (held_id == id) on = !on;
    else if (focused == id) on = true;
    if (!button_part(id, x, y, w, h, hs(hi(hi(hi(91 + dim, on), here), icon), text))) return;
    btn_face(x, y, w, h, on, text, icon);
    if (dim) btn_veil(x, y, w, h);
    if (!here) return;
    const uint16_t c = blend(T->accent, T->btn_on_text, 170);
    rect(BOT, x + 4, y + 2, w - 8, 1, c);
    rect(BOT, x + 4, y + h - 3, w - 8, 1, c);
    rect(BOT, x + 2, y + 4, 1, h - 8, c);
    rect(BOT, x + w - 3, y + 4, 1, h - 8, c);
}

void btn(int id, int x, int y, int w, int h, bool on, const char *text) { btn_icon(id, x, y, w, h, on, text, 0); }

uint16_t heading_ink(void)
{
    const uint16_t *ch = gfx_chrome(TOP);
    return ch ? kit_ink(ch[26 * 256 + 15]) : T->text;
}

void heading(const char *left, const char *right)
{
    clip_text(head_left, sizeof(head_left), left ? left : "");
    clip_text(head_right, sizeof(head_right), right ? right : "");
}

void title(const char *text) { own_title = text != NULL; clip_text(strip_title, sizeof(strip_title), text ? text : ""); }
void action(const char *text) { own_action = text != NULL; snprintf(strip_action, sizeof(strip_action), "%s", text ? text : ""); }
void inside(bool on) { within = on; }

static uint16_t *plain;
static const uint16_t *ruled;

void floor_draw(void)
{
    if (!plain || gfx_chrome(BOT) != plain)
    {
        kit_chrome(BOT, "bot_list");
        const uint16_t *list = gfx_chrome(BOT);
        kit_chrome(BOT, "bot_settings");
        ruled = gfx_chrome(BOT);
        if (list && ruled && (plain || (plain = big_alloc(256 * 192 * 2))))
        {
            memcpy(plain, ruled, 256 * STRIP * 2);
            for (int y = STRIP; y < 192; y++)
            {
                // The list's sheet starts lower and has a groove at the right.
                uint16_t *d = plain + y * 256;
                const uint16_t *from = list + (46 + (y - STRIP) * 145 / 169) * 256;
                memcpy(d, from, 240 * 2);
                for (int x = 240; x < 256; x++) d[x] = from[x - 16];
            }
            gfx_set_chrome(BOT, plain);
        }
    }
    fill(BOT, 0, STRIP, 256, 192 - STRIP, T->panel);
}

void floor_free(void)
{
    if (plain && gfx_chrome(BOT) == plain) gfx_set_chrome(BOT, ruled);
    free(plain);
    plain = NULL;
}

void toast(const char *text)            // NULL: enough of the last one
{
    if (!text) { toast_until = 0; return; }
    clip_text(toast_text, sizeof(toast_text), text);
    toast_until = clock_ms + 2500;
}

const char *saying(void)
{
    own_toast = true;
    return clock_ms < toast_until ? toast_text : NULL;
}

static void draw_heading(void)
{
    const char *right = clock_ms < toast_until ? toast_text : head_right;
    if (!part(PARTS - 1, hs(hs(5, head_left), right))) return;
    if (!*head_left && !*right) return;
    fill(TOP, 0, 16, 256, 22, T->bg);
    uint16_t ink = heading_ink();
    int w = *right ? utext_width(right) : 0;
    const bool said = right == toast_text;      // is read to its end, and the title waits
    if (w > (said ? 236 : 170)) w = said ? 236 : 170;
    if (!said || utext_width(head_left) <= 232 - w) kit_text(TOP, FONT_12, 10, 20, 232 - w, head_left, ink, LEFT, true);
    kit_text(TOP, FONT_12, 246 - w, 20, w, right, ink, RIGHT, true);
}

// Where the drawer was opened from.
static const char *way_out(void)
{
    switch (opened_from)
    {
    case MODE_READER: return TX("뒤로", "Back");
    case MODE_BROWSER: case MODE_LIBRARY: return TX("목록", "Files");
    default: return TX("음악", "Music");
    }
}

static void draw_strip(const char *name, const char *act, const char *back_name)
{
    const bool down = held_id == EV_ACTION, leaving = held_id == EV_BACK;
    if (!part(PARTS - 2, hs(hs(hs(hi(hi(hi(17, down), leaving), language_en), name), act), back_name))) return;
    // The strip of the keyboard page (ui_type.inc), so that every page that
    // is not a tab begins the same way.
    uint16_t edge = blend(T->button, T->text, 65);
    rect(BOT, 0, 0, 256, STRIP, T->button);
    rect(BOT, 0, 0, 256, 1, blend(T->button, RGB(255, 255, 255), 70));
    rect(BOT, 0, STRIP - 1, 256, 1, edge);
    if (leaving) rect(BOT, 0, 1, 53, STRIP - 2, blend(T->button, T->accent, 80));
    rect(BOT, 54, 3, 1, 15, edge);
    for (int i = 0; i < 5; i++) rect(BOT, 5 + i, 10 - i, 1, 1 + i * 2, T->accent);
    label(BOT, 11, 5, 41, back_name, T->text, CENTER);
    kit_stamp(BOT, 62, 5, T->accent);
    int w = *act ? utext_width(act) + 16 : 0;
    if (w && w < 44) w = 44;
    label(BOT, 80, 5, 256 - 80 - w - 8, name, T->text, LEFT);
    if (w) kit_button(BOT, 252 - w, 2, w, 17, !down, act);
}

static int action_width(void)
{
    if (!*strip_action) return 0;
    int w = utext_width(strip_action) + 16;
    return w < 44 ? 44 : w;
}

static void draw_question(bool all)
{
    if (all)
    {
        fill(BOT, 0, STRIP, 256, 192 - STRIP, T->bg);
        if (question.about) label(BOT, 8, 34 + 40 * ((question.count + 1) / 2), 240, question.about, T->text, LEFT);
    }
    draw_strip(question.title, "", TX("닫기", "Close"));
    for (int i = 0; i < question.count; i++)
        btn(i, 6 + 125 * (i % 2), 30 + (question.count > 8 ? 32 : 40) * (i / 2), 119, question.count > 8 ? 27 : 32, question.at == i, question.items[i]);
}

static void draw_writing(bool all)
{
    draw_strip(writing.title, TX("완료", "Done"), TX("취소", "Cancel"));
    strcpy(strip_action, TX("완료", "Done"));
    if (part(0, hs(hi(hi(3, writing.e.caret), writing.e.composing), writing.text)))
        keys_line(writing.text, writing.e.caret, writing.e.composing, writing.hint);
    keys_draw(all, TX("완료", "Done"));
}

void studio_draw(const app_model_t *m)
{
    if (current < 0) return;
    model = m;
    if (!gfx_compose(TOP, true)) return;
    gfx_compose(BOT, true);
    const page_t *p = pages[current];
    bool all = fresh | changed(TOP, 15, 1) | changed(BOT, 15, 1);
    if (all)
    {
        kit_chrome(TOP, "top_lyrics");
        invalidate(TOP);
        region_set(TOP, 15, true); changed(TOP, 15, 1);
        fill(TOP, 0, 16, 256, 176, T->bg);
    }
    const bool over = question.count || writing.on;     // something of the shell's own below
    if (all && over)
    {
        // The page still draws its upper screen.
        part_ok = 0;
        zone_count = 0;
        p->draw(true);
        fresh_below = true;
    }
    all |= fresh_below;
    fresh = fresh_below = false;
    if (all)
    {
        kit_chrome(BOT, "bot_settings");
        invalidate(BOT);
        region_set(BOT, 15, true); changed(BOT, 15, 1);
        fill(BOT, 0, 0, 256, 192, T->bg);
        part_ok = 0;
        for (int i = 0; i < ZONES; i++) zones[i].drawn = false;
    }
    if (!own_title) snprintf(strip_title, sizeof(strip_title), "%s", language_en ? p->en : p->ko);
    if (!own_action) snprintf(strip_action, sizeof(strip_action), "%s", !p->action_ko ? "" : language_en ? p->action_en : p->action_ko);
    zone_count = 0;
    if (question.count) draw_question(all);
    else if (writing.on) draw_writing(all);
    else
    {
        p->draw(all);
        if (*strip_title) draw_strip(strip_title, strip_action, depth || within ? TX("뒤로", "Back") : way_out());
    }
    zone_drawn = zone_count;
    if (!own_toast && (*head_left || *head_right || clock_ms < toast_until)) draw_heading();
    kit_status(m);
    gfx_present(TOP);
    gfx_present(BOT);
    gfx_compose(TOP, false);
    gfx_compose(BOT, false);
}

bool covered(void) { return question.count || writing.on; }
// A page with a quick() moves by itself; only its words are drawn here.
bool studio_busy(void) { return current >= 0 && touching && (!pages[current]->quick || covered() || held_id >= 0); }

// ---------------------------------------------------------------------------
// Input

void ask(const char *name, const char *const *items, int count, answer_t done)
{
    question.title = name;
    question.about = NULL;
    question.count = count > 10 ? 10 : count;
    for (int i = 0; i < question.count; i++) question.items[i] = items[i];
    question.at = 0;
    question.done = done;
    focused = held_id = -1;
    fresh_below = true;     // the upper screen stays as it is
}

static void answer(int choice)
{
    answer_t done = question.done;
    question.count = 0;
    focused = held_id = -1;
    fresh = true;
    if (done) done(choice);
}

void ask_text(const char *name, const char *text, int max, const char *hint, written_t done)
{
    snprintf(writing.title, sizeof(writing.title), "%s", name);
    snprintf(writing.text, sizeof(writing.text), "%s", text ? text : "");
    snprintf(writing.hint, sizeof(writing.hint), "%s", hint ? hint : "");
    writing.e = (type_edit_t){writing.text, max + 1 < (int)sizeof(writing.text) ? (size_t)max + 1 : sizeof(writing.text), 0, false};
    type_seek(&writing.e, strlen(writing.text));
    writing.done = done;
    writing.on = true;
    keys_reset(sp.phone);
    focused = held_id = -1;
    fresh_below = true;
}

static void written(bool ok)
{
    written_t done = writing.done;
    static char copy[256];
    strcpy(copy, writing.text);
    writing.on = false;
    fresh = true;
    if (done) done(ok ? copy : NULL);
}

static void writing_input(const pad_t *p)
{
    if ((p->down & KEY_B) || (p->tap && p->y < STRIP && p->x < 54)) { written(false); return; }
    if ((p->down & KEY_START) || (p->tap && p->y < STRIP && p->x > 200)) { written(true); return; }
    const char *text = NULL;
    int what = keys_input(p, &text);
    if (what == KEYS_ENTER) { written(true); return; }
    keys_apply(&writing.e, what, text);
}

// The nearest button in a direction: distance along it, and twice that aside.
static void move_focus(int dx, int dy)
{
    int from = -1, best = -1, score = 0x7fffffff;
    for (int i = 0; i < zone_drawn; i++) if (zones[i].id == focused) from = i;
    if (from < 0)
    {
        if (zone_drawn) focused = zones[0].id;
        return;
    }
    int cx = zones[from].x * 2 + zones[from].w, cy = zones[from].y * 2 + zones[from].h;
    for (int i = 0; i < zone_drawn; i++)
    {
        if (i == from) continue;
        int x = zones[i].x * 2 + zones[i].w - cx, y = zones[i].y * 2 + zones[i].h - cy;
        int along = x * dx + y * dy, aside = abs(x * dy) + abs(y * dx);
        if (along <= 4) continue;
        int s = along + aside * 2;
        if (s < score) { score = s; best = i; }
    }
    if (best >= 0) focused = zones[best].id;
}

// To the PC while the drawer lies over its remote control.
static void music(action_t act, int32_t arg) { if (!pc_desk_do(act, arg)) app_do(act, arg); }

static bool music_keys(pad_t *p)
{
    // The shoulder on the pen's side holds the music keys. Its own release
    // reaches the page only if nothing was pressed with it.
    static bool used;
    const uint32_t hold = sp.left ? KEY_L : KEY_R;
    if (p->down & hold) used = false;
    if (used && (p->up & hold)) { used = false; p->up &= ~hold; }
    if (!(p->held & hold) || !((p->down | p->rep) & ~(hold | KEY_TOUCH | KEY_START))) return false;
    used = true;
    if (p->down & KEY_LEFT) music(ACT_PREV, 0);
    else if (p->down & KEY_RIGHT) music(ACT_NEXT, 0);
    else if (p->rep & KEY_UP) music(ACT_VOLUME, 1);
    else if (p->rep & KEY_DOWN) music(ACT_VOLUME, -1);
    else if (p->down & KEY_A) music(ACT_PLAY_PAUSE, 0);
    else if (p->down & KEY_Y) music(ACT_SEEK_REL, -10);
    else if (p->down & KEY_X) music(ACT_SEEK_REL, 10);
    return true;
}

static void event(int id)
{
    if (question.count) { answer(id); return; }
    const page_t *p = pages[current];
    if (id == EV_BACK) { back(); return; }
    if (p->event) p->event(id);
}

void studio_input(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, uint32_t rep)
{
    if (current < 0) return;
    model = m;
    letters_pressed(down);
    static int x, y;
    if (held & KEY_TOUCH)
    {
        touchPosition t;
        touchRead(&t);
        x = t.px; y = t.py;
    }
    if (x > 255 || y > 191) x = y = 0;
    pad_t p = {down, held, up, rep | down, x, y, (down & KEY_TOUCH) != 0, (held & KEY_TOUCH) != 0, (up & KEY_TOUCH) != 0};
    touching = p.touch;
    if (held_id >= 0 || question.count || writing.on) pen_skip(&p);
    if (music_keys(&p)) return;
    if (writing.on) { writing_input(&p); return; }
    const page_t *page = pages[current];
    // The lift of a button that went down here is never the page's.
    if (!question.count && held_id < 0 && page->input && page->input(&p)) return;
    if (current < 0 || page != pages[current]) return;
    if (p.tap)
    {
        held_id = -1;
        if (y < STRIP && *strip_title)
        {
            if (x < 55) held_id = EV_BACK;
            else if (!question.count && action_width() && x >= 250 - action_width()) held_id = EV_ACTION;
        }
        else
            for (int i = zone_drawn - 1; i >= 0; i--)
                if (x >= zones[i].x && x < zones[i].x + zones[i].w && y >= zones[i].y && y < zones[i].y + zones[i].h)
                { held_id = zones[i].id; break; }
        focused = -1;
        if (held_id >= 0) app_tap();
        return;
    }
    if (p.lift && held_id >= 0)
    {
        // A button acts where the stylus leaves it, so that a slip can be
        // taken back by moving off.
        int id = held_id;
        bool hit = false;
        if (id == EV_BACK) hit = y < STRIP + 6 && x < 62;
        else if (id == EV_ACTION) hit = y < STRIP + 6 && x > 240 - action_width();
        else
            for (int i = 0; i < zone_drawn; i++)
                if (zones[i].id == id && x >= zones[i].x - 4 && x < zones[i].x + zones[i].w + 4 && y >= zones[i].y - 4 &&
                    y < zones[i].y + zones[i].h + 4) hit = true;
        held_id = -1;
        if (!hit) return;
        if (id == EV_BACK && question.count) answer(-1);
        else event(id);
        return;
    }
    if (question.count)
    {
        int n = question.count, at = question.at;
        if (rep & KEY_LEFT) at -= 1;
        if (rep & KEY_RIGHT) at += 1;
        if (rep & KEY_UP) at -= 2;
        if (rep & KEY_DOWN) at += 2;
        if (at >= 0 && at < n) question.at = at;
        if (down & KEY_A) answer(question.at);
        else if (down & (KEY_B | KEY_START)) answer(-1);
        return;
    }
    if (rep & KEY_LEFT) move_focus(-1, 0);
    else if (rep & KEY_RIGHT) move_focus(1, 0);
    else if (rep & KEY_UP) move_focus(0, -1);
    else if (rep & KEY_DOWN) move_focus(0, 1);
    else if ((down & KEY_A) && focused >= 0) { app_tap(); event(focused); }
    else if (down & KEY_B) event(EV_BACK);
    else if (down & KEY_START) event(EV_MENU);
}

bool studio_tick(void)
{
    if (current < 0) return false;
    clock_step();
    static bool toasting;
    bool shown = clock_ms < toast_until, dirty = shown != toasting;
    toasting = shown;
    if (!question.count && !writing.on && pages[current]->tick) dirty |= pages[current]->tick();
    if (!notes_ready() && !pico_usb_shut() && player_background_ready()) { notes_scan(); dirty |= current == STUDIO_HOME || current == STUDIO_BROWSE; }
    return dirty;
}

bool studio_quick(void)
{
    if (current < 0 || !pages[current]->quick) return false;
    if (!question.count && !writing.on) pages[current]->quick();
    return true;
}

void studio_begin(const char *root)
{
    prefs_load();
    notes_open(root);
    wall_load();
    cover_drawn = cover_of;
}

void studio_background(void)
{
    if (notes_ready() || !*notes_root() || pico_usb_shut()) return;
    notes_scan();
    if (notes_ready()) covers_check();
}

void studio_card_back(void)
{
    prefs_save();
    alarm_store();
}
