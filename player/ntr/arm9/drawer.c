#include "drawer.h"
#include <errno.h>
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "codecs.h"
#include "library.h"
#include "../../common/pen_ipc.h"
#include "../../common/spu_ipc.h"
#include "../../studio.twl/notes.h"

const drawer_ops_t *drawer;
static uint8_t *image, *old;                // old: closed, but the ARM7 may still write its last stylus reading
static uint32_t old_since;
static char wanted[260];

static host_away_t away;
static uint32_t away_since, last_minute;
static time_t away_wall;

static drawer_pins_t *pins;
static uint8_t *note_image;
static const note_ops_t *note_ops;
static enum { LOOK, SCAN, KNOWN } search;   // for notes and the alarm, after the start

int *drawer_errno(void) { return &errno; }
bool drawer_active(void) { return drawer != NULL; }

bool drawer_spare(void)
{
    // What the decoder of this song holds comes back before the next one opens.
    const uint32_t held = codecs_held();
    void *volatile p = malloc(held < LIB_HEAP_RESERVE ? LIB_HEAP_RESERVE - held : 1);
    const bool ok = p != NULL;
    free(p);
    return ok;
}

static void note_unload(void)
{
    if (note_ops) note_ops->done();
    note_ops = NULL;
    free(note_image);
    note_image = NULL;
    if (search == SCAN) search = LOOK;
}

static bool note_load(void)
{
    const char *error;
    if (!note_image && drawer_spare()) note_image = module_load("note", drawer_pump, &error);
    if (note_image) note_ops = *(const note_ops_t *const *)note_image;
    return note_ops != NULL;
}

// ---------------------------------------------------------------------------
// Open and close

static uint32_t away_ms(void)
{
    // The time of day also counts what the console slept.
    const uint32_t ran = drawer_clock() - away_since;
    const time_t wall = time(NULL);
    if (!away.kept || wall == (time_t)-1 || away_wall == (time_t)-1) return ran;
    const int64_t passed = wall - away_wall;
    return passed > ran / 1000 + 2 && passed < 7 * 86400 ? (uint32_t)passed * 1000 : ran;
}

static bool start(int page, bool ring, bool alarm, const char **error)
{
    if (drawer) return true;
    *error = NULL;
    note_unload();
    free(old);
    old = NULL;
    codecs_trim();
    image = module_load("drawer", drawer_pump, error);
    if (!image) return false;
    if (!drawer_spare())
    {
        *error = "Out of memory";
        free(image);
        image = NULL;
        return false;
    }
    drawer = *(const drawer_ops_t *const *)image;
    wanted[0] = 0;
    if (drawer->come(&away, away_ms(), alarm) || (!ring && drawer->open(page, NULL))) return true;
    drawer->leave(&away);
    away_since = drawer_clock();
    away_wall = time(NULL);
    drawer = NULL;
    old = image;
    old_since = drawer_clock();
    image = NULL;
    if (!ring) *error = "Out of memory";
    return false;
}

bool drawer_open(int page, const char **error) { return start(page, false, false, error); }

bool drawer_close(bool anyway)
{
    if (!drawer) return true;
    if (!drawer->close(anyway)) return false;
    drawer_pins_t *now = drawer->pins();
    if (now)
    {
        free(pins);
        pins = now;
        search = KNOWN;
    }
    else if (search != KNOWN) search = LOOK;
    drawer->leave(&away);
    away_since = drawer_clock();
    away_wall = time(NULL);
    // The ARM7 must not use the module's memory any more.
    spu_cue_t quiet = {0};
    fifoSendDatamsg(CUE_FIFO_CHANNEL, sizeof(quiet), (u8 *)&quiet);
    fifoSendValue32(PEN_FIFO_CHANNEL, 0);
    old = image;
    old_since = drawer_clock();
    image = NULL;
    drawer = NULL;
    return true;
}

bool drawer_show(const char *path)
{
    struct stat st;
    char full[300];
    snprintf(full, sizeof(full), LIB_ROOT "%s", path);
    if (stat(full, &st)) return false;
    snprintf(wanted, sizeof(wanted), "%s", path);
    return true;
}

const char *drawer_wanted(void)
{
    static char path[sizeof(wanted)];
    if (!*wanted) return NULL;
    strcpy(path, wanted);
    wanted[0] = 0;
    return path;
}

bool drawer_ring(void)
{
    static uint32_t looked;
    if (drawer || drawer_clock() - looked < 1000) return false;
    looked = drawer_clock();
    bool due = away.due && away_ms() >= away.left_ms, alarm = false;
    if (away.alarm)
    {
        const time_t t = time(NULL);
        const struct tm *tm = t == (time_t)-1 ? NULL : localtime(&t);
        const uint32_t minute = tm ? tm->tm_hour * 60 + tm->tm_min : 0;
        // The minute in which the program started is over for the alarm, as on the DSi.
        if (tm && last_minute && last_minute != minute + 1)
            alarm = minute == away.minute && (!away.days || away.days >> tm->tm_wday & 1);
        if (tm) last_minute = minute + 1;
    }
    if (!due && !alarm) return false;
    const char *error;
    if (start(0, true, alarm, &error)) return true;
    away.due = false;
    return false;
}

// ---------------------------------------------------------------------------
// Notes on songs

void drawer_idle(bool calm)
{
    if (old && drawer_clock() - old_since > 100)
    {
        free(old);
        old = NULL;
    }
    if (!calm || drawer || !lib_card_ok) return;
    struct stat st;
    if (search == LOOK)
    {
        search = KNOWN;
        const bool any = !stat(LIB_ROOT DRAWER, &st) || !stat(LIB_ROOT "Drawer", &st);
        if ((!any && stat(LIB_ROOT "_dsimusic/drawer/alarm.dat", &st)) || !note_load()) return;
        if (!away.kept)
        {
            note_ops->alarm(&away);
            last_minute = 0;
        }
        if (any) search = SCAN;
        else note_unload();
    }
    else if (search == SCAN && !note_ops->scan())
    {
        drawer_pins_t *now = note_ops->pins();
        search = KNOWN;
        note_unload();
        if (!now) return;
        free(pins);
        pins = now;
    }
}

enum { AWAY, SLIDING, OPEN, CORNER };
enum { OPEN_X = 156, OPEN_Y = 52, CORNER_X = 222, CORNER_Y = 98, SHOW_MS = 5000, STEPS = 14 };
uint8_t drawer_note_state;
static int found[NOTES_PER_TARGET], count, showing = -1, next = -1, step;
static bool timed, on_stage;
static const drawer_pins_t *looked_in;
static uint32_t song_seen, since, last_pos;
static uint16_t oam[(NOTE_PIECES + 1) * 4];
static volatile bool oam_new;

void drawer_vblank(void)
{
    if (!oam_new) return;
    oam_new = false;
    for (int i = 0; i < (NOTE_PIECES + 1) * 4; i++) if ((i & 3) != 3) OAM[i] = oam[i];
}

static void sprites(int kind, int x, int y)     // 0 = off, 1 = open, 2 = small
{
    // attr0 bits 14-15 shape, attr1 bits 14-15 size: 96 x 72 in five pieces.
    static const struct { uint8_t x, y, shape, size, tiles, h; } piece[NOTE_PIECES + 1] = {
        {0, 0, 0, 3, 64, 64}, {64, 0, 2, 3, 32, 64}, {0, 64, 1, 1, 4, 8}, {32, 64, 1, 1, 4, 8}, {64, 64, 1, 1, 4, 8}, {0, 0, 0, 2, 16, 32}};
    oam_new = false;
    int tile = 0;
    for (int i = 0; i <= NOTE_PIECES; i++)
    {
        const int px = x + piece[i].x, py = y + piece[i].y;
        uint16_t *o = oam + i * 4;
        const bool on = kind && (kind == 2) == (i == NOTE_PIECES) && px < 256 && py < 192;
        o[0] = on ? (py & 255) | 0x2000 | piece[i].shape << 14 : 0x0200;
        o[1] = (px & 511) | piece[i].size << 14;
        o[2] = tile * 2;        // 256 colours count in steps of 32 bytes
        tile += piece[i].tiles;
    }
    oam_new = true;
}

static bool draw_note(int i)
{
    static bool ready;
    if (!ready)
    {
        ready = true;
        vramSetBankF(VRAM_F_MAIN_SPRITE);
        for (int k = 0; k < 128; k++) OAM[k * 4] = 0x0200;
        REG_DISPCNT = (REG_DISPCNT & ~(uint32_t)0x00300000) | DISPLAY_SPR_1D | DISPLAY_SPR_ACTIVE;
    }
    sprites(0, 0, 0);
    swiWaitForVBlank();
    const drawer_pin_t *p = &pins->pin[found[i]];
    const bool ok = note_load() && note_ops->draw(pins->names + p->name, p->color, SPRITE_GFX, SPRITE_PALETTE);
    note_unload();
    return ok;
}

static void look_up(const pl_now_t *now)
{
    drawer_note_state = AWAY;
    sprites(0, 0, 0);
    count = 0;
    showing = next = -1;
    last_pos = 0;
    if (!pins || !pins->count || pins->show == 2 || !now->loaded || !now->path || strncmp(now->path, LIB_ROOT, sizeof(LIB_ROOT) - 1)) return;
    const char *path = now->path + sizeof(LIB_ROOT) - 1, *name = strrchr(path, '/');
    const uint32_t song = notes_hash(path);
    const track_info_t *info = now->info;
    const uint32_t tag = info ? notes_tag(info->tags.title[0] ? info->tags.title : name ? name + 1 : path, info->tags.artist, now->duration_ms / 1000) : 0;
    for (int pass = 0; pass < 2 && !count; pass++)
        for (int i = 0; i < pins->count && count < NOTES_PER_TARGET; i++)
            if (pass ? tag && pins->pin[i].tag == tag : pins->pin[i].song == song) found[count++] = i;
    for (int i = 0; i < count; i++)
        if (pins->pin[found[i]].at == TIME_UNKNOWN) { next = i; timed = false; break; }
}

void drawer_note(const pl_now_t *now, bool stage, bool calm)
{
    if (now->serial != song_seen || pins != looked_in)
    {
        song_seen = now->serial;
        looked_in = pins;
        look_up(now);
    }
    if (!count) return;
    // A note for a moment of the song comes up when the song gets there.
    const uint32_t pos = now->elapsed_ms;
    if (pos < last_pos || pos - last_pos > 3000) last_pos = pos;
    for (int i = 0; i < count; i++)
    {
        const uint32_t at = pins->pin[found[i]].at;
        if (at != TIME_UNKNOWN && at >= last_pos && at < pos + 300 && (showing != i || drawer_note_state == CORNER) && next != i)
        {
            next = i;
            timed = true;
        }
    }
    last_pos = pos + 300;
    if (stage != on_stage)
    {
        on_stage = stage;
        if (!stage) sprites(0, 0, 0);
        else if (drawer_note_state) drawer_note_move();
    }
    if (!stage || next < 0 || !calm) return;
    const int i = next;
    next = -1;
    if (i != showing && !draw_note(i)) return;
    showing = i;
    since = drawer_clock();
    step = 0;
    drawer_note_state = pins->show == 1 && !timed ? CORNER : SLIDING;
}

void drawer_note_move(void)
{
    if (!drawer_note_state || !on_stage) return;
    if (drawer_note_state == SLIDING)
    {
        // Quick at first, then it settles.
        const int k = STEPS - ++step;
        sprites(1, OPEN_X + k * k * 100 / (STEPS * STEPS), OPEN_Y);
        if (step < STEPS) return;
        drawer_note_state = OPEN;
        since = drawer_clock();
    }
    else if (drawer_note_state == OPEN)
    {
        sprites(1, OPEN_X, OPEN_Y);
        if (drawer_clock() - since < SHOW_MS) return;
        // The next note of the song, or the corner.
        if (!timed)
            for (int i = showing + 1; i < count && next < 0; i++) if (pins->pin[found[i]].at == TIME_UNKNOWN) next = i;
        drawer_note_state = CORNER;
    }
    else sprites(2, CORNER_X, CORNER_Y);
}
