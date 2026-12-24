// "file.nsf*3" is the third song in a file. No file name can have the mark.
#ifndef SONG_NAME_H__
#define SONG_NAME_H__

#include <stddef.h>
#include <string.h>

enum { SONG_MARK = '*' };

// Length of the file part of n bytes. *song: 1.., or 0 without a number.
static inline size_t song_split(const char *path, size_t n, unsigned *song)
{
    size_t i = n;
    unsigned value = 0, scale = 1;
    while (i && path[i-1] >= '0' && path[i-1] <= '9' && n - i < 4)
    {
        value += (path[--i] - '0') * scale;
        scale *= 10;
    }
    if (!i || i == n || path[i-1] != SONG_MARK) value = 0;
    if (song) *song = value;
    return value ? i - 1 : n;
}

#endif
