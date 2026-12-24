// The drawer's files as on the DSi. A picture can always be saved: if the song
// has the memory for that, it lends it and goes on afterwards.
#include "ds.h"
#include "host.h"
#define drawing_write write_drawing
#include "../../arm9/source/studio/files.twl.c"
#undef drawing_write

bool drawing_write(const char *path, png_page_t *page)
{
    errno = 0;
    bool ok = write_drawing(path, page);
    if (ok || errno != ENOMEM) return ok;
    host_rest(true);
    ok = write_drawing(path, page);
    host_rest(false);
    return ok;
}
