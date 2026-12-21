#ifndef MUSIC_USB_RECEIVER_H
#define MUSIC_USB_RECEIVER_H
#include "input.h"
#include "resampler.h"

typedef struct {
    resampler_t src;
    uint32_t cursor, rebuffers;
    int target, settle;
    int32_t error, fraction;
    bool playing;
} receiver_t;

bool receiver_init(receiver_t *s);
void receiver_pump(receiver_t *s,const volatile usb_input_t *queue);
#endif
