#pragma once
#include <stdint.h>
#define AUDIO_BACKEND_SPU 0
int audio_get_backend(void);
void audio_flush(void);
void audio_set_gain(uint16_t gain);
