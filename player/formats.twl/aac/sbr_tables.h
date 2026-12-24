#ifndef SBR_TABLES_H__
#define SBR_TABLES_H__

#include <stdint.h>

typedef struct { uint16_t offset; uint8_t count[20]; } sbr_book_t;      // count: codes of 1.. bits

// The first index: sampling rate of the output, 96000, 88200, 64000 .. 16000
extern const uint8_t sbr_start[9][16], sbr_stop[9][14], sbr_goal[9];
extern const sbr_book_t sbr_books[10];
extern const int8_t sbr_symbols[604];
extern const int32_t sbr_log2[65];              // Q28
extern const int32_t sbr_window[64][10];        // Q31: c[k + 64 * i]
extern const int16_t sbr_noise[512 + 64][2];    // The first entries follow again behind the last

#endif
