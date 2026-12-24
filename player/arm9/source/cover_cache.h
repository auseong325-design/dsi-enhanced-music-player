// Optional thumbnail cache. All normal calls use an aligned 96 by 96 buffer.
// While a song plays it writes only when the audio buffer is full. A miss
// always falls back to the source.
#ifndef MUSIC_COVER_CACHE_H
#define MUSIC_COVER_CACHE_H
#include <string.h>
#include "art.h"
#define COVER_BOX 96
bool cover_render(const art_src_t *source, uint16_t *out, int box, uint16_t background);

// FAT reads every directory entry before a name, and a long name takes one
// entry per 13 characters. A search for art reads at most this much of a
// folder (about 290 names of 160 characters, 1300 short ones), asking in
// between whether to stop, then gives up: a large folder keeps its placeholder.
#define COVER_DIR_BYTES (128 * 1024)
static inline unsigned cover_dir_bytes(const char *name)
{
    return (unsigned)(strlen(name) / 13 + 2) * 32;
}
// art_load with cover_render, but the cover file next to the track comes
// from one bounded pass over its folder (see art_find for the names and
// their order). The last folder's result is kept until cover_forget.
// First of all a cover drawn by hand, when the drawer has one: it writes the
// path of the picture to out. NULL until the drawer sets it.
extern bool (*cover_drawn)(const char *path, const track_info_t *info, char *out, size_t size);
bool cover_load(const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t background);
// The same in pieces: call it again with the same song until it is no longer
// COVER_LATER. enough() is asked after every few pixels, and what is done by
// then is kept. out holds nothing of use before COVER_READY. Another song,
// or cover_load, drops the unfinished picture.
typedef enum { COVER_NONE, COVER_READY, COVER_LATER } cover_result_t;
cover_result_t cover_fetch(const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t background,
                          bool (*enough)(void));
void cover_settle(void);        // when nothing is being looked for: write the last picture down, if the music allows it now
void cover_drop(void);          // closes everything, before files change
// The folder contents may have changed (another folder or a new listing).
void cover_forget(void);
#endif
