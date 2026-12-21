// drflac_init_info includes an entire L2 cache on the stack while opening.
// The decoder already reads aligned 16–128 KiB chunks. Bound the extra RAM
// cache here, identically for every translation unit using drflac structs.
#ifndef DSI_FLAC_CONFIG_H
#define DSI_FLAC_CONFIG_H
#ifndef DR_FLAC_BUFFER_SIZE
#define DR_FLAC_BUFFER_SIZE 1024
#endif
#include "dr_flac.h"
#endif
