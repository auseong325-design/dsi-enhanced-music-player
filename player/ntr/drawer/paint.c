// The paint page in the DS's memory: 128 KB for undo, and the layers and the
// trail of a picture are read straight to where the page keeps them.
#include "ds.h"
#include <stdlib.h>
#include <string.h>
#include "../../arm9/source/storage.h"
#include "../../arm9/source/studio/shell.h"
#include "../../arm9/source/studio/files.h"
extern size_t music_inflate_work(void);
extern size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);

// A picture on its way from the file to the page.
static struct { canvas_t cv; void *room, *trail; size_t bytes; bool given, lent; } in;
static bool no_room;        // the layers are there, but not the memory for them
static void *paint_alloc(size_t n);

static void paint_free(void *p)
{
    if (p && p == in.trail && in.lent) in.lent = false;
    else free(p);
}

static bool sheet_begin(canvas_t *c, void *memory, int w, int h, int layers, void *undo, size_t undo_bytes)
{
    if (!in.given || memory != in.room) return canvas_init(c, memory, w, h, layers, undo, undo_bytes);
    *c = in.cv;
    c->ring = undo;
    c->cap = undo_bytes;
    return true;
}

static void sheet_wipe(canvas_t *c, int paper)
{
    if (in.given && c->layer[0] == in.cv.layer[0]) canvas_paper(c, paper);
    else canvas_wipe(c, paper);
}

static void picture_done(drawing_t *p)
{
    if (!in.room) { drawing_free(p); return; }
    if (!in.given) free(in.room);
    free(p->trail);
    p->px = NULL;
    p->trail = NULL;
    memset(&in, 0, sizeof(in));
}

static bool picture_unpack(uint8_t *file, size_t n, drawing_t *p, bool layers)
{
    png_info_t info;
    if (!layers || !png_info(file, n, &info) || info.layers != 2 || info.w > CV_MAX_W || info.h > CV_MAX_H)
        return drawing_unpack(file, n, p, layers);
    memset(&in, 0, sizeof(in));
    const bool trail = png_read_trail(file, n, &info, NULL, NULL, NULL, 0);
    in.bytes = canvas_bytes(info.w, info.h, 2);
    in.room = big_alloc(in.bytes);
    in.trail = trail && in.room ? big_alloc(TRAIL_ROOM) : NULL;
    void *work = calloc(1, music_inflate_work());
    no_room = !in.room || !work || (trail && !in.trail);
    size_t got = 0;
    bool ok = !no_room && canvas_init(&in.cv, in.room, info.w, info.h, 2, in.room, 65536) &&
              png_read_layers(file, n, &info, music_inflate, work, in.cv.layer[0]);
    if (ok && trail)
    {
        memset(work, 0, music_inflate_work());
        got = png_read_trail(file, n, &info, music_inflate, work, in.trail, TRAIL_ROOM);
    }
    if (!got) { free(in.trail); in.trail = NULL; }
    free(work);
    *p = (drawing_t){info.w, info.h, 2, info.active, info.paper, info.mark, ok ? in.cv.layer[0] : NULL, in.trail, got};
    if (!ok) { free(in.room); in.room = NULL; }
    return ok;
}

// Without its layers a picture opens only if it has none that can be read:
// saved again it would lose them.
static bool picture_read(const char *path, drawing_t *p, bool layers)
{
    if (!layers) return !no_room && drawing_read(path, p, false);
    size_t n;
    uint8_t *file = store_read_file(path, 1536 * 1024, &n);
    memset(p, 0, sizeof(*p));
    no_room = !file && errno == ENOMEM;
    const bool ok = file && picture_unpack(file, n, p, true);
    free(file);
    return ok;
}

#define big_alloc paint_alloc
#define free paint_free
#define canvas_init sheet_begin
#define canvas_wipe sheet_wipe
#define drawing_read picture_read
#define drawing_unpack picture_unpack
#define drawing_free picture_done
#include "../../arm9/source/studio/paint.twl.c"
#undef big_alloc

static void *paint_alloc(size_t n)
{
    if (room && !ring && n > 128 * 1024) return NULL;       // the undo, tried from 1 MB down
    if (in.room && !in.given && n == in.bytes)
    {
        in.given = true;
        return in.room;
    }
    if (in.trail && in.given && n == TRAIL_ROOM)
    {
        in.lent = true;
        return in.trail;
    }
    return big_alloc(n);
}
