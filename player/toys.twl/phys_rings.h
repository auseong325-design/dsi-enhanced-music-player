// The little water tank of the ring game: water that swirls, eight thin
// rings, three pegs, the air under the lid and small bubbles. Whole numbers
// only (16.16, centimetres and seconds); no console calls, so the same file
// is tested on a PC (tests/toys/rings.c).
//
// The tank: x -3..3, y 0..6 (0 = its floor), z -0.72..0.72 (+ = the window).
#ifndef TOY_PHYS_RINGS_H
#define TOY_PHYS_RINGS_H

#include <stdbool.h>
#include <stdint.h>

typedef int32_t fx;
#define FX(v) ((fx)((v) * 65536.0))

enum { RINGS_N = 8, PEGS_N = 3, NODES = 13, BUBBLES_N = 14, TANK_HITS = 6 };
// A ring: 9.2 mm from middle to middle of its tube, the tube 1.8 mm thick. Polystyrene: 5 % heavier than water.
#define RING_R .46
#define RING_T .09
#define TANK_X 3.0
#define TANK_Y 6.0
#define TANK_Z .72
#define PEG_T .11
#define PEG_FOOT .16

typedef struct { fx p[3], v[3], n[3], w[3]; int8_t peg; uint8_t rest; uint8_t side; } ring_t;      // n: across the ring; peg: it hangs on, or -1
typedef struct { fx p[3], v[2]; int16_t size, phase; } bubble_t;                                // size: 1/100 cm, 0 = none
typedef struct { fx x, v, jet; } pump_t;                // how deep the button is (cm), its speed, what comes out of the nozzle
enum { HIT_WALL, HIT_FLOOR, HIT_PEG, HIT_RING, HIT_ON, HIT_OFF, HIT_POP };
typedef struct { uint8_t what, which; int8_t pan; fx hard; } tank_hit_t;      // cm/s; pan -100..100
typedef struct {
    fx curl[NODES][NODES], next[NODES][NODES], flow[NODES][NODES];      // rows from the floor up
    fx u[NODES][NODES], v[NODES][NODES];
    ring_t ring[RINGS_N];
    bubble_t bubble[BUBBLES_N];
    pump_t pump[2];
    fx jet[2], spun, air[2], air_v[2];
    fx core[2][32];                     // what left the nozzles in the last half second, for the narrow middle of the jets
    fx down[3], stir;
    fx lay[3];                          // the pull that the sleeping rings have got used to
    fx calm[2], slosh[2];               // the pull without its jerks; how the water swings against the case when it is shaken
    uint32_t seed;
    uint8_t turn, round, pair;
    bool curled;                        // the water turns somewhere
    uint8_t quiet;                      // rounds since the water came to rest, 0: it moves
    unsigned awake;                     // one bit for each ring that moves
    tank_hit_t hit[TANK_HITS];
    int hits;                           // of the last step
} tank_t;

extern const fx peg_at[PEGS_N][3];      // x, height, z

void tank_reset(tank_t *t, uint32_t seed);
// 240 times a second. pull: gravity and shaking as the case feels them (cm/s2), spin: how it turns in its own plane
// (radians/s), stir: how roughly it is shaken (0..12), hand: how hard the two buttons are pressed (0..1).
void tank_step(tank_t *t, const fx pull[3], fx spin, fx stir, const fx hand[2]);
bool tank_bubble(tank_t *t, fx x, fx y, int size);
int tank_hanging(const tank_t *t, int peg);             // peg -1: all of them
fx tank_swirl(const tank_t *t);                         // mean speed of the water, cm/s
void tank_hang(tank_t *t, int ring, int peg);           // puts it there

#endif
