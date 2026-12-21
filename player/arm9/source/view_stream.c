#include "view_stream.h"
#include "tjpgd.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WINDOW 32768u
#define POOL 16384u

static bool cancelled;
void view_set_cancelled(bool cancel) { cancelled=cancel; }
bool view_cancelled(void) { return cancelled; }

bool view_open(view_stream_t *s, const char *path, void (*pump)(void))
{
    *s = (view_stream_t){.fd = open(path, O_RDONLY), .pump = pump};
    if (s->fd < 0) return false;
    off_t end = lseek(s->fd, 0, SEEK_END);
    if (end < 0 || end > INT32_MAX || !(s->cache = aligned_alloc(32, WINDOW)))
    {
        view_close(s);
        return false;
    }
    s->size = end;
    return true;
}

void view_close(view_stream_t *s)
{
    if (s->fd >= 0) close(s->fd);
    free(s->cache);
    *s = (view_stream_t){.fd = -1};
}

// Sector-aligned cache. Do not issue small FAT reads into arbitrary stack,
// framebuffer or decoder memory, even for headers and partial blocks.
bool view_read(view_stream_t *s, uint32_t pos, void *out, uint32_t n)
{
    if (pos > s->size || n > s->size - pos) return false;
    if (s->memory)
    {
        if (cancelled) return false;
        memcpy(out, s->memory + pos, n);
        return true;
    }
    uint8_t *dst = out;
    while (n)
    {
        if (pos - s->base >= s->fill)
        {
            if (s->pump) s->pump();
            if (cancelled) return false;
            uint32_t base = pos & ~(WINDOW - 1);
            uint32_t want = s->size - base;
            if (want > WINDOW) want = WINDOW;
            s->fill = 0;
            if (lseek(s->fd, base, SEEK_SET) != (off_t)base ||
                read(s->fd, s->cache, want) != (ssize_t)want) return false;
            s->base = base;
            s->fill = want;
        }
        uint32_t len = s->fill - (pos - s->base);
        if (len > n) len = n;
        memcpy(dst, s->cache + (pos - s->base), len);
        dst += len;
        pos += len;
        n -= len;
    }
    return true;
}

typedef struct {
    view_stream_t *stream;
    view_image_t *image;
    uint32_t pos, end;
} jpeg_source_t;

static size_t input(JDEC *jd, uint8_t *dst, size_t count)
{
    jpeg_source_t *src = jd->device;
    if (count > src->end - src->pos) count = src->end - src->pos;
    if (dst && !view_read(src->stream, src->pos, dst, count)) return 0;
    src->pos += count;
    return count;
}

static int output(JDEC *jd, void *pixels, JRECT *r)
{
    jpeg_source_t *src = jd->device;
    view_image_t *im = src->image;
    const uint8_t *p = pixels;
    if (r->right >= im->w || r->bottom >= im->h) return 0;
    if (!r->left && src->stream->pump) src->stream->pump();
    if (cancelled) return 0;
    for (unsigned y = r->top; y <= r->bottom; ++y)
    {
        uint16_t *dest = im->px + y * im->w + r->left;
        for (unsigned x = r->left; x <= r->right; ++x, p += 3)
            *dest++ = 0x8000 | (p[0]>>3) | ((p[1]>>3)<<5) | ((p[2]>>3)<<10);
    }
    return 1;
}

bool view_jpeg(view_image_t *im, view_stream_t *s, uint32_t offset, uint32_t size,
               unsigned max_w, unsigned max_h, unsigned scale)
{
    if (offset > s->size || size > s->size - offset || scale > 3) return false;
    jpeg_source_t src = {s, im, offset, offset + size};
    if (!im->work && !(im->work = malloc(POOL))) return false;
    JDEC jd;
    if (jd_prepare(&jd, input, im->work, POOL, &src) != JDR_OK ||
        jd.width > max_w || jd.height > max_h) return false;
    unsigned w = jd.width >> scale, h = jd.height >> scale;
    if (!w || !h || w*h > 1536u*1024) return false;
    if (im->capacity < w*h)
    {
        uint16_t *fresh = realloc(im->px, w*h*sizeof(*im->px));
        if (!fresh) return false;
        im->px = fresh;
        im->capacity = w*h;
    }
    im->w = w;
    im->h = h;
    // Keep the normal callbacks for cancellable opens and document reads.
    // Movie playback needs neither cancellation nor RGB888 staging.
    if (!s->pump && !scale) jd.dst555 = im->px;
    return jd_decomp(&jd, output, scale) == JDR_OK;
}

void view_dispose(view_image_t *im)
{
    free(im->px);
    free(im->work);
    *im = (view_image_t){0};
}
