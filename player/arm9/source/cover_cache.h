// Optional thumbnail cache. All normal calls use an aligned 96 by 96 buffer.
// Never writes while audio is playing. A miss always falls back to the source.
#ifndef MUSIC_COVER_CACHE_H
#define MUSIC_COVER_CACHE_H
#include "art.h"
#define COVER_BOX 96
bool cover_render(const art_src_t *source, uint16_t *out, int box, uint16_t background);
#endif
