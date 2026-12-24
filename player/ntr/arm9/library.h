// Browser lists: card folders, favourites and the settings page.
//
// Bounded: at most LIB_MAX_ENTRIES entries per folder (the rest is cut with
// a notice) and LIB_MAX_FAVORITES favourites. A list also stops, marked the
// same way, before it takes the memory its own play queue and the decoders
// need, and when the card fails in the middle of a folder: what was read
// stays listed and playable. Viewer and playlist entries stay outside music queues. Reading a folder calls the
// pump every few entries, so audio keeps flowing while a large folder
// loads, and reports its progress for the display.
#ifndef NTR_LIBRARY_H__
#define NTR_LIBRARY_H__

#include <stdbool.h>
#include <stdint.h>

#include "player.h"
#include "ui.h"

#define LIB_ROOT            "fat:/"
#define LIB_MAX_ENTRIES     4096
#define LIB_MAX_FAVORITES   256
#define LIB_HEAP_RESERVE    (640u * 1024)   // kept free for the decoders and their codec files

typedef enum { LIST_FOLDER = UI_LIST_FOLDER, LIST_FAVORITES = UI_LIST_FAVORITES,
               LIST_SETTINGS = UI_LIST_SETTINGS, LIST_PLAYLIST = UI_LIST_PLAYLIST } list_kind_t;

// Settings page rows (order as shown).
enum { SET_LANGUAGE, SET_RESUME, SET_LID, SET_SOUND, SET_SCREEN, SET_PALETTE, SET_SHUFFLE,
       SET_REPEAT, SET_SAVER, SET_VISUAL, SET_START, SET_FIND, SET_INFO_CPU, SET_INFO_MEMORY, SET_INFO_VERSION, SET_ROWS };

enum { ROOT_FAVORITES, ROOT_SETTINGS, ROOT_DRAWER, ROOT_ROWS };

typedef struct {
    list_kind_t kind;
    char cwd[512];          // folder with trailing '/'; LIB_ROOT for favourites
    entry_t *entries;       // real entries (favourites: paths relative to LIB_ROOT)
    int count;
    int virt;               // virtual rows before the entries (root folder: ROOT_ROWS)
    int cursor, top;        // over virt + count rows
    bool truncated;         // partial: entry limit, memory, or a read error on the way
    uint32_t serial;        // changes on any content/cursor change
    struct lib_block *names;
} list_t;

extern list_t lib;
extern bool lib_card_ok;

// 'pump' feeds the audio during long operations. 'scan' gets the number of
// folder entries visited so far, every few entries of a folder read (first
// with 1), and 0 when the read is over. Both run on the main thread while
// 'lib' still is the complete previous list; neither may call into this
// module. Starts with the empty root list.
void lib_init(void (*pump)(void), void (*scan)(uint32_t visited));
int lib_total(void);
// Opens a folder; selects the entry 'select' if given. False keeps the old
// list (emptied if its memory was needed for the read).
bool lib_open_folder(const char *path, const char *select);
void lib_open_favorites(const char *select);
void lib_open_settings(void);
bool lib_playlist(const char *path, char *text);
const char *lib_playlist_name(void);
// Opens the folder 'dir', or the favourites, with the cursor on the file
// 'name' (the resume point). False if the folder cannot be read or the list
// does not hold that file; the list may then be another one than before.
bool lib_open_at(const char *dir, const char *name, bool favorites);
// Parent folder (favourites/settings return to the root).
void lib_up(void);

void lib_move(int delta, bool wrap);
void lib_set_cursor(int index);
void lib_scroll_to(int top);

// Row 'i' (absolute) for the UI. Text lives in 'buf' (128 bytes) when built.
void lib_row(int i, ui_row_t *row, char *buf, const char *audible_path);
// Kind of the absolute row i.
ui_row_kind_t lib_row_kind(int i);

// Favourites (paths relative to LIB_ROOT). fav_load() replaces the list in
// memory with the one on the card and never writes. fav_save() writes a new
// file and swaps it in; the previous list stays recoverable until then.
void fav_load(void);
bool fav_contains(const char *full_path);
// Is cwd + name (a folder entry) a favourite?
bool fav_contains_rel(const char *name, const char *cwd);
// Adds or removes; returns +1 added, 0 removed, -1 full or bad path.
int fav_toggle(const char *full_path);
bool fav_save(void);
int fav_count(void);

// Diagnostics text for the settings info rows (set by main).
extern char lib_info_cpu[64], lib_info_memory[64];

#endif // NTR_LIBRARY_H__
