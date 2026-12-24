#ifndef SID_TABLES_H__
#define SID_TABLES_H__

#include <stdint.h>

extern const int16_t sid_step[64][16], sid_bend[64][16];
extern const uint16_t sid_ladder12[12], sid_ladder11[11], sid_ladder8[8];
extern const uint16_t sid_curve[65];
extern const uint32_t sid_tan[122];

#endif
