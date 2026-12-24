// The movement of the music box and its tunes. Plain numbers without console
// calls, tested on a PC (tests/toys/musicbox.c).
//
// One turn of the cylinder is one tune. A worm of one thread on the crank
// turns a wheel of 16 teeth on the cylinder: 16 turns of the hand. A pin
// takes its tooth along, bends it, and lets go of it: that is the note.
#ifndef TOY_PHYS_MUSICBOX_H
#define TOY_PHYS_MUSICBOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---- Tunes
enum { MB_NOTES = 18, MB_STEPS = 144, MB_LEAST = 16, MB_NAME = 72, MB_TEXT = 12288 };
typedef struct {
    uint32_t pin[MB_STEPS];             // bit n: tooth n, 0 = the lowest
    int16_t steps, tempo;               // tempo: steps a minute
    uint8_t beat, bar;                  // steps in a beat, beats in a bar
    char title[MB_NAME], by[MB_NAME];   // "한국어|English", or one for both
} mb_tune_t;
extern const char *const mb_note[MB_NOTES];
void mb_clear(mb_tune_t *t, int steps);
// A text file, one step a line. Whatever cannot be read is skipped; false: there is no step in it.
bool mb_read(mb_tune_t *t, const char *text, size_t n);
size_t mb_write(const mb_tune_t *t, char *out, size_t size);    // bytes, 0 = it does not fit (MB_TEXT always does)
void mb_word(char *out, size_t size, const char *both, bool english);

// ---- The movement
#define MB_WORM 16
#define MB_PLAY .20f                    // radians the crank turns before the worm meets the other side of the wheel
#define MB_LEAD .42f                    // a pin meets its tooth this much of a step before the note
#define MB_WOUND 200.f                  // a full spring: seconds of music
enum { MB_TOUCH, MB_PLUCK, MB_CLACK };  // the pin meets the tooth; lets it go; passes it backwards
typedef struct { uint8_t what; int16_t step; float hard; } mb_hit_t;   // hard 0..1, from the speed
typedef struct {
    float at;                           // which step stands at the comb, 0 <= at < steps
    float speed;                        // steps a second, negative = backwards
    float crank, crank_w;               // radians, positive = the way that plays
    float lash;                         // 0 .. MB_PLAY: where the worm stands between two teeth
    float spring;                       // seconds left
    float fan;                          // of the governor, radians
    bool runs;                          // the spring drives; the crank stands still
    float drive;                        // of the spring now, 0..1
} mb_move_t;
// goal: the speed the hand wants of the crank, radians/s (ignored while the spring drives).
// Returns the number of things that happened, at most max.
int mb_step(mb_move_t *m, const mb_tune_t *t, float goal, mb_hit_t *hit, int max, float dt);
float mb_ratio(const mb_tune_t *t);     // steps for one radian of the crank

#endif
