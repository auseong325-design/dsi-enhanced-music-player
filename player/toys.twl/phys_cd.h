// How a jewel case and its disc move. Plain numbers: cm, seconds, radians; the lid in degrees. Tested in tests/toys/cd.c.
#ifndef TOY_PHYS_CD_H
#define TOY_PHYS_CD_H

#include <stdbool.h>
#include <stdint.h>

#define COVER_STOP 122.f
typedef struct { float a, w; bool held; float hand; } cover_t;          // a: how far open, hand: where the finger wants it
typedef struct { float shut, stop; bool loose; } cover_hit_t;           // speed at either end in degrees/s; loose: out of its notch
cover_hit_t cover_step(cover_t *s, float dt);

// A disc spinning on a fingertip: w > 0 turns against the clock. It nods quickly after a push and leans slowly as it tires.
typedef struct { float a, w, nut, nut_at, lean_at, x, y; } top_t;       // x, y: how it leans, radians
void top_push(top_t *s, float w);                                       // its new speed
void top_step(top_t *s, bool held, float by, float dt);                 // held: led by a finger, by radians in this step

// Where a player reads: seconds from the start of the disc -> radius in cm, and turns a minute at 1.25 m/s.
float disc_radius(float s);
float disc_rpm(float radius);
#define DISC_END 3265.f         // recorded up to 5.2 cm: 54 minutes

#endif
