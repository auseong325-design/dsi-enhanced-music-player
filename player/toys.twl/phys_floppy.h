// The moving parts of a 3.5-inch floppy disk: the shutter on its spring, the magnetic sheet between two fleeces, and the
// head of a drive. Plain numbers in cm, seconds and radians; tested in tests/toys/floppy.c.
#ifndef TOY_PHYS_FLOPPY_H
#define TOY_PHYS_FLOPPY_H

#include <stdbool.h>
#include <stdint.h>

// ECMA-125: the spring pushes with 0.2 N when the shutter is shut and at most 1 N when it is open; 4.8 g of steel.
#define SLIDE_MAX 1.30f
#define SLIDE_PUSH 4170.f       // cm/s2 when shut
#define SLIDE_RATE 15900.f      // more of it for every cm
#define SLIDE_RUB 420.f
typedef struct { float x, v; bool held; float hand; } slide_t;          // x: how far open
typedef struct { float shut, open; } slide_hit_t;                       // speed at the stops, cm/s, 0 = none
// pull: what shaking does to it, along its opening way.
slide_hit_t slide_step(slide_t *s, float pull, float dt);

typedef struct { float a, w; } film_t;
void film_step(film_t *f, bool held, float by, float dt);               // held: turned by a finger, by radians in this step

// Reads tracks 0 to 79 in no order that means anything, for a few seconds, then comes to its end.
enum { HEAD_STAYS, HEAD_STEP, HEAD_SEEK, HEAD_DONE };
typedef struct { int track, left; float wait; uint32_t seed; int far; } head_t;     // far: tracks of the last move
void head_start(head_t *h, uint32_t seed);
int head_step(head_t *h, float dt);

#endif
