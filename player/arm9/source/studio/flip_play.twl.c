#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "flip_play.h"
#include "../storage.h"
#include "../view_stream.h"
#include "../../../studio.twl/flip.h"

// A longer film shows its first pages only.
enum { POOL = 192 * 1024, FOREIGN = 64 * 1024 };
static struct { flip_t book; uint32_t from; int shown; bool started; } *film;

void flip_play_close(void)
{
    free(film);
    film = NULL;
}

static bool read_part(void *ctx, uint32_t at, void *out, uint32_t n) { return view_read(ctx, at, out, n); }

bool flip_play_open(const char *path)
{
    flip_play_close();
    const size_t head = (sizeof(*film) + 31) & ~(size_t)31;
    view_stream_t s;
    if (!(film = big_alloc(head + flip_bytes(POOL)))) return false;
    memset(film, 0, sizeof(*film));
    flip_init(&film->book, (uint8_t *)film + head, POOL, 0);
    int got = FLIP_BAD;
    uint32_t size = 0;
    if (view_open(&s, path, pump))
    {
        size = s.size;
        got = flip_load(&film->book, size, read_part, &s, true, pump);
        view_close(&s);
    }
    if (got == FLIP_FRAMES && size <= FOREIGN)
    {
        size_t n = 0;
        void *work = big_alloc(FLIP_FRAMES_WORK);
        uint8_t *file = work ? store_read_file(path, FOREIGN, &n) : NULL;
        if (file && flip_load_frames(&film->book, file, n, work, true, pump)) got = FLIP_OK;
        free(file);
        free(work);
    }
    if (got != FLIP_OK) { flip_play_close(); return false; }
    return true;
}

bool flip_play_frame(uint32_t now_ms, uint16_t *px, int stride, int w, int h)
{
    if (!film) return false;
    flip_t *b = &film->book;
    if (!film->started) { film->started = true; film->from = now_ms; film->shown = -1; }
    const int page = flip_frame_at(now_ms - film->from, b->head->speed, 0, flip_count(b), true);
    if (page == film->shown) return false;
    film->shown = page;
    // Only looked at, so the room for drawing is free.
    flip_read(b, page, b->base);
    flip_small(b->base, flip_look(b, page), w, h, 26, px, stride, 0, 0, w, h);
    return true;
}
