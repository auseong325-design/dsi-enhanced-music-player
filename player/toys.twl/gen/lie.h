// Made by tools/toys/make.py lie. Do not edit.
#ifndef TOY_GEN_LIE_H
#define TOY_GEN_LIE_H
#include "../gx.h"
#define LIE_MAKE 0x764A85E7u
enum { LIE_BASE, LIE_K1, LIE_K2, LIE_K3, LIE_K4, LIE_K5, LIE_K6, LIE_K7, LIE_K8, LIE_K9, LIE_KSTAR, LIE_K0, LIE_KHASH, LIE_SEND, LIE_CLEAR, LIE_END, LIE_SOFTL, LIE_SOFTR, LIE_RING, LIE_OK, LIE_PAD, LIE_ARM, LIE_HEAD, LIE_GLASS_UP, LIE_GLASS_LIE, LIE_SHADOW, LIE_PARTS };
static const part_t lie_part[LIE_PARTS] = {
    {0, 445, 1716},    // BASE
    {22720, 14, 56},    // K1
    {23648, 14, 56},    // K2
    {24576, 14, 56},    // K3
    {25504, 14, 56},    // K4
    {26432, 14, 56},    // K5
    {27360, 14, 56},    // K6
    {28288, 14, 56},    // K7
    {29216, 14, 56},    // K8
    {30144, 14, 56},    // K9
    {31072, 14, 56},    // KSTAR
    {32000, 14, 56},    // K0
    {32928, 14, 56},    // KHASH
    {33856, 14, 56},    // SEND
    {34784, 12, 48},    // CLEAR
    {35584, 14, 56},    // END
    {36512, 14, 56},    // SOFTL
    {37440, 14, 56},    // SOFTR
    {38368, 54, 216},    // RING
    {41792, 70, 252},    // OK
    {45888, 18, 72},    // PAD
    {46784, 424, 1644},    // ARM
    {68672, 188, 752},    // HEAD
    {78816, 1, 4},    // GLASS_UP
    {78912, 1, 4},    // GLASS_LIE
    {79008, 1, 4},    // SHADOW
};
#define LIE_KEYZ 0.5500f
enum { LIE_GAP_LIT_N = 1 };
static const uint32_t lie_gap_lit[LIE_GAP_LIT_N] = {3214};
enum { LIE_GAP_PAL_N = 1 };
static const uint32_t lie_gap_pal[LIE_GAP_PAL_N] = {3217};
enum { LIE_KEY_LIT_N = 19 };
static const uint32_t lie_key_lit[LIE_KEY_LIT_N] = {5793, 6025, 6257, 6489, 6721, 6953, 7185, 7417, 7649, 7881, 8113, 8345, 8577, 8809, 9009, 9241, 9473, 9596, 10655};
enum { LIE_KEY_PAL_N = 19 };
static const uint32_t lie_key_pal[LIE_KEY_PAL_N] = {5795, 6027, 6259, 6491, 6723, 6955, 7187, 7419, 7651, 7883, 8115, 8347, 8579, 8811, 9011, 9243, 9475, 9599, 10657};
enum { LIE_FAR_LIT_N = 1 };
static const uint32_t lie_far_lit[LIE_FAR_LIT_N] = {11476};
enum { LIE_FAR_PAL_N = 1 };
static const uint32_t lie_far_pal[LIE_FAR_PAL_N] = {11479};
enum { LIE_LAMP_LIT_N = 1 };
static const uint32_t lie_lamp_lit[LIE_LAMP_LIT_N] = {17147};
enum { LIE_LCD_LIT_N = 2 };
static const uint32_t lie_lcd_lit[LIE_LCD_LIT_N] = {19708, 19732};
enum { LIE_LCD_PAL_N = 2 };
static const uint32_t lie_lcd_pal[LIE_LCD_PAL_N] = {19711, 19735};
enum { LIE_LCD_INK_N = 2 };
static const uint32_t lie_lcd_ink[LIE_LCD_INK_N] = {19712, 19736};
#define LIE_CAPS_TEX 0x12C00000u
#define LIE_CAPS_TPAL 0u
#define LIE_FIELD_TEX 0x12301000u
#define LIE_FIELD_TPAL 64u
#define LIE_LCD_AT 0u
static const struct { float x, y, w, h; uint8_t part; } lie_spot[19] = {
    {-1.5000f, -3.9800f, 0.6800f, 0.4000f, LIE_K1},
    {0.0000f, -3.9800f, 0.6800f, 0.4000f, LIE_K2},
    {1.5000f, -3.9800f, 0.6800f, 0.4000f, LIE_K3},
    {-1.5000f, -4.9400f, 0.6800f, 0.4000f, LIE_K4},
    {0.0000f, -4.9400f, 0.6800f, 0.4000f, LIE_K5},
    {1.5000f, -4.9400f, 0.6800f, 0.4000f, LIE_K6},
    {-1.5000f, -5.9000f, 0.6800f, 0.4000f, LIE_K7},
    {0.0000f, -5.9000f, 0.6800f, 0.4000f, LIE_K8},
    {1.5000f, -5.9000f, 0.6800f, 0.4000f, LIE_K9},
    {-1.5000f, -6.8600f, 0.6800f, 0.4000f, LIE_KSTAR},
    {0.0000f, -6.8600f, 0.6800f, 0.4000f, LIE_K0},
    {1.5000f, -6.8600f, 0.6800f, 0.4000f, LIE_KHASH},
    {-1.7800f, -2.5600f, 0.4600f, 0.2800f, LIE_SEND},
    {0.0000f, -3.1800f, 0.6800f, 0.2000f, LIE_CLEAR},
    {1.7800f, -2.5600f, 0.4600f, 0.2800f, LIE_END},
    {-1.7800f, -1.0600f, 0.4600f, 0.2300f, LIE_SOFTL},
    {1.7800f, -1.0600f, 0.4600f, 0.2300f, LIE_SOFTR},
    {0.0000f, -1.7800f, 1.0200f, 1.0200f, LIE_RING},
    {0.0000f, -1.7800f, 0.5200f, 0.5200f, LIE_OK},
};
enum { LIE_ART_AT = 0, LIE_ART_SIZE = 70789 };
enum { S_LID_SHUT, S_LID_OPEN, S_HINGE, S_DOME, S_DOME_UP, S_PLACE, S_PIANO, S_BELL, S_TURN, S_CATCH, S_FLAP, S_CRASH, S_GROUPS };
#endif
