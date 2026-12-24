// The console next to a PC it is the speaker of: the PC's song in the place
// of the player's own, and what the drawer may do meanwhile. The page itself
// is drawn in experiments/wifi/pc_ui.inc.
#ifndef MUSIC_PC_DESK_H
#define MUSIC_PC_DESK_H
#include <stdbool.h>
#include <stdint.h>
#include "app.h"
#include "../../studio.twl/notes.h"

// The end of app_model(): the rest of the player asks for the PC's song in
// the same way as for its own.
void pico_usb_model(app_model_t *m);
void pico_usb_media(const app_model_t *m);      // in the place of media_update(): cover and lyrics
// The song of the PC as something this console plays, for the songs of the
// month. NULL: it is not the speaker of a PC.
const now_playing_t *pico_usb_heard(void);
// Enough of the PC's sound is ready for a moment of drawing.
bool pico_usb_relaxed(void);
// The title, artist and length as a note remembers them. Two players rarely
// agree on the last second: the neighbours are tried. More than one song
// that fits is none.
uint32_t pico_usb_tag(const app_model_t *m);
// A note the PC sent, until it is put away. color: of its paper. saved: it
// lies in the drawer, or goes there after the connection (MEMO_LATER).
enum { MEMO_LOST, MEMO_SAVED, MEMO_LATER };
const char *pico_usb_memo(unsigned *color, unsigned *saved, uint32_t *revision);
void pico_usb_memo_away(void);
// The page with the large buttons is up: next to the sound of the PC, or as
// its remote control over Wi-Fi (pc_desk_air), where the sound is the PC's.
bool pc_desk_on(void);
bool pc_desk_air(void);
bool pc_desk_offered(void);                     // Wi-Fi brings a song
void pc_desk_remote(bool on);                   // the user opens it, or goes back to the Wi-Fi page
// An action for the PC over Wi-Fi. False: it is the player's own.
bool pc_desk_do(int act, int32_t arg);

// ---- the drawer on the cartridge the cable has (carry.twl.c) ----
enum { CARRY_NOTES = 16 };
// A file below Drawer/ out of the memory, from malloc with a 0 behind it. NULL: not there.
void *pico_usb_file(const char *path, size_t *n);
bool pico_usb_small(const char *path, uint16_t *px);    // the same for a picture, 96 x 72
// Keeps the file of a new note until the card is back, and names it. False: no room.
bool pico_usb_write(note_t *note, const char *end, const void *data, size_t size);
unsigned pico_usb_waiting(unsigned *put);       // notes in memory. put: written after the last connection
void pico_usb_waits(void);                      // every frame
// The page with the large buttons (pc_ui.inc): every key and touch of it.
void ui_pc_page(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, uint32_t rep);
#endif
