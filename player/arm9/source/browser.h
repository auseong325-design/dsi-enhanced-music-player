// Directory listing for the file browser.
#ifndef BROWSER_H__
#define BROWSER_H__

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char *name;
    bool dir;
} entry_t;

typedef struct {
    char cwd[256];      // "" = drive list
    entry_t *entries;
    int count;
    int cursor;
    int top;
    struct browser_block *names;
    uint32_t revision;  // Invalidate previews even when a path is reopened
} browser_t;

// Non-music entries are selectable but never participate in a music queue.
enum { FILE_MUSIC, FILE_TEXT, FILE_MD, FILE_PAGES, FILE_PDF, FILE_AVI, FILE_VIDEO, FILE_DOCUMENT, FILE_MOVIE,
       FILE_PICTURE, FILE_BOOK, FILE_COMIC, FILE_PHOTO_PC };
uint32_t music_view_kind(const char *path);
int music_list_format(const char *path); // -1 = other, 0 M3U, 1 M3U8, 2 CUE, 3 WPL, 4 ASX, 5 PLS
void browser_set_pump(void (*pump)(void));
void browser_close(browser_t *b);
bool browser_open(browser_t *b, const char *path);
bool browser_lists(browser_t *b, const char *path);
// Enters the entry under the cursor (folder). False for files or failure.
bool browser_enter(browser_t *b);
void browser_up(browser_t *b);
// Full path of an entry (static buffer).
const char *browser_path(const browser_t *b, int index);
#endif // BROWSER_H__
