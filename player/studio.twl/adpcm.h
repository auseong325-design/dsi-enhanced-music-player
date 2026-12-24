// Voice recordings: IMA ADPCM in standard WAV blocks, a rate converter and
// the voice effects. Fixed point apart from the filter design; no file,
// screen or console access. Used by the voice page and its host test.
#ifndef STUDIO_ADPCM_H
#define STUDIO_ADPCM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { VOICE_RATE = 16000, WAV_HEAD = 512, IMA_BLOCK = 256, IMA_FRAMES = 505 };

// The step index runs on from block to block; the first sample of a block is
// stored as it is.
typedef struct { int value, index; } ima_t;
void ima_encode(ima_t *s, const int16_t in[IMA_FRAMES], uint8_t out[IMA_BLOCK]);
// bytes: 4 or more. Returns 1 + 8 for each complete group of four bytes.
int ima_decode(const uint8_t *block, int bytes, int16_t *out);

// The header fills one sector, so the sound begins on a sector of its own.
// It may be written again at any time with the length reached so far.
void wav_head(uint8_t out[WAV_HEAD], bool pcm, uint32_t frames);
uint32_t wav_bytes(bool pcm, uint32_t frames);

typedef struct { uint32_t start, bytes, frames, rate; int block, per_block; bool pcm; } wav_t;
// head: the first n bytes of the file (512 are enough for our own files).
// Mono PCM 16 bit and IMA ADPCM only. A length beyond the file is cut.
bool wav_read(const uint8_t *head, size_t n, uint32_t file, wav_t *w);

// Any rate to any rate, 1:4 to 4:1, one channel. 64 phases of a windowed
// sinc; the band ends below the lower of both rates.
enum { CONV_PHASES = 64, CONV_TAPS = 64, CONV_CHUNK = 256 };
typedef struct {
    uint32_t step, at;          // input samples per output, Q20
    int taps, fill, skip;
    int16_t table[CONV_PHASES * CONV_TAPS];
    int16_t in[CONV_TAPS + CONV_CHUNK];
} conv_t;
void conv_open(conv_t *c, uint32_t from, uint32_t to);      // rates in 1/256 Hz
// Room for another conv_room() samples, then output until it returns less
// than max.
int conv_room(const conv_t *c);
void conv_put(conv_t *c, const int16_t *in, int n);
int conv_get(conv_t *c, int16_t *out, int max);
void conv_flush(conv_t *c);     // silence behind the last sample, taps / 2

enum { FX_PLAIN, FX_FAST, FX_SLOW, FX_BACK, FX_ROBOT, VOICE_FX };
// Speed of the tape in 1/256.
int effect_speed(int fx);
typedef struct { int16_t comb[128]; uint32_t phase; int at; } robot_t;
void robot_open(robot_t *r);
void robot_run(robot_t *r, int16_t *s, int n);
// Volume in Q8 that brings a peak to -2 dB, between 1 and 6 times.
int voice_gain(int peak);
void voice_scale(int16_t *s, int n, int gain);      // Q8, limited

// Takes away the constant part and what lies below 90 Hz.
typedef struct { int32_t low; } hum_t;
void hum_run(hum_t *h, int16_t *s, int n);

// The loudest samples of a recording of any length in a fixed number of
// columns: when they are full, two become one.
enum { PEAKS = 480 };
typedef struct { uint32_t per, left; int count, now; uint8_t top[PEAKS]; } peaks_t;
void peaks_open(peaks_t *p, uint32_t per);
void peaks_run(peaks_t *p, const int16_t *s, int n);
int peaks_all(const peaks_t *p);        // the loudest, 0..127

#endif
