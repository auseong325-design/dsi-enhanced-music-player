// Made by tools/toys/make.py box. Do not edit.
#ifndef TOY_GEN_BOX_H
#define TOY_GEN_BOX_H
#include "../gx.h"
#define BOX_MAKE 0xF0F261D1u
enum { BOX_TAPE, BOX_PHONE, BOX_GLOBE, BOX_KEYS, BOX_FLOPPY, BOX_CD, BOX_CAPSULE, BOX_CAMERA, BOX_RINGS, BOX_SPRING, BOX_PINWHEEL, BOX_MUSICBOX, BOX_LIE, BOX_SHADOW, BOX_PARTS };
static const part_t box_part[BOX_PARTS] = {
    {0, 44, 176},    // TAPE
    {2240, 85, 335},    // PHONE
    {6368, 99, 365},    // GLOBE
    {11424, 58, 232},    // KEYS
    {14432, 19, 74},    // FLOPPY
    {15424, 14, 56},    // CD
    {16160, 78, 304},    // CAPSULE
    {20128, 58, 224},    // CAMERA
    {22880, 96, 368},    // RINGS
    {27808, 90, 360},    // SPRING
    {34208, 63, 232},    // PINWHEEL
    {38144, 38, 140},    // MUSICBOX
    {40032, 65, 260},    // LIE
    {43360, 1, 4},    // SHADOW
};
static const box_form_t box_form[13] = {
    {1.3600f, 1.0000f, 0.8000f, 0.5000f, 0},
    {0.9800f, 0.9000f, 1.6000f, 0.8000f, 0},
    {1.3800f, 0.0000f, 2.4000f, 1.5000f, 0},
    {0.6200f, 1.3500f, 0.7000f, 0.7500f, 0},
    {1.6600f, 0.3000f, 0.5000f, 0.3000f, 0},
    {2.2500f, 0.5500f, 0.8000f, 0.4000f, 0},
    {1.1500f, 0.9500f, 3.0000f, 1.4000f, 0},
    {0.7000f, 0.7200f, 2.3000f, 0.8000f, 0},
    {1.3400f, 0.4200f, 1.6000f, 0.7500f, 0},
    {1.2500f, 0.7500f, 0.7000f, 1.0000f, 0},
    {1.1000f, 1.7500f, 0.1200f, 0.4500f, 1},
    {1.1500f, 0.8500f, 1.6000f, 1.3000f, 0},
    {0.9800f, 0.9000f, 1.6000f, 0.6000f, 0},
};
enum { S_BOX_WALL, S_BOX_HARD, S_BOX_SOFT, S_BOX_LIFT, S_GROUPS };
#endif
