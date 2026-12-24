// Made by tools/toys/make.py cd. Do not edit.
#ifndef TOY_GEN_CD_H
#define TOY_GEN_CD_H
#include "../gx.h"
#define CD_MAKE 0x0D1E5E43u
enum { CD_BASE, CD_HUB, CD_LID, CD_BOOK, CD_PAGE, CD_RIM, CD_MIDDLE, CD_TITLE, CD_FINGER, CD_SHADOW, CD_SHADOW2, CD_PARTS };
static const part_t cd_part[CD_PARTS] = {
    {0, 66, 264},    // BASE
    {3808, 144, 568},    // HUB
    {11200, 19, 76},    // LID
    {12128, 1, 4},    // BOOK
    {12224, 2, 8},    // PAGE
    {12416, 28, 112},    // RIM
    {13888, 44, 176},    // MIDDLE
    {16096, 1, 4},    // TITLE
    {16192, 60, 228},    // FINGER
    {19424, 1, 4},    // SHADOW
    {19520, 1, 4},    // SHADOW2
};
#define CD_W 14.2000f
#define CD_H 12.4600f
#define CD_CX 0.6500f
#define CD_PIVX -6.7500f
#define CD_PIVZ -0.0500f
#define CD_DISC_Z 0.1700f
#define CD_R_IN 2.2500f
#define CD_R_DATA 2.5000f
#define CD_R_END 5.2000f
#define CD_R_OUT 5.9400f
#define CD_Z1 0.5200f
#define CD_S_MAX 2.5600f
#define CD_LABEL_TEX 0x32401000u
#define CD_LABEL_TPAL 64u
#define CD_DATA_TEX 0x32401800u
#define CD_DATA_TPAL 96u
#define CD_LABEL_FAST_TEX 0x31B02600u
#define CD_LABEL_FAST_TPAL 162u
#define CD_DATA_FAST_TEX 0x31B02800u
#define CD_DATA_FAST_TPAL 194u
#define CD_SPECTRUM_TEX 0x04C02A00u
#define CD_SPECTRUM_TPAL 226u
#define CD_COVER_AT 0u
#define CD_TITLE_AT 32768u
#define CD_SPINE_AT 40960u
#define CD_SMALL_AT 45056u
enum { S_UNLATCH, S_SHUT, S_STOP, S_HINGE, S_CRACK, S_SEAT, S_TICK, S_FLICK, S_RATTLE, S_CASE, S_WHIRR, S_RUB, S_GROUPS };
#endif
