#ifndef MUSIC_USB_RECEIVER_H
#define MUSIC_USB_RECEIVER_H
#include "input.h"
#include "resampler.h"

// Output frames kept back until playback starts. A power of two.
#define RECEIVER_HOLD 2048

typedef struct {
    resampler_t src;
    uint32_t cursor, rebuffers;
    int target, settle;
    int32_t error, fraction;
    bool playing;
    // Converted audio waits here before the start, so that a late call
    // can drop the oldest part instead of starting with too much queued.
    unsigned held, head;
    int16_t hold[RECEIVER_HOLD*2] __attribute__((aligned(4)));
} receiver_t;

bool receiver_init(receiver_t *s);
void receiver_pump(receiver_t *s,const volatile usb_input_t *queue);
#endif
