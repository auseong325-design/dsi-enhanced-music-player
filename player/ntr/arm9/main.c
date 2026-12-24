// DS Fliptune (NTR): standalone MP3/FLAC player for Nintendo DS and DS Lite.
// DS mode only (unit code 0), storage through the DLDI driver on fat:/.
// No wireless, no USB, no DSi hardware.
//
// Main loop, in priority order: input (once per VBlank), player state, audio
// refill (8 ms steps, up to PUMP_LIMIT while the ring is below LOW_LEVEL),
// UI frame (skipped while the ring is low), housekeeping. Screen copies run
// as DMA started from the VBlank interrupt, so drawing never waits for the
// display. Card writes (settings, resume point) wait for a moment when
// nothing is audible or enough audio is queued.
#include <fat.h>
#include <malloc.h>
#include <nds.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "audio.h"
#include "decoder.h"
#include "drawer.h"
#include "formats.h"
#include "ntr_ipc.h"
#include "lang.h"
#include "library.h"
#include "../../arm9/source/opening.h"
#include "player.h"
#include "pages.h"
#include "pocket.h"
#include "profile.h"
#include "settings.h"
#include "ui.h"
#include "util.h"

#ifndef NTR_VERSION
#define NTR_VERSION "0.0.0"
#endif

#define LOW_LEVEL       16384u      // 0.5 s: below this the UI waits
#define STEP_BUDGET     (BUS_CLOCK / 125)   // 8 ms of decoding per pass when healthy
#define PUMP_LIMIT      (BUS_CLOCK / 16)    // 62 ms per pass at most, so input still works
#define UI_PERIOD_MS    33
#define HOLD_MS         400
#define SAVE_PERIOD_MS  30000       // resume point while playing
#define SAVE_SETTLE_MS  2000        // quiet time after the last settings change
#define SAVE_RETRY_MS   30000       // after a failed write; doubles up to 8 minutes
#define MESSAGE_MS      3000
#define SCAN_SHOW_MS    200         // a folder read longer than this shows its progress
#define SCAN_PERIOD_MS  100         // progress display rate

// --- Test/diagnostic probe -------------------------------------------------
// Plain data in main RAM, found by the emulator harness through its magic.
// Read-only for everything except this file; costs a few hundred bytes.
typedef struct {
    uint32_t magic0, magic1, version, dsi_mode;
    uint32_t card_ok, state, elapsed_ms, duration_ms;
    uint32_t rate, channels, bits, serial;
    uint32_t order, count, underruns, ack_timeouts;
    uint32_t decode_errors, open_failures, level, level_min;
    uint32_t cpu_decode_permille, cpu_ui_permille, max_step_us, max_ui_us;
    uint32_t max_io_us, heap_used, heap_peak, bad_frames;
    uint32_t list_kind, list_count, cursor, list_serial;
    uint32_t ui_frames, volume, palette, english;
    uint32_t direct, timer, played_lo, written_lo;
    uint32_t loops, settings_saves, save_failures, lid;
    uint32_t cpu_split[4];      // permille: decode, filter, output, open
    uint32_t max_split_us[4];
    char path[160];
    char title[64];
    // Appended later; everything above keeps its offset.
    uint32_t list_top, row_flags;       // row_flags: UI_ROWF_* of rows 0..5, 4 bits each
    uint32_t fav_count, scan_seen, scan_frames, save_state;
    uint32_t drawer, note;              // drawer: open, busy, done, last error; note: drawer_note_state
} probe_t;

__attribute__((used)) volatile probe_t ntr_probe = { .magic0 = 0x5052544E, .magic1 = 0x45424F52 };

// --- Profiling glue for engine/profile.h ---------------------------------
volatile unsigned int prof_acc[PROF_COUNT];
unsigned int prof_max_io, prof_max_decode, prof_max_ui, prof_window_ui;
unsigned int prof_ticks(void) { return cpuGetTiming(); }

// --- Screens ---------------------------------------------------------------
static uint16_t fb_top[UI_W * UI_H] __attribute__((aligned(32)));
static uint16_t fb_bottom[UI_W * UI_H] __attribute__((aligned(32)));
static uint16_t *vram_top, *vram_bottom;
static volatile bool present_req;
static ui_rows_t present_top, present_bottom;
static volatile uint32_t vblanks;
static volatile uint32_t film_presses;
static bool screens_on = true;
static bool force_all = true;
static bool ui_ready;               // skin_init() done: frames may be drawn

static ui_snapshot_t snap, prev_snap;
static char row_text[UI_ROWS][128];
static char title_buf[128], file_buf[128], folder_buf[512];
static const char *message_text = "";
static uint32_t message_until, message_serial, prev_message_serial;
static uint32_t prev_track_serial = UINT32_MAX, prev_list_serial = UINT32_MAX;
static uint8_t meter_l, meter_r;
static uint16_t meter_thr[UI_METER_MAX];
static uint8_t master_curve[UI_VOLUME_MAX + 1];

// --- Input state -----------------------------------------------------------
typedef struct {
    bool active, seeking;
    int dir;                // -1 rewind, +1 forward
    uint32_t since_ms, last_ms;
    uint32_t preview_ms;
} hold_t;
static hold_t hold;
static int touch_ctl = UI_CTL_NONE;
static int touch_y0, touch_top0;
static bool touch_drag;
static uint32_t touch_since, touch_repeat;
static uint32_t last_input_ms;
static bool select_used=true, from_playlist, page_dirty;
static uint32_t sleep_end;
static unsigned sleep_choice;

static void close_page(void)
{
    if (page.mode) { pages_close(); force_all=true; }
}

// The persistent resume record identifies a folder or Favorites. For an
// imported list, resume the actual file in its folder, never as a favourite.
static void queue_location(const char **dir,const char **name)
{
    static char folder[512];
    const char *leaf=strrchr(*name,'/');
    if (!from_playlist || !leaf) return;
    size_t n=strlen(*dir), len=leaf+1-*name;
    memcpy(folder,*dir,n);
    memcpy(folder+n,*name,len);
    folder[n+len]=0;
    *dir=folder;
    *name=leaf+1;
}

static uint32_t settings_change_ms, last_save_ms;
static bool settings_changed;       // the user changed a setting; saved after SAVE_SETTLE_MS
static bool save_wanted;            // the resume point should reach the card soon
static bool save_told;              // the failure of the pending change was shown
static uint8_t save_failed;         // consecutive failed writes
static uint32_t save_retry_ms;      // no write before this time after a failure
static uint32_t ui_ticks, last_ui_ms;

// Folder read in progress (lib_open_folder): shown after SCAN_SHOW_MS.
static struct {
    bool active;
    uint32_t since_ms, last_ms;
    uint32_t shown;                 // snapshot value, 0 = no indicator
} scan;
static void pump(void);
static bool pumping;                // inside pump(): no drawing from there

// A pass of the main loop can take longer than a tap while a heavy song plays
// or a page saves. The keys and the stylus are therefore looked at whenever
// the sound is served, and each change waits here for its turn.
typedef struct { uint32_t down, held, up, rep; touchPosition at; } pad_t;
static pad_t pads[8], pad;
static int pad_first, pad_count;
static uint32_t pad_scanned;

static void pads_look(void)
{
    if (vblanks == pad_scanned) return;
    pad_scanned = vblanks;
    scanKeys();
    pad_t *last = pad_count ? &pads[(pad_first + pad_count - 1) % 8] : NULL;
    pad_t p = {keysDown(), keysHeld(), keysUp(), keysDownRepeat(), last ? last->at : pad.at};
    if (p.held & KEY_TOUCH) touchRead(&p.at);
    const bool same = !(p.down | p.up);
    if (last && same && !(last->down | last->up)) p.rep |= last->rep;
    else if (pad_count < 8) last = &pads[(pad_first + pad_count++) % 8];
    else if (same) return;
    *last = p;
}

// keysCurrent() has X, Y and the stylus only as the last scanKeys() found them.
uint32_t pads_now(void)
{
    pads_look();
    return keysCurrent();
}

static void pads_forget(void)
{
    pads_look();
    pad_count = 0;
}

static bool pads_next(void)
{
    if (!pad_count) return false;
    pad = pads[pad_first];
    pad_first = (pad_first + 1) % 8;
    pad_count--;
    return true;
}

static uint32_t now_ms(void)
{
    return (uint32_t)((uint64_t)vblanks * 1000000 / 59826);
}

static void vblank_irq(void)
{
    vblanks++;
    audio_vblank();
    drawer_vblank();
    opening_vblank();
    // Decoding an MPEG picture can span several VBlanks. Remember short
    // transport presses without calling libnds input or the player in IRQ.
    static uint32_t previous;
    uint32_t pad=~REG_KEYINPUT;
    if (!(pad&KEY_SELECT)) film_presses |= (pad & ~previous) & (KEY_START|KEY_B);
    previous=pad;
    if (present_req)
    {
        // Line-sized DMA stays ahead of the beam when started at VBlank.
        if (present_top.y1 > present_top.y0)
            dmaCopyWordsAsynch(1, fb_top + present_top.y0 * UI_W, vram_top + present_top.y0 * UI_W,
                               (present_top.y1 - present_top.y0) * UI_W * 2);
        if (present_bottom.y1 > present_bottom.y0)
            dmaCopyWordsAsynch(2, fb_bottom + present_bottom.y0 * UI_W,
                               vram_bottom + present_bottom.y0 * UI_W,
                               (present_bottom.y1 - present_bottom.y0) * UI_W * 2);
        present_req = false;
        opening_reveal();
    }
}

static void say(const char *text)
{
    if (!text)
        return;
    message_text = text;
    message_until = now_ms() + MESSAGE_MS;
    message_serial++;
}

static void screens_power(bool on)
{
    if (on == screens_on)
        return;
    screens_on = on;
    if (on)
    {
        powerOn(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
        force_all = true;
    }
    else
        powerOff(PM_BACKLIGHT_TOP | PM_BACKLIGHT_BOTTOM);
}

// --- Settings helpers -------------------------------------------------------
static void apply_volume(void)
{
    audio_set_volume(master_curve[settings.volume > UI_VOLUME_MAX ? UI_VOLUME_MAX : settings.volume]);
}

static void mark_settings(void)
{
    settings_changed = true;
    save_told = false;
    settings_change_ms = now_ms();
}

static void update_resume_point(void)
{
    const char *dir, *name;
    pl_now_t now;
    player_now(&now);
    if (!player_queue_entry(&dir, &name))
        return;
    // Any path the player opens fits. One that cannot be stored leaves no
    // resume point at all, never the one of an earlier track.
    queue_location(&dir,&name);
    settings_resume_set(dir, name, now.state == PL_ENDED ? 0 : now.elapsed_ms);
}

// After a failed write the card is left alone for a while: a read-only or
// worn card must not cost a write attempt and a notice at every track.
static bool save_blocked(uint32_t t)
{
    return save_failed && (int32_t)(t - save_retry_ms) < 0;
}

// True if a card write cannot starve the output: nothing is audible, or at
// least 'need' samples are queued.
static bool write_window(uint32_t need)
{
    pl_now_t now;
    player_now(&now);
    return (now.state != PL_PLAYING && now.state != PL_BUFFERING) || audio_level() >= need;
}

static void save_now(void)
{
    uint32_t t = now_ms();
    if (!lib_card_ok)
    {
        // No volume was mounted: nothing to write to, nothing to report.
        settings_changed = save_wanted = false;
        return;
    }
    if (save_blocked(t))
        return;         // settings_changed / save_wanted stay set for the retry
    save_wanted = false;
    update_resume_point();
    if (!settings_dirty())
    {
        settings_changed = false;
        return;
    }
    last_save_ms = t;
    if (settings_save())
    {
        ntr_probe.settings_saves++;
        save_failed = 0;
        settings_changed = false;
        return;
    }
    ntr_probe.save_failures++;
    // Told once per failing streak and once more for each new change.
    if (!save_failed || (settings_changed && !save_told))
        say(T(T_SAVE_FAILED));
    save_told = true;
    if (save_failed < 5)
        save_failed++;
    save_retry_ms = t + (SAVE_RETRY_MS << (save_failed - 1));
    save_wanted = true;
}

// Deferred card writes, once per main loop pass.
static void housekeeping(void)
{
    static uint32_t serial_seen;
    static pl_state_t state_seen = PL_IDLE;
    uint32_t t = now_ms();
    pl_now_t now;
    player_now(&now);
    bool audible = now.state == PL_PLAYING || now.state == PL_BUFFERING;
    uint32_t need = LOW_LEVEL;
    if (now.serial != serial_seen)
    {
        serial_seen = now.serial;       // another track: new resume point
        save_wanted = true;
    }
    if (now.state != state_seen)
    {
        // Paused, stopped or finished: the position will not move again.
        if (!audible && (state_seen == PL_PLAYING || state_seen == PL_BUFFERING))
            save_wanted = true;
        state_seen = now.state;
    }
    bool settled = settings_changed && t - settings_change_ms > SAVE_SETTLE_MS;
    if (!save_wanted && !settled)
    {
        if (now.state != PL_PLAYING || t - last_save_ms <= SAVE_PERIOD_MS)
            return;
        need = 2 * LOW_LEVEL;           // periodic resume point: only with a full buffer
    }
    if (!lib_card_ok)
    {
        settings_changed = save_wanted = false;
        return;
    }
    if (!save_blocked(t) && write_window(need))
        save_now();
}

// --- Actions ---------------------------------------------------------------
static void toggle_favorite(void)
{
    pl_now_t now;
    player_now(&now);
    if (!now.path || !now.path[0])
    {
        say(T(T_NOTHING));
        return;
    }
    int r = fav_toggle(now.path);
    if (r < 0)
    {
        say(T(T_FAV_FULL));
        return;
    }
    say(T(r ? T_FAV_ADDED : T_FAV_REMOVED));
    if (lib_card_ok && !fav_save())
        say(T(T_SAVE_FAILED));
    lib.serial++;
    if (lib.kind == LIST_FAVORITES)
    {
        int c = lib.cursor;
        lib_open_favorites(NULL);
        lib_set_cursor(c);
    }
}

static void set_shuffle(bool on)
{
    settings.shuffle = on;
    player_set_shuffle(on);
    say(T(on ? T_SHUFFLE_ON : T_SHUFFLE_OFF));
    mark_settings();
}

static void cycle_repeat(void)
{
    settings.repeat = (settings.repeat + 1) % 3;
    player_set_repeat(settings.repeat);
    say(T(settings.repeat == UI_REPEAT_ALL ? T_REPEAT_ALL :
          settings.repeat == UI_REPEAT_ONE ? T_REPEAT_ONE : T_REPEAT_OFF));
    mark_settings();
}

static void next_palette(void)
{
    int n = theme_count();
    settings.palette = n > 0 ? (settings.palette + 1) % n : 0;
    theme_select(pump);
    say(theme_title());
    force_all = true;
    mark_settings();
}

static void change_volume(int delta)
{
    int v = settings.volume + delta;
    if (v < 0) v = 0;
    if (v > UI_VOLUME_MAX) v = UI_VOLUME_MAX;
    if (v == settings.volume)
        return;
    settings.volume = v;
    apply_volume();
    mark_settings();
}

// --- The drawer ----------------------------------------------------------------
static uint32_t drawer_drawn;       // 0: draw at once
static bool drawer_error;

void drawer_touch(touchPosition *at) { *at = pad.at; }

static bool drawer_start(int page)
{
    const char *error;
    close_page();
    if (!lib_card_ok) { say(T(T_NO_CARD)); return false; }
    bool ok = drawer_open(page, &error);
    if (!ok && lib.count)
    {
        // A long list in memory may be what is in the way.
        lib_open_folder(LIB_ROOT, NULL);
        ok = drawer_open(page, &error);
    }
    drawer_error = !ok;
    if (!ok) say(decoder_reason(error, settings.english));
    drawer_drawn = 0;
    touch_ctl = UI_CTL_NONE;
    select_used = true;
    force_all = true;
    return ok;
}

static void activate(int i);
static void drawer_stop(void)
{
    if (!drawer_close(false)) return;
    apply_volume();
    force_all = true;
    touch_ctl = UI_CTL_NONE;
    select_used = true;
    const char *path = drawer_wanted(), *name = path ? strrchr(path, '/') : NULL;
    if (!path) return;
    static char dir[512];
    snprintf(dir, sizeof(dir), LIB_ROOT "%.*s", name ? (int)(name + 1 - path) : 0, path);
    if (lib_open_at(dir, name ? name + 1 : path, false)) activate(lib.cursor);
}

uint32_t drawer_clock(void) { return now_ms(); }
void drawer_pump(void)
{
    // With a heavy song on a slow card one turn does not make up for what the
    // page has taken: a quarter of a second of sound always stays in reserve.
    const uint32_t t = now_ms();
    do pump(); while (player_hungry() && audio_level() < LOW_LEVEL / 2 && now_ms() - t < 500);
}
uint16_t *drawer_screen(int s) { return s ? fb_bottom : fb_top; }
const ui_snapshot_t *drawer_snapshot(void) { return &snap; }
void drawer_volume(int v)
{
    change_volume(v - settings.volume);
    apply_volume();
}

void drawer_fade(unsigned gain)
{
    // The drawer counts in decibels. Close to the player's own step it is that one.
    const int v = gain * 127 >> 15, own = master_curve[settings.volume];
    if (v - own <= 1 + own / 16 && own - v <= 1 + own / 16) apply_volume();
    else audio_set_volume(gain && !v ? 1 : v);
}

bool drawer_play_list(const entry_t *list, int count, int start)
{
    if (!player_play(LIB_ROOT, list, count, start, 0, 0, false)) return false;
    from_playlist = true;
    return true;
}

bool drawer_play(const char *path, uint32_t ms, bool paused)
{
    if (strncmp(path, LIB_ROOT, sizeof(LIB_ROOT) - 1)) return false;
    static char dir[512], file[512];
    for (int i = 0; player_queue_at(i, file); i++)
        if (!strcasecmp(file, path))
        {
            player_play_at(i);
            if (ms) player_seek(ms);
            if (paused) player_pause();
            return true;
        }
    const char *name = strrchr(path, '/') + 1;
    unsigned song;
    song_split(name, strlen(name), &song);
    snprintf(dir, sizeof(dir), "%.*s", (int)(name - path), path);
    if (lib_open_at(dir, name, false))
    {
        from_playlist = false;
        return player_play(lib.cwd, lib.entries, lib.count, lib.cursor - lib.virt, song, ms, paused);
    }
    // The folder is too long for the memory that is left.
    const entry_t one = {(char *)path + sizeof(LIB_ROOT) - 1, false};
    from_playlist = true;
    return player_play(LIB_ROOT, &one, 1, 0, song, ms, paused);
}

static bool files_changed;
void drawer_files_changed(void) { files_changed = true; }

static void show_playing(void)
{
    const char *dir, *name;
    if (!player_queue_entry(&dir, &name))
    {
        say(T(T_NOTHING));
        return;
    }
    queue_location(&dir,&name);
    if (strchr(name, '/'))
        lib_open_favorites(name);
    else if (!lib_open_folder(dir, name))
        say(T(T_NO_CARD));
}

static void toggle_setting(int i)
{
    switch (i)
    {
    case SET_LANGUAGE:
        settings.english = !settings.english;
        lang_set(settings.english);
        force_all = true;
        break;
    case SET_RESUME: settings.resume = (settings.resume + 1) % RESUME_MODES; break;
    case SET_LID: settings.lid = (settings.lid + 1) % LID_MODES; break;
    case SET_SOUND:
        settings.sound = (settings.sound + 1) % SOUND_MODES;
        player_set_sound(settings.sound);
        break;
    case SET_SCREEN: settings.screen_off = (settings.screen_off + 1) % SCREEN_OFF_MODES; break;
    case SET_PALETTE: next_palette(); break;
    case SET_SHUFFLE: set_shuffle(!settings.shuffle); break;
    case SET_REPEAT: cycle_repeat(); break;
    case SET_SAVER: pocket_saver(); break;
    case SET_VISUAL: pocket_visual(); break;
    case SET_START: pocket_start(); break;
    case SET_FIND: lib_open_folder(LIB_ROOT,NULL); pocket_search(); force_all=true; return;
    default: return;
    }
    lib.serial++;
    mark_settings();
}

static void activate(int i)
{
    close_page();
    if (lib.kind == LIST_SETTINGS)
    {
        toggle_setting(i);
        return;
    }
    if (i < lib.virt)
    {
        if (i == ROOT_FAVORITES)
            lib_open_favorites(NULL);
        else if (i == ROOT_SETTINGS)
            lib_open_settings();
        else
            drawer_start(DRAWER_PAGE_HOME);
        return;
    }
    int e = i - lib.virt;
    if (e < 0 || e >= lib.count)
        return;
    if (lib.entries[e].dir)
    {
        static char path[512];
        snprintf(path, sizeof(path), "%s%s", lib.cwd, lib.entries[e].name);
        if (!lib_open_folder(path, NULL))
            say(T(T_NO_CARD));
        return;
    }
    int kind=lib_row_kind(i);
    if (kind==UI_ROW_PHOTO || kind==UI_ROW_TEXT || kind==UI_ROW_LIST)
    {
        static char path[512];
        snprintf(path,sizeof(path),"%s%s",lib.cwd,lib.entries[e].name);
        if (!pages_open(path,kind))
            say(settings.english ? "Cannot open file" : "파일 열기 실패");
        force_all=true;
        return;
    }
    if (!player_play(lib.cwd, lib.entries, lib.count, e, 0, 0, false))
    {
        const char *why = player_take_message();
        say(why ? why : T(T_CANNOT_PLAY));
    }
    else
    {
        from_playlist=lib.kind==LIST_PLAYLIST;
        save_now();
    }
}

static void hold_begin(int dir)
{
    hold = (hold_t){ .active = true, .dir = dir, .since_ms = now_ms(), .last_ms = now_ms() };
}

static void hold_update(void)
{
    if (!hold.active)
        return;
    uint32_t t = now_ms();
    if (!hold.seeking && t - hold.since_ms >= HOLD_MS)
    {
        pl_now_t now;
        player_now(&now);
        if (!now.loaded)
            return;
        hold.seeking = true;
        hold.preview_ms = now.elapsed_ms;
        hold.last_ms = t;
    }
    if (hold.seeking)
    {
        pl_now_t now;
        player_now(&now);
        // 16x for the first two seconds, then 64x.
        uint32_t speed = t - hold.since_ms < 2000 + HOLD_MS ? 16 : 64;
        int64_t p = (int64_t)hold.preview_ms + (int64_t)hold.dir * (t - hold.last_ms) * speed;
        int64_t max = now.duration_ms > 1000 ? now.duration_ms - 1000 : 0;
        if (p < 0) p = 0;
        if (now.duration_ms && p > max) p = max;
        hold.preview_ms = (uint32_t)p;
        hold.last_ms = t;
    }
}

static void hold_end(void)
{
    if (!hold.active)
        return;
    if (hold.seeking)
        player_seek(hold.preview_ms);
    else if (hold.dir < 0)
        player_prev();
    else
        player_next();
    hold.active = hold.seeking = false;
    save_now();
}

static void control(int ctl)
{
    switch (ctl)
    {
    case UI_CTL_PLAY_PAUSE:
        player_toggle();
        save_now();
        break;
    case UI_CTL_VOL_DOWN: change_volume(-1); break;
    case UI_CTL_VOL_UP: change_volume(1); break;
    case UI_CTL_BACK: if (page.mode) close_page(); else lib_up(); break;
    case UI_CTL_FAVORITE: toggle_favorite(); break;
    case UI_CTL_SHUFFLE: set_shuffle(!settings.shuffle); break;
    case UI_CTL_REPEAT: cycle_repeat(); break;
    case UI_CTL_PALETTE: next_palette(); break;
    case UI_CTL_NOW_PLAYING: show_playing(); break;
    default:
        if (ctl >= UI_CTL_ROW0 && ctl <= UI_CTL_ROW_LAST)
        {
            int i = lib.top + (ctl - UI_CTL_ROW0);
            int total = lib.kind == LIST_SETTINGS ? SET_ROWS : lib_total();
            if (i >= total)
                break;
            if (i == lib.cursor)
                activate(i);
            else
                lib_set_cursor(i);
        }
        break;
    }
}

static void scrollbar(int y)
{
    int total = lib.kind == LIST_SETTINGS ? SET_ROWS : lib_total();
    if (total <= UI_ROWS)
        return;
    lib_scroll_to(scroll_top_at(y, total));
}

static void touch_input(uint32_t down, uint32_t held, uint32_t up)
{
    touchPosition tp;
    uint32_t t = now_ms();
    if (down & KEY_TOUCH)
    {
        tp = pad.at;
        touch_ctl = skin_hit(&snap, tp.px, tp.py);
        touch_y0 = tp.py;
        touch_top0 = lib.top;
        touch_drag = false;
        touch_since = touch_repeat = t;
        if (touch_ctl == UI_CTL_SCROLLBAR)
            scrollbar(tp.py);
        else if (touch_ctl == UI_CTL_PREV || touch_ctl == UI_CTL_NEXT)
            hold_begin(touch_ctl == UI_CTL_PREV ? -1 : 1);
        else if (touch_ctl == UI_CTL_VOL_DOWN || touch_ctl == UI_CTL_VOL_UP)
            control(touch_ctl);
        return;
    }
    if ((held & KEY_TOUCH) && touch_ctl != UI_CTL_NONE)
    {
        tp = pad.at;
        if (touch_ctl == UI_CTL_SCROLLBAR)
            scrollbar(tp.py);
        else if (touch_ctl >= UI_CTL_ROW0 && touch_ctl <= UI_CTL_ROW_LAST)
        {
            int dy = tp.py - touch_y0;
            if (!touch_drag && (dy > 8 || dy < -8))
                touch_drag = true;
            if (touch_drag)
                lib_scroll_to(touch_top0 - dy / UI_ROW_H);
        }
        else if ((touch_ctl == UI_CTL_VOL_DOWN || touch_ctl == UI_CTL_VOL_UP) &&
                 t - touch_since >= HOLD_MS && t - touch_repeat >= 120)
        {
            touch_repeat = t;
            control(touch_ctl);
        }
        return;
    }
    if ((up & KEY_TOUCH) && touch_ctl != UI_CTL_NONE)
    {
        int ctl = touch_ctl;
        touch_ctl = UI_CTL_NONE;
        if (ctl == UI_CTL_PREV || ctl == UI_CTL_NEXT)
            hold_end();
        else if (ctl == UI_CTL_VOL_DOWN || ctl == UI_CTL_VOL_UP || ctl == UI_CTL_SCROLLBAR)
            ;
        else if (!touch_drag)
            control(ctl);
    }
}

static void keys_input(uint32_t down, uint32_t held, uint32_t rep, uint32_t up, bool lid)
{
    if (lid)
    {
        // Closed lid: shoulder buttons only.
        if (down & KEY_L) hold_begin(-1);
        if (down & KEY_R) hold_begin(1);
        if (up & (KEY_L | KEY_R)) hold_end();
        return;
    }
    if (page.mode==VIEW_FIND)
    {
        touchPosition tp;
        int x=-1,y=-1;
        if (down&KEY_TOUCH) { tp=pad.at; x=tp.px; y=tp.py; }
        if (down || rep)
        {
            int result=pocket_key(down,rep,x,y);
            force_all=true;
            if (result!=-1)
            {
                close_page();
                if (result>=0) { lib_set_cursor(result); activate(result); }
            }
            if (down&KEY_START) player_toggle();
        }
        select_used=true;
        return;
    }
    if (down & KEY_SELECT) select_used=false;
    if (held & KEY_SELECT)
    {
        if ((down|held) & ~KEY_SELECT) select_used=true;
        if (page.mode==VIEW_BOOK && (down&(KEY_X|KEY_A)))
        {
            pocket_mark((down&KEY_A)!=0);
            page_dirty=true;
            return;
        }
        if (down&KEY_UP)
        {
            close_page();
            if (!pocket_search()) say(settings.english ? "Open a folder first" : "폴더에서 검색하세요");
            force_all=true;
            return;
        }
        if (down&KEY_START)
        {
            if (page.mode==VIEW_PHOTO) pocket_slides();
            else { close_page(); page.mode=VIEW_SAVER; page.option=saver ? saver : 1; }
            force_all=true;
            return;
        }
        if (down&KEY_RIGHT)
        {
            if (page.mode) close_page();
            else { page.mode=VIEW_SCOPE; force_all=true; }
            return;
        }
        if (down&KEY_LEFT)
        {
            close_page();
            pocket_saver();
            say(settings.english ? (const char *[]){"Saver off","Station clock","Vinyl","Starlight"}[saver] :
                (const char *[]){"보호기 끔","벽시계","레코드","별밤"}[saver]);
            lib.serial++;
            return;
        }
        if (down & (KEY_A|KEY_B|KEY_DOWN)) close_page();
        if (down & KEY_DOWN)
        {
            static const int minutes[]={0,15,30,60};
            static char timer[48];
            sleep_choice=(sleep_choice+1)%4;
            sleep_end=now_ms()+60000*minutes[sleep_choice];
            snprintf(timer,sizeof(timer),settings.english ? "Sleep in %d min" : "취침 예약  %d분",minutes[sleep_choice]);
            say(sleep_choice ? timer : settings.english ? "Sleep off" : "취침 예약 해제");
        }
        if (down & KEY_A) show_playing();
        if (down & KEY_B) lib_open_folder(LIB_ROOT, NULL);
        if (down & KEY_X) toggle_favorite();
        if (down & KEY_Y) next_palette();
        if (down & KEY_L) set_shuffle(!settings.shuffle);
        if (down & KEY_R) cycle_repeat();
        return;
    }
    if ((up & KEY_SELECT) && !select_used)
    {
        select_used=true;
        if (page.mode) close_page();
        else
        {
            pl_now_t now;
            player_now(&now);
            if (now.loaded) { pages_words(&now); force_all=true; }
            else say(T(T_NOTHING));
        }
    }
    if (page.mode && (down & KEY_B)) { close_page(); down&=~KEY_B; }
    if (page.mode==VIEW_BOOK && (rep & (KEY_LEFT|KEY_RIGHT|KEY_UP|KEY_DOWN)))
    {
        pages_turn(rep & (KEY_LEFT|KEY_UP) ? -1 : 1);
        page_dirty=true;
        rep&=~(KEY_LEFT|KEY_RIGHT|KEY_UP|KEY_DOWN);
    }
    if (rep & KEY_UP) lib_move(-1, true);
    if (rep & KEY_DOWN) lib_move(1, true);
    if (rep & KEY_LEFT) lib_move(-UI_ROWS, false);
    if (rep & KEY_RIGHT) lib_move(UI_ROWS, false);
    if (down & KEY_A) activate(lib.cursor);
    if (down & KEY_B) lib_up();
    if (down & KEY_START) control(UI_CTL_PLAY_PAUSE);
    if (rep & KEY_X) change_volume(1);
    if (rep & KEY_Y) change_volume(-1);
    if (down & KEY_L) hold_begin(-1);
    if (down & KEY_R) hold_begin(1);
    if (up & (KEY_L | KEY_R)) hold_end();
}

// --- Lid, screens, sleep ------------------------------------------------------
#define LID_SLEEP_MS 300        // closed this long before the console sleeps

static bool lid_was_closed;
static uint32_t lid_closed_ms;

// Asks the ARM7 for sleep mode and returns when the lid is open again. The
// request is not carried out at once (the ARM7 first ramps the speaker bias
// down, then stops the whole console until the lid opens), so the main loop
// must not go on meanwhile: it would see the lid still closed and ask again,
// and the ARM7 would act on that second request after waking - asleep with
// the lid open.
static void sleep_until_open(void)
{
    systemSleep();
    do
    {
        swiWaitForVBlank();
        scanKeys();
    } while (keysHeld() & KEY_LID);
    pad_count = 0;                      // nothing from before the sleep
    pad.held = keysHeld();
}

static void lid_and_screens(bool lid, bool any_input)
{
    pl_now_t now;
    player_now(&now);
    bool playing = now.state == PL_PLAYING || now.state == PL_BUFFERING;
    if (lid && !lid_was_closed)
    {
        if (lib_card_ok && !pocket_save()) say(T(T_SAVE_FAILED));
        if (settings.lid == LID_PAUSE_SLEEP && playing)
        {
            player_pause();
            playing = false;
        }
        // Pending changes and the position: at once when nothing plays
        // (below, before sleeping), else as soon as the buffer allows.
        save_wanted = true;
        lid_closed_ms = now_ms();
    }
    bool opened = !lid && lid_was_closed;
    lid_was_closed = lid;
    if (opened)
    {
        screens_power(true);
        last_input_ms = now_ms();
    }
    if (lid)
    {
        screens_power(false);
        if (!playing && !hold.active)
        {
            // Nothing audible: write what is pending, then real sleep
            // until the lid opens. A lid that only bounces does not sleep.
            if (save_wanted || settings_changed)
                save_now();
            if (now_ms() - lid_closed_ms >= LID_SLEEP_MS)
            {
                sleep_until_open();
                lid_was_closed = false;
                screens_power(true);
                last_input_ms = now_ms();
            }
        }
        return;
    }
    static const uint32_t timeout[] = { 0, 30000, 60000, 180000 };
    uint32_t limit = timeout[settings.screen_off % SCREEN_OFF_MODES];
    if (any_input)
        screens_power(true);
    else if (saver && !page.mode && !drawer_active() && screens_on && now_ms()-last_input_ms>=30000)
    {
        page.mode=VIEW_SAVER;
        page.option=saver;
        force_all=true;
    }
    else if (page.mode==VIEW_SAVER || page.mode==VIEW_FILM || slides) return;
    else if (limit && playing && screens_on && now_ms() - last_input_ms > limit)
    {
        screens_power(false);
        save_wanted = true;         // left alone: keep the position current
    }
    else if (!screens_on && !playing)
        screens_power(true);
}

// --- Snapshot and frame -----------------------------------------------------
static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static uint8_t meter_step(uint16_t peak)
{
    uint8_t m = 0;
    while (m < UI_METER_MAX && peak >= meter_thr[m])
        m++;
    return m;
}

static void update_meters(bool playing)
{
    static int16_t lr[2 * 1090];
    uint16_t pl = 0, pr = 0;
    bool have=playing && audio_peek(lr,1090);
    if (page.mode==VIEW_SCOPE || (visual && !page.mode))
    {
        pocket_spectrum(have ? lr : NULL);
        memcpy(snap.levels,levels,sizeof(levels));
    }
    else memset(snap.levels,0,sizeof(snap.levels));
    if (have)
    {
        for (int i = 0; i < 1090; i++)
        {
            int l = lr[2 * i], r = lr[2 * i + 1];
            if (l < 0) l = -l;
            if (r < 0) r = -r;
            if (l > pl) pl = l > 32767 ? 32767 : l;
            if (r > pr) pr = r > 32767 ? 32767 : r;
        }
    }
    snap.peak_l = pl;
    snap.peak_r = pr;
    uint8_t ml = meter_step(pl), mr = meter_step(pr);
    meter_l = ml >= meter_l ? ml : meter_l - 1;
    meter_r = mr >= meter_r ? mr : meter_r - 1;
    snap.meter_l = meter_l;
    snap.meter_r = meter_r;
}

static void build_snapshot(void)
{
    pl_now_t now;
    player_now(&now);
    uint32_t t = now_ms();

    snap.api_version = UI_API_VERSION;
    snap.page=&page;
    snap.cover=pages_art(now.serial);
    snap.now_ms = t;
    static const uint8_t states[] = { UI_STATE_STOPPED, UI_STATE_BUFFERING, UI_STATE_PLAYING,
                                      UI_STATE_PAUSED, UI_STATE_STOPPED };
    snap.state = states[now.state];
    snap.repeat = settings.repeat;
    snap.shuffle = settings.shuffle;
    snap.volume = settings.volume;
    int pals = skin_palette_count();
    snap.palette = pals > 0 && settings.palette < pals ? settings.palette : 0;
    snap.english = settings.english;

    const track_info_t *info = now.info;
    if (now.serial != prev_track_serial)
    {
        // Long names are cut between characters, never inside one.
        unsigned song;
        const char *base = base_name(now.path ? now.path : "");
        format_split(base, &song);
        if (song) base = format_label(base);        // "Game #3"
        utf8_copy(file_buf, sizeof(file_buf), base, SIZE_MAX);
        if (info && info->tags.title[0])
            utf8_copy(title_buf, sizeof(title_buf), info->tags.title, sizeof(info->tags.title));
        else
        {
            const char *dot = strrchr(base, '.');
            utf8_copy(title_buf, sizeof(title_buf), base, dot && dot != base && !song ? (size_t)(dot - base) : SIZE_MAX);
        }
    }
    snap.favorite = now.path && now.path[0] && fav_contains(now.path);
    snap.title = title_buf;
    snap.file = file_buf;
    snap.artist = info ? info->tags.artist : "";
    snap.album = info ? info->tags.album : "";
    snap.codec = info ? info->codec : "";
    snap.rate = info ? (uint32_t)info->rate : 0;
    snap.kbps = info ? (uint16_t)info->kbps : 0;
    snap.channels = info ? (uint8_t)info->channels : 0;
    snap.bits = info ? (uint8_t)info->bits : 0;
    snap.elapsed_ms = hold.seeking ? hold.preview_ms : now.elapsed_ms;
    snap.duration_ms = now.duration_ms;
    snap.track_number = now.info ? (uint16_t)now.order : 0;
    snap.track_count = (uint16_t)now.count;
    if (message_text[0] && (int32_t)(t - message_until) > 0)
    {
        message_text = "";
        message_serial++;
    }
    snap.message = message_text;
    snap.scan_seen = scan.shown;

    snap.list_kind = lib.kind;
    snap.no_card = !lib_card_ok;
    snap.list_truncated = lib.truncated;
    if (lib.kind==LIST_PLAYLIST)
        snprintf(folder_buf,sizeof(folder_buf),"%s",lib_playlist_name());
    else if (lib.kind == LIST_FOLDER)
        snprintf(folder_buf, sizeof(folder_buf), "%s", lib.cwd);
    else
        snprintf(folder_buf, sizeof(folder_buf), "%s", T(lib.kind == LIST_FAVORITES ? T_FAVORITES : T_SETTINGS));
    snap.folder = folder_buf;
    int total = lib.kind == LIST_SETTINGS ? SET_ROWS : lib_total();
    snap.list_count = (uint16_t)total;
    snap.list_top = (uint16_t)lib.top;
    snap.cursor = (uint16_t)lib.cursor;
    // A playlist can repeat a path. Use the original slot even in shuffle mode.
    bool exact_row = lib.kind == LIST_PLAYLIST && from_playlist && now.count == lib.count &&
                     now.index >= 0 && now.index < lib.count &&
                     !strncmp(now.path, LIB_ROOT, sizeof(LIB_ROOT)-1) &&
                     !strcmp(now.path+sizeof(LIB_ROOT)-1, lib.entries[now.index].name);
    snap.row_count = 0;
    for (int i = 0; i < UI_ROWS && lib.top + i < total; i++)
    {
        lib_row(lib.top + i, &snap.rows[i], row_text[i],
                exact_row && lib.top+i != now.index ? NULL : now.path);
        if (touch_ctl == UI_CTL_ROW0 + i && !touch_drag)
            snap.rows[i].flags |= UI_ROWF_PRESSED;
        snap.row_count++;
    }
    snap.pressed = (uint8_t)touch_ctl;

    if (!drawer_active()) update_meters(snap.state == UI_STATE_PLAYING);

    static uint32_t battery_ms = UINT32_MAX;
    if (battery_ms == UINT32_MAX || t - battery_ms > 10000)
    {
        uint32_t b = getBatteryLevel();
        uint32_t level = b & BATTERY_LEVEL_MASK;
        snap.battery = level >= 12 ? 4 : level >= 8 ? 3 : level >= 4 ? 2 : 1;
        snap.charging = (b & BATTERY_CHARGER_CONNECTED) != 0;
        battery_ms = t;
    }
    time_t clock = time(NULL);
    struct tm *tm = localtime(&clock);
    if (tm)
    {
        snap.hour = tm->tm_hour;
        snap.minute = tm->tm_min;
        snap.second = tm->tm_sec;
    }

    // What changed.
    uint16_t c = 0;
    const ui_snapshot_t *p = &prev_snap;
    if (snap.cover!=p->cover || now.serial != prev_track_serial || snap.rate != p->rate || snap.track_number != p->track_number ||
        snap.track_count != p->track_count || snap.kbps != p->kbps)
        c |= UI_CHANGED_TRACK;
    if (snap.elapsed_ms / 100 != p->elapsed_ms / 100 || snap.duration_ms != p->duration_ms)
        c |= UI_CHANGED_TIME;
    if (snap.meter_l != p->meter_l || snap.meter_r != p->meter_r)
        c |= UI_CHANGED_LEVEL;
    if (snap.state != p->state || snap.shuffle != p->shuffle || snap.repeat != p->repeat ||
        snap.favorite != p->favorite)
        c |= UI_CHANGED_STATE;
    if (snap.volume != p->volume)
        c |= UI_CHANGED_VOLUME;
    if (lib.serial != prev_list_serial || snap.list_kind != p->list_kind)
        c |= UI_CHANGED_LIST;
    if (snap.pressed != p->pressed)
        c |= UI_CHANGED_PRESS | UI_CHANGED_LIST;
    if (message_serial != prev_message_serial || snap.scan_seen != p->scan_seen)
        c |= UI_CHANGED_MESSAGE;
    if (snap.hour != p->hour || snap.minute != p->minute || snap.battery != p->battery ||
        snap.charging != p->charging)
        c |= UI_CHANGED_CLOCK;
    if (snap.palette != p->palette || snap.english != p->english)
        c |= UI_CHANGED_ALL;
    if (memcmp(snap.levels,p->levels,sizeof(levels))) c|=UI_CHANGED_LEVEL;
    if (page.mode==VIEW_SCOPE && (c&(UI_CHANGED_LEVEL|UI_CHANGED_TRACK|UI_CHANGED_STATE|UI_CHANGED_VOLUME))) page_dirty=true;
    if (page.mode==VIEW_SAVER && (snap.second!=p->second || (c&UI_CHANGED_TRACK) ||
        (page.option!=1 && t/125!=p->now_ms/125))) page_dirty=true;
    if (page_dirty) c|=UI_CHANGED_PAGE;
    page_dirty=false;
    if (force_all)
        c = UI_CHANGED_ALL;
    snap.changed = c;
    prev_track_serial = now.serial;
}

// Copies rows of both pictures to the LCDs at the next VBlank.
static void present(ui_rows_t top, ui_rows_t bottom)
{
    ui_rows_t *d[2] = { &top, &bottom };
    for (int i = 0; i < 2; i++)
    {
        if (d[i]->y0 < 0) d[i]->y0 = 0;
        if (d[i]->y1 > UI_H) d[i]->y1 = UI_H;
        if (d[i]->y1 > d[i]->y0)
            DC_FlushRange((i ? fb_bottom : fb_top) + d[i]->y0 * UI_W, (d[i]->y1 - d[i]->y0) * UI_W * 2);
    }
    int old = enterCriticalSection();
    present_top = top;
    present_bottom = bottom;
    present_req = top.y1 > top.y0 || bottom.y1 > bottom.y0;
    leaveCriticalSection(old);
    ntr_probe.ui_frames++;
}

// The drawer works and draws once per LCD frame at most: 60 times a second
// under the pen, else when something moved or ten times a second.
static bool drawer_touched;
static void drawer_frame(void)
{
    if (!screens_on || present_req || dmaBusy(1) || dmaBusy(2)) return;
    const uint32_t t = now_ms();
    uint32_t t0 = cpuGetTiming();
    const int now = drawer->tick();
    ntr_probe.drawer = 1 | now << 1;
    if (now & DRAWER_DONE) { drawer_stop(); return; }
    const uint32_t least = now & DRAWER_BUSY ? 0 : now & DRAWER_DRAW || drawer_touched ? UI_PERIOD_MS - 2 : 100;
    if (!drawer_drawn || t - drawer_drawn >= least)
    {
        int rows[4] = {0};
        drawer_touched = false;
        build_snapshot();
        prev_snap = snap;
        drawer->draw(rows);
        drawer_drawn = last_ui_ms = t | 1;
        present((ui_rows_t){rows[0], rows[1]}, (ui_rows_t){rows[2], rows[3]});
    }
    uint32_t dt = cpuGetTiming() - t0;
    ui_ticks += dt;
    uint32_t us = (uint32_t)((uint64_t)dt * 1000000 / BUS_CLOCK);
    if (us > ntr_probe.max_ui_us) ntr_probe.max_ui_us = us;
}

static void frame(void)
{
    if (!ui_ready || !screens_on || present_req || dmaBusy(1) || dmaBusy(2))
        return;
    uint32_t t = now_ms();
    if (t - last_ui_ms < UI_PERIOD_MS && !force_all)
        return;
    // Limit view polling to LCD refreshes. player_now includes 64-bit division.
    if (pocket_step(t)) force_all=true;
    if (page.mode==VIEW_PHOTO && pages_animate(t)) page_dirty=true;
    if (!scan.active && (page.mode==VIEW_FILM || !page.mode))
    {
        pl_now_t now;
        player_now(&now);
        if (page.mode==VIEW_FILM || (now.info && !strcmp(now.info->codec,"DPG")))
        {
            bool active=page.mode==VIEW_FILM;
            if (film_frame(&now,pump)) page_dirty=true;
            if (active && page.mode!=VIEW_FILM) force_all=true;
        }
    }
    if (page.mode==VIEW_WORDS)
    {
        pl_now_t now;
        player_now(&now);
        if (pages_sync(&now)) page_dirty=true;
    }
    else if (!scan.active && !page.mode && !hold.active && !touch_ctl &&
             (audio_level()>=LOW_LEVEL || !player_hungry()))
    {
        pl_now_t now;
        player_now(&now);
        // A demanding song may never fill the buffer further than this.
        if (now.state==PL_PAUSED || audio_level()>=2*LOW_LEVEL || now.elapsed_ms>=5000)
            pages_cover(&now);
    }
    build_snapshot();
    if (!snap.changed)
        return;
    last_ui_ms = t;
    ui_target_t target = { fb_top, fb_bottom, { 0, 0 }, { 0, 0 } };
    uint32_t t0 = cpuGetTiming();
    skin_draw(&snap, &target);
    uint32_t dt = cpuGetTiming() - t0;
    ui_ticks += dt;
    uint32_t us = (uint32_t)((uint64_t)dt * 1000000 / BUS_CLOCK);
    if (us > ntr_probe.max_ui_us)
        ntr_probe.max_ui_us = us;
    snap.frame++;
    if (snap.scan_seen)
        ntr_probe.scan_frames++;
    prev_snap = snap;
    prev_list_serial = lib.serial;
    prev_message_serial = message_serial;
    force_all = false;

    present(target.top_dirty, target.bottom_dirty);
}

// --- Audio pump --------------------------------------------------------------
// Also called while a folder loads or sorts (no input). A pass ends after
// STEP_BUDGET when the ring is healthy and after PUMP_LIMIT in any case: a
// file that decodes slower than it plays must not lock out the buttons.
static void pump(void)
{
    pumping = true;
    pads_look();
    player_tick();
    uint32_t t0 = cpuGetTiming();
    while (player_hungry() && player_step())
    {
        pads_look();
        uint32_t dt = cpuGetTiming() - t0;
        if (dt >= PUMP_LIMIT || (dt >= STEP_BUDGET && audio_level() >= LOW_LEVEL))
            break;
    }
    pumping = false;
}

// Decoding goes first. A song that leaves hardly any time for the buffer still
// gets a picture five times a second.
static bool frame_due(void)
{
    uint32_t level = audio_level();
    return level >= LOW_LEVEL || !player_hungry() || (level >= LOW_LEVEL / 4 && now_ms() - last_ui_ms >= 200);
}

// --- Folder read progress ------------------------------------------------------
// Called by the library after its pump call, every few entries of a folder
// read ('seen' = entries visited) and with 0 when the read is over. 'lib' is
// the complete previous list during the whole read, so a normal frame can be
// drawn; nothing here touches the card. Short reads never show anything.
static void scan_progress(uint32_t seen)
{
    if (!seen)
    {
        // The next regular frame removes the indicator (UI_CHANGED_MESSAGE).
        scan.active = false;
        scan.shown = ntr_probe.scan_seen = 0;
        return;
    }
    uint32_t t = now_ms();
    if (!scan.active)
    {
        scan.active = true;
        scan.since_ms = scan.last_ms = t;
        return;
    }
    if (pumping || t - scan.since_ms < SCAN_SHOW_MS || t - scan.last_ms < SCAN_PERIOD_MS)
        return;
    scan.last_ms = t;
    scan.shown = ntr_probe.scan_seen = seen;
    const char *m = player_take_message();
    if (m)
        say(m);
    // Same rule as the main loop: no drawing while the ring is low.
    if (audio_level() >= LOW_LEVEL || !player_hungry())
        frame();
}

// Called by the player in a long seek. As above, nothing here touches the card.
static void seek_wait(void)
{
    if (drawer_active()) return;        // its pages are on the screens
    say(T(T_SEEKING));
    bool reading = scan.active;
    scan.active = force_all = true;
    frame();
    scan.active = reading;
}

// --- Probe -------------------------------------------------------------------
// Text for the harness, which samples this memory at any instant: always
// well-formed UTF-8 (cut between characters), and published by its first
// byte, which is written last, so a reader sees the old text, "" or the new.
static void probe_text(volatile char *dst, size_t size, const char *src, size_t n)
{
    char text[sizeof(ntr_probe.path)];
    size_t len = utf8_copy(text, size < sizeof(text) ? size : sizeof(text), src, n);
    dst[0] = 0;
    for (size_t i = len; i >= 1; i--)
        dst[i] = text[i];
    dst[0] = text[0];
}

static void update_probe(void)
{
    static uint32_t window_ms, window_work, window_ui, heap_peak;
    pl_now_t now;
    pl_stats_t ps;
    audio_stats_t as;
    player_now(&now);
    player_stats(&ps);
    audio_get_stats(&as);
    uint32_t t = now_ms();
    if (t - window_ms >= 1000)
    {
        uint32_t span = (uint32_t)((uint64_t)(t - window_ms) * (BUS_CLOCK / 1000));
        if (window_ms && span)
        {
            ntr_probe.cpu_decode_permille = (uint32_t)((uint64_t)(ps.work_ticks - window_work) * 1000 / span);
            ntr_probe.cpu_ui_permille = (uint32_t)((uint64_t)(ui_ticks - window_ui) * 1000 / span);
        }
        static uint32_t window_split[4];
        for (int i = 0; i < 4; i++)
        {
            if (span)
                ntr_probe.cpu_split[i] = (uint32_t)((uint64_t)(ps.ticks[i] - window_split[i]) * 1000 / span);
            window_split[i] = ps.ticks[i];
            ntr_probe.max_split_us[i] = ps.max_us[i];
        }
        window_ms = t;
        window_work = ps.work_ticks;
        window_ui = ui_ticks;
        struct mallinfo mi = mallinfo();
        ntr_probe.heap_used = mi.uordblks;
        if ((uint32_t)mi.arena > heap_peak) heap_peak = mi.arena;
        ntr_probe.heap_peak = heap_peak;
        snprintf(lib_info_cpu, sizeof(lib_info_cpu), "%s %lu%% / UI %lu%% / %s %lu", T(T_INFO_CPU),
                 (unsigned long)(ntr_probe.cpu_decode_permille + 5) / 10,
                 (unsigned long)(ntr_probe.cpu_ui_permille + 5) / 10,
                 settings.english ? "gaps" : "끊김", (unsigned long)as.underruns);
        snprintf(lib_info_memory, sizeof(lib_info_memory), "%s %lu KB / %s %lu ms",
                 T(T_INFO_MEMORY), (unsigned long)mi.uordblks / 1024,
                 settings.english ? "buffer" : "버퍼",
                 (unsigned long)((uint64_t)audio_level() * 1000 * AUDIO_MIXER_HZ_DEN / AUDIO_MIXER_HZ_NUM));
        if (lib.kind == LIST_SETTINGS)
            lib.serial++;
    }
    ntr_probe.dsi_mode = isDSiMode();
    ntr_probe.card_ok = lib_card_ok;
    ntr_probe.state = now.state;
    ntr_probe.elapsed_ms = now.elapsed_ms;
    ntr_probe.duration_ms = now.duration_ms;
    ntr_probe.rate = now.info ? now.info->rate : 0;
    ntr_probe.channels = now.info ? now.info->channels : 0;
    ntr_probe.bits = now.info ? now.info->bits : 0;
    ntr_probe.serial = now.serial;
    ntr_probe.order = now.order;
    ntr_probe.count = now.count;
    // Real underruns only; end-of-queue and rate-switch drains are intended.
    ntr_probe.underruns = ps.underruns;
    ntr_probe.ack_timeouts = as.ack_timeouts;
    ntr_probe.decode_errors = ps.decode_errors;
    ntr_probe.open_failures = ps.open_failures;
    ntr_probe.level = audio_level();
    ntr_probe.level_min = as.min_level;
    ntr_probe.max_step_us = ps.max_step_us;
    ntr_probe.max_io_us = (uint32_t)((uint64_t)prof_max_io * 1000000 / BUS_CLOCK);
    ntr_probe.bad_frames = decoder_bad_frames;
    ntr_probe.list_kind = lib.kind;
    ntr_probe.list_count = lib.kind == LIST_SETTINGS ? SET_ROWS : lib_total();
    ntr_probe.cursor = lib.cursor;
    ntr_probe.list_serial = lib.serial;
    ntr_probe.volume = settings.volume;
    ntr_probe.palette = settings.palette;
    ntr_probe.english = settings.english;
    ntr_probe.direct = audio_timer() != NTR_TIMER_MIXER; // actual output path
    ntr_probe.timer = audio_timer();
    ntr_probe.played_lo = (uint32_t)audio_played();
    ntr_probe.written_lo = (uint32_t)audio_written();
    ntr_probe.loops++;
    ntr_probe.list_top = lib.top;
    uint32_t flags = 0;
    for (int i = 0; i < prev_snap.row_count && i < UI_ROWS; i++)
        flags |= (uint32_t)(prev_snap.rows[i].flags & 15) << (4 * i);
    ntr_probe.row_flags = flags;        // as drawn in the last frame
    ntr_probe.fav_count = fav_count();
    ntr_probe.scan_seen = scan.shown;
    ntr_probe.save_state = settings_changed | save_wanted << 1 | (uint32_t)save_failed << 8;
    static uint32_t last_serial = UINT32_MAX;
    if (now.serial != last_serial)
    {
        last_serial = now.serial;
        probe_text(ntr_probe.path, sizeof(ntr_probe.path), now.path ? now.path : "", SIZE_MAX);
        probe_text(ntr_probe.title, sizeof(ntr_probe.title), now.info ? now.info->tags.title : "",
                   now.info ? sizeof(now.info->tags.title) : 0);
    }
}

// --- Boot ----------------------------------------------------------------------
static void resume(void)
{
    const char *dir, *name;
    bool favorites;
    if (settings.resume == RESUME_OFF || !lib_card_ok || !settings_resume_get(&dir, &name, &favorites))
        return;
    if (!lib_open_at(dir, name, favorites))
    {
        lib_open_folder(LIB_ROOT, NULL);
        return;
    }
    unsigned song;
    song_split(name, strlen(name), &song);
    if (player_play(lib.cwd, lib.entries, lib.count, lib.cursor - lib.virt, song, settings.resume_ms,
                    settings.resume == RESUME_PAUSED))
        say(T(T_RESUMED));
}

static void notices(void)
{
    // Keep the attribution and source notice in the binary (RPSL 1.0).
    static const char notice[] =
        "DS Fliptune " NTR_VERSION "\n"
        "Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. "
        "All rights reserved.\n"
        "RPSL 1.0 source: Source.zip in DS Fliptune " NTR_VERSION ", see LICENSE.txt";
    __asm__ volatile ("" : : "r"(notice));
}

// Both screens as one 16-bit bitmap each.
static void layers(void)
{
    videoSetMode(MODE_5_2D);
    vram_top = bgGetGfxPtr(bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0));
    dmaCopyWords(3, fb_top, vram_top, sizeof(fb_top));
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    notices();
    defaultExceptionHandler();
    cpuStartTiming(0);
    disableSleep();     // the lid is handled below; music keeps playing

    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    int bg_bottom = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    vram_bottom = bgGetGfxPtr(bg_bottom);
    lcdMainOnTop();
    setBackdropColor(0);
    setBackdropColorSub(0);
    for (int i = 0; i < UI_W * UI_H; i++)
        fb_top[i] = fb_bottom[i] = 0x8000;
    DC_FlushRange(fb_top, sizeof(fb_top));
    DC_FlushRange(fb_bottom, sizeof(fb_bottom));
    layers();
    dmaCopyWords(3, fb_bottom, vram_bottom, sizeof(fb_bottom));

    for (int v = 0; v <= UI_VOLUME_MAX; v++)
        master_curve[v] = v ? (uint8_t)lrintf(127.0f * powf(10.0f, -(UI_VOLUME_MAX - v) * 1.5f / 20.0f)) : 0;
    for (int m = 0; m < UI_METER_MAX; m++)
        meter_thr[m] = (uint16_t)lrintf(32767.0f * powf(10.0f, (m + 1 - UI_METER_MAX) * 1.5f / 20.0f));
    for (int v = 1; v <= UI_VOLUME_MAX; v++)
        if (!master_curve[v]) master_curve[v] = 1;

    keysSetRepeat(20, 4);
    irqSet(IRQ_VBLANK, vblank_irq);
    irqEnable(IRQ_VBLANK);
    lib_card_ok = fatInitDefault();
    if (lib_card_ok) pocket_load();
    opening_begin(NTR_VERSION, layers, !start_quiet);

    audio_init();
    player_init();
    pages_init(pump);
    lib_init(pump, scan_progress);
    player_waiting = seek_wait;

    settings_load();
    lang_set(settings.english);
    player_set_shuffle(settings.shuffle);
    player_set_repeat(settings.repeat);
    player_set_sound(settings.sound);
    apply_volume();
    if (lib_card_ok)
        fav_load();
    else
        say(T(T_NO_CARD));
    themes_init(lib_card_ok);
    theme_select(pump);
    skin_init();
    opening_end(NULL, pads_now);
    pads_forget();      // a press that ended the picture is not for the player
    ui_ready = true;
    lib_open_folder(LIB_ROOT, NULL);
    resume();
    last_input_ms = last_save_ms = now_ms();

    for (;;)
    {
        bool fresh = false;
        // The ARM7 reports buttons, touch and lid once per frame. Scanning
        // once per VBlank keeps the repeat rate steady when a pass is short.
        uint32_t down = 0, rep = 0, up = 0;
        pads_look();
        if (pads_next())
        {
            fresh = true;
            down = pad.down;
            rep = pad.rep;
            up = pad.up;
            int irq=enterCriticalSection();
            uint32_t missed=film_presses;
            film_presses=0;
            leaveCriticalSection(irq);
            // The ARM7 report can trail the physical edge by a frame.
            // Use a single source for transport edges to avoid two toggles.
            if (page.mode==VIEW_FILM && !(pad.held&KEY_SELECT))
                down=(down & ~(KEY_START|KEY_B)) | missed;
        }
        uint32_t held = pad.held;
        bool lid = (held & KEY_LID) != 0;
        bool any = (down & ~KEY_LID) != 0 || (drawer_active() && (held & KEY_TOUCH));
        if (any)
            last_input_ms = now_ms();

        // A press that only wakes the screens does nothing else.
        if (page.mode==VIEW_SAVER && any && !lid)
        {
            if (down & (KEY_LEFT|KEY_RIGHT))
            {
                page.option=(page.option+((down&KEY_RIGHT) ? 0 : 1))%3+1;
                page_dirty=true;
            }
            else close_page();
            select_used=true;
            touch_ctl=UI_CTL_NONE;
            screens_power(true);
        }
        else if (!screens_on && any && !lid)
        {
            screens_power(true);
            select_used=true;
            down = rep = 0;
            up &= ~KEY_TOUCH;
            touch_ctl = UI_CTL_NONE;
        }
        else if (drawer_active() && !lid)
        {
            if (fresh && screens_on)
            {
                do
                {
                    drawer->input(pad.down, pad.held, pad.up, pad.rep);
                    if (pad.down | pad.up | pad.rep) drawer_touched = true;
                } while (pads_next());
            }
        }
        else
        {
            bool keyboard=page.mode==VIEW_FIND;
            keys_input(down, held, rep, up, lid);
            if (!lid && !keyboard && page.mode!=VIEW_FIND)
                touch_input(down, held, up);
        }
        hold_update();
        lid_and_screens(lid, any);

        pump();
        const char *m = player_take_message();
        if (m && drawer_active())
            drawer->say(m);
        else if (m)
            say(m);

        if (sleep_choice && (int32_t)(now_ms()-sleep_end)>=0)
        {
            sleep_choice=0;
            player_pause();
            save_wanted=true;
            say(settings.english ? "Sleep timer" : "취침 예약 종료");
        }
        if (drawer_ring())
        {
            close_page();
            screens_power(!lid);
            last_input_ms = now_ms();
            drawer_drawn = 0;
        }
        if (drawer_active() && (lid || !screens_on)) drawer->rest();
        if (frame_due() && !drawer_active()) frame();
        else if (frame_due()) drawer_frame();
        if (files_changed && !drawer_active())
        {
            files_changed = false;
            if (lib.kind == LIST_FOLDER) lib_open_folder(lib.cwd, NULL);
        }
        pl_now_t playing;
        player_now(&playing);
        // The buffer fills first when a song begins.
        const bool calm = audio_level() >= (playing.elapsed_ms < 3000 ? 3 : 2) * LOW_LEVEL || (playing.state != PL_PLAYING && playing.state != PL_BUFFERING);
        drawer_idle(calm);
        drawer_note(&playing, !drawer_active() && !page.mode && screens_on, calm);
        if (fresh) drawer_note_move();
        ntr_probe.note = drawer_note_state;
        if (!drawer_active()) ntr_probe.drawer = drawer_error << 8;

        static uint32_t pocket_due;
        if (lib_card_ok && (int32_t)(now_ms()-pocket_due)>=0 && (audio_level()>=LOW_LEVEL || !player_hungry()))
        {
            pocket_due=now_ms()+2000;
            if (!pocket_save()) { say(T(T_SAVE_FAILED)); pocket_due+=30000; }
        }
        housekeeping();
        update_probe();
        ntr_probe.lid = lid;

        if (!player_hungry())
            swiWaitForVBlank();
    }
}
