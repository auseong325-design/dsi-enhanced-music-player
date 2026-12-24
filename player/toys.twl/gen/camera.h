// Made by tools/toys/make.py camera. Do not edit.
#ifndef TOY_GEN_CAMERA_H
#define TOY_GEN_CAMERA_H
#include "../gx.h"
#define CAMERA_MAKE 0x7AE7E505u
enum { CAMERA_BODY, CAMERA_GLASS, CAMERA_FLASH, CAMERA_KEY, CAMERA_BUTTON, CAMERA_WHEEL, CAMERA_LAMP, CAMERA_SLIT, CAMERA_SHADOW, CAMERA_PARTS };
static const part_t camera_part[CAMERA_PARTS] = {
    {0, 561, 2230},    // BODY
    {29056, 60, 220},    // GLASS
    {32224, 33, 132},    // FLASH
    {34016, 72, 264},    // KEY
    {37568, 84, 308},    // BUTTON
    {41696, 112, 424},    // WHEEL
    {46912, 16, 56},    // LAMP
    {47744, 2, 8},    // SLIT
    {47936, 1, 4},    // SHADOW
};
#define CAMERA_WIDE 10.7000f
#define CAMERA_HIGH 5.3000f
#define CAMERA_DEEP 2.3000f
#define CAMERA_LX -0.2000f
#define CAMERA_LY -0.6200f
#define CAMERA_VX -0.2000f
#define CAMERA_VY 2.0300f
#define CAMERA_FX 3.5500f
#define CAMERA_FY 1.4200f
#define CAMERA_KX 3.5500f
#define CAMERA_KY -0.2200f
#define CAMERA_SX -2.2500f
#define CAMERA_SZ 0.2500f
#define CAMERA_WX -3.9500f
#define CAMERA_WY 2.6000f
#define CAMERA_WZ -0.7800f
#define CAMERA_NX 1.0500f
#define CAMERA_NZ 0.1000f
#define CAMERA_PX 2.5500f
#define CAMERA_PZ 0.3500f
#define CAMERA_FACE 1.2000f
#define CAMERA_CELL 17
enum { CAMERA_FLASH_LIT_N = 2 };
static const uint32_t camera_flash_lit[CAMERA_FLASH_LIT_N] = {8060, 8388};
enum { CAMERA_FLASH_PAL_N = 1 };
static const uint32_t camera_flash_pal[CAMERA_FLASH_PAL_N] = {8391};
enum { CAMERA_LAMP_LIT_N = 1 };
static const uint32_t camera_lamp_lit[CAMERA_LAMP_LIT_N] = {11732};
#define CAMERA_DIAL_TEX 0x11501000u
#define CAMERA_DIAL_TPAL 32u
#define CAMERA_TUNNEL_TEX 0x19B01800u
#define CAMERA_TUNNEL_TPAL 66u
#define CAMERA_VIEW_TEX 0x1E404000u
#define CAMERA_VIEW_TPAL 0u
#define CAMERA_SMALL_TEX 0x1DB05000u
#define CAMERA_SMALL_TPAL 0u
#define CAMERA_VIEW_AT 0u
#define CAMERA_SMALL_AT 32768u
enum { S_RATCHET, S_LOCK, S_KNOCK, S_PRESS, S_RELEASE, S_SHUTTER, S_FLASH_KEY, S_FLASH, S_REWIND, S_REWIND_END, S_RATTLE, S_CARD, S_PRINT, S_CORD, S_GROUPS };
#endif
