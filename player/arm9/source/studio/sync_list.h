// The lines of a song's words and when they begin. Reads LRC or plain text,
// writes LRC that every player reads. Nothing of the original is lost: tags,
// lines without a time and word times stay.
#ifndef STUDIO_SYNC_LIST_H
#define STUDIO_SYNC_LIST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { SYNC_LINES = 1024, SYNC_BYTES = 65000 };
#define SYNC_NONE UINT32_MAX

typedef struct {
    uint32_t ms;                // SYNC_NONE = no time yet
    uint32_t base;              // the time its word times belong to
    uint32_t text;              // offset, as in the file
} sync_line_t;

typedef struct {
    sync_line_t *line;
    int count, room;
    char *text;
    uint32_t used, size, tags;  // tags: "[ti:..]" lines, 0 = none
    bool words;                 // some lines have times inside, "<00:12.34>"
    bool lrc, changed;
} sync_t;

typedef enum { SYNC_OK, SYNC_EMPTY, SYNC_MANY, SYNC_LONG, SYNC_MEMORY } sync_result_t;
// data is UTF-8, any line ends; it stays the caller's.
sync_result_t sync_read(sync_t *s, const char *data, size_t n, void (*pump)(void));
void sync_free(sync_t *s);

typedef struct { const char *title, *artist, *album; uint32_t sec; } sync_song_t;
typedef bool (*sync_put_t)(void *to, const void *data, size_t n);
// Tags the file lacks are added from song (may be NULL).
bool sync_write(const sync_t *s, const sync_song_t *song, sync_put_t put, void *to);

int sync_timed(const sync_t *s);
void sync_set(sync_t *s, int i, uint32_t ms);       // rounded to 1/100 s; its word times move along
void sync_clear(sync_t *s);                         // all times
void sync_drop_words(sync_t *s);                    // the times inside the lines
void sync_shift(sync_t *s, int32_t ms);             // all lines
bool sync_edit(sync_t *s, int i, const char *text); // the words of one line
bool sync_early(const sync_t *s, int i);            // begins before the line above it
int sync_early_count(const sync_t *s);
void sync_sort(sync_t *s);                          // lines without a time stay behind the one above
int sync_at(const sync_t *s, uint32_t ms);          // the line that is sung, -1 = before the first
void sync_show(const sync_t *s, int i, char *out, size_t size);     // without times inside
#endif
