// The drawer: writing, drawing and keeping things next to the music. This is
// all the rest of the player knows about it (MODE_STUDIO in app.h).
#ifndef MUSIC_STUDIO_H
#define MUSIC_STUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "app.h"

// Pages. STUDIO_LAST opens what was open last.
enum { STUDIO_HOME, STUDIO_MEMO, STUDIO_STICKY, STUDIO_PAINT, STUDIO_DIARY, STUDIO_FLIP, STUDIO_TAPE, STUDIO_SYNC,
       STUDIO_VOICE, STUDIO_PHOTO, STUDIO_BROWSE, STUDIO_DESK, STUDIO_STAMP, STUDIO_RENAME, STUDIO_REPLAY, STUDIO_TOYS,
       STUDIO_SCAN, STUDIO_MONTH, STUDIO_PAGES };

// arg: a file (its full path), or NULL for something new. False with a
// notice if the page cannot open; nothing has changed then.
bool studio_open(const app_model_t *m, int page, const char *arg);
// Before that: the keys it was asked for with, or KEY_TOUCH (letters.h).
void letters_pressed(uint32_t down);
// Saves what is open. False: the page stays, for example on a full card.
// anyway: leave it even then.
bool studio_close(bool anyway);
bool studio_active(void);
void studio_input(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, uint32_t rep);
// Every frame while the drawer is open. True = something moved, redraw.
bool studio_tick(void);
void studio_draw(const app_model_t *m);
// Redraw every frame: a stroke or a drag is in progress.
bool studio_busy(void);
// Pages that answer within a few milliseconds: called again and again between
// two frames, while there is sound enough. False: nothing open needs it.
bool studio_quick(void);
// Where the player was started from (argv[0]), or NULL: the toys lie in this file.
extern const char *pack_rom;
// The player was started from the cartridge that is about to become the PC's
// loudspeaker: the toys come into memory, the last one first. False: there is
// no room for any. Afterwards put_back() frees it and saves what they remember.
bool toys_carry(void);
bool toys_carried(void);
void toys_put_back(void);
// The user asked to go back to the music.
bool studio_done(void);
// The lid was closed or the screens went off.
void studio_rest(void);

// The player's side. One lookup when the song changes; a sticky note on the
// upper screen of the play page and of a book's page.
void studio_begin(const char *root);            // once, when the card is ready
void studio_background(void);                   // idle time: reads one month
void studio_card_back(void);                    // the PC gave the cartridge back: writes what had to wait
void studio_song(const app_model_t *m);         // after each redraw
void studio_frame(void);                        // once a frame: the note moves
int studio_song_notes(void);                    // notes pinned to the audible song
uint16_t studio_page_note(void);                // colour of the note on the open page or picture, 0 = none
void studio_refresh(void);
// Both screens as one PNG file in the drawer. True if it was saved.
bool studio_screenshot(const app_model_t *m, char *name, int size);
// A file of the card into the drawer's trash.
bool studio_trash(const char *path);

// app.c, for the drawer: what a note sticks to besides a song. The page of
// the open book, the open picture, or the file under the cursor of the list,
// as a path from the card's root and a stretch from..to. Returns the pin of
// notes.h, 0 = nothing.
int app_here(char *path, size_t size, uint32_t *from, uint32_t *to);
int app_pin(const char *path);                  // the pin for a file: by its kind
// Leave the drawer and open this file (from the root) there.
bool app_show(const char *path, uint32_t at);
void app_tap(void);                             // the click of a button
unsigned app_gain(void);                        // the volume the music has now, 32768 = full
void app_files_changed(void);

#endif
