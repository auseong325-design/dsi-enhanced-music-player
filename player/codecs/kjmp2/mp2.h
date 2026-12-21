#ifndef MUSIC_MP2_H
#define MUSIC_MP2_H

#include <stdbool.h>
#include <stdint.h>

typedef struct mp2_state mp2_state_t;
unsigned mp2_packet(const uint8_t *header, unsigned *hz);
mp2_state_t *mp2_open(void);
void mp2_reset(mp2_state_t *state);
// The destination receives 1152 stereo frames even for a mono track.
bool mp2_decode(mp2_state_t *state, const uint8_t *packet, unsigned bytes, int16_t *out);

#endif
