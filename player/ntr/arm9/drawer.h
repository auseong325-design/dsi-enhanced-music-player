// The drawer on the DS: memos, drawings and the desk next to the music
// (docs/DSi-Music/Drawer.md). Its pages are a file like the decoders, in
// memory while the drawer is open (ntr/drawer/). Here is what stays: opening
// and closing it, the clock of its alarm, and the notes stuck to songs.
#ifndef NTR_DRAWER_H__
#define NTR_DRAWER_H__
#include <stdbool.h>
#include <stdint.h>
#include <nds.h>
#include "player.h"
#include "ui.h"
#include "../drawer/module.h"

// False with a reason (NULL: nothing to say). Nothing has changed then.
bool drawer_open(int page, const char **error);
bool drawer_active(void);
extern const drawer_ops_t *drawer;          // NULL: closed
bool drawer_close(bool anyway);             // false: a page could not be saved
// The timer or the alarm is due: opens the desk if it really rings.
bool drawer_ring(void);
const char *drawer_wanted(void);            // a file to show after the drawer, from the root, or NULL

// Once per pass of the main loop. calm: there is time for the card.
void drawer_idle(bool calm);
// The note over the upper screen. stage: the play page is on it.
void drawer_note(const pl_now_t *now, bool stage, bool calm);
void drawer_note_move(void);                // once per VBlank
void drawer_vblank(void);                   // interrupt: the note's sprites
extern uint8_t drawer_note_state;           // 0 = none, 1 = sliding, 2 = open, 3 = in the corner

// For the module (ntr/drawer/host.c), besides player.h and pages.h
int *drawer_errno(void);
bool drawer_spare(void);                    // the next song still gets its memory
bool drawer_show(const char *path);
// main.c
uint32_t drawer_clock(void);                // milliseconds since the start
void drawer_pump(void);
void drawer_touch(touchPosition *at);       // where the stylus was at the change the page is given
void drawer_volume(int v);
void drawer_fade(unsigned gain);            // of 32768
bool drawer_play(const char *path, uint32_t ms, bool paused);
bool drawer_play_list(const entry_t *list, int count, int start);
uint16_t *drawer_screen(int s);
const ui_snapshot_t *drawer_snapshot(void);
void drawer_files_changed(void);
#endif
