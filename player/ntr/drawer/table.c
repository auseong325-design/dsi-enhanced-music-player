// The first word of drawer.bin: what the player calls.
#include "ds.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../../arm9/source/studio/shell.h"
#include "../../arm9/source/studio/files.h"
#include "../../arm9/source/studio/desk.h"
#include "../../arm9/source/storage.h"
#include "host.h"
#include "../../arm9/source/studio/letters.h"
#include "module.h"
#include "pins.h"
#include "port.h"

void clock_leave(host_away_t *a);
bool clock_come(const host_away_t *a, uint32_t away_ms, bool alarm_due);
const app_model_t *link_model(void);
void diary_finish(void);

// The rest of song.twl.c: the note over the play page is the player's here.
void studio_refresh(void) {}
int studio_song_notes(void) { return 0; }
const char *page_note_file(void) { return NULL; }
bool file_there(const char *path)
{
    struct stat st;
    return !stat(path, &st);
}
bool player_ready(void) { return host_quiet(); }

bool studio_trash(const char *path)
{
    const char *s = strchr(path, ':'), *below = drawer_file(path);
    s = s && s[1] == '/' ? s + 2 : path;
    return below && notes_find(below) >= 0 ? notes_trash(below, clock_minutes()) : notes_trash_file(s, clock_minutes());
}

static void begin(void)
{
    static bool begun;
    if (begun) return;
    begun = true;
    port_theme();
    port_model();
    store_set_pump(pump);
    gfx_set_buffer(BOT, host_screen(BOT));
    studio_begin("fat:/");
}

static bool open_page(int page, const char *arg)
{
    begin();
    port_model();
    return studio_open(link_model(), page, arg);
}

static bool come(const host_away_t *a, uint32_t away_ms, bool alarm_due)
{
    begin();
    return clock_come(a, away_ms, alarm_due) && open_page(STUDIO_DESK, NULL);
}

static void input(uint32_t down, uint32_t held, uint32_t up, uint32_t rep)
{
    letters_pressed(down);
    port_model();
    studio_input(link_model(), down, held, up, rep);
}

static int tick(void)
{
    port_model();
    bool dirty = studio_tick();
    if (desk_tick()) dirty |= open_page(STUDIO_DESK, NULL);
    return dirty * DRAWER_DRAW | studio_busy() * DRAWER_BUSY | studio_done() * DRAWER_DONE;
}

static void draw(int rows[4])
{
    port_model();
    studio_draw(link_model());
    port_rows(TOP, rows, rows + 1);
    port_rows(BOT, rows + 2, rows + 3);
}

static bool close(bool anyway)
{
    const bool ok = studio_close(anyway);
    if (ok) diary_finish();
    if (ok) utext_clip(0, 0, 256, 192);
    return ok;
}

// The last call before the module goes.
static void leave(host_away_t *a)
{
    clock_leave(a);
    notes_close();
}

static const drawer_ops_t ops = {open_page, come, close, input, tick, draw, studio_rest, toast, leave, pins_make};
__attribute__((section(".codec"), used)) const drawer_ops_t *const drawer_table[1] = {&ops};
