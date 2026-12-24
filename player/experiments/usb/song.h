// The song the PC plays, as its application tells it over the cable. Only
// messages in and out: nothing here knows about USB, so the same can come
// over Wi-Fi. The pieces are described in docs/DSi-Music/USB.md.
#ifndef MUSIC_PC_SONG_H
#define MUSIC_PC_SONG_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lyrics.h"
#include "mail.h"

enum { PC_NOTHING, PC_PLAYING, PC_PAUSED, PC_STOPPED };
enum { PC_CAN_SEEK = 1, PC_CAN_NEXT = 2, PC_CAN_PREVIOUS = 4, PC_CAN_PAUSE = 8 };
// What the PC says, and what it is told.
enum { PC_HELLO = 1, PC_STATE, PC_SONG, PC_COVER, PC_LYRICS, PC_NOTE, PC_BYE, PC_KINDS };
enum { SAY_HELLO = 1, SAY_RETRY, SAY_SEEK, SAY_PAUSE, SAY_PLAY, SAY_NOTE_DONE, SAY_WANT, SAY_NEXT, SAY_PREVIOUS,
       SAY_VOLUME, SAY_MUTE };
enum { PC_NOTE_SAVED, PC_NOTE_SHOWN, PC_NOTE_REFUSED };
enum { PC_COVER_SIZE = 96, PC_SILENCE = 12000 };

typedef struct {
    uint8_t status, can;
    bool known;                 // the texts belong to the song that plays
    bool timed;                 // the lyrics have times
    bool counted;               // the PC writes down itself what was heard
    const uint16_t *cover;      // 96 x 96, or NULL
    uint16_t lines;             // of the lyrics
    uint32_t position, length;  // ms, running on by our own clock; length 0: not known
    uint32_t revision;          // of everything but the position
    uint32_t cover_revision, lyrics_revision;
    char title[160], artist[96], album[96], player[48], name[32];
} pc_song_t;

// keeps: notes can be saved. False without the memory: then there is no song.
bool pc_song_open(bool keeps);
void pc_song_close(void);
// NULL while no application is there.
const pc_song_t *pc_song(void);
void pc_song_take(const uint8_t report[MAIL_IN]);
void pc_song_tick(uint32_t ms);             // what has passed since the last time
// The next message for the application. False if there is none.
bool pc_song_letter(uint8_t letter[MAIL_OUT]);
// SAY_SEEK takes a position, SAY_VOLUME steps of the PC's volume up or down
// (a cast int), the others nothing. False if too many wait.
bool pc_song_say(unsigned kind, uint32_t value);
// A copy the caller frees with lyrics_free.
bool pc_song_lyrics(lyrics_t *out);
// A note that came in, once. pc_note_done answers it.
const char *pc_song_note(unsigned *color);
void pc_note_done(unsigned result);
#endif
