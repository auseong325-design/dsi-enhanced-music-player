// Bounded random access shared by AVI and paged documents.
#ifndef VIEW_STREAM_H
#define VIEW_STREAM_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    int fd;
    uint32_t size, base, fill;
    uint8_t *cache;
    const uint8_t *memory; // Borrowed subfile (e.g. decompressed comic page).
    void (*pump)(void);
} view_stream_t;

typedef struct {
    uint16_t *px;
    unsigned w, h, capacity;
    void *work;
} view_image_t;

static inline uint16_t view_u16(const uint8_t *p) { return p[0] | ((uint16_t)p[1]<<8); }
static inline uint32_t view_u32(const uint8_t *p) { return view_u16(p) | ((uint32_t)view_u16(p+2)<<16); }
// Opening a document or movie is synchronous and exclusive. The load
// callbacks can abort the transaction before it owns the audio output.
void view_set_cancelled(bool cancel);
bool view_cancelled(void);
bool view_open(view_stream_t *s, const char *path, void (*pump)(void));
void view_close(view_stream_t *s);
bool view_read(view_stream_t *s, uint32_t pos, void *out, uint32_t n);
bool view_jpeg(view_image_t *img, view_stream_t *s, uint32_t offset, uint32_t size,
               unsigned max_w, unsigned max_h, unsigned scale);
void view_dispose(view_image_t *img);
#endif
