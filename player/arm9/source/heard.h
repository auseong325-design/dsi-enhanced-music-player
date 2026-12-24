// What was heard and where it stopped: small text files in _dsimusic/ that
// the player and the Windows app (tools/desktop/SyncHeard.cs) both read and
// write. Both sides are tested on the same files (tests/sync). All of them
// are records of storage.c: "#DSM1 length crc", written as .tmp, the last one
// kept as .bak.
//
// _dsimusic/resume.dat, the song of the PC and its position
//   resume=1
//   when=14183934        minutes since 2000-01-01, local time
//   at=192400            milliseconds
//   len=251              seconds, 0 = unknown
//   done=0               1: taken or refused, not offered again
//   song=Music/a.mp3     from the root of the card, empty = not known there
//   title=...
//   artist=...
// The other direction needs no file of its own: path= and pos_ms= of
// _dsimusic.cfg are the song and the position of the console.
//
// _dsimusic/heard.dat, the switch: heard=1, on=0 or 1, me=<8 hex digits>, the
// name under which this card counts.
//
// _dsimusic/heard/YYYY-MM.dat, what was heard in a month
//   #heard 1 2026-12
//   gone <tab> me
//   me <tab> count <tab> days <tab> last <tab> len <tab> cue <tab> path <tab> title <tab> artist
// me: who counted, 8 hex digits. days: bit 0 = the 1st, 8 hex digits. last:
// minutes since 2000. cue: first CD frame of a part of a file, else 0.
// gone: this side deleted its history and counts under another name since.
// These lines come first, in the order of the names, and most files have none.
//
// Every side counts only in rows of its own. To merge two files, the rows of
// the same side and song become one with the larger count, all days and the
// later date. Doing it again changes nothing, so nothing is ever counted
// twice. The song's total is the sum over the sides. The marks of both files
// are kept, and the rows of a side with a mark dropped, so what was deleted
// does not come back from the other file.
//
// A month has room for HEARD_ROWS rows and HEARD_BYTES bytes. When there are
// more, the sides take turns in the order of their names, and each keeps by
// turns the song it heard last and the one it heard most of those left, until
// the next one has no room. So a new song stays long enough to be counted
// again, no side pushes the other out, and the order of merging does not
// matter. The PC decides the same way.
#ifndef MUSIC_HEARD_H
#define MUSIC_HEARD_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { HEARD_PATH = 256, HEARD_TITLE = 96, HEARD_ARTIST = 64 };     // with the zero
// ROOM and TEXT: two full files while they are merged.
enum { HEARD_ROWS = 500, HEARD_BYTES = 60000, HEARD_ROOM = 1000, HEARD_TEXT = 128000, HEARD_GONE = 200 };

typedef struct {
    char song[HEARD_PATH], title[HEARD_TITLE], artist[HEARD_ARTIST];
    uint32_t when, at, len;
    bool done;
} resume_t;
enum { RESUME_BYTES = 640 };
bool resume_parse(const char *text, size_t n, resume_t *r);
size_t resume_text(const resume_t *r, char out[RESUME_BYTES]);
bool resume_load(const char *root, resume_t *r);
bool resume_save(const char *root, const resume_t *r);

typedef struct {
    uint32_t me, count, days, last, len, cue;
    uint32_t path_hash, title_hash, artist_hash;
    uint32_t path, title, artist;       // offsets into text
} heard_row_t;
typedef struct {
    int year, month, count, gones;
    uint32_t used;
    bool changed, full;                 // full: a merge ran out of text room
    uint32_t gone[HEARD_GONE + 1];
    heard_row_t row[HEARD_ROOM];
    uint16_t last[HEARD_ROOM], most[HEARD_ROOM], turn[HEARD_ROOM];  // to choose what stays
    char text[HEARD_TEXT];
} heard_month_t;                        // about 182 KB, from big_alloc()
typedef struct {
    const char *path, *title, *artist;  // path from the root of the card
    uint32_t len, cue;
} heard_song_t;

void heard_clear(heard_month_t *m, int year, int month);
// Adds the rows of a file or of a part of one. False: not such a text, or of
// another month or a later version. Damaged lines are skipped.
bool heard_merge(heard_month_t *m, const char *text, size_t n, void (*pump)(void));
// Side me deleted its history: a mark for it, and no rows of it from now on.
void heard_forget(heard_month_t *m, uint32_t me);
bool heard_gone(const heard_month_t *m, uint32_t me);
void heard_add(heard_month_t *m, uint32_t me, const heard_song_t *s, uint32_t now);
// The file's text without the header of storage.c. Rows that have no room are
// dropped as described above. out: HEARD_BYTES + 1.
size_t heard_text(heard_month_t *m, char *out, void (*pump)(void));
typedef struct { int row; uint32_t count, days, last; } heard_top_t;
int heard_top(const heard_month_t *m, heard_top_t *out, int max, void (*pump)(void));
static inline const char *heard_str(const heard_month_t *m, uint32_t at) { return m->text + at; }

enum { HEARD_NONE, HEARD_OK, HEARD_FOREIGN };       // foreign: leave that file alone
int heard_load(const char *root, heard_month_t *m, int year, int month, void (*pump)(void));
bool heard_save(const char *root, heard_month_t *m, void (*pump)(void));

typedef struct { bool on; uint32_t me; } heard_switch_t;
bool heard_switch_load(const char *root, heard_switch_t *s);
bool heard_switch_save(const char *root, const heard_switch_t *s);

// A song counts once it was heard for 30 seconds, or half of it if it is
// shorter than a minute. Starting it again counts again.
typedef struct { uint32_t song, played, pos; bool counted; } heard_ear_t;
bool heard_listen(heard_ear_t *e, uint32_t song, uint32_t pos_ms, uint32_t len_ms, uint32_t passed_ms);
#endif
