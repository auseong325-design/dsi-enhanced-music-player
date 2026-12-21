#ifndef MUSIC_MOVIE_AVC_H
#define MUSIC_MOVIE_AVC_H
#include <stdbool.h>
#include <stdint.h>

typedef struct avc_reader avc_reader_t;
avc_reader_t *avc_open(uint8_t *config, unsigned len, unsigned width, unsigned height);
bool avc_dimensions(uint8_t *config, unsigned len, uint32_t *w, uint32_t *h);
bool avc_probe(uint8_t *config, unsigned len, uint32_t *w, uint32_t *h, uint32_t *rate, uint32_t *scale);
void avc_close(avc_reader_t *avc);
bool avc_picture(avc_reader_t *avc, uint8_t *data, unsigned n, bool reset, bool annex, uint16_t *dst);
bool movie_fit(unsigned w, unsigned h, unsigned *ow, unsigned *oh);
void movie_yuv(uint16_t *dst, const uint8_t *const *planes, unsigned w, unsigned h, unsigned stride);
#endif
