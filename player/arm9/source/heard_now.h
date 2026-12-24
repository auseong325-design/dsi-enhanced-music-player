// The player's side of heard.h: counts what is played here, and keeps the song
// that was playing on the PC until it is taken.
#ifndef MUSIC_HEARD_NOW_H
#define MUSIC_HEARD_NOW_H
#include "heard.h"
#include "player.h"

// Once a second. Does nothing until the user turned counting on.
void heard_observe(const now_playing_t *np);
bool heard_on(void);
bool heard_set(bool on);            // false: the card refused
uint32_t heard_me(void);            // the name of this card, made the first time. 0 = refused
bool heard_flush(void);             // writes what waits. False: something still does

// The song the PC left here, at most a week ago. NULL = none.
const resume_t *resume_offer(void);
void resume_arrived(const resume_t *r);
bool resume_take(void);             // plays it from there. False: it is not on the card, and not offered again
// "PC에서 듣던 곡 · 3:12", or why it cannot be played. NULL = nothing to say.
const char *resume_line(void);
// The song of these names in the library, from the root of the card.
bool heard_find(char path[HEARD_PATH], const char *title, const char *artist);
#endif
