// Looped console streams. sdat.c opens the STRM entries of an archive here.
#ifndef FORMAT_STREAM_H__
#define FORMAT_STREAM_H__

#include "decoder.h"

// Opens the stream in bytes base..base+size of the file (size 0: to the end)
// and installs its own ops in d->ops.
bool stream_open_at(decoder_t *d, track_info_t *info, uint32_t base, uint32_t size);

// One channel of ADPCM. a and b are the last two samples (DSP, ADX, PSX), or
// the predictor and the step index (IMA).
typedef struct { int32_t a, b; } stream_hist_t;

extern const decoder_ops_t stream_ops;

// Whole frames: 14 samples from 8 bytes. src and coef are word aligned, step
// counts samples between two outputs. coef has eight pairs.
void stream_dsp_frames(const uint8_t *src, int16_t *out, int frames, int step, const int16_t *coef, stream_hist_t *h);

extern const int16_t stream_ima_step[89];
extern const int8_t stream_ima_move[16];

#endif
