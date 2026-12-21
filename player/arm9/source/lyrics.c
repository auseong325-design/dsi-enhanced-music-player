#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "lyrics.h"

#define MAX_BYTES (64 * 1024)
#define MAX_LINES 1024

extern const uint16_t cp949_table[126 * 190];

extern int music_lrc_decode(const void *, size_t, void *, size_t, const uint16_t *);
extern size_t music_lrc_parse(char *, size_t, lyric_line_t *, size_t);

static int cmp_line(const void *a, const void *b)
{
    const lyric_line_t *x = a, *y = b;
    return x->ms < y->ms ? -1 : x->ms > y->ms;
}

bool lyrics_parse(lyrics_t *l, char *text, int len)
{
    memset(l, 0, sizeof(*l));
    if (!text || len <= 0 || len > MAX_BYTES) { free(text); return false; }
    int need = music_lrc_decode(text, len, NULL, 0, cp949_table);
    if (need < 0) { free(text); return false; }
    if (need)
    {
        char *converted = malloc(need);
        if (converted) len = music_lrc_decode(text, len, converted, need, cp949_table);
        free(text);
        if (!converted || len <= 0) { free(converted); return false; }
        text = converted;
    }
    else
    {
        char *sized = realloc(text, len + 1);
        if (!sized) { free(text); return false; }
        text = sized;
    }
    l->buf = text;
    l->count = music_lrc_parse(text, len, NULL, MAX_LINES);
    if (!l->count || !(l->lines = malloc(sizeof(lyric_line_t) * l->count)) ||
        music_lrc_parse(text, len, l->lines, l->count) != (size_t)l->count)
    {
        lyrics_free(l);
        return false;
    }
    qsort(l->lines, l->count, sizeof(lyric_line_t), cmp_line);
    return true;
}

bool lyrics_load(lyrics_t *l, const char *track_path)
{
    memset(l, 0, sizeof(*l));
    static char path[512];
    const char *dot = strrchr(track_path, '.');
    const char *slash = strrchr(track_path, '/');
    int base = dot && (!slash || dot > slash) ? (int)(dot - track_path) : (int)strlen(track_path);
    if (base + 5 > (int)sizeof(path))
        return false;
    memcpy(path, track_path, base);
    strcpy(path + base, ".lrc");

    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    long size = lseek(fd, 0, SEEK_END);
    if (size <= 0 || size > MAX_BYTES || lseek(fd, 0, SEEK_SET) != 0)
    {
        close(fd);
        return false;
    }
    // 32-byte-aligned, whole-sector buffer: the storage driver corrupts
    // transfers into unaligned memory on the DSpico.
    long cap = (size + 511) & ~511L;
    char *text = aligned_alloc(32, cap + 512);
    if (text == NULL)
    {
        close(fd);
        return false;
    }
    long got = read(fd, text, cap);
    close(fd);
    if (got != size)
    {
        free(text);
        return false;
    }
    text[got] = '\0';
    return lyrics_parse(l, text, (int)got);
}

void lyrics_free(lyrics_t *l)
{
    free(l->lines);
    free(l->buf);
    memset(l, 0, sizeof(*l));
}

int lyrics_find(const lyrics_t *l, uint32_t ms)
{
    int lo = 0, hi = l->count - 1, r = -1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (l->lines[mid].ms <= ms)
        {
            r = mid;
            lo = mid + 1;
        }
        else
            hi = mid - 1;
    }
    return r;
}
