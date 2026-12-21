#ifndef MUSIC_TEAK_SCOPE_H
#define MUSIC_TEAK_SCOPE_H
#include <stdbool.h>
#include "analyzer.h"
#include "fft_link.h"

void scope_tick(uint32_t clock, bool active);
bool scope_display(spectrum_t *output, const int16_t *pcm, bool discontinuity, uint32_t clock);
bool scope_failed(void);

// Platform transport, also supplied by the host integration test.
bool scope_boot(void);
void scope_off(void);
bool scope_submit(const int16_t *input, uint16_t seq);
bool scope_reply(uint16_t *value);
bool scope_read(uint16_t *data);

#endif
