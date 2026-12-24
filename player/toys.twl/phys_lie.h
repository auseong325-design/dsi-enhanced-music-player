// The screen of the lying telephone turns on a cam with a spring: it rests
// upright (0) and lying (90 degrees), and falls to the nearer one when the
// thumb lets go. Plain numbers, tested on a PC (tests/toys/lie.c).
#ifndef TOY_PHYS_LIE_H
#define TOY_PHYS_LIE_H

#include <stdbool.h>

#define ROLL_LIE 90.f
#define ROLL_OVER 45.f
typedef struct { float a, w; bool held; float hand; int drive; } roll_t;   // degrees, degrees/s; drive: -1 up, 1 down, 0 only the spring
typedef struct { float up, lie; bool over; } roll_hit_t;                    // speed at the catch, 0 = none
roll_hit_t roll_step(roll_t *s, float dt);
static inline bool roll_rests(const roll_t *s) { return !s->held && s->w == 0 && (s->a <= 0 || s->a >= ROLL_LIE); }

#endif
