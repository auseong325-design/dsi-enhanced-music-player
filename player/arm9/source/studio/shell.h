// Shared by the drawer's pages: input, buttons that redraw only when they
// change, the keyboard, questions, and the song that is playing.
#ifndef STUDIO_SHELL_H
#define STUDIO_SHELL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "studio.h"
#include "../ui_kit.h"
#include "../../../studio.twl/notes.h"

// The DS shares most pages. It has no camera, and its few megabytes have no
// room for photos on a page, for the toys, or for a year of listening.
#ifdef DRAWER_DS
enum { ON_DSI = 0 };
#else
enum { ON_DSI = 1 };
#endif

typedef struct {
    uint32_t down, held, up, rep;   // keys, without the ones the shell used
    int x, y;                       // stylus, also at the moment it lifts
    bool tap, touch, lift;
} pad_t;

typedef struct {
    const char *ko, *en;
    const char *action_ko, *action_en;  // right end of the title strip, or NULL
    bool (*open)(const char *arg);
    bool (*leave)(void);                // save; false: stay on the page
    void (*close)(void);                // give all memory back
    void (*draw)(bool all);             // all: both screens are blank below the strips
    void (*event)(int id);              // a button of this page, or EV_*
    bool (*input)(const pad_t *p);      // before the buttons; true = used up
    bool (*tick)(void);                 // idle and timed work; true = redraw
    void (*quick)(void);                // several times a frame (studio_quick), or NULL
    void (*draft)(void);                // draft_put() at once, or NULL: the page is left although the card refuses it
} page_t;

enum { EV_ACTION = 1000, EV_MENU, EV_BACK };    // the strip's button, START, B or 뒤로
enum { STRIP = 22 };                            // height of the title strip

extern const page_t page_home, page_memo, page_sticky, page_paint, page_diary, page_flip, page_tape, page_sync, page_voice,
    page_photo, page_browse, page_desk, page_stamp, page_rename, page_replay, page_toys, page_scan, page_month;

// Navigation. The page itself is left with leave(); a stack remembers the way back.
bool go(int page, const char *arg);
void back(void);                        // leave this page
void leave_drawer(void);                // back to the music
// A page that keeps memory while another one works for it: called if the
// drawer closes before the way back. NULL when it is back.
void on_leaving(void (*f)(void));
// Another page takes the place of the open one, which is not closed; returns
// that one, to be put back in the same way (snap.twl.c).
const page_t *page_swap(const page_t *p);
void cover_edited(void);                // the player looks for its covers again
const app_model_t *now(void);           // the player as of this frame
void now_model(const app_model_t *m);
uint32_t ms(void);                      // since the drawer opened
void redraw_all(void);
bool covered(void);                     // a question or the keyboard lies over the lower screen

// ---- Drawing. T is the theme.
#define T (kit_theme())
// True if this part has to be drawn again. slot: 0..47 for each page.
bool part(int slot, uint32_t key);
// A button. Remembered as a touch and D-pad target for this frame.
void btn(int id, int x, int y, int w, int h, bool on, const char *label);
// The same with a picture above or left of the label (icons.h).
void btn_icon(int id, int x, int y, int w, int h, bool on, const char *label, int icon);
void btn_dim(bool on);                  // the next buttons are closed now, and look like it
// A target without a picture.
void zone(int id, int x, int y, int w, int h);
int focus(void);                        // id under the D-pad, -1 = none
void set_focus(int id);
bool pressed(int id);                   // the stylus holds this button down
void label(int s, int x, int y, int w, const char *t, uint16_t c, int align);
void label16(int s, int x, int y, int w, const char *t, uint16_t c, int align);
// The heading below the status bar of the upper screen. right may be NULL.
void heading(const char *left, const char *right);
void title(const char *text);           // of the strip; NULL = the page's name
void action(const char *text);          // of the strip's button; "" hides it
void inside(bool on);                   // a view of the page: its way back leads to the page, not to the music
// The lower screen without the ruled lines of the settings, which would run
// through rows of our own. Call when everything is drawn, before drawing.
void floor_draw(void);
void floor_free(void);
void panel(int s, int x, int y, int w, int h);  // a sheet with the theme's outline
// Replaces the heading's right side for two seconds.
void toast(const char *text);
// For pages without a heading: the words of toast() while they last, or NULL.
// The page shows them itself then.
const char *saying(void);
uint16_t heading_ink(void);

// ---- Questions. The answer arrives after the page is back on screen.
typedef void (*answer_t)(int choice);           // -1 = B
void ask(const char *title, const char *const *items, int count, answer_t done);
typedef void (*written_t)(const char *text);    // NULL = B
void ask_text(const char *title, const char *text, int max_bytes, const char *hint, written_t done);

// ---- The keyboard (keys.twl.c). Lower screen from y = 52.
enum { KEYS_NONE, KEYS_TEXT, KEYS_ERASE, KEYS_LEFT, KEYS_RIGHT, KEYS_UP, KEYS_DOWN, KEYS_ENTER,
       KEYS_AGAIN,     // like KEYS_TEXT, but in place of what the last key wrote
       KEYS_CLOSE };   // the syllable is finished
void keys_reset(bool phone);
void keys_draw(bool all, const char *enter);
// What the key press means; text is valid until the next call.
int keys_input(const pad_t *p, const char **text);
bool keys_phone(void);
// Applies a key to a line of text. True if the text or the caret changed.
#include "../typing.h"
bool keys_apply(type_edit_t *e, int what, const char *text);
void keys_line(const char *text, int caret, bool composing, const char *hint);    // y 22..52
int keys_line_at(const char *text, int caret, int x);   // the offset under the stylus
// "[ ] " and "[x] " at the start of a line are shown as a box.
int check_mark(const char *t);              // 0 = none, 1 = open, 2 = done
void draw_check(int s, int x, int y, int mark, uint16_t ink, uint16_t paper);

// ---- Editor for many lines (editor.twl.c)
typedef struct editor editor_t;
editor_t *editor_new(size_t capacity);
void editor_free(editor_t *e);
bool editor_set(editor_t *e, const char *text, size_t n);
const char *editor_text(const editor_t *e, size_t *n);
bool editor_dirty(const editor_t *e);
void editor_saved(editor_t *e);
bool editor_key(editor_t *e, int what, const char *text);
void editor_insert(editor_t *e, const char *text);
bool editor_undo(editor_t *e);
bool editor_redo(editor_t *e);
bool editor_find(editor_t *e, const char *what);
int editor_line(const editor_t *e, int i, const char **text);  // bytes, -1 = none
int editor_lines(const editor_t *e);
int editor_caret_line(const editor_t *e);
int editor_caret(const editor_t *e);
bool editor_composing(const editor_t *e);
void editor_seek(editor_t *e, int at);
void editor_mark(editor_t *e, bool on);     // start or drop a selection
bool editor_selection(const editor_t *e, int *from, int *to);
bool editor_cut(editor_t *e, bool remove);  // into the clipboard
bool editor_paste(editor_t *e);
void editor_wrap(editor_t *e, int width);   // pixels of the 12 px font, 0 = cells of 16
uint32_t editor_revision(const editor_t *e);
// Text on paper: a window of lines with caret and selection.
enum { SHEET_LINED, SHEET_GRID, SHEET_PLAIN, SHEET_COUNT };
// Only rows that changed are drawn, unless all. caret: show and follow it.
void editor_sheet(editor_t *e, int s, int x, int y, int w, int h, int style, bool all, bool caret);
void editor_scroll(editor_t *e, int rows);
int editor_top(const editor_t *e);
void editor_toggle_check(editor_t *e);      // none, open, done
int editor_at(const editor_t *e, int x, int y);     // text offset under a point of the sheet

// ---- The pen (pen.twl.c)
typedef struct { int x, y; bool down, start; } pen_sample_t;    // Q4 pixels
void pen_start(void);
void pen_stop(void);
void pen_frame(const pad_t *p);              // once a frame
bool pen_next(pen_sample_t *s);             // every sample since the last frame, in order
void pen_skip(const pad_t *p);               // the shell: this touch belongs to a button
unsigned pen_lost(void);

// ---- What the list shows next (browse.twl.c)
void browse_kind(int kind);                 // NOTE_*, -1 = all, -2 = the bin
void browse_find(const char *text);

// ---- Files
uint32_t clock_minutes(void);               // for notes.h, 0 = the clock is not set
void clock_now(int *y, int *m, int *d, int *h, int *min, int *s);
void pump(void);                            // refills the sound buffer inside long work
void pump_more(void);                       // the same after a piece of some 50 ms (a row of a large JPEG): goes on until it is nearly full
const char *card(void);                     // "sd:/" or "fat:/"
void full_path(const char *file, char *out, size_t size);   // below Drawer/
void clip_text(char *out, size_t size, const char *text);  // cut between characters
void clip_line(char *out, size_t size, const char *text);  // only its first line
// Fills date and, if a song plays, song, title, artist and length.
void note_begin(note_t *n, int kind);
bool play_song(const note_t *n);            // the song a note remembers
const char *page_note_file(void);           // the note on the open page of a book or picture, or NULL
bool save_failed_notice(void);              // toast for a card that refuses; false
const char *drawer_file(const char *path);  // the part below Drawer/, or NULL
bool file_there(const char *path);
bool player_ready(void);                    // enough sound is ready for work on the card
void *big_alloc(size_t n);                  // NULL leaves enough for the player
// Drafts: the open page every 20 s. draft_clear() when all of it is saved, or
// thrown away; those of other days are not touched by either.
void draft_put(int page, const char *file, const void *data, size_t n);
void draft_clear(void);
// The draft being continued (a page opened with "@draft"): its data and file.
void *draft_get(char file[NOTE_PATH], size_t *n);
void draft_done(void);

typedef struct {
    uint8_t version, left, phone, paper, sheet, note_show, note_color, language;
    uint8_t ink, size[16], onion, fps, tape, voice, frame, first, mirror, grid;
    uint8_t toy_sound, toy_wear, toy_floor, toy_flags;      // toys.twl.c
    uint8_t cam_side, cam_grid;                             // the camera of every page
    uint8_t spare[9];
    uint16_t color, recent[8];
    int16_t days[8];
} studio_prefs_t;
extern studio_prefs_t sp;
void prefs_changed(void);

// Colours that stay the same in every theme: paper, ink, sticky notes.
extern const uint16_t note_colors[5], palette16[16];
uint16_t shade(uint16_t c, int k);          // k < 0 darker, > 0 lighter, of 32

#endif
