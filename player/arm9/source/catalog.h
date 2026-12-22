#ifndef MUSIC_CATALOG_H
#define MUSIC_CATALOG_H
#include "playlist.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum { CAT_IDLE, CAT_SCAN, CAT_SORT, CAT_DONE, CAT_CANCELLED, CAT_ERROR, CAT_VOLATILE } catalog_phase_t;
typedef enum { SORT_TITLE, SORT_ARTIST, SORT_ALBUM, SORT_GENRE, SORT_COUNT } catalog_order_t;
typedef struct {
    uint32_t folded[48];
    uint8_t prefix[48];
    uint32_t len, initial, open;
} music_query_t;
int music_query(music_query_t *q, const char *text);
// The last syllable is still being typed and may yet grow or split.
int music_query_live(music_query_t *q, const char *text);
int music_match(const music_query_t *q, const char *text);
int music_index_valid(const void *data, size_t size);

typedef struct {
    catalog_phase_t phase;
    uint32_t revision;
    unsigned found, skipped, bytes;
    unsigned unread;            // folders left out because of a read error
    bool resumed, cached_order;
    bool partial;               // ran out of room, the first tracks are kept
    bool automatic;             // not asked for by the user
    bool quiet;                 // checks for changes behind a usable list
} catalog_status_t;

const catalog_status_t *catalog_status(void);
bool catalog_busy(void);
void catalog_init(void);
void catalog_free(void);
bool catalog_start(const char *root); // Empty string for both mounted drives
// Looks for new and removed files and probes only the new ones. A list that
// is already right is left alone. Without a list this is a full scan.
bool catalog_refresh(void);
void catalog_cancel(void);
bool catalog_step(void); // At most one entry, one file, or a bounded merge
int catalog_count(void);
const char *catalog_root(void);
int catalog_groups(catalog_order_t order);
int catalog_boundary(catalog_order_t order, int group);
int catalog_index(catalog_order_t order, int position);
const char *catalog_field(int index, catalog_order_t key);
const char *catalog_path(int index);
bool catalog_song(int index, song_t *song);
bool catalog_match(int index, const music_query_t *q);
#endif
