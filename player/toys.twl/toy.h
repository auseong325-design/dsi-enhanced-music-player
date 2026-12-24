// What every toy shares: how it is held and thrown about, its file, and the
// player around it (arm9/source/studio/toys.twl.c). One toy is one C file
// here, one maker in tools/toys and one line in all.c.
#ifndef TOY_TOY_H
#define TOY_TOY_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "gx.h"
#include "phys.h"
#include "snd.h"
#include "../arm9/source/studio/shell.h"

#define DT (1 / 240.f)

// ---- In the hand (body.c). Gravity is about 980 cm/s2; the desk leans away from the eye.
typedef struct {
    rot_t r, home;
    float w[3];                         // turning, radians/s, axes of the picture
    float at[2], v[2];                  // the toy follows the hand a little: shaking shakes it
    float to[2], move[2];               // where the hand holds it, how far it went since the last step
    bool held, homing;
    bool loose;                         // the hand has gone far enough to turn it
    int px, py;
    float past[16][2]; unsigned turn;   // how it turned in the last 16 steps
    float pull[3], jolt;                // gravity and shaking as its loose parts feel them (toy axes, cm/s2); how rough it is, 0..12
    float acc[2];
    float nod[3], nod_w[3];             // a push from its own parts: it gives way and comes back
} body_t;
void body_set(body_t *b, rot_t home);
void body_down(body_t *b, int x, int y);
void body_move(body_t *b, int x, int y);
void body_up(body_t *b);
void body_tilt(body_t *b, unsigned held);       // the cross
void body_step(body_t *b);
// A lid that shuts, a key that clicks, a lever that is pulled: the toy gives
// way by about speed / 40 radians and returns to where the hand left it.
// Never add such a push to w[]: what is not symmetric adds up there.
void body_nod(body_t *b, int axis, float speed);
mt body_mt(const body_t *b, float x, float y, float z);     // where it is drawn; x, y, z: its place in the picture

// ---- The file of a toy (pack.c), made by tools/toys. Sections start at multiples of 32 bytes.
enum { PACK_LIST, PACK_TEX, PACK_PAL, PACK_CLIP, PACK_GROUP, PACK_DATA, PACK_SOUND, PACK_SECTIONS = PACK_SOUND + 3 };
typedef struct { uint32_t at, size, crc, zero; } pack_section_t;
typedef struct { char magic[4]; uint32_t make, size, count; pack_section_t section[PACK_SECTIONS]; } pack_head_t;
typedef struct {
    void *block;
    const uint32_t *list;               // may be changed by gx_tint()
    const uint8_t *tex, *pal, *data;    // data: whatever the maker put there
    uint32_t tex_size, pal_size, data_size;
    bank_t bank;                        // for snd.c
    uint8_t *sound;
    uint32_t sound_room;
} pack_t;
enum { PACK_OK, PACK_MISSING, PACK_DAMAGED, PACK_FOREIGN, PACK_NO_MEMORY, PACK_AWAY };       // AWAY: not among what was carried
// make: NAME_MAKE of the generated header. Code and file are of one make, or it is not opened.
int pack_load(pack_t *p, const char *id, uint32_t make, int wear);
int pack_wear(pack_t *p, const char *id, uint32_t make, int wear);  // another state of its sounds
void pack_free(pack_t *p);
// Before the cartridge is lent to the USB sound: its file stays in memory until pack_put_back(), and nothing else is opened.
int pack_carry(const char *id, uint32_t make, int wear);
void pack_put_back(void);
bool pack_ready(const char *id, uint32_t make);         // false: something is carried, but not this one
extern const char *pack_rom;            // where the player was started from (argv[0]), or NULL
extern pack_t pack;                     // of the toy that is open

// ---- A toy
enum { PEN_ON, PEN_GO, PEN_OFF };
typedef struct {
    const char *id;                     // its file: toys/ID.toy
    uint32_t make;
    const char *ko, *en;                // the title strip
    const char *tip_ko[3], *tip_en[3];  // how to touch it, shown at first
    void (*enter)(void);                // the file is loaded; its static state may be from the last time
    void (*leave)(void);                // may be NULL, like everything below except step and draw
    void (*pen)(int what, int x, int y);            // below the title strip, up to 240 times a second
    void (*keys)(unsigned down, unsigned held, unsigned up);    // once a frame. Not: START, SELECT, shoulders, B
    void (*step)(void);                 // 240 times a second: movement and sound
    void (*frame)(void);                // once a picture, before draw
    void (*draw)(void);                 // from gx_begin() to the last part, without gx_end()
    void (*vblank)(void);               // gx_live() of pictures that changed
    void (*top)(bool all);              // its part of the upper sheet, about 10 times a second: see row()
    bool whole;                         // top() fills the whole sheet, also where the song would stand
    int (*menu)(const char *items[3]);  // up to three lines of its own in the START menu
    void (*chosen)(int i);
    void (*taste)(void);                // a sample sound, after the wear or the volume was changed
    void (*forget)(void);               // 'back to its place': everything as new
    void (*dark)(void);                 // the screens went dark (lid shut): nothing is called until they are back
    void (*card)(void);                 // the card is back while the toy lies in the drawer: write what still waits
    void *save; uint16_t save_size;     // kept on the card between two sessions, at most 64 bytes, no pointers
    bool b_is_key;                      // B belongs to the toy; holding it for half a second puts it down
    bool (*busy)(void);                 // true: B belongs to it just now, as with b_is_key
} toy_t;

enum { TOY_TAPE, TOY_PHONE, TOY_GLOBE, TOY_KEYS, TOY_FLOPPY, TOY_CD, TOY_CAPSULE, TOY_CAMERA, TOY_RINGS, TOY_SPRING, TOY_PINWHEEL,
       TOY_MUSICBOX, TOYS };
extern const toy_t *const toys[TOYS];   // NULL: not there
extern const toy_t *const toy_phone_2;  // the other telephone in the place of the first: one of the two lies in the drawer

// ---- The player around it (studio/toys.twl.c)
typedef struct {
    bool valid, playing;                // a song is chosen; it sounds
    bool remote;                        // it plays on the PC this console is connected to
    const char *title, *artist;         // UTF-8, never NULL
    uint32_t ms, len;                   // place and length, len 0 = unknown
    uint32_t id;                        // another number for another song
    float level;                        // how loud it is now, 0..1, smoothed
    float beat;                         // jumps to 1 on a beat, then falls to 0 within half a second
} tune_t;
const tune_t *tune(void);
enum { TUNE_PAUSE, TUNE_NEXT, TUNE_PREV };
void tune_key(int what);
void tune_seek(uint32_t ms);            // starts from there; the sound follows after some 100 ms
bool tune_cover(uint16_t *out, int size);               // size x size pixels, 0x8000 set; false: this song has no picture
uint32_t toy_ms(void);                  // since the drawer opened
float toy_random(void);                 // 0..1
void toy_changed(void);                 // its save[] changed: write it when it is put down
void toy_keep(void);                    // the same, written now: for what a power cut must not undo (a few ms of the card)
void toy_top(void);                     // draw the upper screen again soon
void toy_read(void);                    // the tips have been read: its part of the upper sheet from now on
// While the console is the PC's loudspeaker. No card: no file may be opened, read or written, and nothing can be
// saved; the toy says so (toy_no_card) instead of trying. No microphone: its timer has other work.
bool toy_card(void);
bool toy_mic(void);
void toy_no_card(void);                 // the notice for it
// Leaves the toys for another page of the drawer and comes back afterwards. It happens after the step that asks
// for it, so step() and pen() may call it; if the page does not open the toy just goes on.
void toy_go(int page, const char *arg);

// The sheet of the upper screen: x 8..248, y 40..186, colours T->text, T->sub, T->accent on T->panel. The page
// draws the song into its upper half; a toy has x 14..242, y 118..182, with .whole all from y 44 on.
// A line that is drawn only when it changed. slot: 0..35 of this toy (part()).
void row(int slot, int x, int y, int w, const char *text, uint16_t color, int align);
void row16(int slot, int x, int y, int w, const char *text, uint16_t color, int align);
// An area that is drawn only when key changed; it has been cleared then.
bool area(int slot, int x, int y, int w, int h, uint32_t key, bool all);

// Drawing there: a ring (r0 = 0: a disc) and a line.
void ring2(int cx, int cy, int r0, int r1, uint16_t c);
void line2(int x0, int y0, int x1, int y1, uint16_t c);
// Words into a picture of a toy (w x h pixels, h <= 64), over what is there: the player's own letters,
// so every script works. font: FONT_12 or FONT_16. hand: a little uneven, as written with a pen. Returns the width.
int words(uint16_t *px, int w, int h, int x, int y, int room, const char *text, int font, uint16_t ink, bool hand);

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

#endif
