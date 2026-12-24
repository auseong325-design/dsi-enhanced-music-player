#ifndef POLYPHASE32_H__
#define POLYPHASE32_H__

#include <stdint.h>

extern const int16_t polyphase_window[264];

// 32 output samples of one channel in Q31. v: buffer of FDCT32 at the current
// index, stride: distance between output samples.
void polyphase32(int32_t *restrict out, const int *restrict v, int stride);

#endif
