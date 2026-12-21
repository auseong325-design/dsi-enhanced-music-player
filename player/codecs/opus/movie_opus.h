#ifndef MUSIC_MOVIE_OPUS_H
#define MUSIC_MOVIE_OPUS_H
#include <stdbool.h>
#include <stdint.h>

bool movie_opus_open(unsigned channels);
bool movie_opus_reset(void);
bool movie_opus_frame(const uint8_t *packet, unsigned bytes, int16_t *stereo, unsigned frames);
void movie_opus_close(void);
#endif
