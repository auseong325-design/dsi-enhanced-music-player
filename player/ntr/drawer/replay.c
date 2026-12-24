// The replay page. For the few seconds of a GIF animation its working space
// may come out of what is kept for the next song.
#include "ds.h"
#include <malloc.h>
#include "../../arm9/source/studio/shell.h"
static void *film_alloc(size_t n);
#define big_alloc film_alloc
#include "../../arm9/source/studio/replay.twl.c"
#undef big_alloc
static void *film_alloc(size_t n) { return n == sizeof(film_t) ? memalign(32, n) : big_alloc(n); }
