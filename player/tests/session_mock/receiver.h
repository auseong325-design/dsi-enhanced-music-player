#pragma once
#include "input.h"
typedef struct { int live; } resampler_t;
typedef struct { resampler_t src; } receiver_t;
void resampler_free(resampler_t *r);
bool receiver_init(receiver_t *s);
void receiver_pump(receiver_t *s, const volatile usb_input_t *queue);
