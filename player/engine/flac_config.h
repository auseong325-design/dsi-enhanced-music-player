// drflac_init_info includes an entire L2 cache on the stack while opening.
// The decoder already reads aligned 16–128 KiB chunks. Bound the extra RAM
// cache here, identically for every translation unit using drflac structs.
#ifndef DSI_FLAC_CONFIG_H
#define DSI_FLAC_CONFIG_H
#ifndef DR_FLAC_BUFFER_SIZE
#define DR_FLAC_BUFFER_SIZE 1024
#endif
#include <stdint.h>
#include "dr_flac.h"
// Continue at another frame boundary, after the caller moved the input there.
void flac_restart(drflac *f, uint64_t frame);
// More than two channels as a stereo mix. mask: speakers in WAVE order, 0 for the usual ones.
int flac_mixed(drflac *f, uint32_t mask, int32_t *out, int max);
#endif
