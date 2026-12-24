// Single foreground decoder. The music IRQ never calls Opus. The opcodes
// and all large working arrays remain outside the ARM9 user stack.
#include "movie_opus.h"
#include "opus.h"
#include "dsi_mdct.h"
#include "arch.h"
#include "stack_alloc.h"
#include <setjmp.h>
#include <stdlib.h>

static OpusDecoder *decoder;
static char *scratch;
static bool tables;
static jmp_buf failure;
// The decode in progress, also of music streams (formats.twl/ogg/opus_state.c).
jmp_buf *opus_failure;

// Route hardening checks (including scratch exhaustion) to the normal
// decode error path. Only the three protected calls below enter libopus.
__attribute__((noreturn)) void celt_fatal(const char *msg, const char *file, int line)
{
    (void)msg;
    (void)file;
    (void)line;
    longjmp(*opus_failure,1);
}

void movie_opus_close(void)
{
    free(decoder);
    decoder=NULL;
    free(scratch);
    global_stack=scratch_ptr=scratch=NULL;
    if (tables) opus_mdct_close();
    tables=false;
}

bool movie_opus_open(unsigned channels)
{
    if (decoder || (channels!=1 && channels!=2)) return false;
    if (!tables && !(tables=opus_mdct_open())) return false;
    global_stack=scratch_ptr=scratch=malloc(GLOBAL_STACK_SIZE);
    if (!scratch) return false;
    opus_failure=&failure;
    if (setjmp(failure)) return false;
    int bytes=opus_decoder_get_size(channels);
    if (bytes<=0 || !(decoder=malloc((unsigned)bytes))) return false;
    return opus_decoder_init(decoder,48000,channels)==OPUS_OK;
}

bool movie_opus_reset(void)
{
    if (!decoder) return false;
    opus_failure=&failure;
    if (setjmp(failure)) return false;
    global_stack=scratch_ptr=scratch;
    return opus_decoder_ctl(decoder,OPUS_RESET_STATE)==OPUS_OK;
}

bool movie_opus_frame(const uint8_t *packet, unsigned bytes, int16_t *dst, unsigned frames)
{
    if (!decoder || !bytes || bytes>2048 || frames>1152) return false;
    opus_failure=&failure;
    if (setjmp(failure)) return false;
    global_stack=scratch_ptr=scratch;
    return opus_decode(decoder,packet,bytes,dst,frames,0)==(int)frames;
}
