// Inner loops of fm.c: one operator over a run of samples. fm_arm.s has the
// ARM versions, fm.c the same in C.
#ifndef FM_KERNEL_H__
#define FM_KERNEL_H__

#include <stdint.h>

typedef struct {
    uint32_t phase, step;       // A turn is 2^32
    const uint16_t *wave;       // Attenuation << 1 of the waveform, 4.8 bits
    const void *power;          // fm_power, or fm_gain for the tones
    const uint32_t *seg;        // Attenuation << 16 | samples (1..255), ends with 0
    int32_t *out;
    const int32_t *in;          // Modulation, one more word than samples is read
    int32_t last, prev;         // Own output of the last two samples
    uint32_t shift;             // Feedback, 10 - n, with FM_THIN 11 - n
} fm_run_t;

// Three modulators: none, the in buffer, own feedback. set stores, add sums.
// The sine loops use a quarter of the period, 256 steps: the data cache has
// only 4 KB. The wave loops use 1024 steps with the sign in bit 0.
typedef void fm_kernel_t(fm_run_t *run);
fm_kernel_t fm_sine_plain_set, fm_sine_plain_add, fm_sine_mod_set, fm_sine_mod_add, fm_sine_fb_set, fm_sine_fb_add,
            fm_wave_plain_set, fm_wave_plain_add, fm_wave_mod_set, fm_wave_mod_add, fm_wave_fb_set, fm_wave_fb_add;

// The same for operators that nothing depends on but the output: a multiply
// with samples instead of the second table, within the last bits of the chip.
// wave has the samples (int16_t) of a quarter of the sine, or all 1024.
fm_kernel_t fm_tone_plain, fm_tone_mod, fm_full_plain, fm_full_mod;

#endif
