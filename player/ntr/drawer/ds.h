// The first lines of every source file that the DS drawer shares with the DSi
// (-include, see ntr/drawer.mk). Both programs call some functions by the same
// name; the drawer's side gets another one here.
#ifndef NTR_DRAWER_DS_H
#define NTR_DRAWER_DS_H
#include <errno.h>
#include <fcntl.h>      // before anything is called open or read
#include <stdbool.h>
#include <stdint.h>
#define DRAWER_DS       // studio/shell.h: what this console does not have
#undef errno
int *drawer_errno(void);            // errno belongs to the player's thread data
#define errno (*drawer_errno())

#define player_now          studio_player_now
#define player_next         studio_player_next
#define player_prev         studio_player_prev
#define player_tick         studio_player_tick
#define player_init         studio_player_init
#define player_waiting      studio_player_waiting
#define player_set_repeat   studio_player_set_repeat
#define player_set_shuffle  studio_player_set_shuffle
#define touchRead           drawer_touch            // the player has kept the place
#define audio_init          studio_audio_init
#define audio_peek          studio_audio_peek

// The place of arm9/source/media.h: the DS keeps the cover elsewhere, and only
// while there is one.
#define MEDIA_H__
const uint16_t *host_cover(void);
const char *link_cover_path(void);
void media_art_changed(void);
extern char media_lyr_key[1];
#define media_np_ok     (host_cover() != NULL)
#define media_np_art    host_cover()
#define media_np_key    link_cover_path()
#define media_art_box() 96
#endif
