// Synchronised lyrics from a .lrc file next to the track (same name,
// ".lrc" extension). UTF-8 (with or without BOM) CP949 or UTF-16 with BOM.
#ifndef LYRICS_H__
#define LYRICS_H__

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t ms;
    const char *text;       // UTF-8, points into the lyrics buffer
} lyric_line_t;

typedef struct {
    lyric_line_t *lines;    // Sorted by time
    int count;
    char *buf;
} lyrics_t;

// Loads the .lrc for a track. Returns false (and an empty set) if none.
bool lyrics_load(lyrics_t *l, const char *track_path);
// Parses .lrc text (takes ownership of 'text', a malloc'd buffer).
bool lyrics_parse(lyrics_t *l, char *text, int len);
void lyrics_free(lyrics_t *l);
// Index of the line showing at 'ms' (-1 before the first).
int lyrics_find(const lyrics_t *l, uint32_t ms);

#endif // LYRICS_H__
