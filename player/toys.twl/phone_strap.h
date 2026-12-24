// The string of beads on the telephone: phys.c's chain in whole numbers.
#ifndef TOY_PHONE_STRAP_H
#define TOY_PHONE_STRAP_H

#include <stdint.h>

enum { BEADS_N = 11, BEAD_ONE = 1 << 16 };                  // centimetres in 16.16
typedef struct { int32_t p[BEADS_N][3], q[BEADS_N][3]; } beads_t;
void beads_reset(beads_t *s, const int32_t at[3], int32_t link);
int beads_step(beads_t *s, const int32_t at[3], int32_t link);     // 1/120 s; speed of the fastest against its neighbour, cm/s

#endif
