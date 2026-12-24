// Shared by the sound chip and its inner loops: spu_mix.s, or spu_mix.c for
// hosts. Both give the same bits.
#ifndef PSX_SPU_H__
#define PSX_SPU_H__

#define SPU_BLOCK_END (28 << 12)

#ifndef __ASSEMBLER__
#include <stdint.h>

// Volume of a voice for some frames. The sides are -0x4000..0x3fff.
typedef struct {
    const int16_t (*weights)[4];    // spu_gauss, or a copy
    int32_t level, change;      // Envelope, Q30
    int32_t left, right;
} spu_gain_t;

// 31 samples: three of the last block, then 28 new ones. Pairs from every even
// place, 16 words further pairs from every odd place, so that four samples in a
// row always start at a word.
typedef uint32_t spu_buffer_t[32];

extern const int16_t spu_gauss[256][4] __attribute__((aligned(8)));

// The 14 bytes at in + 2. predict: two weights in Q14, scale: 1 << (14 - shift).
void spu_adpcm(uint32_t *buf, const uint8_t *in, uint32_t predict, uint32_t scale);
// Adds up to 64 frames that start inside the block. The level moves every second frame.
void spu_voice(int32_t *out, const uint32_t *buf, uint32_t pos, uint32_t step, int n, const spu_gain_t *g);

// The reverb. All of these take pairs of samples in words, n is a multiple of 4.
// Resampling: 20 taps around the middle one. The results are Q30 times volume / 2.
void spu_fir(int32_t *out, const uint32_t *x, const uint32_t *middle, int n, int32_t volume);
// walls: gain of the wall, and in the upper half of the filter. old: its last output << 16
void spu_reflect(const uint32_t *in, const uint32_t *from, uint32_t *to, int n, uint32_t walls, int32_t old);
// Sum of four delays, Q31. volumes: halves of the four gains.
void spu_comb(int32_t *out, const uint32_t *const from[4], int n, const uint32_t volumes[2]);
void spu_allpass(int32_t *v, const uint32_t *from, uint32_t *to, int n, int32_t gain);

// Sums have the 16-bit range times 2^11. n frames, a multiple of 4.
// Adds wet to dry, and sorts it into the inputs of the reverb: left even, left
// odd, right even, right odd frames. All but the second start at the upper half
// of a word, whose lower half is taken over.
void spu_split(const int32_t *wet, int32_t *dry, int n, uint32_t *const to[4]);
// Results of spu_fir as samples. Results of spu_allpass, to the upper half of
// the first word on. This one returns the bits in which they differ from 0 or -1.
void spu_pack(uint32_t *out, const int32_t *v, int n);
int32_t spu_pack_odd(uint32_t *out, const int32_t *v, int n);
// Adds the output of the reverb: v from spu_fir for every second frame, back
// for the others. n of each.
typedef struct {
    const int32_t *left, *right;
    const uint32_t *left_back, *right_back;     // This one from the upper half of its first word on
    int32_t volumes;                            // Left in the lower half
} spu_echo_t;
void spu_echo(int32_t *dry, const spu_echo_t *e, int n);
// Output with the main volumes, left in level[0]. Clears the sums.
void spu_output(int16_t *out, int32_t *dry, int n, const int32_t level[2], const int32_t step[2]);
#endif
#endif
