// dr_flac implementation unit: scalar code only (the ARM9 has no SIMD), no
// Ogg, no stdio wrappers (the player supplies its own I/O callbacks).
// CRC checking stays enabled so corrupted frames are detected.
#include "decoder.h"
// Count frames dr_flac drops on a CRC mismatch (it skips them silently).
#define DRFLAC_ON_CORRUPT_FRAME() (decoder_bad_frames++)
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_WCHAR
#include "flac_config.h"
