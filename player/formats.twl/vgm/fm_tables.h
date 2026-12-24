#ifndef FM_TABLES_H__
#define FM_TABLES_H__

#include <stdint.h>

extern const uint16_t fm_sine[256], fm_power[256], fm_opm_step[768];
extern const uint32_t fm_gain[64], fm_increment[64];
extern const uint8_t fm_detune[32][4], fm_opn_pm[8][8], fm_opll_patch[18][8], fm_vrc7_patch[18][8];

#endif
