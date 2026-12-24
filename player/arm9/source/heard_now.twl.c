// What is played here, counted into _dsimusic/heard (heard.h). Off until the
// user turns it on. A song waits in memory until the player has enough sound
// ready for work on the card, or until a PC gives the cartridge back.
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "heard_now.h"
#include "catalog.h"
#include "pc_sound.h"
#include "studio/shell.h"
#ifdef MUSIC_WIFI
#include "pc_link.h"
#endif

// WAITING: more than a day of songs. LATER: seconds until a card that refused is asked again.
enum { WAITING = 400, WEEK = 7 * 24 * 60, LATER = 60 };

static heard_switch_t state;
static bool known, offered;
static heard_ear_t ear;
static uint32_t ticks;
typedef struct waiting {
    struct waiting *next;
    uint32_t len, cue, when;
    uint16_t title, artist;         // where they begin in the text, which begins with the path
    char text[];
} waiting_t;
static waiting_t *first;
static int waiting, later;
static resume_t left;
static bool missing;                // the last one was not on the card

static void load(void)
{
    if (known || pico_usb_shut()) return;
    known = true;
    heard_switch_load(card(), &state);
}

bool heard_on(void)
{
    load();
    return state.on;
}

static uint32_t new_name(void)
{
    // Any number will do that no other card has.
    int y, mo, d, h, mi, s;
    clock_now(&y, &mo, &d, &h, &mi, &s);
    uint32_t seed[4] = {cpuGetTiming(), (uint32_t)(y * 372 + mo * 31 + d), (uint32_t)(h * 3600 + mi * 60 + s), (uint32_t)catalog_count()};
    char text[36];
    snprintf(text, sizeof(text), "%08lx%08lx%08lx%08lx", (unsigned long)seed[0], (unsigned long)seed[1],
             (unsigned long)seed[2], (unsigned long)seed[3]);
    heard_switch_t next = {state.on, notes_hash(text)};
    if (heard_switch_save(card(), &next)) state = next;
    return state.me;
}

uint32_t heard_me(void)
{
    load();
    return state.me ? state.me : new_name();
}

static void drop(waiting_t **at)
{
    waiting_t *w = *at;
    *at = w->next;
    free(w);
    waiting--;
}

bool heard_set(bool on)
{
    if (!heard_me()) return false;
    heard_switch_t next = {on, state.me};
    if (!heard_switch_save(card(), &next)) return false;
    state = next;
    while (!on && first) drop(&first);
    return true;
}

static void below(char *out, size_t size, const char *path)
{
    const char *s = strchr(path, ':');
    s = s && s[1] == '/' ? s + 2 : path;
    if (!strncmp(path, "pc:/", 4)) s = "";      // a song of the PC is no file of this card
    // "file.flac*3" is a part of a file.
    const char *part = strrchr(s, '*');
    size_t n = part ? (size_t)(part - s) : strlen(s);
    if (n >= size) n = 0;
    memcpy(out, s, n);
    out[n] = 0;
}

static bool in_month(const waiting_t *w, int y, int mo)
{
    int y2, mo2, d, h, mi;
    notes_date(w->when, &y2, &mo2, &d, &h, &mi);
    return y2 == y && mo2 == mo;
}

bool heard_flush(void)
{
    if (!first) return true;
    if (pico_usb_shut()) return false;
    heard_month_t *m = big_alloc(sizeof(*m));
    if (!m) return false;
    bool ok = true;
    while (first && ok)
    {
        int y, mo, d, h, mi;
        notes_date(first->when, &y, &mo, &d, &h, &mi);
        int found = heard_load(card(), m, y, mo, pump);
        // Nothing counts any more under a name whose history was deleted.
        if (heard_gone(m, state.me)) new_name();
        // All that belong to the same month in one go. A file of a later
        // version is left alone.
        for (waiting_t *w = first; w && found != HEARD_FOREIGN; w = w->next)
        {
            const heard_song_t s = {w->text, w->text + w->title, w->text + w->artist, w->len, w->cue};
            if (in_month(w, y, mo)) heard_add(m, state.me, &s, w->when);
        }
        ok = found == HEARD_FOREIGN || heard_save(card(), m, pump);
        for (waiting_t **w = &first; *w && ok; )
            if (in_month(*w, y, mo)) drop(w); else w = &(*w)->next;
    }
    free(m);
    if (!ok) later = LATER;
    return ok;
}

static void wait_for_card(const now_playing_t *np)
{
    static char path[HEARD_PATH], name[HEARD_TITLE], artist[HEARD_ARTIST];
    const char *file = strrchr(np->path, '/');
    const uint32_t when = clock_minutes();
    // Without a clock nobody knows the month.
    if (!when || waiting >= WAITING) return;
    clip_text(name, sizeof(name), np->info.tags.title[0] ? np->info.tags.title : file ? file + 1 : np->path);
    clip_text(artist, sizeof(artist), np->info.tags.artist);
    below(path, sizeof(path), np->path);
    const size_t a = strlen(path) + 1, b = a + strlen(name) + 1, n = b + strlen(artist) + 1;
    waiting_t *w = malloc(sizeof(*w) + n), **end = &first;
    if (!w) return;
    *w = (waiting_t){.len = np->len_ms / 1000, .cue = np->first_cd, .when = when, .title = (uint16_t)a, .artist = (uint16_t)b};
    strcpy(w->text, path);
    strcpy(w->text + a, name);
    strcpy(w->text + b, artist);
    while (*end) end = &(*end)->next;
    *end = w;
    waiting++;
}

void heard_observe(const now_playing_t *np)
{
    uint32_t now = cpuGetTiming(), passed = (now - ticks) / (BUS_CLOCK / 1000);
    ticks = now;
    if (!heard_on()) return;
    if (np->valid && np->state == PS_PLAYING && np->path &&
        heard_listen(&ear, notes_hash(np->path), np->pos_ms, np->len_ms, passed)) wait_for_card(np);
#ifdef MUSIC_WIFI
    if (pc_transferring()) return;
#endif
    if (later) later--;
    else if (first && player_background_ready()) heard_flush();
}

// ---------------------------------------------------------------------------
// The song of the PC

const resume_t *resume_offer(void)
{
    if (!offered && !pico_usb_shut())
    {
        offered = true;
        if (!resume_load(card(), &left)) left.done = true;
    }
    uint32_t now = clock_minutes();
    if (!offered || left.done || (!left.song[0] && !left.title[0])) return NULL;
    if (now && left.when && now > left.when && now - left.when > WEEK) return NULL;
    return &left;
}

void resume_arrived(const resume_t *r)
{
    left = *r;
    offered = true;
    missing = false;
}

const char *resume_line(void)
{
    static char line[48];
    if (missing) return TX("그 노래가 카드에 없어요", "That song is not on the card");
    const resume_t *r = resume_offer();
    if (!r) return NULL;
    const unsigned s = r->at / 1000;
    if (s >= 3600) snprintf(line, sizeof(line), TX("PC에서 듣던 곡 · %u:%02u:%02u", "From the PC · %u:%02u:%02u"), s / 3600, s / 60 % 60, s % 60);
    else snprintf(line, sizeof(line), TX("PC에서 듣던 곡 · %u:%02u", "From the PC · %u:%02u"), s / 60, s % 60);
    return line;
}

static bool same(const char *a, const char *b) { return a && !strcasecmp(a, b); }

bool heard_find(char path[HEARD_PATH], const char *title, const char *artist)
{
    path[0] = 0;
    if (!*title) return false;
    for (int i = 0; i < catalog_count() && !path[0]; i++)
    {
        if (!(i & 63)) pump();
        if (same(catalog_field(i, SORT_TITLE), title) && same(catalog_field(i, SORT_ARTIST), artist)) below(path, HEARD_PATH, catalog_path(i));
    }
    return path[0] != 0;
}

bool resume_take(void)
{
    if (!resume_offer()) return false;
    if (pico_usb_speaker() || pico_usb_shut())      // it stays offered
    {
        if (studio_active()) toast(TX("PC 연결을 끝내면 들을 수 있어요", "Plays after the PC connection"));
        return false;
    }
    static note_t n;
    static char path[HEARD_PATH + 8];
    struct stat st;
    memset(&n, 0, sizeof(n));
    snprintf(path, sizeof(path), "%s%s", card(), left.song);
    if (!left.song[0] || stat(path, &st) || !S_ISREG(st.st_mode))
    {
        // Not where the PC thinks: look for the names in the library.
        if (!heard_find(left.song, left.title, left.artist))
        {
            missing = left.done = true;
            if (studio_active()) toast(resume_line());
            return false;
        }
    }
    memcpy(n.song, left.song, sizeof(n.song));
    memcpy(n.title, left.title, sizeof(n.title));
    memcpy(n.artist, left.artist, sizeof(n.artist));
    n.pin = PIN_SONG;
    // At its end there is nothing to go on with.
    n.at = left.len && left.at / 1000 + 3 >= left.len ? 0 : left.at;
    if (!play_song(&n)) return false;
    left.done = true;
    resume_save(card(), &left);
    return true;
}
