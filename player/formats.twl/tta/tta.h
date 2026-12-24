// Shared by tta.c and tta_arm.s. The assembly relies on these offsets.
#ifndef TTA_H__
#define TTA_H__

#define TTA_CHUNK 128           // Frames per pass

#ifndef __ASSEMBLER__
#include <stdint.h>

// Bits come least significant first. lo always holds 32 of them, hi the next
// "more" (0..31), and the rest starts at p.
typedef struct {
    uint32_t lo, hi, more;
    const uint32_t *p;
    const uint32_t *stop;       // The fast path does not load from here on
} tta_bits_t;

typedef struct { uint32_t k0, k1, sum0, sum1; } tta_rice_t;

typedef struct {
    int32_t gain[8];            // Filter weights
    uint32_t signs;             // Bit 31 down to 24: weight step of tap 0..7 is negative
    int32_t line[8 + TTA_CHUNK];    // Oldest first: 4 delayed values, 3 differences, the last output
} tta_filter_t;

// Decodes up to count values, with the coder states of the channels in turn
// starting at rice[0]. Stops early at values that need the careful path.
// Returns the number done.
int tta_rice(tta_bits_t *bits, tta_rice_t *rice, unsigned channels, int32_t *out, int count);
// Residuals to filter output in place, count values that lie step bytes apart.
void tta_filter9(tta_filter_t *f, int32_t *x, int count, int step);     // 16 bit files
void tta_filter10(tta_filter_t *f, int32_t *x, int count, int step);    // 8 and 24 bit
#endif

#endif
