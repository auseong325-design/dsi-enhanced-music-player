// The paper plane: one key, over roofs with water tanks and under the washing.
// The song decides where the gaps are. The field is 195 x 118 units whatever
// the screen has; heights count from the top of the whole picture (14..132).
#ifndef POCKET_PLANE_H
#define POCKET_PLANE_H

#include <stdbool.h>
#include <stdint.h>

enum { PLANE_W = 195, PLANE_TOP = 14, PLANE_FLOOR = 132, PLANE_X = 44, PLANE_STEP = 60, PLANE_WIDE = 22, PLANE_SEEN = 5 };
enum { PLANE_READY, PLANE_FLIES, PLANE_FALLS, PLANE_OVER };
enum { PLANE_FLAPPED = 1, PLANE_PASSED = 2, PLANE_HIT = 4, PLANE_BEGAN = 8 };

typedef struct {
    int state, since;                       // steps in this state
    uint32_t seed, dice;                    // of the course; where its dice stand
    int32_t y, v;                           // 1/65536 unit, and that a step
    uint32_t flown, waited;                 // steps under way, steps before the start
    int passed;                             // roofs behind it: the score
    int first;                              // number of gate[0]
    int16_t gate[PLANE_SEEN + 1];           // heights of the gaps' middles, from that one on
} plane_t;

typedef struct { int x, y, gap, number; } plane_gate_t;     // left edge, middle and height of the gap

void plane_new(plane_t *g, uint32_t seed);
unsigned plane_key(plane_t *g);             // what happened
unsigned plane_step(plane_t *g);            // 1/240 s
int plane_gates(const plane_t *g, plane_gate_t out[PLANE_SEEN]);    // those in the picture
int plane_height(const plane_t *g);
int plane_way(const plane_t *g);            // how far the town has gone by
int plane_tilt(const plane_t *g);           // -4 up .. 5 down
int plane_gap(int number);

#endif
