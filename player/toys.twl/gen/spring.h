// Made by tools/toys/make.py spring. Do not edit.
#ifndef TOY_GEN_SPRING_H
#define TOY_GEN_SPRING_H
#include "../gx.h"
#define SPRING_MAKE 0xF57738C1u
enum { SPRING_STEP0, SPRING_STEP1, SPRING_STEP2, SPRING_STEP3, SPRING_MITTEN, SPRING_PARTS };
static const part_t spring_part[SPRING_PARTS] = {
    {0, 8, 32},    // STEP0
    {512, 9, 36},    // STEP1
    {1088, 9, 36},    // STEP2
    {1664, 8, 32},    // STEP3
    {2176, 106, 408},    // MITTEN
};
#define SPRING_DEEP 4.4000f
#define SPRING_HIGH 2.2000f
#define SPRING_SHADE_TEX 0x19B00A00u
#define SPRING_SHADE_TPAL 33u
#define SPRING_BAND_TEX 0x1CB04000u
#define SPRING_BAND_TPAL 0u
#define SPRING_BAND_AT 0u
static const uint16_t spring_rainbow[16] = {
    11646,
    11870,
    10046,
    8155,
    8146,
    8138,
    15305,
    24523,
    31691,
    31467,
    31177,
    30954,
    30962,
    30971,
    25918,
    18814,
};
enum { S_CLACK, S_TICK, S_LAND, S_STEP, S_PALM, S_GRAB, S_GROUPS };
#endif
