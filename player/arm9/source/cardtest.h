// How quickly a card gives its data while the music goes on: read only, with
// one file of the user. The page is in ui_diagnostics.inc, the loop in app.c.
#ifndef MUSIC_CARDTEST_H
#define MUSIC_CARDTEST_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool on;                // something plays
    uint32_t waiting;       // ms of sound that is ready
    uint32_t gaps;          // times it ran dry, counted since the start of the player
} card_sound_t;
typedef struct {
    uint32_t kib_s;                 // one piece after the other
    uint32_t seek_us, seek_max_us;  // a small piece from somewhere else in the file
    uint32_t low_ms, gaps;          // of the sound during both, with music
    bool music, failed, cancelled;
} card_report_t;
enum { CARD_BROKEN, CARD_GAPS, CARD_SLOW, CARD_FAIR, CARD_GOOD };

// step: called between two reads, the music goes on there. False ends it.
bool cardtest_run(const char *path, card_report_t *out, void (*sound)(card_sound_t *now), bool (*step)(unsigned percent));
unsigned cardtest_verdict(const card_report_t *r);
#endif
