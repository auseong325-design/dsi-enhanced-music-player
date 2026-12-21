#ifndef MUSIC_LIBRARY_H
#define MUSIC_LIBRARY_H

#include "catalog.h"
#include "collection.h"

typedef enum { LIB_HOME, LIB_TITLES, LIB_GROUPS, LIB_ALBUM, LIB_STARS, LIB_RECENT,
               LIB_KEYBOARD, LIB_RESULTS, LIB_LISTS } library_page_t;
typedef enum { LIB_OK, LIB_PLAY, LIB_SCAN, LIB_ERROR } library_result_t;
typedef struct {
    library_page_t page;
    catalog_order_t order;
    int group, count, cursor, top;
    int keyboard, key;
    unsigned revision;
    char query[97];
    bool searching;
    int matches;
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
const char *library_key(int idx);
const char *library_result_name(int idx);
void library_refresh(void);
bool library_lists(void);
#endif
