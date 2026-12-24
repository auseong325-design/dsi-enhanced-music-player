// DS Music (NTR) - public boundary between the player core and the skin.
//
// The core owns playback, storage, input and timing. The skin owns every
// pixel. Once per UI frame the core fills a ui_snapshot_t and calls
// skin_draw() with two 256x192 RGB555 buffers in main RAM. The skin draws
// what changed and reports the modified rows; the core copies those rows to
// the LCDs during vertical blank. The skin never calls storage, audio or
// libnds input functions, never blocks and never allocates per frame.
//
// player/ntr/skin.c draws the controls. The same touch geometry is
// exposed by ui_default_hit() in arm9/text.c and checked by the host tests.
//
// Screens and pixel format
//   Top screen    = "now playing" deck (no touch).
//   Bottom screen = browser + transport (touch).
//   Buffers are row-major, 256 pixels per row, uint16_t per pixel:
//   bit 15 must be 1 (opaque), bits 14..10 blue, 9..5 green, 4..0 red.
//   Use UI_RGB(). A pixel with bit 15 clear shows the black backdrop.
//   Buffers keep their contents between frames (draw only what changed).
//
// Timing budget
//   skin_draw() runs on the ARM9 between audio refills. Reserve full
//   paints for boot, wake, language and palette changes. Time and level
//   meters have separate bands. The core can skip frames when the buffer is
//   low; the skin must cope with irregular frame intervals (use the values
//   in the snapshot, not frame counts, for anything time based).
//
// API version: bump UI_API_VERSION on any incompatible change.
#ifndef NTR_UI_H__
#define NTR_UI_H__

#include <stdbool.h>
#include <stdint.h>

#define UI_API_VERSION 3

#define UI_W 256
#define UI_H 192

// r, g, b: 0..31.
#define UI_RGB(r, g, b) ((uint16_t)(0x8000u | ((unsigned)(b) & 31u) << 10 | \
                                    ((unsigned)(g) & 31u) << 5 | ((unsigned)(r) & 31u)))

// ---------------------------------------------------------------------------
// Default layout (bottom screen). Coordinates are inclusive-exclusive:
// a band "y 24..150" covers rows 24 through 149.
//
//   y   0.. 24  header     BACK x0..32 | folder title x32..160 |
//                          FAVORITE x160..192 | SHUFFLE x192..224 |
//                          REPEAT x224..256
//   y  24..150  file list  6 rows of 21 px: row i covers
//                          y = 24 + 21*i .. 24 + 21*(i+1)
//                          scroll strip x 240..256 of the list band returns
//                          UI_CTL_SCROLLBAR only when list_count > UI_ROWS
//                          (ui_default_hit); otherwise the row is hit
//   y 150..192  transport  PREV x0..51 | PLAY/PAUSE x51..103 |
//                          NEXT x103..154 | VOLUME- x154..205 |
//                          VOLUME+ x205..256
//
// Top screen suggestion (not enforced, no touch): one now-playing deck with
// title, artist, album, state, elapsed/total time, progress bar, volume,
// two level meters, track n/N, shuffle/repeat/favorite marks, clock and
// battery. All of it is in ui_snapshot_t.
// ---------------------------------------------------------------------------
#define UI_HEADER_Y      0
#define UI_HEADER_H      24
#define UI_LIST_Y        24
#define UI_ROW_H         21
#define UI_ROWS          6
#define UI_LIST_H        (UI_ROW_H * UI_ROWS)          // 126
#define UI_TRANSPORT_Y   (UI_LIST_Y + UI_LIST_H)       // 150
#define UI_TRANSPORT_H   (UI_H - UI_TRANSPORT_Y)       // 42
#define UI_SCROLLBAR_X   240

// Controls. Values are stable; new ones are only appended.
typedef enum {
    UI_CTL_NONE = 0,
    UI_CTL_PREV,            // tap: previous track (or restart if > 3 s in); hold: rewind
    UI_CTL_PLAY_PAUSE,
    UI_CTL_NEXT,            // tap: next track; hold: fast forward
    UI_CTL_VOL_DOWN,        // repeats while held
    UI_CTL_VOL_UP,
    UI_CTL_BACK,            // parent folder
    UI_CTL_FAVORITE,        // toggle favourite of the playing track
    UI_CTL_SHUFFLE,
    UI_CTL_REPEAT,          // off -> all -> one
    UI_CTL_PALETTE,         // next palette
    UI_CTL_NOW_PLAYING,     // show the playing track in the browser
    UI_CTL_SCROLLBAR,       // list jump; position from the touch y
    UI_CTL_ROW0 = 32,       // list row 0..5 on screen: first tap selects,
                            // tapping the selected row opens/plays it,
                            // vertical drag scrolls the list
    UI_CTL_ROW_LAST = UI_CTL_ROW0 + UI_ROWS - 1,
} ui_control_t;

typedef struct {
    int16_t x, y, w, h;     // bottom screen pixels
    uint8_t control;        // ui_control_t
} ui_hitbox_t;

// ---------------------------------------------------------------------------
// Snapshot. Every pointer is non-NULL, UTF-8, NUL terminated and valid only
// during the skin_draw() call. Unknown text is "".
// ---------------------------------------------------------------------------
typedef enum {
    UI_STATE_STOPPED = 0,   // nothing loaded or queue finished
    UI_STATE_PLAYING,
    UI_STATE_PAUSED,
    UI_STATE_BUFFERING,     // waiting for the card (start, seek, slow read)
} ui_state_t;

enum { UI_REPEAT_OFF = 0, UI_REPEAT_ALL, UI_REPEAT_ONE };

typedef enum {
    UI_ROW_FOLDER = 0,
    UI_ROW_MP3,
    UI_ROW_FLAC,
    UI_ROW_FAVORITES,       // virtual folder at the top of the root
    UI_ROW_SETTINGS,        // virtual folder at the top of the root
    UI_ROW_SETTING,         // one option line ("Lid closed: keep playing")
    UI_ROW_INFO,            // read-only line (diagnostics, empty folder)
    UI_ROW_WAV, UI_ROW_LIST, UI_ROW_TEXT, UI_ROW_PHOTO, UI_ROW_RETRO, UI_ROW_FILM,
    UI_ROW_DRAWER,          // virtual folder at the top of the root
} ui_row_kind_t;

// ui_row_t.flags
#define UI_ROWF_CURSOR    0x01  // keyboard/touch selection
#define UI_ROWF_PLAYING   0x02  // the audible file
#define UI_ROWF_FAVORITE  0x04
#define UI_ROWF_PRESSED   0x08  // finger down on this row

typedef struct {
    const char *name;       // display text (file name, folder name, option)
    uint8_t kind;           // ui_row_kind_t
    uint8_t flags;          // UI_ROWF_*
} ui_row_t;

typedef enum {
    UI_LIST_FOLDER = 0,     // a card folder (fat:/...)
    UI_LIST_FAVORITES,
    UI_LIST_SETTINGS, UI_LIST_PLAYLIST,
} ui_list_kind_t;

// ui_snapshot_t.changed (also passed to skin_draw) - what differs from the
// previous call. UI_CHANGED_ALL on the first frame, after a palette change,
// after the screens were off and whenever the core lost the old buffers.
#define UI_CHANGED_TRACK    0x0001  // title/artist/album/codec/format/index
#define UI_CHANGED_TIME     0x0002  // elapsed_ms crossed a 1/10 s step or duration changed
#define UI_CHANGED_LEVEL    0x0004  // meters
#define UI_CHANGED_STATE    0x0008  // state/shuffle/repeat/favorite
#define UI_CHANGED_VOLUME   0x0010
#define UI_CHANGED_LIST     0x0020  // folder, rows, cursor, scroll
#define UI_CHANGED_PRESS    0x0040  // pressed control / row
#define UI_CHANGED_MESSAGE  0x0080
#define UI_CHANGED_CLOCK    0x0100  // minute or battery
#define UI_CHANGED_PAGE     0x0400
#define UI_CHANGED_PALETTE  0x0200
#define UI_CHANGED_ALL      0xFFFF

#define UI_VOLUME_MAX   31
#define UI_METER_MAX    32      // meter_* steps: 0 = below -48 dBFS, 32 = 0 dBFS

enum { VIEW_DECK, VIEW_WORDS, VIEW_BOOK, VIEW_PHOTO, VIEW_FILM, VIEW_SAVER, VIEW_FIND, VIEW_SCOPE };
#define PAGE_LINES 10
typedef struct {
    int mode, page, pages, length[PAGE_LINES];
    int bookmark, option;
    const char *keys[40];
    const char *line[PAGE_LINES];
    const uint16_t *picture;
    const char *name;
} ui_page_t;

typedef struct {
    uint16_t api_version;   // UI_API_VERSION
    uint16_t changed;       // UI_CHANGED_*
    uint32_t frame;         // increments per skin_draw call
    const uint16_t *cover; // optional 96x96 sleeve
    const ui_page_t *page; // optional upper-screen replacement
    uint32_t now_ms;        // monotonic milliseconds since boot

    // --- Now playing (top screen) ---
    uint8_t state;          // ui_state_t
    uint8_t repeat;         // UI_REPEAT_*
    bool shuffle;
    bool favorite;          // playing track is a favourite
    uint8_t volume;         // 0..UI_VOLUME_MAX
    uint8_t palette;        // 0..skin_palette_count()-1
    uint8_t levels[16],second;
    uint8_t meter_l, meter_r;       // 0..UI_METER_MAX, log scale, with decay
    uint16_t peak_l, peak_r;        // 0..32767 linear peak of the last ~33 ms
    const char *title;      // tag title, else file name without extension
    const char *artist;
    const char *album;
    const char *codec;      // "MP3", "FLAC" or ""
    const char *file;       // file name of the audible track
    uint32_t rate;          // source sample rate (Hz), 0 if none
    uint16_t kbps;          // average bit rate, 0 if unknown
    uint8_t channels;       // 1 or 2, 0 if none
    uint8_t bits;           // source bits per sample
    uint32_t elapsed_ms;
    uint32_t duration_ms;   // 0 if unknown
    uint16_t track_number;  // 1-based position in the play order, 0 if none
    uint16_t track_count;
    const char *message;    // transient status or error ("" if none)
    uint32_t scan_seen;     // folder entries visited during a long read, 0 = inactive. UI_CHANGED_MESSAGE

    // --- Browser (bottom screen) ---
    uint8_t list_kind;      // ui_list_kind_t
    bool no_card;           // DLDI volume unavailable at boot
    bool list_truncated;    // Partial list: entry cap, low memory or a read error
    const char *folder;     // "fat:/Music/Album/", "Favorites", "Settings"
    uint16_t list_count;    // total entries in this list
    uint16_t list_top;      // index of rows[0]
    uint16_t cursor;        // absolute index of the selection
    uint8_t row_count;      // rows[] valid entries, 0..UI_ROWS
    ui_row_t rows[UI_ROWS];
    uint8_t pressed;        // ui_control_t under the finger, UI_CTL_NONE

    // --- System ---
    uint8_t battery;        // 0..4 (DS reports only 4 = ok, 1 = low)
    bool charging;          // DS Lite style power LED is not readable; false
    uint8_t hour, minute;   // RTC
    bool english;           // UI language: false = Korean (default), true = English.
                            // Core text (settings rows, messages, virtual
                            // folder names) is already in this language.
} ui_snapshot_t;

// Rows of each buffer the skin modified, [y0, y1). Set y1 = y0 for none.
typedef struct {
    int16_t y0, y1;
} ui_rows_t;

typedef struct {
    uint16_t *top;          // 256*192, 32-byte aligned, main RAM
    uint16_t *bottom;
    ui_rows_t top_dirty;    // the core zeroes both before each call
    ui_rows_t bottom_dirty;
} ui_target_t;

// ---------------------------------------------------------------------------
// Skin entry points.
// ---------------------------------------------------------------------------

// Once at boot, after the text helpers work. Buffers are cleared to black.
void skin_init(void);

// Draw a frame. 'changed' is the same as s->changed. Mark what you modified
// in t->top_dirty / t->bottom_dirty.
void skin_draw(const ui_snapshot_t *s, ui_target_t *t);

// Control at a bottom-screen point, ui_control_t. The default uses the
// layout above. Called on touch down and while dragging.
int skin_hit(const ui_snapshot_t *s, int x, int y);

// Number of selectable palettes (>= 1). The core stores the choice in the
// settings and passes it in ui_snapshot_t.palette; skin_draw is called with
// UI_CHANGED_ALL after a change.
int skin_palette_count(void);

// ---------------------------------------------------------------------------
// Helpers the core provides to the skin (arm9/text.c). 12 px bitmap font
// (Latin, Hangul, kana, common hanja) from player/arm9/data/font12.bin.
// ---------------------------------------------------------------------------
#define UI_FONT_HEIGHT 12

// Draws UTF-8 text with its cell's top-left at (x, y), clipped to
// x..x+max_w and to the buffer. Text that does not fit ends with "..".
// Transparent background. Returns the width drawn.
int ui_text_draw(uint16_t *fb, int x, int y, int max_w, const char *s, uint16_t color);
// The bar at the top of the lyrics page, for pages of their own.
void skin_status(uint16_t *fb, const ui_snapshot_t *s);
// The part of the screen that text may touch, 0, 0, 256, 192 at the start.
void ui_text_clip(int x0, int y0, int x1, int y1);
// Width of the whole string in pixels.
int ui_text_width(const char *s);
// Bytes of the longest prefix that fits in w pixels.
int ui_text_fit(const char *s, int w);
// Solid rectangle, clipped.
void ui_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t color);

// The default hit boxes (bottom screen), for skins that keep the layout.
extern const ui_hitbox_t ui_default_hitboxes[];
extern const int ui_default_hitbox_count;
// Returns the control of the first box containing (x, y), or UI_CTL_NONE.
int ui_hit_boxes(const ui_hitbox_t *boxes, int count, int x, int y);
// The default skin_hit(): ui_default_hitboxes, plus UI_CTL_SCROLLBAR for
// x >= UI_SCROLLBAR_X inside the list band when list_count > UI_ROWS.
int ui_default_hit(const ui_snapshot_t *s, int x, int y);

// ---------------------------------------------------------------------------
// Buttons (handled by the core, listed here for help screens):
//   Up/Down      move selection (repeats)    Left/Right  page up/down
//   A            open folder / play file / change option
//   B            parent folder               START       play/pause
//   L / R        previous / next track; hold to seek
//   X / Y        volume up / down (repeats)
//   SELECT + A   show playing track          SELECT + B  root folder
//   SELECT + X   toggle favourite            SELECT + Y  next palette
//   SELECT + L   toggle shuffle              SELECT + R  cycle repeat
//   Lid closed   L / R still skip and seek; other buttons are ignored.
// ---------------------------------------------------------------------------

#endif // NTR_UI_H__
