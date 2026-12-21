// Single foreground decoder. The music IRQ never calls Opus. The opcodes
// and all large working arrays remain outside the ARM9 user stack.
#include "movie_opus.h"
#include "opus.h"
#include "arch.h"
#include "stack_alloc.h"
#include <setjmp.h>
#include <stdlib.h>

static OpusDecoder *decoder;
static jmp_buf failure;

// Route hardening checks (including scratch exhaustion) to the normal
// decode error path. Only the three protected calls below enter libopus.
__attribute__((noreturn)) void celt_fatal(const char *msg, const char *file, int line)
{
    (void)msg;
    (void)file;
    (void)line;
    longjmp(failure,1);
}

void movie_opus_close(void)
{
    free(decoder);
    decoder=NULL;
    free(scratch_ptr);
    global_stack=scratch_ptr=NULL;
}

bool movie_opus_open(unsigned channels)
{
    if (decoder || (channels!=1 && channels!=2)) return false;
    global_stack=scratch_ptr=malloc(GLOBAL_STACK_SIZE);
    if (!global_stack) return false;
    if (setjmp(failure)) return false;
    int bytes=opus_decoder_get_size(channels);
    if (bytes<=0 || !(decoder=malloc((unsigned)bytes))) return false;
    return opus_decoder_init(decoder,48000,channels)==OPUS_OK;
}

bool movie_opus_reset(void)
{
    if (!decoder) return false;
    if (setjmp(failure)) return false;
    global_stack=scratch_ptr;
    return opus_decoder_ctl(decoder,OPUS_RESET_STATE)==OPUS_OK;
}

bool movie_opus_frame(const uint8_t *packet, unsigned bytes, int16_t *dst, unsigned frames)
{
    if (!decoder || !bytes || bytes>2048 || frames>1152) return false;
    if (setjmp(failure)) return false;
    global_stack=scratch_ptr;
    return opus_decode(decoder,packet,bytes,dst,frames,0)==(int)frames;
}
