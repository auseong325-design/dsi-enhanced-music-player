// How the loose parts of the toys move. Plain numbers in centimetres,
// seconds, degrees and gram-force; no console calls, so the same file is
// tested on a PC (tests/test_toys.c).
#ifndef TOY_PHYS_H
#define TOY_PHYS_H

#include <stdbool.h>
#include <stdint.h>

// A part with play inside a housing (a cassette hub has 1.0 to 1.9 mm of it).
typedef struct { float p[3], v[3]; } loose_t;
// Speed of the hardest knock in this step, 0 = none.
float loose_step(loose_t *s, const float pull[3], const float room[3], float bounce, float dt);

// Two reels and one tape: 16 micrometres (C60), hub 21.7 mm across, 47.625 mm/s.
#define REEL_HUB 1.085f
#define REEL_SPEED 4.7625f
#define REEL_LENGTH 8573.f
#define SLACK_MAX 9.f
typedef struct { float on[2]; float turn[2]; float slack; } reel_t;     // cm of tape on each hub, angle in radians, loose tape
float reel_radius(float cm);
// Turns hub h by a (radians, positive = takes tape up). Returns the tape
// moved in cm; short of a when it runs out or jams.
float reel_wind(reel_t *r, int h, float a);

// A lid with an over-centre spring: by hand below over, the spring drives it on.
#define LID_OPEN 155.f
#define LID_OVER 45.f
typedef struct { float a, w; bool held; float hand; } lid_t;
typedef struct { float shut, open; bool over; } lid_hit_t;              // speed of the stop in degrees/s, 0 = none
lid_hit_t lid_step(lid_t *s, float dt);

// Key switches: 4 mm of travel, force against travel as measured.
enum { SW_LINEAR, SW_TACTILE, SW_CLICKY, SW_BAR, SW_KINDS };
enum { SW_TOUCHED = 1, SW_SNAPPED = 2, SW_BOTTOM = 4, SW_RETURNED = 8, SW_TOP = 16 };
typedef struct { float x, v; bool snapped, touched, low; } sw_t;
float sw_force(int kind, float x, bool down);                           // gf
unsigned sw_step(sw_t *s, int kind, float finger, float dt);            // what happened in this step

// A chain of beads on a strap, in the space of the picture.
enum { STRAP_N = 11 };
typedef struct { float p[STRAP_N][3], q[STRAP_N][3]; } strap_t;
void strap_reset(strap_t *s, const float at[3], float link);
float strap_step(strap_t *s, const float at[3], float link, float dt);  // speed of the fastest bead against its neighbour

// Snow in water. The globe turns, the water follows later, the flakes sink at 8 mm/s.
enum { FLAKES = 64 };
typedef struct { float p[FLAKES][3], eddy[FLAKES][3]; float water[3], swirl; float bubble[3], bv[3]; uint32_t seed; } snow_t;
void snow_reset(snow_t *s);
// down: which way is down inside the globe (unit); spin: how the globe
// turns, in its own axes; jolt: how hard it is shaken.
void snow_step(snow_t *s, const float down[3], const float spin[3], float jolt, float dt);
int snow_lying(const snow_t *s);
#define GLOBE_IN 2.62f
float snow_ground(float r2);            // height of the snow cover at a distance from the middle

// Things that slide about in a drawer: a few circles each, on a plane. The
// longest have two or three circles on a line through their middle.
enum { HEAP_MAX = 14 };
typedef struct {
    float x, y, a;                      // cm, radians
    float vx, vy, w;
    float r, half;                      // radius of the circles, distance of the outer ones from the middle (0 = one circle)
    float heavy;                        // 1 = about 50 g
    bool held;
} heap_thing_t;
typedef struct { int a, b; float hard; } heap_hit_t;    // b = -1: the wall
// wide, high: half the size of the drawer. pull: tilt of the drawer in cm/s2.
// Returns the number of knocks written to hit (at most max), hardest kept.
int heap_step(heap_thing_t *t, int n, float wide, float high, const float pull[2], heap_hit_t *hit, int max, float dt);

#endif
