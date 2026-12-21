#ifndef MUSIC_COLLECTION_H
#define MUSIC_COLLECTION_H
#include "player.h"
typedef enum { STARS, HISTORY } shelf_t;
void collection_init(void);
void collection_free(void);
bool collection_save(void);
void collection_observe(const now_playing_t *np);
bool collection_star(const song_t *song);
bool collection_contains(const song_t *song);
int collection_count(shelf_t which);
bool collection_get(shelf_t which, int i, song_t *song);
unsigned collection_revision(void);
#endif
