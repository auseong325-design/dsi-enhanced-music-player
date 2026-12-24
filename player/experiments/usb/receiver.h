#ifndef MUSIC_USB_RECEIVER_H
#define MUSIC_USB_RECEIVER_H
#include "eq.h"
#include "input.h"
#include "resampler.h"
#include "tone.h"

// Output frames kept back until playback starts. A power of two.
#define RECEIVER_HOLD 2048

typedef struct {
    resampler_t src;
    uint32_t cursor, rebuffers;
    int target, settle;
    int32_t error, fraction;
    bool playing;
    volatile bool busy;     // the main loop is in here: the interrupt stays out
    bool assisted;
    // Converted audio waits here before the start, so that a late call
    // can drop the oldest part instead of starting with too much queued.
    unsigned held, head;
    int16_t hold[RECEIVER_HOLD*2] __attribute__((aligned(4)));
    // The player's equalizer and sound modes. Off, no sample passes them.
    eq_t eq;
    tone_t tone;
    int32_t fine[(USB_FRAMES+2)*2];
    int from,late;          // frames that wait before the start; packets before the interrupt helps
    bool again;             // another delay: start over
} receiver_t;

bool receiver_init(receiver_t *s);
// gain: ten bands in dB, or NULL; tone: TONE_*. quick: about 31 ms of sound
// wait instead of 52. After receiver_init, and whenever one of them changes.
void receiver_tune(receiver_t *s,const int8_t *gain,unsigned tone,bool quick);
void receiver_pump(receiver_t *s,const volatile usb_input_t *queue);
// From the output interrupt, every 5 ms: keeps a stream alive while the main
// loop repaints both screens or waits for a file. It never starts, stops or
// resets one.
void receiver_assist(receiver_t *s,const volatile usb_input_t *queue);
#endif
