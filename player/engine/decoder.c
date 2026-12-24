#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>

#include "decoder.h"
#include "formats.h"
#include "profile.h"

// Large reads: fewer, bigger SD/DLDI transactions. A multiple of the
// 512-byte sector.
#ifdef __NDS__
#include <nds.h>
#include <fat.h>
#elif defined(MUSIC_TEST_FAT_CACHE)
extern int fatInitLookupCache(int fd, uint32_t maximum);
#endif
uint32_t decoder_lookup_ok, decoder_lookup_miss;
static unsigned block_mode;
static uint32_t recent_us;

void decoder_set_block(unsigned mode)
{
    block_mode = mode <= 4 ? mode : 0;
}

unsigned decoder_get_block(void) { return block_mode; }

unsigned decoder_block_kib(void)
{
    // Do not guess that a bigger transaction is faster. In automatic mode,
    // bound a single stall on a slow card. The FIFO handles burst jitter.
    return block_mode ? 16u << (block_mode - 1) : recent_us >= 80000 ? 16 : 32;
}

void decoder_observe_io(uint32_t usec)
{
    // Leaky peak over read operations, independent of the current UI view.
    recent_us -= (recent_us + 63) / 64;
    if (usec > recent_us) recent_us = usec > 1000000 ? 1000000 : usec;
}

uint32_t decoder_margin(void)
{
    // Add about two read times above 20 ms, up to 0.5 seconds.
    if (recent_us <= 20000) return 0;
    uint32_t frames = (recent_us - 20000) / 10;
    return frames > 24000 ? 24000 : frames;
}
#define SECTOR_MASK 511L

volatile uint32_t decoder_bad_frames;
volatile uint32_t decoder_io_errors;

bool decoder_supported(const char *path) { return format_find(path) != NULL; }

extern const uint16_t cp949_table[126 * 190];
extern void music_read_tag(music_tags_t *tags, const char *key, uint32_t key_len,
                           const uint8_t *data, uint32_t size, const uint16_t *cp);

void decoder_parse_tag(track_info_t *info, const char *key, const uint8_t *data, uint32_t size)
{
    music_read_tag(&info->tags, key, strlen(key), data, size, cp949_table);
}

#ifdef MUSIC_USB
static const char *cached_path;
static uint8_t *const *cached_parts;
static long cached_size;

void decoder_cache_only(const char *path, uint8_t *const *parts, long size)
{
    cached_path=path;
    cached_parts=parts;
    cached_size=size;
}

static long cached_read(long base, uint8_t *out, uint32_t bytes)
{
    if (!cached_parts || base<0 || base>=cached_size) return -1;
    if (bytes>(uint32_t)(cached_size-base)) bytes=cached_size-base;
    for (uint32_t done=0; done<bytes;)
    {
        uint32_t at=(base+done)%DECODER_PART, n=DECODER_PART-at;
        if (n>bytes-done) n=bytes-done;
        memcpy(out+done,cached_parts[(base+done)/DECODER_PART]+at,n);
        done+=n;
    }
    return bytes;
}
#endif

static decoder_t *file_open(const char *name, char *err, size_t errlen, uint32_t capacity)
{
    const music_format_t *format = format_find(name);
    unsigned song;
    char path[512];
    size_t n = format_split(name, &song);
    if (!format || n >= sizeof(path))
    {
        snprintf(err, errlen, "Unsupported file type");
        return NULL;
    }
    memcpy(path, name, n);
    path[n] = 0;

    decoder_t *d = calloc(1, sizeof(*d));
    if (d == NULL)
    {
        snprintf(err, errlen, "Out of memory");
        return NULL;
    }
    d->ops = format->ops;
    d->song = song;
    d->path = name;
#ifdef MUSIC_USB
    if (cached_path)
    {
        d->capacity=capacity>32768?32768:capacity;
        d->iobuf=NULL;
        if (!cached_parts || cached_size<=0 || strcmp(name,cached_path) || !(d->iobuf=aligned_alloc(32,d->capacity)))
        {
            snprintf(err,errlen,cached_parts && !strcmp(name,cached_path)?"Out of memory":"Not the buffered song");
            free(d);
            return NULL;
        }
        d->fd=-1;
        d->lookup_tried=true;
        d->file_size=cached_size;
        return d;
    }
#endif
    d->capacity = capacity;
    d->iobuf = aligned_alloc(32, capacity);
    // A large user selection must not turn a playable song into an OOM.
    while (!d->iobuf && d->capacity > 16384)
    {
        d->capacity >>= 1;
        d->iobuf = aligned_alloc(32, d->capacity);
    }
    d->fd = open(path, O_RDONLY);
    if (d->fd < 0 || d->iobuf == NULL)
    {
        snprintf(err, errlen, d->iobuf ? "Cannot open file" : "Out of memory");
        if (d->fd >= 0)
            close(d->fd);
        free(d->iobuf);
        free(d);
        return NULL;
    }
    // Seeking to EOF can walk a long FAT chain before the first audio byte.
    // Some DLDI devices only supply file length through seek, so keep that
    // fallback for descriptors with incomplete stat support.
    struct stat st;
    off_t size = !fstat(d->fd, &st) && st.st_size > 0 ? st.st_size : lseek(d->fd, 0, SEEK_END);
    d->file_size = size > 0 && (uint64_t)size <= 0x7fffffffU ? (long)size : 0;
    if (d->file_size <= 0)
    {
        snprintf(err, errlen, "Empty or oversized file");
        decoder_close(d);
        return NULL;
    }
    return d;
}

int32_t replaygain_q15(const replaygain_t *tag, unsigned mode)
{
    if (mode != RG_TRACK && mode != RG_ALBUM) return 32768;
    bool album = mode == RG_ALBUM && (tag->flags & RG_ALBUM);
    if (!album && !(tag->flags & RG_TRACK)) return 32768;
    int db = album ? tag->album_db100 : tag->track_db100;
    uint32_t peak = album && tag->album_peak ? tag->album_peak : tag->track_peak;
    if (tag->track_peak > peak) peak = tag->track_peak;
    // Tags are not trusted. Never boost without a measured peak, never above
    // +12 dB, and cap requested gain to the peak before the user's headroom.
    if (db > 1200) db = 1200;
    if (db < -6000) db = -6000;
    int32_t scale = (int32_t)lrintf(32768.0f * powf(10.0f, db / 2000.0f));
    int32_t cap = !peak ? 32768 : peak <= 250000 ? 131072 :
                  (int32_t)(32768000000ULL / peak);
    return scale < cap ? scale : cap;
}

// Fill what a decoder left open, and keep impossible values out of the UI.
static bool finish_info(decoder_t *d, track_info_t *info)
{
    if (info->rate < 1000 || info->rate > 400000 || info->channels < 1 || info->channels > 2 ||
        info->bits < 1) return false;
    if (!info->kbps && info->total_frames)
    {
        uint64_t rate = (uint64_t)d->file_size * info->rate / info->total_frames / 125;
        info->kbps = rate > 99999 ? 99999 : (int)rate;
    }
    return true;
}

// On failure nothing is left to close, and d->error has the message of the first attempt.
static bool open_any(decoder_t *d, track_info_t *info)
{
    const decoder_ops_t *named = d->ops;
    uint8_t head[16] = {0};
    char error[sizeof(d->error)] = "";
    dio_read(d, head, sizeof(head));
    for (unsigned i = 0; !d->io_failed && (d->ops = format_guess(named, head, i)); i++)
    {
        dio_seek(d, 0, SEEK_SET);
        memset(info, 0, sizeof(*info));
        d->error[0] = 0;
        if ((d->probing && d->ops->probe ? d->ops->probe : d->ops->open)(d, info) && !(d->probing && d->io_failed) &&
            finish_info(d, info)) return true;
        // mp3_open may already own a Helix decoder and the DTCM synthesis buffer.
        if (d->priv) d->ops->close(d);
        d->priv = NULL;
        if (!i) memcpy(error, d->error, sizeof(error));
    }
    memcpy(d->error, error, sizeof(error));
    return false;
}

bool decoder_probe(const char *path, track_info_t *info)
{
    memset(info, 0, sizeof(*info));
    char err[48];
    decoder_t *d = file_open(path, err, sizeof(err), 4096);
    if (!d) return false;
    d->probing = true;
    bool ok = open_any(d, info);
    d->path = NULL;
    decoder_close(d);
    return ok;
}

bool (*decoder_poll)(void);

unsigned decoder_songs(const char *path)
{
    const music_format_t *f = format_find(path);
    unsigned song;
    format_split(path, &song);
    if (!f || !(f->flags & F_SONGS) || song) return 1;
    track_info_t info;
    if (!decoder_probe(path, &info) || !info.songs) return 1;
    return info.songs < 9999 ? info.songs : 9999;       // As many as the names can count
}

decoder_t *decoder_open(const char *path, track_info_t *info, char *err, size_t errlen)
{
    decoder_t *d = file_open(path, err, errlen, (block_mode ? decoder_block_kib() : 32) * 1024);
    if (!d) return NULL;
    memset(info, 0, sizeof(*info));
    if (!open_any(d, info))
    {
        snprintf(err, errlen, "%s", d->error[0] ? d->error : "Cannot decode file");
        decoder_close(d);
        return NULL;
    }
    d->path = NULL;
    d->channels = info->channels;
    if (info->rate > 96000 && !halve_open(d, info))
    {
        snprintf(err, errlen, "Out of memory");
        decoder_close(d);
        return NULL;
    }
    return d;
}

// Loads the aligned block that contains io_pos.
static bool io_fill(decoder_t *d)
{
    if (d->io_pos >= d->file_size || d->io_failed)
        return false;
    long base = d->io_pos & ~SECTOR_MASK;
    bool sequential = !d->reposition && d->io_len > 0 && base == d->io_base + d->io_len;
    d->reposition = false;
    d->io_base = base;
    d->io_len = 0;
#ifdef MUSIC_USB
    if (d->fd<0)
    {
        long got=cached_read(base,d->iobuf,d->capacity);
        d->io_failed=got<=0;
        if (got>0) d->io_len=got;
        return d->io_pos-base<got;
    }
#endif
    PROF_START();
    if (!sequential && lseek(d->fd, base, SEEK_SET) != base)
    {
        d->io_failed = true;
        decoder_io_errors++;
        return false;
    }
    unsigned size = decoder_block_kib() * 1024;
    if (size > d->capacity) size = d->capacity;
#ifdef __NDS__
    uint32_t started = prof_t_;
#endif
    ssize_t got = read(d->fd, d->iobuf, size);
    PROF_MARK(PROF_IO);
#ifdef __NDS__
    if (d->capacity >= 16384)
        decoder_observe_io((uint64_t)(prof_t_ - started) * 1000000 / BUS_CLOCK);
#endif
    long remain = d->file_size - base;
    if (got <= 0 || got != (remain < (long)size ? remain : (long)size))
    {
        d->io_failed = true;
        decoder_io_errors++;
        return false;
    }
    d->io_len = got;
    return d->io_pos - base < got;
}

long dio_scan(decoder_t *d, long base, uint8_t *block, uint32_t bytes)
{
    if (!d || d->io_failed || !block || ((uintptr_t)block & 31) || base < 0 ||
        (base & SECTOR_MASK) || (bytes & SECTOR_MASK) || bytes < 512) return -1;
#ifdef MUSIC_USB
    if (d->fd<0) return cached_read(base,block,bytes);
#endif
    // The shared fd can move, but the playback cache, codec state, buffered
    // reads and error flag belong to the foreground decoder alone.
    decoder_t view = { .fd = d->fd, .iobuf = block, .capacity = bytes,
                       .io_pos = base, .file_size = d->file_size };
    d->reposition = true;
    return io_fill(&view) ? view.io_len : -1;
}

size_t dio_read(decoder_t *d, void *dst, size_t n)
{
    uint8_t *out = dst;
    size_t done = 0;
    while (done < n)
    {
        long off = d->io_pos - d->io_base;
        if (off < 0 || off >= d->io_len)
        {
            if (!io_fill(d))
                break;
            off = d->io_pos - d->io_base;
        }
        size_t k = (size_t)(d->io_len - off);
        if (k > n - done)
            k = n - done;
        memcpy(out + done, d->iobuf + off, k);
        done += k;
        d->io_pos += k;
    }
    return done;
}

const uint8_t *dio_view(decoder_t *d, size_t n, void *scratch)
{
    long off = d->io_pos - d->io_base;
    if (off < 0 || off >= d->io_len)
    {
        if (!io_fill(d)) return NULL;
        off = d->io_pos - d->io_base;
    }
    if ((size_t)(d->io_len - off) >= n)
    {
        d->io_pos += n;
        return d->iobuf + off;
    }
    return dio_read(d, scratch, n) == n ? scratch : NULL;
}

extern size_t music_inflate_work(void);
extern size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);

// Bytes before the deflate stream of a gzip member, or 0.
static uint32_t gzip_header(const uint8_t *p, uint32_t n)
{
    if (n < 18 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8) return 0;
    uint32_t at = 10;
    if (p[3] & 4)
    {
        at += 2 + p[10] + p[11] * 256;
        if (at >= n) return 0;
    }
    for (unsigned flag = 8; flag <= 16; flag *= 2)
        if (p[3] & flag)
            do if (at >= n) return 0; while (p[at++]);
    if (p[3] & 2) at += 2;
    return at + 8 < n ? at : 0;
}

uint8_t *dio_load(decoder_t *d, uint32_t max, uint32_t *size)
{
    enum { SPARE = 16 };
    uint32_t n = d->file_size;
    if (n > max)
    {
        snprintf(d->error, sizeof(d->error), "File too large");
        return NULL;
    }
    uint8_t *raw = malloc(n + SPARE);
    if (!raw || dio_seek(d, 0, SEEK_SET) || dio_read(d, raw, n) != n)
    {
        if (!raw) snprintf(d->error, sizeof(d->error), "Out of memory");
        free(raw);
        return NULL;
    }
    uint32_t head = gzip_header(raw, n);
    if (head)
    {
        uint32_t full = raw[n-4] | raw[n-3] << 8 | raw[n-2] << 16 | (uint32_t)raw[n-1] << 24;
        uint8_t *out = full && full <= max ? malloc(full + SPARE) : NULL;
        void *work = out ? calloc(1, music_inflate_work()) : NULL;
        bool ok = work && music_inflate(work, raw + head, n - head - 8, out, full, false) == full;
        free(work);
        free(raw);
        if (!ok)
        {
            snprintf(d->error, sizeof(d->error), out ? "Damaged gzip data" : "Out of memory");
            free(out);
            return NULL;
        }
        raw = out;
        n = full;
    }
    memset(raw + n, 0, SPARE);
    *size = n;
    return raw;
}

int dio_seek(decoder_t *d, long offset, int whence)
{
    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END)
        return -1;
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? d->io_pos : d->file_size;
    if (offset < -base || offset > d->file_size - base)
        return -1;
    long p = base + offset;
    d->io_pos = p;
    return 0;
}

long dio_tell(decoder_t *d)
{
    return d->io_pos;
}

// Decoders with 16-bit output provide read16 alone. Widen in place, from the
// end, for the few callers that want Q31.
static int read_wide(decoder_t *d, int32_t *out, int max_frames)
{
    if (d->ops->read) return d->ops->read(d, out, max_frames);
    int n = d->ops->read16(d, (int16_t *)out, max_frames);
    for (int i = n * d->channels - 1; i >= 0; i--)
    {
        int16_t v;
        memcpy(&v, (int16_t *)out + i, sizeof(v));
        out[i] = (int32_t)((uint32_t)v << 16);
    }
    return n;
}

static int pull_frames(decoder_t *d, int32_t *out, int max_frames)
{
    return d->halve ? halve_read(d, out, max_frames, read_wide) : read_wide(d, out, max_frames);
}

bool decoder_prime(decoder_t *d, int channels)
{
    if (!d || channels < 1 || channels > 2) return false;
    if (d->primed) return d->primed == channels;
    if (pull_frames(d, d->first, 1) != 1 || d->io_failed) return false;
    d->primed = channels;
    return true;
}

int decoder_read(decoder_t *d, int32_t *out, int max_frames)
{
    if (max_frames <= 0) return 0;
    if (d->primed)
    {
        memcpy(out, d->first, d->primed * sizeof(*out));
        d->primed = 0;
        return 1;
    }
    int n = pull_frames(d, out, max_frames);
    return n == 0 && d->io_failed ? -1 : n;
}

int decoder_read16(decoder_t *d, int16_t *out, int max_frames)
{
    if (max_frames <= 0) return 0;
    if (d->primed)
    {
        for (unsigned i = 0; i < d->primed; i++) out[i] = d->first[i] >> 16;
        d->primed = 0;
        return 1;
    }
    int n = d->ops->read16(d, out, max_frames);
    return n == 0 && d->io_failed ? -1 : n;
}

bool decoder_has_read16(const decoder_t *d)
{
    return d->ops->read16 != NULL && !d->halve;
}

uint64_t decoder_seek(decoder_t *d, uint64_t frame)
{
    d->primed = 0;
#if defined(__NDS__) || defined(MUSIC_TEST_FAT_CACHE)
    // Lazily install a bounded FAT cluster map on the first actual seek.
    // Sequential playback, probing and short songs pay nothing. The file
    // remains read-only. BlocksDS releases its map on close.
    if (!d->lookup_tried && d->capacity >= 16384 && d->file_size >= 2L * 1024 * 1024)
    {
        d->lookup_tried = true;
        if (fatInitLookupCache(d->fd, 4096) == 0) decoder_lookup_ok++;
        else decoder_lookup_miss++;
        d->reposition = true;
    }
#endif
    if (d->halve) return halve_seek(d, frame);
    return d->ops->seek(d, frame);
}

void decoder_close(decoder_t *d)
{
    if (d == NULL)
        return;
    if (d->priv) d->ops->close(d);
    free(d->halve);
    if (d->fd>=0) close(d->fd);
    free(d->iobuf);
    free(d);
}
