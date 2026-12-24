// Shared by wv.c and wv_arm.s. The assembly relies on these offsets.
#ifndef WV_H__
#define WV_H__

#define WV_CHUNK 256            // Frames per pass

#ifndef __ASSEMBLER__
#include <stdint.h>

// Bits come least significant first: bc of them in sr, the rest from p on.
typedef struct {
    uint32_t sr, bc;
    const uint16_t *p, *stop;   // From stop on there may be less than 32 bytes left
} wv_bits_t;

typedef struct {
    wv_bits_t bits;
    uint32_t held;              // The last count of ones was odd: 1, even: 2 (the next value needs none)
    uint32_t median[2][3];
} wv_words_t;

typedef struct {
    int32_t term, delta;
    int32_t weight[2];
    int32_t past[16];           // Output of this pass before the chunk, oldest first, as in the buffer
} wv_term_t;

// Decodes lossless values, the channels in turn from "first" on. stereo: 0, or
// 12 for the way to the medians of the other channel. Stops early at values
// that need the careful path. Returns the number done.
int wv_words(wv_words_t *w, int32_t *out, int count, int first, int stereo);
// One decorrelation pass in place over an even number of frames, with the past
// in front of x. Returns where it stopped: before a sample of 28 bits or more,
// which wide looks for.
int32_t *wv_stereo(int32_t *x, int32_t *end, wv_term_t *t, int wide);
int32_t *wv_mono(int32_t *x, int32_t *end, wv_term_t *t, int wide);
#endif

#endif
