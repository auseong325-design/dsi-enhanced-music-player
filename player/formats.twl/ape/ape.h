// Shared by the files of this directory. The assembly relies on these offsets.
#ifndef APE_H__
#define APE_H__

#define APE_CHUNK 128           // Frames per pass, a multiple of 4
#define APE_BIAS 0x4000         // Kept in the filter weights, so that they are never negative

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

// Range decoder. The input is kept one bit later than in the file, so that
// whole bytes can be added to low. range 0 marks damaged data.
typedef struct {
    const uint8_t *p, *stop;    // No frame of values starts behind stop
    uint32_t low, range;
    const uint32_t *inverse;    // 2^32 / i rounded up, for i = 2..512
} ape_range_t;

// Adaptive filter of 16 to 1280 taps for one channel, four samples per step.
//
// The original changes every weight after every sample by a small step. Its
// size depends only on the age of the tap and on the sample there: a * f, with
// a from 8 for the newest tap to 1 from the ninth on, and f one of 0, 1, 2, 4
// with a sign. Here the four youngest taps are done that way. All others are
// changed once in four samples, by sums of four f that were prepared in rows,
// and the sums of products are corrected for the steps they have missed. The
// results are the same to the last bit.
typedef struct {
    int16_t *w;                 // Weights without the 4 youngest: ages 8..5 at half size, then from
                                // the oldest to age 9. Fours in the order 0 2 1 3, each + bias
    int16_t *x;                 // Outputs, the last "order" of them from pos on
    int16_t *f;                 // Step sizes, likewise
    uint32_t *rows;             // For every 4 places of x 8 words of 4 sums + 16: signs
                                // ++++ +++- ++-+ ++-- +-++ +-+- +--+ +---
    uint32_t *mixed;            // One word each, for signs with zeros
    uint32_t pos, order;
    uint32_t shift, bias;
    uint32_t average;
    int32_t head[4];            // Weights of age 4..1
    int32_t kept[3];            // Sums of f * x at distance 1..3 without the newest part
    int32_t sum;                // Sum of x, the ages 8..5 twice
    uint32_t bytes;             // The last four f + 4
    uint32_t old;               // Step rule before version 3.98
    uint32_t carry;             // Added to a sample where the rounding of its sum overflows
    uint32_t ring;              // x, f and rows have "order" places, x and f the first 4 once more.
                                // Otherwise they have room for a chunk behind, and pos starts at 0
} ape_filter_t;

// The last predictor of a channel: nine taps on its own past and on the other
// channel, then a fixed one.
typedef struct {
    int32_t ma[4], a[4];        // Weights; differences of the last outputs, newest third; last output
    int32_t out;
    int32_t mb[5], b[5];        // The same for the other channel, its last value at the end
    uint32_t level;             // Typical input, 24 bit files only
    uint8_t *wide;              // See ape_t
} ape_stage_t;

// Values of n frames for one channel, or two in turn (out1 first). sum: coder
// state of the channels. Returns the frames done: fewer when the input runs
// out or is damaged.
int32_t ape_value(ape_range_t *r, uint32_t *sum);
int ape_values(ape_range_t *r, uint32_t *sum, int32_t *out0, int32_t *out1, int n);
// n samples in place, n a multiple of 4.
void ape_filter4(ape_filter_t *f, int32_t *v, int n);
// n values in place. kind 0: one channel. 1: two channels, s and v of the
// first, those of the second behind. + 2: 24 bit files that may need sums of
// more than 32 bits, see ape_choose.
void ape_stages(ape_stage_t *s, int32_t *v, int n, int kind);
int32_t ape_choose(ape_stage_t *s, int32_t in, int32_t cut, int32_t whole);
// Two channels of 16 or 24 bits to the output format. Returns the checksum, and
// something in the upper half if a sample had more than 16 bits.
uint64_t ape_store16(const int32_t *v, int16_t *out, int n, uint32_t crc, const uint32_t *table);
uint32_t ape_store24(const int32_t *v, int32_t *out, int n, uint32_t crc, const uint32_t *table);
#endif

#endif
