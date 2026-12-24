// The sound chip of the Super Nintendo. Same results as Spc_Dsp of
// Game_Music_Emu 0.6.6, but one voice after the other for blocks of samples.
// Copyright (C) 2007 Shay Green, LGPL 2.1 or later (LICENSE).
#ifndef SPC_DSP_H
#define SPC_DSP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SPC_BLOCK = 32, SPC_PAST = 12 };

typedef struct {
    int32_t buf[SPC_PAST];          // Decoded samples, the oldest first
    uint32_t pos;                   // Between them, 4096 is one. From 4 on, the next 4 are decoded
    uint16_t addr;                  // Of the BRR block
    int16_t env, hidden;            // hidden: before limits
    uint8_t at;                     // In the block: 1, 3, 5, 7
    uint8_t delay, mode;            // delay: samples until a new note starts
} spc_voice_t;

typedef struct {
    uint8_t reg[128];
    uint32_t hist[8];               // Of the echo, left in the low half
    uint32_t noise;
    int32_t count[3];               // Down to the next step of the slowest rates
    uint32_t echo_at, echo_end;
    uint8_t odd, kon, new_kon, koff;
    spc_voice_t voice[8];
} spc_dsp_t;

void spc_dsp_init(spc_dsp_t *s, const uint8_t reg[128]);

static inline void spc_dsp_write(spc_dsp_t *s, unsigned reg, unsigned data)
{
    s->reg[reg] = data;
    if (reg == 0x4c) s->new_kon = data;
    if (reg == 0x7c) s->reg[reg] = 0;
}

// True if a write changes nothing: many programs set everything again and again.
static inline bool spc_dsp_same(const spc_dsp_t *s, unsigned reg, unsigned data)
{
    return s->reg[reg] == data && reg != 0x7c && (reg & 14) != 8 && (reg != 0x4c || !(data | s->new_kon));
}

// n samples, with out at most SPC_BLOCK. Without only time passes: nothing is
// decoded and the echo stays as it is.
void spc_dsp_run(spc_dsp_t *s, uint8_t *ram, int16_t (*out)[2], int n);

// How loud the voices are: the envelope and the volume, 18 bits.
static inline uint32_t spc_dsp_level(const spc_dsp_t *s, int voice)
{
    int l = (int8_t)s->reg[voice << 4], r = (int8_t)s->reg[voice << 4 | 1];
    l = l < 0 ? -l : l, r = r < 0 ? -r : r;
    return s->voice[voice].env * (l > r ? l : r);
}

#ifdef __cplusplus
}
#endif

#endif
