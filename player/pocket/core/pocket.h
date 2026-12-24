// A telephone of 2004 as rules only: its screens, the service behind the key
// in the middle, the bill, and the game that was bought there. No picture, no
// sound and no console in here. Standard C and whole numbers, so the same
// keys at the same steps end the same everywhere.
//
// The doors: key, body, song (and clock), step, what stands in pocket_t for a
// skin to draw, sounds and wishes for the shell to carry out, load and save.
#ifndef POCKET_H
#define POCKET_H

#include <stdbool.h>
#include <stdint.h>
#include "../games/plane.h"

enum { POCKET_SECOND = 240 };                               // steps in a second

enum { PK_0, PK_1, PK_2, PK_3, PK_4, PK_5, PK_6, PK_7, PK_8, PK_9, PK_STAR, PK_HASH,
       PK_OK, PK_UP, PK_DOWN, PK_LEFT, PK_RIGHT, PK_MENU, PK_SOFT, PK_CALL, PK_END, PK_KEYS };

// What the screen shows. LINK: the service is being called. CUT: and somebody wants out of it.
enum { PS_IDLE, PS_DIAL, PS_CALL, PS_LINK, PS_CUT, PS_HOME, PS_OFFER, PS_GET, PS_BILL, PS_NOTICE, PS_REST, PS_MINE, PS_PLAY, PS_SCREENS };
enum { PM_NONE, PM_ESCAPED, PM_NO_ANSWER, PM_EMERGENCY };   // two lines over the clock for a moment

// Sounds to make, one bit each.
enum { PZ_LINK = 1, PZ_HOME = 2, PZ_CUT = 4, PZ_FREE = 8, PZ_NOTE = 16, PZ_GOT = 32, PZ_NO = 64, PZ_FLAP = 128, PZ_PASS = 256,
       PZ_CRASH = 512, PZ_RECORD = 1024, PZ_START = 2048, PZ_PAID = 4096 };
// Wishes about the music.
enum { PA_NONE, PA_PAUSE, PA_NEXT, PA_PREV };

// The bill, in won. A month never passes the cap: the service rests instead. One note at the first line,
// nothing owed, nobody scolds, and no record of who spent most.
enum { POCKET_BASE = 14000, POCKET_NOTES = 21, POCKET_NOTE = 30, POCKET_GAME = 2000, POCKET_CAP = 30000, POCKET_TELL = 20000, POCKET_KB = 150 };
enum { POCKET_BESTS = 40, POCKET_SAVE = 32 + 6 * POCKET_BESTS };

typedef struct {
    // kept
    bool off;                               // the service is switched off: the game is simply there, no bill
    bool owned, bought, told;               // the game is there; its price is on this month's bill; the note of this month has come
    int month;                              // year * 12 + month - 1
    int32_t money;                          // of this month, in half won
    int escape, escape_money;               // the fastest way out: steps, half won; 0 = none
    int top;                                // the best flight of all
    struct { uint32_t song; uint16_t best; } best[POCKET_BESTS];    // the songs flown last come first
    // now
    int screen, since;                      // steps on this screen
    int at;                                 // the marked line
    uint32_t clock;
    int packets, session;                   // of this call; half won
    int hits, cut_at;                       // END pressed how often, since when
    int kb;                                 // of the download, in 1/256
    int message, message_time;
    int escaped, escaped_money;             // this time
    bool fastest, record;
    char number[16];
    bool tone;                              // the other telephone is ringing
    bool open, lying, paused, by_itself;    // by_itself: the screen lay down for the game and gets up after it
    int pose;                               // how the screen wants to stand: 0 up, 1 lying, -1 as it is
    int year, mon, day, week, hour, minute;
    uint32_t song;
    char title[96];
    bool has_song, playing;
    uint32_t flying;                        // the song of this flight
    plane_t plane;
    unsigned sounds;
    int ask;
    bool changed;                           // something to save
    unsigned fresh;                         // another number for another picture (the flight moves always)
} pocket_t;

void pocket_new(pocket_t *p);
bool pocket_load(pocket_t *p, const uint8_t *from, int size);       // false: not such a save, everything as new
int pocket_save(const pocket_t *p, uint8_t to[POCKET_SAVE]);        // bytes, little end first
void pocket_switch(pocket_t *p, bool on);                           // the service

void pocket_key(pocket_t *p, int key, bool down);
void pocket_body(pocket_t *p, bool open, bool lying);               // how it stands now, once a movement has ended
void pocket_song(pocket_t *p, const char *title, const char *artist, bool playing);     // NULL: no song
void pocket_clock(pocket_t *p, int year, int month, int day, int week, int hour, int minute);
void pocket_step(pocket_t *p);
unsigned pocket_sounds(pocket_t *p);                                // since the last call
int pocket_ask(pocket_t *p);

int pocket_won(int32_t half);
int pocket_best(const pocket_t *p, uint32_t song);
static inline bool pocket_online(const pocket_t *p) { return p->screen >= PS_LINK && p->screen <= PS_GET; }

#endif
