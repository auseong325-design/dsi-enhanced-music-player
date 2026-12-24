// ARM9 side of the audio output.
//
// Decoded, resampled 47.605 kHz stereo s16 frames go into a PCM FIFO in main
// RAM (1.38 s). One of two backends plays them:
//
// - SPU (default): the same path as the DSi Sound app. A 200 Hz timer IRQ
//   copies frames into two looping PCM16 rings that the ARM7 plays on NITRO
//   SPU channels 0/1 at exactly one sample per 47.6 kHz I2S frame, unity
//   volume and full-left/right pan (bit-transparent channel stage).
// - DSP: the Teak copies frames by DMA into its ring and feeds the BTDMP
//   (DSP-only I2S mix). Kept for A/B comparison.
#ifndef AUDIO_OUT_H__
#define AUDIO_OUT_H__

#include <stdbool.h>
#include <stdint.h>

#include "audio_ipc.h"

#define PCM_FIFO_FRAMES ARM_FIFO_FRAMES

#define AUDIO_BACKEND_SPU   0
#define AUDIO_BACKEND_DSP   1

typedef struct {
    int backend;            // AUDIO_BACKEND_*
    uint16_t underruns;     // Output ran out of data while playing
    uint16_t late;          // SPU: fill IRQ too late, stale samples played
    uint16_t peak_l, peak_r;    // Max |sample| since the previous call
    uint32_t out_level;     // Frames taken by the backend, not played yet
    uint32_t fifo_level;    // Frames waiting in the ARM9 FIFO
    uint32_t fifo_min;      // SPU, UINT32_MAX until an active refill
    // DSP backend only:
    uint16_t dsp_state;
    uint16_t heartbeat;
    uint32_t chk_count;     // Played 256-frame windows verified against the source
    uint32_t chk_bad;       // ... that did not match
    uint16_t idx_err;       // DSP ring position slipped against the ARM9 index
    uint16_t loop_max_us;   // Longest DSP loop pass since the previous call
    uint16_t stalls;        // DSP loop passes over 120 us
    uint16_t dma_chunk;     // Frames per DSP DMA copy
    uint16_t hw_empty;      // I2S FIFO ran dry while playing (audible gap)
    uint16_t dma_max_us;    // Longest exclusive DMA copy since the previous call
    uint16_t dma_mode;      // 1 = exclusive (no I2S FIFO writes during DMA)
} audio_status_t;

// Sound hardware on, at 47 kHz. Both stop whatever plays, so this comes
// before the first sound and audio_init() leaves them alone.
void audio_power(void);
// Loads the DSP (optional) and starts the SPU backend. Returns false with a
// message when no backend works.
bool audio_init(char *err, int errlen);
void audio_shutdown(void);

int audio_get_backend(void);
bool audio_backend_available(int backend);
// Why the DSP backend is unavailable, or NULL.
const char *audio_dsp_error(void);
// Drops everything buffered and switches backends. The caller restarts
// playback (the buffers are empty afterwards).
bool audio_set_backend(int backend);
#ifdef MUSIC_USB
// Drops everything buffered and starts the SPU channels again, so the ARM7
// can start its USB mirror clock with them. SPU backend only.
bool audio_restart(void);
#endif

// Free space in the ARM9 FIFO, in frames (keeps a guard behind the reader).
uint32_t audio_fifo_space(void);
// Frames queued in the ARM9 FIFO, not yet taken by the backend.
uint32_t audio_fifo_level(void);
// Appends frames (interleaved s16 stereo). count <= audio_fifo_space().
void audio_fifo_write(const int16_t *frames, uint32_t count);

// Total frames ever written to the FIFO, and frames actually played so far
// (written - queued in FIFO - queued in the backend). Monotonic, 64-bit.
uint64_t audio_frames_written(void);
uint64_t audio_frames_played(void);
// The frames that play now, as mono (L + R) / 2, for visualizations. False
// if they are not in the FIFO (nothing playing).
bool audio_peek(int16_t *out, int frames);
bool audio_peek_stereo(int16_t *out, int frames);

void audio_play(void);   // Fade in / resume
void audio_pause(void);  // Fade out, keep buffers
// Fade out and drop everything buffered. Blocks until the backend confirms
// (a few ms). Returns false on timeout.
bool audio_flush(void);

// Optional hand-off to a movie. Just after a flush the unplayed SPU frames
// are still intact. Retain them before the movie overwrites the ring. After
// another flush, restore them and report how far to move music timestamps.
// The caller frees the returned allocation, including on restore failure.
typedef struct audio_pending audio_pending_t;
audio_pending_t *audio_retain(uint64_t previous_end);
bool audio_requeue(const audio_pending_t *saved, uint64_t *advance);

// When set, running out of data is the end of the stream, not an underrun.
void audio_set_eos(bool eos);
// Volume, Q15 with 32768 = unity (bit-exact passthrough).
void audio_set_gain(uint16_t gain);
// DSP DMA copy size (16..256 frames) and mode, for A/B testing. Exclusive:
// the DSP fills the I2S FIFO, then copies and waits (no overlap).
void audio_set_dma(uint16_t frames, bool exclusive);

// SPU samples since the last diagnostic tick, independent of seeks and meters.
uint32_t audio_take_window_min(void);
void audio_reset_min(void);
void audio_get_status(audio_status_t *st);
// Same snapshot, without consuming the GUI's peaks or DSP maxima.
void audio_inspect(audio_status_t *st);
// cpuGetTiming() ticks spent in the audio IRQ since the previous call.
uint32_t audio_take_isr_time(void);
// False once the active backend has stopped advancing for ~2 s.
bool audio_alive(void);

// DSi backlight register value (0..4 = levels 1..5), or -1. Asks the ARM7.
int audio_backlight_level(void);

#endif // AUDIO_OUT_H__
