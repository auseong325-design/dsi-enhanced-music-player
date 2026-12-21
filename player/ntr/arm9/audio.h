// ARM9 side of the DS audio output.
//
// Two looping PCM16 rings (left/right, AUDIO_RING samples each) are played
// by SPU channels 0/1. The ARM9 writes decoded samples ahead of the play
// position; the play position comes from ARM9 timers 2/3 counting SPU sample
// periods (both derive from the 33.513982 MHz bus clock, so they never
// drift). Positions are absolute sample counts since boot and never go back.
//
// Every start begins at ring index 0. Restarting after a pause or a buffer
// underrun rotates the unplayed samples to index 0 first, so nothing that
// was written is lost or repeated.
#ifndef NTR_AUDIO_H__
#define NTR_AUDIO_H__

#include <stdbool.h>
#include <stdint.h>

#define AUDIO_RING          65536u      // samples per channel (2.0 s at 32.7 kHz)
#define AUDIO_GUARD         512u        // never write this close behind the play head
#define AUDIO_UNDERRUN      1024u       // stop output below this many queued samples
#define AUDIO_MIXER_HZ_NUM  33513982u   // mixer rate = NUM / DEN Hz
#define AUDIO_MIXER_HZ_DEN  1024u

typedef struct {
    uint32_t underruns;     // output stopped because the ring ran dry
    uint32_t starts, stops;
    uint32_t ack_timeouts;  // ARM7 did not answer in time
    uint32_t min_level;     // lowest queued level seen while running (samples)
} audio_stats_t;

void audio_init(void);

// SPU timer (16.756 MHz ticks per sample). Only while stopped and empty.
void audio_set_timer(uint16_t timer);
uint16_t audio_timer(void);

// Samples that can be written now.
uint32_t audio_space(void);
// Samples written but not played yet.
uint32_t audio_level(void);
// Interleaved stereo s16 frames. count <= audio_space().
void audio_write(const int16_t *frames, uint32_t count);
// count samples of silence (for end-of-queue padding).
void audio_write_silence(uint32_t count);

uint64_t audio_written(void);
uint64_t audio_played(void);

bool audio_running(void);
// Starts output (fade-in). Needs at least AUDIO_UNDERRUN queued samples.
bool audio_start(void);
// Stops output with a fade, keeping the unplayed samples (pause).
void audio_stop(void);
// Stops output and drops everything queued (seek, track change).
void audio_flush(void);
// True once (then cleared) if the interrupt stopped the output on a dry ring.
bool audio_take_underrun(void);

// Master volume 0..127 (SPU master, applies at once).
void audio_set_volume(uint8_t volume);

// Interleaved stereo s16 frames that play now (for meters). False if idle.
bool audio_peek(int16_t *lr, uint32_t frames);

void audio_get_stats(audio_stats_t *st);

// Called from the VBlank interrupt (60 Hz).
void audio_vblank(void);

#endif // NTR_AUDIO_H__
