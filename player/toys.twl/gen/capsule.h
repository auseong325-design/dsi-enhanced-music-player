// Made by tools/toys/make.py capsule. Do not edit.
#ifndef TOY_GEN_CAPSULE_H
#define TOY_GEN_CAPSULE_H
#include "../gx.h"
#define CAPSULE_MAKE 0x1A6257F1u
enum { CAPSULE_BOX, CAPSULE_CHUTE, CAPSULE_FLAP, CAPSULE_COVER, CAPSULE_COIN, CAPSULE_CRANK, CAPSULE_GLASS, CAPSULE_CARD, CAPSULE_ROTOR, CAPSULE_BALL, CAPSULE_CUP, CAPSULE_LID, CAPSULE_LID_IN, CAPSULE_MARBLE, CAPSULE_S_MARBLE, CAPSULE_RING, CAPSULE_S_RING, CAPSULE_STAR, CAPSULE_S_STAR, CAPSULE_CAR, CAPSULE_S_CAR, CAPSULE_WHEELS, CAPSULE_S_WHEELS, CAPSULE_RUBBER, CAPSULE_S_RUBBER, CAPSULE_STONE, CAPSULE_S_STONE, CAPSULE_TOP, CAPSULE_S_TOP, CAPSULE_HAND, CAPSULE_S_HAND, CAPSULE_SHADOW, CAPSULE_PARTS };
static const part_t capsule_part[CAPSULE_PARTS] = {
    {0, 292, 1152},    // BOX
    {15072, 18, 72},    // CHUTE
    {15968, 12, 48},    // FLAP
    {16576, 82, 316},    // COVER
    {20672, 48, 168},    // COIN
    {22944, 160, 616},    // CRANK
    {31008, 48, 192},    // GLASS
    {33568, 1, 4},    // CARD
    {33664, 1, 4},    // ROTOR
    {33760, 32, 112},    // BALL
    {35424, 208, 776},    // CUP
    {45952, 272, 1056},    // LID
    {60288, 36, 132},    // LID_IN
    {62176, 242, 912},    // MARBLE
    {74848, 99, 360},    // S_MARBLE
    {79904, 220, 848},    // RING
    {91456, 70, 268},    // S_RING
    {94784, 20, 60},    // STAR
    {95488, 20, 60},    // S_STAR
    {96192, 101, 400},    // CAR
    {101440, 54, 214},    // S_CAR
    {104000, 62, 236},    // WHEELS
    {106912, 33, 120},    // S_WHEELS
    {108192, 112, 420},    // RUBBER
    {114176, 45, 162},    // S_RUBBER
    {116544, 48, 168},    // STONE
    {118752, 24, 84},    // S_STONE
    {119744, 156, 602},    // TOP
    {128000, 64, 242},    // S_TOP
    {131296, 242, 968},    // HAND
    {143552, 180, 720},    // S_HAND
    {152352, 1, 4},    // SHADOW
};
#define CAPSULE_W 5.4000f
#define CAPSULE_D 4.5000f
#define CAPSULE_CX 1.4500f
#define CAPSULE_CY -2.5200f
#define CAPSULE_CR 0.9500f
#define CAPSULE_OX -1.3500f
#define CAPSULE_OY -3.5200f
#define CAPSULE_OW 1.8000f
#define CAPSULE_OH 1.3600f
#define CAPSULE_FLOOR -0.2600f
#define CAPSULE_ROOM_X 2.4300f
#define CAPSULE_ROOM_Z 1.9500f
#define CAPSULE_ROOM_Y 3.7400f
#define CAPSULE_BIG 4.3333f
#define CAPSULE_BALL_WORD 0x0D6EA31Eu
#define CAPSULE_CUP_WORD 0x118FA31Eu
#define CAPSULE_CUP_IN_WORD 0x0D4DA31Eu
#define CAPSULE_STONE_WORD 0x11909EDDu
enum { CAPSULE_BALL_LIT_N = 1 };
static const uint32_t capsule_ball_lit[CAPSULE_BALL_LIT_N] = {8444};
enum { CAPSULE_CUP_LIT_N = 2 };
static const uint32_t capsule_cup_lit[CAPSULE_CUP_LIT_N] = {8860, 10929};
enum { CAPSULE_STONE_LIT_N = 1 };
static const uint32_t capsule_stone_lit[CAPSULE_STONE_LIT_N] = {29140};
enum { CAPSULE_S_STONE_LIT_N = 1 };
static const uint32_t capsule_s_stone_lit[CAPSULE_S_STONE_LIT_N] = {29692};
#define CAPSULE_ART_TEX 0x1E404000u
#define CAPSULE_ART_TPAL 0u
#define CAPSULE_SMALL_TEX 0x3DB05000u
#define CAPSULE_SMALL_TPAL 0u
#define CAPSULE_ART_AT 0u
#define CAPSULE_SMALL_AT 32768u
static const uint16_t capsule_color[6] = {
    8990,
    27306,
    19965,
    14063,
    8797,
    26132,
};
enum { S_TOOTH, S_PAWL, S_CLUNK, S_BALL, S_BALL_SOFT, S_COIN, S_FLAP, S_CREAK, S_POP, S_PAPER, S_GLASS, S_RUBBER, S_BITS, S_ZIP, S_GROUPS };
#endif
