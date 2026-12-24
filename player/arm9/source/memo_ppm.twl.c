#include "memo_ppm.h"
#include "view_stream.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

enum { MAX_FILE = 1 << 20, HEAD = 0x6A8, MARKS = 512, BLOCK = 32768, NONE = 0x7FFFFFFF };
enum { LOOP = 1, LOCKED = 2, HIDE_FRONT = 4, HIDE_BACK = 8, SOUND = 16, DAMAGED = 32 };

typedef struct { uint32_t at, end; int32_t value, index; } voice_t;
// The same layout as Memo in rust/queue/src/ppm.rs.
typedef struct {
    const uint8_t *file;
    uint32_t size;
    uint8_t *layers;
    uint32_t *marks, mark_cap;
    uint32_t frames, speed, recorded, thumbnail, flags, modified;
    char author[32], original[32];
    uint32_t data, data_end, triggers, track[4], length[4];
    uint32_t sample, frame, fraction;
    int32_t before, after;
    voice_t voice[4];
    uint32_t known;
} memo_t;
extern bool music_memo_open(memo_t *, void (*)(void));
extern bool music_memo_card(memo_t *);
extern uint32_t music_memo_key(const memo_t *, uint32_t);
extern int music_memo_frame(const memo_t *, uint32_t);
extern bool music_memo_thumbnail(const memo_t *, uint16_t *);
extern void music_memo_seek(memo_t *, uint32_t, void (*)(void));
extern uint32_t music_memo_audio(memo_t *, int16_t *, uint32_t);

static struct {
    void *block;            // Layers, marks, file
    memo_t memo;
    ppm_info_t info;
    void (*pump)(void);
    unsigned shown;         // The frame in the layers
    int head;
} m;

bool ppm_is_memo(const uint8_t head[16])
{
    return !memcmp(head, "PARA", 4) && view_u32(head + 4) <= MAX_FILE;
}

static bool ends_ppm(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && !strcasecmp(dot, ".ppm");
}

static bool head(const char *path, uint8_t *out, int bytes)
{
    int fd = open(path, O_RDONLY);
    bool ok = fd >= 0 && read(fd, out, bytes) == bytes;
    if (fd >= 0) close(fd);
    return ok;
}

bool ppm_is_file(const char *path)
{
    uint8_t h[16];
    return ends_ppm(path) && head(path, h, sizeof(h)) && ppm_is_memo(h);
}

bool ppm_peek(const char *path, ppm_info_t *info, uint16_t thumbnail[PPM_THUMB_W * PPM_THUMB_H])
{
    if (!ends_ppm(path)) return false;
    uint8_t *file = malloc(HEAD);
    memo_t *f = calloc(1, sizeof(*f));
    bool ok = file && f && head(path, file, HEAD) && ppm_is_memo(file);
    if (ok)
    {
        f->file = file;
        f->size = HEAD;
        ok = music_memo_card(f) && music_memo_thumbnail(f, thumbnail);
    }
    if (ok)
    {
        memset(info, 0, sizeof(*info));
        memcpy(info->author, f->author, sizeof(info->author));
        memcpy(info->original, f->original, sizeof(info->original));
        info->frames = f->frames;
        info->modified = f->modified;
    }
    free(f);
    free(file);
    return ok;
}

void ppm_close(void)
{
    free(m.block);
    memset(&m, 0, sizeof(m));
}

static bool load(const char *path)
{
    int fd = open(path, O_RDONLY);
    off_t n = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
    const size_t front = 2 * PPM_LAYER + MARKS * sizeof(uint32_t);
    bool ok = n > 0 && n <= MAX_FILE && lseek(fd, 0, SEEK_SET) == 0 &&
              (m.block = aligned_alloc(32, front + (((size_t)n + 511) & ~(size_t)511)));
    uint8_t *file = (uint8_t *)m.block + front;
    for (off_t at = 0; ok && at < n; at += BLOCK)
    {
        size_t want = n - at < BLOCK ? (size_t)(n - at) : BLOCK;
        if (m.pump) m.pump();
        ok = !view_cancelled() && read(fd, file + at, want) == (ssize_t)want;
        if (ok && !at) ok = want >= 16 && ppm_is_memo(file);
    }
    if (fd >= 0) close(fd);
    if (!ok) return false;
    m.memo.file = file;
    m.memo.size = n;
    m.memo.layers = m.block;
    m.memo.marks = (uint32_t *)((uint8_t *)m.block + 2 * PPM_LAYER);
    m.memo.mark_cap = MARKS;
    return music_memo_open(&m.memo, m.pump);
}

bool ppm_open(const char *path, void (*pump)(void))
{
    ppm_close();
    m.shown = NONE;
    m.pump = pump;
    if (!load(path) || view_cancelled())
    {
        ppm_close();
        return false;
    }
    const memo_t *f = &m.memo;
    ppm_info_t *info = &m.info;
    memcpy(info->author, f->author, sizeof(info->author));
    memcpy(info->original, f->original, sizeof(info->original));
    info->frames = f->frames;
    info->speed = f->speed;
    info->duration = f->frames * 100000u / f->speed;
    info->modified = f->modified;
    info->thumbnail = f->thumbnail;
    info->loop = f->flags & LOOP;
    info->locked = f->flags & LOCKED;
    info->sound = f->flags & SOUND;
    info->damaged = f->flags & DAMAGED;
    ppm_audio_seek(0);
    return true;
}

const ppm_info_t *ppm_info(void) { return &m.info; }

bool ppm_thumbnail(uint16_t out[PPM_THUMB_W * PPM_THUMB_H])
{
    return m.block && music_memo_thumbnail(&m.memo, out);
}

bool ppm_frame(unsigned index, ppm_frame_t *out)
{
    if (!m.block || index >= m.memo.frames) return false;
    if (index != m.shown)
    {
        unsigned from = music_memo_key(&m.memo, index);
        if (m.shown < index && m.shown >= from) from = m.shown + 1;
        for (unsigned i = from; i <= index; i++)
        {
            m.shown = NONE;
            m.head = music_memo_frame(&m.memo, i);
            if (m.head < 0) return false;
            m.shown = i;
            if ((i - from) % 4 == 3 && m.pump) m.pump();
        }
    }
    enum { BLACK = 0x8421, WHITE = 0xFFFF, RED = 0x94BF, BLUE = 0xFCE1 };
    bool white = m.head & 1;
    const uint16_t ink = white ? BLACK : WHITE;
    const uint16_t pens[4] = {ink, ink, RED, BLUE};
    out->paper = white ? WHITE : BLACK;
    out->pen[0] = pens[m.head >> 1 & 3];
    out->pen[1] = pens[m.head >> 3 & 3];
    out->layer[0] = m.memo.layers;
    out->layer[1] = m.memo.layers + PPM_LAYER;
    out->visible[0] = !(m.memo.flags & HIDE_FRONT);
    out->visible[1] = !(m.memo.flags & HIDE_BACK);
    return true;
}

int ppm_audio(int16_t *out, int frames)
{
    return m.block && frames > 0 ? (int)music_memo_audio(&m.memo, out, frames) : 0;
}

void ppm_audio_seek(unsigned frame)
{
    if (m.block) music_memo_seek(&m.memo, frame, m.pump);
}

uint32_t ppm_audio_position(void) { return m.memo.sample; }

unsigned ppm_frame_at(uint32_t sample)
{
    if (!m.block) return 0;
    // Frame n starts at sample n * 819200 / speed, rounded down.
    unsigned n = (((uint64_t)sample + 1) * m.memo.speed - 1) / (PPM_RATE * 100u);
    return n < m.memo.frames ? n : m.memo.frames - 1;
}
