// Made by tools/toys/make.py pinwheel. Do not edit.
#ifndef TOY_GEN_PINWHEEL_H
#define TOY_GEN_PINWHEEL_H
#include "../gx.h"
#define PINWHEEL_MAKE 0xBA31780Du
enum { PINWHEEL_WOOD, PINWHEEL_STRAW, PINWHEEL_PIN, PINWHEEL_SPACER, PINWHEEL_SHADOW, PINWHEEL_SHADOW_STICK, PINWHEEL_PARTS };
static const part_t pinwheel_part[PINWHEEL_PARTS] = {
    {0, 48, 176},    // WOOD
    {2784, 110, 420},    // STRAW
    {8992, 154, 568},    // PIN
    {17088, 64, 224},    // SPACER
    {20320, 1, 4},    // SHADOW
    {20416, 1, 4},    // SHADOW_STICK
};
#define PINWHEEL_POINTS 13
#define PINWHEEL_R 5.3033f
#define PINWHEEL_HUB 0.5500f
#define PINWHEEL_PAPERS 4
#define PINWHEEL_FOUR0_TEX 0x11B00400u
#define PINWHEEL_FOUR0_TPAL 2u
#define PINWHEEL_FOUR1_TEX 0x11B00600u
#define PINWHEEL_FOUR1_TPAL 34u
#define PINWHEEL_FOUR2_TEX 0x11B00800u
#define PINWHEEL_FOUR2_TPAL 66u
#define PINWHEEL_FOUR3_TEX 0x11B00A00u
#define PINWHEEL_FOUR3_TPAL 98u
#define PINWHEEL_FOUR_BLUR_TEX 0x18201500u
#define PINWHEEL_FOUR_BLUR_TPAL 291u
#define PINWHEEL_DOTS0_TEX 0x11B00C00u
#define PINWHEEL_DOTS0_TPAL 130u
#define PINWHEEL_DOTS_BLUR_TEX 0x18201520u
#define PINWHEEL_DOTS_BLUR_TPAL 292u
#define PINWHEEL_LINES0_TEX 0x11B00E00u
#define PINWHEEL_LINES0_TPAL 162u
#define PINWHEEL_LINES_BLUR_TEX 0x18201540u
#define PINWHEEL_LINES_BLUR_TPAL 293u
#define PINWHEEL_CHECK0_TEX 0x11B01000u
#define PINWHEEL_CHECK0_TPAL 194u
#define PINWHEEL_CHECK_BLUR_TEX 0x18201560u
#define PINWHEEL_CHECK_BLUR_TPAL 294u
static const struct { int16_t at[5]; } pinwheel_rest[13] = {
    {{0, 0, 0, 0, 511}},
    {{898, 898, 0, 0, 511}},
    {{1797, 1797, 0, 0, 511}},
    {{2722, 2720, 42, -72, 506}},
    {{3620, 3568, 321, -259, 441}},
    {{4519, 4184, 958, -454, 234}},
    {{5444, 4312, 1857, -500, -103}},
    {{6342, 3856, 2611, -325, -394}},
    {{7241, 3032, 2933, -37, -510}},
    {{8139, 2157, 2773, 202, -469}},
    {{9037, 1398, 2297, 318, -400}},
    {{9963, 688, 1704, 329, -391}},
    {{10861, 0, 1126, 329, -391}},
};
static const struct { int16_t at[5]; } pinwheel_full[13] = {
    {{0, 0, 0, 0, 511}},
    {{898, 898, 0, 0, 511}},
    {{1797, 1797, 0, 0, 511}},
    {{2722, 2722, 0, 0, 511}},
    {{3620, 3618, 49, -96, 502}},
    {{4519, 4407, 447, -366, 356}},
    {{5444, 4716, 1289, -509, -46}},
    {{6342, 4279, 2042, -298, -415}},
    {{7241, 3428, 2269, 28, -510}},
    {{8139, 2559, 2055, 174, -481}},
    {{9037, 1714, 1749, 174, -480}},
    {{9963, 844, 1433, 174, -480}},
    {{10861, 0, 1126, 174, -480}},
};
enum { S_FLAP, S_SLAP, S_WHIRR, S_WHOOSH, S_TICK, S_PAPER, S_GROUPS };
#endif
