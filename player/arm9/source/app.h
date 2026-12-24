// Application layer between input, the player engine and the UI.
//
// Input (keys, touch) is turned into actions; app_do() is the only place that
// acts on the player, the audio output and the browser. Once per frame the UI
// reads a snapshot (app_model_t) and draws from it, so any UI (the text UI
// now, a graphical one later) only needs ui.h and this file.
#ifndef APP_H__
#define APP_H__

#include <stdbool.h>
#include <stdint.h>

#include "audio_out.h"
#include "preferences.h"
#include "browser.h"
#include "player.h"
#include "profile.h"
#include "library.h"

#define APP_VERSION "1.0.0"

typedef enum { MODE_BROWSER, MODE_PLAYER, MODE_SETTINGS, MODE_QUEUE, MODE_LIBRARY, MODE_READER, MODE_MOVIE,
               MODE_STUDIO } app_mode_t;

typedef enum {
    ACT_NONE,
#ifdef MUSIC_WIFI
    ACT_WIFI,
#endif
    ACT_VIEW_CLOSE, ACT_VIEW_MOVE, ACT_MOVIE_FORCE,
    ACT_LIBRARY, ACT_LIBRARY_HOME, ACT_LIBRARY_BACK, ACT_LIBRARY_SELECT, ACT_LIBRARY_TOP,
    ACT_LIBRARY_X, ACT_LIBRARY_Y, ACT_SCAN, ACT_SEARCH, ACT_FAVORITE,
    ACT_MENU, ACT_MENU_MOVE, ACT_MENU_GO, ACT_POD_HOME, ACT_POD_PLAY,
    ACT_LOOP, ACT_LOOP_CLEAR, ACT_PREPARE_SEEK, ACT_QUEUE_ADD, ACT_QUEUE_EDIT,
    ACT_QUEUE_REMOVE, ACT_QUEUE_NEXT, ACT_QUEUE_EXPORT,
    ACT_PLAY_PAUSE,
    ACT_PREV,
    ACT_NEXT,
    ACT_SEEK_REL,           // arg: seconds
    ACT_SEEK_TO,            // arg: milliseconds
    ACT_VOLUME,             // arg: dB step
    ACT_SETTINGS_PAGE, ACT_SETTINGS_MOVE, ACT_SETTINGS_STEP, ACT_SETTINGS_TAP,
    ACT_BLOCK, ACT_IDLE, ACT_ECONOMY, ACT_DRIVES,
    ACT_LANGUAGE, ACT_EFFECTS, ACT_START_SOUND, ACT_MOTION, ACT_LID_LOCK, ACT_SAVER, ACT_SAVER_PREVIEW,
    ACT_CYCLE_OPEN, ACT_CYCLE_MOVE, ACT_CYCLE_SET, ACT_CYCLE_ALL,
    ACT_BIND_OPEN, ACT_BIND_CHOOSE, ACT_BIND_MOVE, ACT_BIND_APPLY, ACT_BIND_BACK, ACT_BIND_RESET,
    ACT_REPLAYGAIN,         // 0 = off, 1 = track, 2 = album
    ACT_HEADROOM_CYCLE,     // 0 / -1 / -3 dB
    ACT_REPEAT_CYCLE,
    ACT_OUTPUT_TOGGLE,      // SPU <-> DSP
    ACT_SHOW_LIST,
    ACT_SHOW_PLAYER,
    ACT_SCREENS_TOGGLE,
    ACT_LIST_MOVE,          // arg: cursor delta (clamped to the list)
    ACT_LIST_OPEN,          // arg: entry index, -1 = the cursor
    ACT_LIST_UP,            // parent folder
    ACT_LOG_WRITE, ACT_LOG_DETAIL,
    ACT_READ_CHECK,         // storage read check of the entry under the cursor
    ACT_CARD_TEST,          // how quickly its card reads while the music goes on
    ACT_SHOW_SETTINGS,      // arg: 1 = show, 0 = back to the previous screen, -1 = toggle
    ACT_LIST_SELECT,        // arg: entry index (moves the cursor, no open)
    ACT_LIST_TOP,           // arg: first visible entry (scrolling)
    ACT_HEADROOM_SET,       // arg: 0 = 0 dB, 1 = -1 dB, 2 = -3 dB
    ACT_REPEAT_SET,         // arg: repeat_t
    ACT_LIST_DENSITY,       // arg: 0 = stylus (small rows), 1 = finger (large rows)
    ACT_BRIGHTNESS,         // arg: 1..5
    ACT_TOP_VIEW,           // arg: 0 = album art, 1 = lyrics, 2 = diagnostics, 3 = analysis
    ACT_WAKE,               // screens back on (e.g. a touch while they are off)
    ACT_SHOW_QUEUE,
    ACT_SHUFFLE_SET,        // arg: 0 / 1
    ACT_QUEUE_MOVE,         // arg: queue cursor delta
    ACT_QUEUE_PLAY,         // arg: play-order position, -1 = the queue cursor
    ACT_QUEUE_TOP,          // arg: first visible queue row (scrolling)
    ACT_SLEEP_SET,          // arg: minutes, 0 = off
    ACT_THEME_PICKER,       // arg: open with the current selection, or close
    ACT_THEME_MOVE,         // arg: +/-1 column, +/-3 row, +/-9 page
    ACT_THEME,              // arg: theme index (file themes, else 0 = bright, 1 = dark)
    ACT_LOCK_TOGGLE,        // keys and touch locked (SELECT held)
    ACT_LIST_VIEW,          // arg: 1 = cover flow, 0 = rows
    ACT_STOP,               // Pause and back to the start of the track
    ACT_VOLUME_SET,         // arg: dB (0 .. -40, -41 = mute)
    ACT_MUTE_TOGGLE,
    ACT_EXIT,               // Leave the player
    ACT_LIST_ROOT,          // The storage's top folder
    // Equalizer
    ACT_EQ_PAGE,            // arg: 1 = open the EQ page in the settings, 0 = close
    ACT_EQ_ON,              // arg: 0 / 1
    ACT_EQ_PRESET,          // arg: preset index; eq_preset_count = 사용자 지정 (custom)
    ACT_EQ_PRESET_STEP,     // arg: -1 / +1 through the presets
    ACT_EQ_BAND,            // arg: band * 256 + (gain dB - EQ_MIN_DB); custom from then on
    ACT_EQ_SELECT,          // arg: band selected for the keys
    ACT_EQ_NUDGE,           // arg: dB step for the selected band
    ACT_TONE_STEP,          // arg: -1 / +1 through the sound modes
    // Stylus keyboard (library search and playlist names)
    ACT_LIBRARY_KEY,        // arg: keycap id, pressed without moving the focus
    ACT_LIBRARY_FOCUS,      // arg: keycap id under the stylus
    ACT_LIBRARY_CARET,      // arg: byte offset in the typed line
    // The drawer (studio/studio.h)
    ACT_STUDIO,             // arg: page
    ACT_STUDIO_CLOSE,
    ACT_STUDIO_FILE,        // arg: page that takes the file under the cursor
    ACT_TRASH, ACT_SCREENSHOT,
    ACT_WALL,               // the open picture, or arg 1: the file under the cursor, behind the player
    ACT_WALL_OFF,
    ACT_FILM_TEXT,          // 0: next subtitle language or off, else a shift in ms
} action_t;

typedef struct {
    action_t act;
    int32_t arg;
} app_action_t;

typedef struct { const char *name; action_t act; int arg; } menu_item_t;
typedef struct {
    const menu_item_t *menu;
    int menu_count, menu_cursor;
    bool pod_home, queue_edit, favorite, diagnostics_detail;
    const library_view_t *library;
    const char *notice;
    app_mode_t mode;
    bool screens_visible;
    now_playing_t np;
    bool pc;                // np is what a connected PC plays through this console
    audio_status_t st;
    browser_t *br;          // The UI may adjust br->top to keep the cursor in view
    int vol_db;             // 0 .. -40, -41 = mute
    unsigned replaygain;
    int headroom_step;      // 0 = 0 dB, 1 = -1 dB, 2 = -3 dB
    repeat_t repeat;
    const char *msg;        // Error / status line, or NULL
    uint32_t cpu_dec, cpu_src, cpu_isr, cpu_ui;     // Per mille of the ARM9
    uint32_t cpu_prof[PROF_COUNT];                  // Per mille, engine/profile.h
    uint32_t bad_frames, io_errors, clipped, stack_free;
    // Settings
    int settings_row, idle, block;
    int settings_page;
    preferences_t prefs;
    int cycle_row;                 // -1 outside the top-view rotation editor
    int bind_slot, bind_choice;    // -1 = not displaying this level
    int saver;                    // actual screen state, independent of preference
    bool economy, save_failed;
    int list_big;           // 1 = finger-size list rows
    int brightness;         // 1..5, 0 = left as the system set it
    int top_view;           // 0 = album art, 1 = lyrics, 2 = diagnostics, 3 = analysis
    bool shuffle;
    int theme_cursor;       // -1 when the chooser is closed
    int theme;              // Index into the file themes (skin.h), else 0 = bright, 1 = dark
    bool list_flow;         // The list shows the 3D cover flow
    int sleep_min;          // Chosen sleep timer (0 = off)
    int sleep_left_s;       // Seconds until it stops playback (0 = off)
    bool locked;
    int queue_cursor, queue_top;
    int battery;            // 0..15 (DSi level), -1 = unknown
    bool charging;
    // Equalizer
    bool eq_avail;          // The theme supports EQ
    bool eq_page;           // The EQ page is open (settings)
    bool eq_on;
    bool eq_running;        // The output goes through it now
    int eq_preset;          // eq_presets index, eq_preset_count = custom
    int eq_sel;             // Band selected for the keys
    int8_t eq_gain[10];     // Gains shown (dB), EQ_BANDS
    unsigned tone;          // Sound mode, TONE_*
} app_model_t;

// After storage and audio are up: opens the file browser. Returns false if
// no storage is usable.
// "sd:/" or "fat:/" as reported by the launcher, set before app_init().
// NULL keeps the cartridge first.
extern const char *app_launch_drive;
// Before app_init(), for the picture at the start: the setting on the card.
bool app_start_sound(void);
bool app_init(bool fat_ok);
// After app_init: saved settings and the last track (paused where it was).
void app_restore(void);
// Writes settings and the resume point when they changed (force: always).
void app_save(bool force);
void app_do(action_t act, int32_t arg);
// with_status: also take the audio status (peaks and maxima are reset by
// each read, so only the once-per-redraw snapshot asks for it).
void app_model(app_model_t *m, bool with_status);
app_mode_t app_mode(void);
bool app_screens_visible(void);
bool app_reader_tick(void);
void app_lid(bool closed);
void app_activity(void);
void app_controls(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, uint32_t rep);
void app_background(void);
// After ui_draw(): what waits for a finished picture.
void app_drawn(const app_model_t *m);
#ifdef MUSIC_USB
// What the USB page remembers (USB_PREF_*), and the screens of a console
// whose PC went to sleep. False if they were off already.
unsigned app_usb_memory(void);
void app_usb_remember(unsigned bits);
// USB_EQ and USB_TONE of the PC's sound, and its curve; NULL = no equalizer.
const int8_t *app_usb_sound(uint8_t *choice);
void app_usb_choose(unsigned sound);
bool app_rest(void);
void app_say(const char *s);            // a line for three seconds, outside the drawer
#endif
// Once per second: CPU accounting over 'span' cpuGetTiming() ticks.
void app_stats(uint32_t span, uint32_t ui_ticks);

// True once ACT_EXIT was requested (the main loop ends).
bool app_exit_requested(void);
bool app_editable(const char *path);     // a text file the memo pad can change

// Provided by main.c.
uint32_t main_stack_free(void);

#endif // APP_H__
