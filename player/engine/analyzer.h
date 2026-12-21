#ifndef MUSIC_ANALYZER_H
#define MUSIC_ANALYZER_H
#include <stdint.h>

#define ANALYSIS_FRAMES 1024
#define ANALYSIS_BANDS 24
#define ANALYSIS_WAVE 112

typedef struct {
    uint8_t bars[ANALYSIS_BANDS]; // Approx. -60 dB through full scale
    uint8_t peak[2];
    int8_t low[2][ANALYSIS_WAVE], high[2][ANALYSIS_WAVE];
    uint16_t strongest_bin;
} spectrum_t;

// Refresh only waveform and peaks when the optional DSP supplied the bins.
void analyze_wave(spectrum_t *out, const int16_t pcm[2*ANALYSIS_FRAMES]);

// Main thread only. Stereo signed 16-bit input remains unmodified.
void analyze_pcm(spectrum_t *out, const int16_t pcm[2*ANALYSIS_FRAMES]);
#endif
