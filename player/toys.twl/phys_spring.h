// A plastic walking spring: 24 coils, kept as 13 stiff rings two coils apart
// with springs between them (stretching, sliding, leaning), as in Holmes,
// Borum, Moore, Plaut and Dillard, "Equilibria and Instabilities of a Slinky"
// (2014). It moves in one plane. Whole numbers only (16.16; centimetres,
// seconds, radians); no console calls, tested on a PC (tests/toys/spring.c).
#ifndef TOY_PHYS_SPRING_H
#define TOY_PHYS_SPRING_H

#include <stdbool.h>
#include <stdint.h>

typedef int32_t fx;
#define FX(v) ((fx)((v) * 65536.0))

enum { LINKS = 12, BARS = LINKS + 1, SPRING_HITS = 6 };
// Half the size of a real one (80 mm across, 6 cm closed), so it falls with half of gravity.
#define COIL_R 1.75
#define COIL_H .13
#define CLOSED (2 * COIL_H)             // two coils
#define ROOM_X 7.2                      // on the desk

typedef struct { fx x, y, a, vx, vy, w; } bar_t;        // a: direction of the axis there, from the first coil to the last
typedef struct { bool on; int8_t bar; fx x, y, turn, was; } grip_t;     // a hand: which bar, where it wants to be
typedef struct { int n; fx x, top; } leg_t;             // so many rings, one flat on the other; their middle; how high
typedef struct { uint8_t link; fx hard; } spring_hit_t; // cm/s; link LINKS: the ground
typedef struct {
    bar_t b[BARS];
    grip_t hand[2];                     // 0 the user's, 1 the one that lifts an end over by itself (or the second palm)
    grip_t foot[2];                     // the first and the last coil, put down flat: it sticks until it is pulled hard; was: for how many steps
    fx c[BARS], s[BARS];                // cosine and sine of a
    bool shut[LINKS], met[LINKS], down[BARS];   // the two coils touch; they lie flat on each other; it lies on the ground
    unsigned held;                      // the rings in hands, one bit each
    uint8_t rank[BARS];                 // how many rings away from what holds it up: that one gives way last
    // lifting an end over
    bool lift; int lift_t, lift_len; fx from[3], to[3], arch;
    int8_t pour, way; int pour_t;       // then the coils run over to the last (1) or to the first one (-1); to the right (1) or left
    int steps; fx far;                  // so many more, so far each
    unsigned landed;                    // how often an end has come down
    // endless stairs, going down to the right: each one deep x high, the one from x = left on at height 0
    bool stairs; fx left, deep, high;
    bool palms;                         // both ends lie on hands: no desk
    int still, loose;                   // steps without movement; steps since it fell over
    int laid, knot;                     // steps that the end in the hand lies still on the ground; that two rings are in each other's place
    int bow;                            // for how many steps it has stood on two feet
    int same; int16_t was[BARS][2];     // steps since a ring left its place; the places then (1/256 cm)
    leg_t leg[2];                       // what stands on the first and on the last coil
    spring_hit_t hit[SPRING_HITS]; int hits;    // of the last step
} spring_t;

void spring_reset(spring_t *s, fx x);                   // a closed stack on the ground at x
void spring_palms(spring_t *s, fx x0, fx y0, fx x1, fx y1);     // between two hands, all of it on the first
void spring_step(spring_t *s, fx pull_x, fx pull_y);    // 240 times a second; gravity and shaking, cm/s2: (0, -490) at rest
fx spring_ground(const spring_t *s, fx x);
void spring_take(spring_t *s, int hand, int bar);       // a hand takes hold of a ring
void spring_aim(spring_t *s, int hand, fx x, fx y);
void spring_let(spring_t *s, int hand);
int spring_near(const spring_t *s, fx x, fx y, fx reach);       // the ring under a finger, ends first; -1: none
int spring_rear(const spring_t *s, int way);            // the end that goes over next: the one on top, or the one behind
// Over it goes: steps times to the right (1) or left (-1), far each time (on stairs: one stair). False: it is in a hand.
bool spring_go(spring_t *s, int way, fx far, int steps);
bool spring_stacked(const spring_t *s);                 // it stands closed
int spring_behind(const spring_t *s, int way);          // how many rings still lie on the foot it is leaving
void spring_shift(spring_t *s, fx dx, fx dy);
fx spring_length(const spring_t *s);                    // along its middle
fx sine(fx a);

#endif
