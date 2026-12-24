// The side of match.twl.c that needs the player and the drawer. Main thread.
#ifndef MUSIC_MATCH_CARD_H
#define MUSIC_MATCH_CARD_H
#include "link.h"
enum link_result match_card(link_client *c, unsigned op, size_t n, size_t *out);
bool match_playing(const link_client *c); // c->final is the song in the player
#endif
