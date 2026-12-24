// The song of the PC over the paired link (LINK_SONG): the messages of song.h
// as over USB, many in one request. The sound is at the PC; this console
// shows its song and has the keys. All of it on the main thread.
#ifndef MUSIC_SONG_LINK_H
#define MUSIC_SONG_LINK_H
#include "link.h"

// One turn of a request, its messages lie in c->data. LINK_AGAIN: some are
// left for the next frame. LINK_OK: what the DSi has to say is there instead.
enum link_result song_link_turn(link_client *c, size_t n, size_t *out);
void song_link_tick(void);  // once a frame while the link is up
void song_link_close(void);
// Since the last question the PC played, or a key of this console went to it.
bool song_link_used(void);
// Messages of a PC come over Wi-Fi. pc_song() tells whether there is a song.
bool song_link_on(void);
#endif
