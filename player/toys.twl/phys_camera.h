// The strap of the camera: a loop of cord tied to its side at two places. It
// hangs, swings after the hand and slides off the body. Whole numbers only,
// tested on a PC (tests/toys/camera.c).
#ifndef TOY_PHYS_CAMERA_H
#define TOY_PHYS_CAMERA_H

#include <stdint.h>

enum { CORD = 13 };                     // points, the first and the last are tied
typedef struct { int32_t p[CORD][3], q[CORD][3]; } cord_t;      // 20.12, the space of the picture

void cord_reset(cord_t *c, const int32_t a[3], const int32_t b[3]);
// 60 times a second. a, b: where it is tied now. m: where the body is (as mt),
// half: half its size. Returns how hard it struck the body (20.12 units a
// step), 0 = not at all.
int32_t cord_step(cord_t *c, const int32_t a[3], const int32_t b[3], const int32_t m[3][4], const int32_t half[3]);

#endif
