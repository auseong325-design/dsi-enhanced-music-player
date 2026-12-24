// What the drawer holds: files under Drawer/YYYY-MM and, for each month, a
// readable month.ini with the date, the song that was playing and the place a
// note is pinned to. Those files are the only truth. The list in memory is
// made from them, one month at a time.
#ifndef STUDIO_NOTES_H
#define STUDIO_NOTES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DRAWER "Drawer/"

enum { NOTE_TEXT, NOTE_STICKY, NOTE_PAINT, NOTE_DIARY, NOTE_FLIP, NOTE_VOICE, NOTE_PHOTO, NOTE_OTHER, NOTE_KINDS };
enum { PIN_NONE, PIN_SONG, PIN_PAGE, PIN_PHOTO, PIN_LIST, PIN_HOME, PIN_COVER, PIN_KINDS };
enum { NOTES_MAX = 2000, NOTES_PER_TARGET = 8, NOTES_TRASH = 30, NOTE_PATH = 80 };
enum { TIME_UNKNOWN = 0xffffffffu };    // note_t.at: pinned to the whole song or book

typedef struct {
    uint32_t song, tag;     // song path and title/artist/length, folded and hashed. 0 = none
    uint32_t at;            // milliseconds in the song, or a position in the book
    uint32_t date;          // minutes since 2000-01-01, 0 = unknown
    uint32_t name;          // offset of "YYYY-MM/file" in the pool
    uint8_t kind, pin, color, flags;
} note_rec_t;
enum { NOTE_TRASHED = 1, NOTE_LISTED = 2 };

typedef struct {
    char file[NOTE_PATH];   // "2026-12/1223-2114.txt", below Drawer/
    uint8_t kind, pin, color, weather;
    uint32_t date, at, len; // len: the song's length in seconds
    uint32_t gone;          // moved to the trash at
    char song[256];         // path from the card's root; for a pin also a book or picture
    char title[96], artist[64], from[256];
} note_t;

// Minutes since 2000. 0 if the clock is not set.
uint32_t notes_minutes(int year, int month, int day, int hour, int minute);
void notes_date(uint32_t minutes, int *year, int *month, int *day, int *hour, int *minute);
int notes_weekday(int year, int month, int day);    // 0 = Sunday
int notes_days(int year, int month);

// root: "sd:/" or "fat:/". Forgets the list and looks for the months.
bool notes_open(const char *root);
void notes_close(void);
const char *notes_root(void);
// Reads one more month, the latest first. False when all are read.
bool notes_scan(void);
bool notes_ready(void);
int notes_count(void);
const note_rec_t *notes_at(int i);      // newest first, trash last
const char *notes_name(const note_rec_t *r);
void notes_path(const note_rec_t *r, char *out, size_t size);
int notes_find(const char *file);       // index, or -1
uint32_t notes_hash(const char *path);
uint32_t notes_tag(const char *title, const char *artist, uint32_t seconds);
// Notes pinned to a song, a book or a picture. A song that moved is found by
// its title, artist and length. Returns how many (at most max).
int notes_pinned(uint32_t song, uint32_t tag, int out[], int max);
// The newest cover drawn for the song, or else for its folder (the hash of
// "Music/Album/"). -1 = none.
int notes_cover(uint32_t song, uint32_t tag, uint32_t folder);

// Everything month.ini knows about a file.
bool notes_info(const char *file, note_t *out);
// Picks a free name for now ("2026-12/1223-2114.txt") and makes the folders.
bool notes_name_new(uint32_t minutes, const char *extension, char out[NOTE_PATH]);
// Writes the entry of a file that exists, and lists it.
bool notes_put(const note_t *note);
// Only writes the entry. Between begin and end, for several of one month, it
// is changed in memory and end writes them all at once, or none.
bool notes_save(const note_t *note);
bool notes_begin(const char *month);
bool notes_end(bool write);
// Only lists it: a note that lies in memory until the card can be written.
bool notes_show(const note_t *note);
// Move to Drawer/Trash and back. The oldest leave when there are more than 30.
// The entry is written before the file moves, so a power cut loses neither.
bool notes_trash(const char *file, uint32_t now);
bool notes_restore(const char *file);
bool notes_erase(const char *file);     // from the trash, for good
// Any file of the card (path from the root) into the same trash.
bool notes_trash_file(const char *path, uint32_t now);
// Either of them, only on the card: the list may be open. "2026-12/a.png", or
// from the root with a slash, "/Drawer/Todo.txt". Nothing leaves the trash.
bool notes_put_away(const char *file, uint32_t now);
// Finishes the saves that a power cut stopped, in a month, or "" for the files
// beside the months and for a page that was on its way to the trash.
// notes_scan does it by itself.
bool notes_recover(const char *month);
// A file was renamed or removed by the caller.
void notes_forget(const char *file);

#endif
