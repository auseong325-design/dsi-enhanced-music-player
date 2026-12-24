// Made by tools/toys/make.py keys. Do not edit.
#ifndef TOY_GEN_KEYS_H
#define TOY_GEN_KEYS_H
#include "../gx.h"
#define KEYS_MAKE 0xCEA14659u
enum { KEYS_FRAME, KEYS_CAP0, KEYS_CAP1, KEYS_CAP2, KEYS_CAP3, KEYS_STEM0, KEYS_STEM1, KEYS_STEM2, KEYS_STEM3, KEYS_GLOW, KEYS_CHAIN, KEYS_SHADOW, KEYS_PARTS };
static const part_t keys_part[KEYS_PARTS] = {
    {0, 285, 1108},    // FRAME
    {13664, 106, 424},    // CAP0
    {19200, 106, 424},    // CAP1
    {24736, 106, 424},    // CAP2
    {30272, 106, 424},    // CAP3
    {35808, 15, 60},    // STEM0
    {36480, 15, 60},    // STEM1
    {37152, 15, 60},    // STEM2
    {37824, 15, 60},    // STEM3
    {38496, 1, 4},    // GLOW
    {38592, 204, 816},    // CHAIN
    {49536, 1, 4},    // SHADOW
};
#define KEYS_PITCH 1.9050f
enum { KEYS_LED_LIT_N = 1 };
static const uint32_t keys_led_lit[KEYS_LED_LIT_N] = {2567};
enum { KEYS_CAP_LIT_N = 8 };
static const uint32_t keys_cap_lit[KEYS_CAP_LIT_N] = {3420, 4086, 4804, 5470, 6188, 6854, 7572, 8238};
enum { KEYS_TOP_LIT_N = 4 };
static const uint32_t keys_top_lit[KEYS_TOP_LIT_N] = {4523, 5907, 7291, 8675};
enum { KEYS_TOP_PAL_N = 4 };
static const uint32_t keys_top_pal[KEYS_TOP_PAL_N] = {4526, 5910, 7294, 8678};
enum { KEYS_FRONT_LIT_N = 4 };
static const uint32_t keys_front_lit[KEYS_FRONT_LIT_N] = {4755, 6139, 7523, 8907};
enum { KEYS_FRONT_PAL_N = 4 };
static const uint32_t keys_front_pal[KEYS_FRONT_PAL_N] = {4758, 6142, 7526, 8910};
enum { KEYS_GLOW_LIT_N = 1 };
static const uint32_t keys_glow_lit[KEYS_GLOW_LIT_N] = {9628};
enum { KEYS_GLOW_PAL_N = 1 };
static const uint32_t keys_glow_pal[KEYS_GLOW_PAL_N] = {9631};
enum { KEYS_GLOW_INK_N = 1 };
static const uint32_t keys_glow_ink[KEYS_GLOW_INK_N] = {9632};
#define KEYS_FACE_TEX 0x31B00400u
#define KEYS_FACE_TPAL 2u
enum { S_LIN_DOWN, S_LIN_UP, S_TAC_DOWN, S_TAC_UP, S_CLK_DOWN, S_CLK_UP, S_CLK_SNAP, S_CLK_BACK, S_BAR_SNAP, S_BAR_BACK, S_TOUCH, S_RING, S_TRAY, S_PLACE, S_GROUPS };
#endif
