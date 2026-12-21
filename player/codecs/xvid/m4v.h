#ifndef MUSIC_M4V_H
#define MUSIC_M4V_H
#include <stdint.h>
void *m4v_open(unsigned w, unsigned h);
void m4v_close(void *state);
// Word-aligned input must be followed by at least 12 zero padding bytes.
int m4v_decode(void *state, void *src, unsigned len, int reset);
void m4v_planes(void *state, const uint8_t **planes, unsigned *stride);
#endif
