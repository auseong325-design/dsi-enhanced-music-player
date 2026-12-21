#ifndef PLAYLIST_H
#define PLAYLIST_H
#include "music_queue.h"
#include <stddef.h>

typedef struct {
    const char *path, *title, *artist, *album;
    uint32_t first, end, track;
} song_t;

typedef struct list_row list_row_t;
typedef struct {
    list_row_t *rows;
    char *text;
    uint32_t count, cap, used, size;
    bool clips, failed;
} song_list_t;

// Source strings remain valid and stable for both passes. Audio may refill.
typedef bool (*playlist_item_t)(const void *, uint32_t, song_t *);
bool playlist_collect(music_queue_t *dst, const void *context, int count,
                      playlist_item_t get, void (*pump)(void));
bool playlist_edit(const music_queue_t *src, music_queue_t *dst, const song_t *add,
                   int position, bool shuffled, void (*pump)(void));
bool song_add(song_list_t *list, const song_t *song);
void song_free(song_list_t *list);
// Success transfers ownership of the text and resets the builder.
bool song_finish(song_list_t *list, music_queue_t *out);
void song_at(const music_queue_t *q, int index, song_t *song, char path[512]);
bool playlist_load(const char *path, music_queue_t *out, void (*pump)(void));
bool playlist_parse(const char *base, const void *data, size_t size, int format, music_queue_t *out);
bool playlist_export(const char *path, const music_queue_t *q);
bool playlist_save_songs(const char *path, song_t *const *songs, int count);
#endif
