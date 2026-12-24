// The capsules in the box of the machine: balls of one size that roll, knock
// and pile up. Whole numbers only (no floats on this processor), 60 steps a
// second. Lengths: 4096 = one unit of the model (4 cm).
#ifndef TOY_PHYS_CAPSULE_H
#define TOY_PHYS_CAPSULE_H

#include <stdbool.h>
#include <stdint.h>

enum { CAPS = 20, CAP_R = 2458, CAP_STEPS = 60 };       // .60 units
enum { CAP_OUT, CAP_IN, CAP_SINKS };                    // SINKS: it lies in a hole of the rotor and goes down
typedef struct {
    int32_t p[CAPS][3], v[CAPS][3];     // place, way in one step
    int32_t w[CAPS][3];                 // turning, 4096 = one radian a step
    int16_t r[CAPS][9];                 // how it stands, 16384 = 1, row by row
    uint8_t is[CAPS];
    int32_t room[3];                    // half width, height, half depth, as the balls' middles have it
    int32_t felt[3];
    int calm, alone;                    // steps without movement, and since something was done to it
    bool asleep;
    uint32_t seed;
} caps_t;
typedef struct { int hard, x; } cap_hit_t;              // speed of the knock and its place from left to right

void caps_reset(caps_t *c, float wide, float high, float deep);     // half, whole, half: the room inside
void caps_put(caps_t *c, int i);                        // dropped in from above
// pull: the way gravity and shaking add in one step; wheel: turning of the
// plate below them in one step. Hardest knock in *hit; false when nothing moves.
bool caps_step(caps_t *c, const int32_t pull[3], int wheel, cap_hit_t *hit);
int caps_lowest(const caps_t *c, int but_not);          // one that lies on the plate, -1 = none

#endif
