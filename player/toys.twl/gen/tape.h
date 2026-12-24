// Made by tools/toys/make.py tape. Do not edit.
#ifndef TOY_GEN_TAPE_H
#define TOY_GEN_TAPE_H
#include "../gx.h"
#define TAPE_MAKE 0xF3C27B59u
enum { TAPE_SHELL, TAPE_INK_A, TAPE_INK_B, TAPE_HUB, TAPE_PANE, TAPE_PENCIL, TAPE_SHADOW, TAPE_PARTS };
static const part_t tape_part[TAPE_PARTS] = {
    {0, 140, 560},    // SHELL
    {8000, 1, 4},    // INK_A
    {8096, 1, 4},    // INK_B
    {8192, 86, 344},    // HUB
    {11936, 4, 16},    // PANE
    {12224, 48, 180},    // PENCIL
    {14784, 1, 4},    // SHADOW
};
#define TAPE_HX 2.1250f
#define TAPE_HY 0.2900f
#define TAPE_W 10.0400f
#define TAPE_H 6.3800f
#define TAPE_D 0.8600f
#define TAPE_TITLE_A_AT 0u
#define TAPE_TITLE_B_AT 8192u
enum { S_KNOCK, S_KNOCK_SOFT, S_TOOTH, S_TAPE, S_CASE_DOWN, S_CLUNK, S_SLIP, S_BEAD, S_GROUPS };
#endif
