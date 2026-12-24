// Parametric stereo for the AAC decoder: a second channel from one and a few numbers.
#ifndef PS_H__
#define PS_H__

#include <stdbool.h>
#include <stdint.h>
#include "bits.h"
#include "num.h"
#include "../common/fft.h"

typedef struct ps ps_t;

ps_t *ps_open(void);                // free() it
void ps_restart(ps_t *p);
bool ps_read(ps_t *p, bits_t *b);
// The settings that were read for this frame, or those from before
void ps_begin(ps_t *p, const num_tables_t *t, unsigned slots);
// low: the row of the lowest bands at this slot, 6 more follow in steps of width.
// left: 64 bands of the one channel, then of the left one.
void ps_slot(ps_t *p, const num_tables_t *t, unsigned slot, const cpx_t *low, unsigned width, cpx_t *left, cpx_t *right);
void ps_end(ps_t *p, const cpx_t *low, unsigned width);                     // low: six rows before the end

#endif
