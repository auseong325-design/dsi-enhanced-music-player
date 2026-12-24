#include <setjmp.h>
#include <stdlib.h>
#include "opus_state.h"
#include "opus.h"
#include "dsi_mdct.h"
#include "arch.h"
#include "stack_alloc.h"

// Set by every user of libopus before a call. celt_fatal() jumps there.
extern jmp_buf *opus_failure;

struct opus_state {
    char *scratch;
    int gain;
    bool tables;
    OpusDecoder *decoder;
};

// The library keeps its large arrays in a stack of its own behind two globals.
#define GUARD(s, bad) \
    jmp_buf failure; \
    global_stack = scratch_ptr = (s)->scratch; \
    opus_failure = &failure; \
    if (setjmp(failure)) { opus_failure = NULL; return bad; }

static int prepare(opus_state_t *s, unsigned channels)
{
    GUARD(s, -1);
    return opus_decoder_init(s->decoder, 48000, channels) == OPUS_OK ? 0 : -1;
}

opus_state_t *opus_state_open(unsigned channels)
{
    opus_state_t *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->scratch = malloc(GLOBAL_STACK_SIZE);
    s->tables = opus_mdct_open();
    s->decoder = s->scratch && s->tables ? malloc(opus_decoder_get_size(channels)) : NULL;
    if (s->decoder && !prepare(s, channels)) return s;
    opus_state_close(s);
    return NULL;
}

void opus_state_close(opus_state_t *s)
{
    if (!s) return;
    if (scratch_ptr == s->scratch) global_stack = scratch_ptr = NULL;
    free(s->scratch);
    free(s->decoder);
    if (s->tables) opus_mdct_close();
    free(s);
}

static int control(opus_state_t *s, bool restart)
{
    GUARD(s, -1);
    if (restart) opus_decoder_ctl(s->decoder, OPUS_RESET_STATE);
    return opus_decoder_ctl(s->decoder, OPUS_SET_GAIN(s->gain));
}

void opus_state_restart(opus_state_t *s) { control(s, true); }

void opus_state_gain(opus_state_t *s, int q8)
{
    s->gain = q8;
    control(s, false);
}

unsigned opus_state_frames(const uint8_t *packet, int bytes)
{
    int n = bytes > 0 ? opus_packet_get_nb_samples(packet, bytes, 48000) : 0;
    return n > 0 ? n : 0;
}

int opus_state_decode(opus_state_t *s, const uint8_t *packet, int bytes, int16_t *out, int max)
{
    GUARD(s, -1);
    int n = opus_decode(s->decoder, bytes > 0 ? packet : NULL, bytes, out, max, 0);
    return n < 0 ? -1 : n;
}
