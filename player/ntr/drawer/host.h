// The DS player as the drawer sees it. Plain types only: this header is read
// by files with the DSi's headers and by files with the DS's.
#ifndef NTR_DRAWER_HOST_H
#define NTR_DRAWER_HOST_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "decoder.h"

enum { HOST_STOPPED, HOST_PLAYING, HOST_PAUSED };
typedef struct {
    bool valid;
    int state, index, count;        // index: place in the order of playing
    const char *path;
    const track_info_t *info;
    uint32_t pos_ms, len_ms, serial;
} host_now_t;
void host_now(host_now_t *n);
bool host_quiet(void);              // time for work on the card
bool host_loading(void);
void host_toggle(void);
void host_step(int by);             // -1, 1: previous, next song
void host_seek(uint32_t ms);
int host_volume(void);              // 0..31
void host_set_volume(int v);
void host_fade(unsigned gain);      // of 32768, over the volume; host_set_volume() ends it
int host_repeat(void);
void host_set_repeat(int mode);     // until the player's own setting is touched
bool host_shuffle(void);
void host_set_shuffle(bool on);
// Plays a file of the card in the list of its folder.
bool host_play(const char *path, uint32_t ms);
// Plays a list of paths below the card's root.
bool host_play_list(char *const *names, int count, int start);
// Song of the queue, in the order of playing. False behind the last.
bool host_queue(int at, char path[512]);
bool host_peek(int16_t *lr, uint32_t frames);
const uint16_t *host_cover(void);   // 96 x 96 of the audible song, or of the skin
const uint16_t *host_colors(void);  // finish_t of ntr/skin.c
const uint16_t *host_backdrop(void);
uint16_t *host_screen(int s);
bool host_english(void);
// What the bar at the top shows, folded into a number, and the bar itself.
uint32_t host_status_key(void);
void host_status(uint16_t *fb);
void host_tap(void);
void host_pump(void);               // the sound buffer, inside long work
void host_rest(bool on);             // lends the memory of the open song (player_rest)
bool host_spare(void);              // the next song still gets its memory
void host_files_changed(void);
bool host_show(const char *path);   // from the root: that file, after the drawer is closed
uint32_t host_queue_serial(void);
void host_queue_play(int at);
// A JPEG file of the card, fitted into w x h.
bool host_jpeg(const char *path, uint16_t *px, int w, int h);
#endif
