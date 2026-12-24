// A mixtape as a file: an M3U8 list every player opens, with the tape's kind,
// its label and the start of side B in comment lines. What is not understood
// is kept where it was.
//
//   #EXTM3U
//   #PLAYLIST:title
//   #DSI-TAPE:kind=C60,side=A,color=2,date=words
//   #EXTINF:292,song
//   ../../Music/song.mp3
//   #DSI-SIDE:B
//   ...
#ifndef STUDIO_TAPE_LIST_H
#define STUDIO_TAPE_LIST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../playlist.h"

enum { TAPE_C60, TAPE_C90, TAPE_CD, TAPE_KINDS };
enum { TAPE_COLORS = 4, TAPE_TITLE = 96, TAPE_DATE = 32, TAPE_MORE = 64, TAPE_SONGS = 65535, TAPE_BYTES = 1 << 20 };
enum { TAPE_TIMED = 1,      // the length is known
       TAPE_LOOKED = 2,     // the file was looked for
       TAPE_GONE = 4,       // and is not there
       TAPE_MEASURED = 8 }; // its length was asked for in vain

typedef struct {
    uint32_t path, title, artist;   // offsets into text, 0 = none. path as in the file
    uint32_t inf;                   // what follows the number of #EXTINF, 0 = no such line
    uint32_t rest;                  // its other lines, as they were
    uint32_t sec;
    uint8_t flags;
} tape_song_t;

typedef struct {
    tape_song_t *song;
    int count, room, split;         // side A is [0, split), side B the rest
    char *text;
    uint32_t used, size;
    uint32_t head, tail;            // other lines before the first and after the last song
    uint8_t kind, side, color;      // side: the one that is up
    bool bom, crlf, marked;         // marked: the file had the line of a tape
    bool changed;
    char title[TAPE_TITLE], date[TAPE_DATE], more[TAPE_MORE];
} tape_t;

void tape_new(tape_t *t, int kind);
void tape_free(tape_t *t);
// data stays the caller's. False: no memory, too many songs, or not UTF-8.
bool tape_read(tape_t *t, const char *data, size_t n, void (*pump)(void));
// Only the label: from the first bytes of a file.
void tape_peek(tape_t *t, const char *data, size_t n);
typedef bool (*tape_put_t)(void *to, const void *data, size_t n);
bool tape_write(const tape_t *t, tape_put_t put, void *to);

const char *tape_str(const tape_t *t, uint32_t at);     // "" for 0
uint32_t tape_limit(int kind);                          // seconds of a side
int tape_sides(int kind);
const char *tape_mark(int kind);                        // "60", "90", "80"
int tape_from(const tape_t *t, int side);               // the first song of a side
int tape_to(const tape_t *t, int side);                 // behind its last
uint32_t tape_time(const tape_t *t, int side, int *unknown);
// Room for sec more on a side.
bool tape_fits(const tape_t *t, int side, uint32_t sec);

// All of these set changed. A song goes to the end of the side.
int tape_add(tape_t *t, int side, const char *path, const song_t *s, uint32_t sec);     // index or -1
void tape_remove(tape_t *t, int i);
void tape_move(tape_t *t, int from, int to);            // within its side
int tape_other_side(tape_t *t, int i);                  // the new index
void tape_set_kind(tape_t *t, int kind);
void tape_set_length(tape_t *t, int i, uint32_t sec);
// Fills side A first, the rest is side B.
void tape_share_out(tape_t *t);

// list: the folder of the tape, "sd:/Drawer/Mixtapes/". Both paths are full
// paths then; false if it cannot be a song of this card.
bool tape_full(const char *list, const char *name, char out[512]);
bool tape_relative(const char *list, const char *full, char out[512]);
// The range of a CUE song and its number and album, from its lines.
void tape_clip(const tape_t *t, int i, song_t *s, char album[TAPE_TITLE]);
#endif
