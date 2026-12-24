#ifndef MUSIC_LIBRARY_H
#define MUSIC_LIBRARY_H

#include "catalog.h"
#include "collection.h"

typedef enum { LIB_HOME, LIB_TITLES, LIB_GROUPS, LIB_ALBUM, LIB_STARS, LIB_RECENT,
               LIB_KEYBOARD, LIB_RESULTS, LIB_LISTS } library_page_t;
// LIB_FULL: the typed line cannot take that key. LIB_NAME: a playlist name
// was accepted and the caller saves the queue as library_view()->query.
typedef enum { LIB_OK, LIB_PLAY, LIB_SCAN, LIB_ERROR, LIB_FULL, LIB_NAME } library_result_t;
typedef struct {
    library_page_t page;
    catalog_order_t order;
    int group, count, cursor, top;
    int keyboard, key;     // KBD_KO/KBD_EN/KBD_SYMBOL, focused keycap
    unsigned revision;
    char query[97];        // search text, or the playlist name while naming
    bool searching;
    int matches;
    bool shifted, composing, naming;
    const char *enter;      // legend of the last key, NULL = by naming
    int caret;             // UTF-8 byte offset, just after an open syllable
} library_view_t;

void library_init(void);
void library_free(void);
const library_view_t *library_view(void);
const char *library_heading(void);
const char *library_row(int position, int *count);
bool library_song(int pos, song_t *song);
void library_home(void);
void library_search(void);
void library_move(int dx, int dy);
void library_scroll(int top);
library_result_t library_select(int pos);
bool library_back(void); // true means leave the library
bool library_step(void);
// The library is on screen. The first time in a run, look for music without
// being asked: a full scan when there is no list yet, else only for changes.
void library_sync(void);
void library_changed(void); // files were added or removed, check them again
bool library_pause(void);   // stop an automatic check for now, false if busy
bool library_scan(const char *root); // the user's own scan, or stop the one shown
bool library_scanning(void); // a scan the user can see and stop
bool library_filling(void);  // the first list is still being made
const char *library_key(int idx);   // text a keycap commits, "" for commands
library_result_t library_type(int key); // a keycap without moving the focus
void library_focus(int key);
void library_caret(int at);
// Playlist name on the same keyboard. The search and the page underneath
// are kept as they were and come back with library_name_end.
void library_name(void);
void library_name_end(void);
bool library_result_song(int idx, song_t *song);
void library_refresh(void);
bool library_lists(void);
#endif
