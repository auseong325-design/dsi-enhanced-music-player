// Snow in water, a bubble under the glass, a comb with eighteen teeth. Plain
// numbers, no console calls (tests/toys/globe.c). Places in centimetres * 65536.
#ifndef TOY_PHYS_GLOBE_H
#define TOY_PHYS_GLOBE_H

#include <stdbool.h>
#include <stdint.h>

enum { SNOW_N = 96, CM = 65536, SNOW_ROOM = 171704, BUBBLE_AT = 174326 };       // 2.62 cm: as far out as a flake goes; 2.66
typedef struct {
    int32_t p[SNOW_N][3], eddy[SNOW_N][3];      // where a flake is, how the water around it pushes it, a step
    float water[3];                     // how the water turns, radians/s
    float swirl;                        // 0..9: how stirred up it is
    float current;                      // 0..1: the slow round that the song drives
    float bubble[3], bv[3];             // cm, cm/s
    int lying;
    uint32_t seed;
} globe_t;
void globe_reset(globe_t *s);           // all the snow on the ground
// 60 times a second. down: which way is down inside the globe (unit); spin: how the globe turns, in its own
// axes, radians/s; jolt: how hard it is shaken; song: 0..1.
void globe_step(globe_t *s, const float down[3], const float spin[3], float jolt, float song);
void globe_tap(globe_t *s, float x, float y);   // a finger on the glass, seen from the front
int32_t globe_ground(int32_t r2);       // height of the snow cover; r2: distance from the middle, squared, cm2 * 65536

typedef struct { uint16_t at; int8_t tone; } pluck_t;       // when (steps), how many half tones above C5
enum { TEETH = 18 };
// Files the comb for a tune: a tooth must be still before its next pin comes, so the notes that come
// most often are there two or three times and take turns. tooth[i]: which one note i plucks.
void comb_file(const pluck_t *n, int count, int8_t tone[TEETH], uint8_t *tooth);

#endif
