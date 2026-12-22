#pragma once
#include <stdint.h>
typedef struct {
    uint32_t folded[48];
    uint8_t prefix[48];
    uint32_t len, initial, open;
} music_query_t;
int music_query(music_query_t *q, const char *text);
// The last syllable is still being typed and may yet grow or split.
int music_query_live(music_query_t *q, const char *text);
int music_match(const music_query_t *q, const char *text);
