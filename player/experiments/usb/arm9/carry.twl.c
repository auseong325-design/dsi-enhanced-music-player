// The drawer on a cartridge that is lent to the cable. Before: the notes that
// are stuck to songs, the two lists of the desk and the toys come into
// memory. Meanwhile: a new note stays in memory, up to CARRY_NOTES of them.
// After: they go to the card, and if it refuses, at the next chance.
#include <nds.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "app.h"
#include "config.h"
#include "heard_now.h"
#include "pc_desk.h"
#include "pico.h"
#include "player.h"
#include "storage.h"
#include "studio/files.h"
#include "studio/shell.h"

// SPARE: what stays free for the connection and an open page. RAW: a picture
// of a note as it is shown; a smaller file is carried as it is.
enum { BLOCK = 65536, BLOCKS = 8, PLACES = 320, SPARE = 1 << 20, RAW = STICKY_W * STICKY_H * 2, WORDS = 600 };
// Frames: the words on the screen come before the toys, which take a while,
// music that is short of data goes first, but some of it is always short, and
// a card that refused gets a rest.
enum { SHOWN = 14, PATIENCE = 30, AGAIN = 1800 };
enum { MONTHS, LISTS, SONGS, WAIT, TOYS_TOO, DONE };

typedef struct { const char *name; uint8_t *data; uint32_t size; bool small; } place_t;
static uint8_t *block[BLOCKS];
static unsigned blocks, used, places, stage, frames, waited;
static place_t *place;
static int at;

typedef struct { note_t note; char end[4]; bool listed; size_t size; uint8_t data[]; } fresh_t;
static fresh_t *fresh[CARRY_NOTES];
static uint8_t waits, written;
static uint16_t rest;

bool pico_usb_packs(void) { return *config_root() && !strncmp(config_root(), "fat:", 4); }

// ---------------------------------------------------------------------------
// Before the gate closes

static uint8_t *take(const char *name, size_t n, bool small)
{
    const size_t letters = (strlen(name) + 4) & ~(size_t)3, whole = letters + ((n + 3) & ~(size_t)3);
    if (places == PLACES || whole > BLOCK) return NULL;
    if (!blocks || used + whole > BLOCK)
    {
        void *volatile spare = blocks < BLOCKS ? malloc(SPARE) : NULL;
        uint8_t *more = spare ? malloc(BLOCK) : NULL;
        free(spare);
        if (!more) return NULL;
        block[blocks++] = more;
        used = 0;
    }
    uint8_t *to = block[blocks - 1] + used;
    used += whole;
    place[places++] = (place_t){strcpy((char *)to, name), to + letters, n, small};
    return to + letters;
}

static void list_in(const char *name)
{
    static char path[NOTE_PATH + 16];
    size_t n;
    full_path(name, path, sizeof(path));
    store_recover(path);
    uint8_t *file = store_read_file(path, BLOCK - 64, &n);
    uint8_t *to = file ? take(name, n, false) : NULL;
    if (to) memcpy(to, file, n);
    free(file);
}

// False: there is no room for more.
static bool note_in(const note_rec_t *r)
{
    static char path[NOTE_PATH + 16], words[WORDS];
    const char *name = notes_name(r), *dot = strrchr(name, '.');
    struct stat st;
    size_t n;
    if (!dot) return true;
    full_path(name, path, sizeof(path));
    if (!strcasecmp(dot, ".txt"))
    {
        text_form_t form;
        char *text = text_read(path, &n, &form);
        if (!text) return true;
        clip_text(words, sizeof(words), text);
        free(text);
        uint8_t *to = take(name, strlen(words), false);
        if (to) memcpy(to, words, strlen(words));
        return to != NULL;
    }
    if (strcasecmp(dot, ".png") || stat(path, &st)) return true;
    if (st.st_size > RAW)
    {
        uint16_t *px = malloc(RAW);
        uint8_t *to = NULL;
        const bool good = px && sticky_read(path, r->color, px);
        if (good && (to = take(name, RAW, true))) memcpy(to, px, RAW);
        free(px);
        return !good || to;
    }
    uint8_t *file = store_read_file(path, RAW, &n), *to = file ? take(name, n, false) : NULL;
    if (to) memcpy(to, file, n);
    const bool room = !file || to;
    free(file);
    return room;
}

static void forget(void)
{
    while (blocks) free(block[--blocks]);
    free(place);
    place = NULL;
    places = used = stage = frames = waited = 0;
    at = 0;
}

// Once a frame, while the music plays on. False: all of it is there.
bool pico_usb_pack(void)
{
    if (!pico_usb_packs() || stage == DONE) return false;
    if (!frames++)
    {
        if (strcmp(notes_root(), card())) notes_open(card());
        place = calloc(PLACES, sizeof(*place));
    }
    if (!player_background_ready() && waited < PATIENCE) { waited++; return true; }
    const uint32_t from = cpuGetTiming();
    do switch (stage)
    {
    case MONTHS:
        if (notes_ready() || !*notes_root()) stage = place ? LISTS : WAIT;
        else notes_scan();
        break;
    case LISTS:
        list_in("Todo.txt");
        list_in("Days.txt");
        stage = SONGS;
        break;
    case SONGS:
    {
        // The newest are the first of the list, the thrown away the last.
        const note_rec_t *r = notes_at(at++);
        if (!r || r->flags & NOTE_TRASHED || (r->pin == PIN_SONG && !note_in(r))) stage = WAIT;
        break;
    }
    case WAIT:
        if (frames < SHOWN) return true;
        stage = TOYS_TOO;
        break;
    default:
        toys_carry();
        stage = DONE;
    }
    while (stage != DONE && cpuGetTiming() - from < BUS_CLOCK / 200);
    return stage != DONE;
}

// ---------------------------------------------------------------------------
// While the cable has the cartridge

static const place_t *place_of(const char *path)
{
    const char *name = pico_usb_shut() ? drawer_file(path) : NULL;
    for (unsigned i = 0; name && i < places; i++) if (!strcmp(place[i].name, name)) return &place[i];
    return NULL;
}

void *pico_usb_file(const char *path, size_t *n)
{
    const uint8_t *data = NULL;
    const place_t *p = place_of(path);
    const char *name = drawer_file(path);
    *n = 0;
    if (p && !p->small) { data = p->data; *n = p->size; }
    for (unsigned i = 0; name && !p && i < waits; i++)
        if (!strcmp(fresh[i]->note.file, name)) { data = fresh[i]->data; *n = fresh[i]->size; }
    uint8_t *copy = data ? malloc(*n + 1) : NULL;
    if (!copy) return NULL;
    memcpy(copy, data, *n);
    copy[*n] = 0;
    return copy;
}

bool pico_usb_small(const char *path, uint16_t *px)
{
    const place_t *p = place_of(path);
    if (!p || !p->small) return false;
    memcpy(px, p->data, RAW);
    return true;
}

unsigned pico_usb_waiting(unsigned *put) { if (put) *put = written; return waits; }

bool pico_usb_write(note_t *n, const char *end, const void *data, size_t size)
{
    static unsigned number;
    fresh_t *f = waits < CARRY_NOTES ? malloc(sizeof(*f) + size) : NULL;
    if (!f) { errno = ENOMEM; return false; }
    // No folder has this name, so no file of the card can be meant.
    number = number % 999 + 1;
    snprintf(n->file, sizeof(n->file), "@/%03u.%s", number, end);
    f->note = *n;
    snprintf(f->end, sizeof(f->end), "%s", end);
    f->listed = false;
    f->size = size;
    memcpy(f->data, data, size);
    fresh[waits++] = f;
    return true;
}

// ---------------------------------------------------------------------------
// The card is back

static bool lay_down(const fresh_t *f)
{
    static note_t n;
    static char path[NOTE_PATH + 16];
    n = f->note;
    if (strcmp(notes_root(), card())) notes_open(card());
    if (!notes_name_new(n.date, f->end, n.file)) return false;
    full_path(n.file, path, sizeof(path));
    if (!store_replace(path, f->data, f->size)) return false;
    if (notes_put(&n)) return true;
    unlink(path);       // the next chance would leave a second one
    return false;
}

static void put_all(void)
{
    // Only what lies on the card stays in the list.
    for (unsigned i = 0; i < waits; i++)
        if (fresh[i]->listed) { notes_forget(fresh[i]->note.file); fresh[i]->listed = false; }
    while (waits && lay_down(fresh[0]))
    {
        free(fresh[0]);
        memmove(fresh, fresh + 1, --waits * sizeof(*fresh));
        written++;
        pump();
    }
    rest = AGAIN;
    studio_refresh();
}

void pico_usb_unpack(void)
{
    if (!frames && !waits) return;
    written = 0;
    toys_put_back();
    if (frames) forget();
    if (waits) put_all();
    studio_card_back();
    heard_flush();
}

// Every frame. The list of the notes stands still while a page may use it.
void pico_usb_waits(void)
{
    if (!waits || studio_active()) return;
    if (pico_usb_shut())
    {
        bool news = false;
        for (unsigned i = 0; i < waits; i++)
            if (!fresh[i]->listed) news |= fresh[i]->listed = notes_show(&fresh[i]->note);
        if (news) studio_refresh();
        return;
    }
    if (pico_usb_reserved() || frames || (rest && --rest) || !player_background_ready()) return;
    const unsigned before = waits;
    written = 0;
    put_all();
    if (waits == before) return;
    static char line[64];
    snprintf(line, sizeof(line), TX("메모 %u장을 서랍에 넣었어요", "Notes put into the drawer: %u"), before - waits);
    app_say(line);
}
