// The picture diary in the DS's memory. The layers of a page are read
// straight into the page, less is kept for undo, and while the paint page has
// the picture, the page waits on the card.
#include "ds.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../arm9/source/studio/shell.h"
#include "../../arm9/source/studio/files.h"
#include "../../arm9/source/studio/paint.h"
#include "../../arm9/source/storage.h"
extern size_t music_inflate_work(void);
extern size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);

// The page asks for its undo, for the lower screen without ink, and while it
// is saved for a picture of both halves. Here the first two are one block of
// the size of the third, which takes their place: a saved page starts a new
// undo, and the lower screen is drawn again.
enum { SCREEN = 256 * 192 * 2 };
static canvas_t *sheet;
static uint8_t *block, *lower;
static bool lent;
static void block_lent(void);

static void *room_for(size_t n)
{
    if (n == 2 * SCREEN && block && sheet)
    {
        block_lent();
        lent = true;
        return block;
    }
    if (n == SCREEN) return lower = block ? block + SCREEN : NULL;
    void *p = big_alloc(n);
    if (n == 2 * SCREEN) block = p;
    return p;
}

static void room_free(void *p)
{
    if (p && p == lower) { lower = NULL; return; }
    if (p && p == block)
    {
        if (lent) { lent = false; return; }
        block = NULL;
        sheet = NULL;
    }
    free(p);
}

static bool sheet_init(canvas_t *c, void *memory, int w, int h, int layers, void *undo, size_t undo_bytes)
{
    sheet = c;
    return canvas_init(c, memory, w, h, layers, undo, SCREEN);
}

static bool sheet_unpack(uint8_t *file, size_t n, drawing_t *p, bool layers)
{
    png_info_t info;
    if (!layers || !png_info(file, n, &info) || info.layers != sheet->layers || info.w != sheet->w || info.h != sheet->h)
        return drawing_unpack(file, n, p, layers);
    void *work = calloc(1, music_inflate_work());
    const bool ok = work && png_read_layers(file, n, &info, music_inflate, work, sheet->layer[0]);
    free(work);
    if (!ok) memset(sheet->layer[0], 0, info.w * info.h * info.layers * 2);
    *p = (drawing_t){info.w, info.h, info.layers, info.active, info.paper, info.mark, ok ? sheet->layer[0] : NULL};
    return ok;
}

static bool sheet_read(const char *path, drawing_t *p, bool layers)
{
    size_t n;
    uint8_t *file = store_read_file(path, 1536 * 1024, &n);
    const bool ok = file && sheet_unpack(file, n, p, layers);
    free(file);
    return ok;
}

static void sheet_done(drawing_t *p) { if (sheet && p->px == sheet->layer[0]) p->px = NULL; else drawing_free(p); }
static bool leave_to(int page, const char *arg);

#define free room_free
#define big_alloc room_for
#define canvas_init sheet_init
#define drawing_unpack sheet_unpack
#define drawing_read sheet_read
#define drawing_free sheet_done
#define go leave_to
#define page_diary page_diary_dsi
#include "../../arm9/source/studio/diary.twl.c"
#undef free
#undef go
#undef page_diary

static void block_lent(void)
{
    if (cv->open) canvas_end(cv);
    cv->head = cv->tail = 0;
    cv->first = cv->count = cv->done = 0;
    base_old = true;
}

static bool painting, took;
static char waiting[sizeof(file)];
static bool take(void) { return took = true; }

static bool leave_to(int page, const char *arg)
{
    if (page != STUDIO_PAINT) return go(page, arg);
    keep = false;
    if (!save()) { paint_job_free(); return false; }
    memcpy(waiting, file, sizeof(file));
    painting = true;
    took = false;
    paint_job.done = take;
    paint_job.draft = NULL;             // the page is saved and closed, not waiting
    on_leaving(NULL);
    return go(page, arg);
}

// The page again, with what was painted.
static bool come_back(void)
{
    static char path[NOTE_PATH + 16];
    if (*waiting) full_path(waiting, path, sizeof(path));
    // The layers lie in the way of the page: elsewhere they do not.
    for (int l = 0; l < 2; l++)
    {
        const size_t n = PIC_W * PIC_H * 2;
        uint16_t *p = paint_job.layer[l] ? malloc(n) : NULL;
        if (!p) continue;
        memcpy(p, paint_job.layer[l], n);
        free(paint_job.layer[l]);
        paint_job.layer[l] = p;
    }
    const bool ok = page_open(*waiting ? path : NULL);
    if (!ok && took) return false;      // diary_finish() tries again
    painting = false;
    if (ok && took)
    {
        for (int l = 0; l < 2; l++)
            for (int y = 0; y < PIC_H && paint_job.layer[l]; y++)
                memcpy(cv->layer[l] + (PIC_Y + y) * 256 + PIC_X, paint_job.layer[l] + y * PIC_W, PIC_W * 2);
        canvas_flatten(cv, PIC_X, PIC_Y, PIC_W, PIC_H);
        picture_paper = paint_job.paper % PAPER_CLEAR;
        dirty = true;
    }
    paint_job_free();
    if (ok && took) save();
    return ok;
}

void diary_finish(void)
{
    if (!painting) return;
    if (took) { come_back(); page_close(); }
    paint_job_free();
    painting = false;
}

static bool open_ds(const char *arg)
{
    if (painting && !arg) return come_back();
    diary_finish();
    return page_open(arg);
}

const page_t page_diary = {.ko = "그림일기", .en = "Diary", .action_ko = "도장", .action_en = "Stamp", .open = open_ds, .leave = save,
                           .close = page_close, .draw = draw, .event = event, .input = input, .tick = tick};
