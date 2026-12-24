// Made by tools/toys/make.py floppy. Do not edit.
#ifndef TOY_GEN_FLOPPY_H
#define TOY_GEN_FLOPPY_H
#include "../gx.h"
#define FLOPPY_MAKE 0x4E35C54Bu
enum { FLOPPY_SHELL, FLOPPY_RIM, FLOPPY_SHUTTER, FLOPPY_DISK, FLOPPY_HUB, FLOPPY_TAB, FLOPPY_BAND, FLOPPY_INK, FLOPPY_DRIVE, FLOPPY_LED, FLOPPY_EJECT, FLOPPY_SHADOW, FLOPPY_DARK, FLOPPY_PARTS };
static const part_t floppy_part[FLOPPY_PARTS] = {
    {0, 146, 580},    // SHELL
    {7936, 12, 48},    // RIM
    {8480, 38, 152},    // SHUTTER
    {10752, 80, 320},    // DISK
    {15328, 32, 96},    // HUB
    {16768, 27, 108},    // TAB
    {18112, 1, 4},    // BAND
    {18208, 1, 4},    // INK
    {18304, 19, 76},    // DRIVE
    {19616, 1, 4},    // LED
    {19712, 5, 20},    // EJECT
    {19968, 1, 4},    // SHADOW
    {20064, 1, 4},    // DARK
};
#define FLOPPY_W 9.0000f
#define FLOPPY_H 9.4000f
#define FLOPPY_D 0.3300f
#define FLOPPY_HUB_Y -0.1500f
#define FLOPPY_SHUT_X 2.4200f
#define FLOPPY_SHUT_W 4.7500f
#define FLOPPY_SHUT_Y 1.4500f
#define FLOPPY_SHUT_MAX 1.3000f
#define FLOPPY_TAB_X -4.0000f
#define FLOPPY_TAB_Y -3.8250f
#define FLOPPY_LAB_Y 0.8600f
#define FLOPPY_LAB_W 7.1000f
enum { FLOPPY_LAMP_LIT_N = 1 };
static const uint32_t floppy_lamp_lit[FLOPPY_LAMP_LIT_N] = {4908};
#define FLOPPY_LABEL_AT 0u
enum { S_SHUT, S_SHUT_SOFT, S_STOP, S_SLIDE, S_TIN, S_RUSTLE, S_FLEECE, S_TAB, S_DOWN, S_PAPER, S_IN, S_EJECT, S_MOTOR, S_STEP, S_SEEK, S_GROUPS };
#endif
