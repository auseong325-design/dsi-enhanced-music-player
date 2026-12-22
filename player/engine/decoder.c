#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>

#include "decoder.h"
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

static const char *extension(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot ? dot + 1 : "";
}

#ifdef MUSIC_NTR
extern const decoder_ops_t wav_ops, retro_ops, film_ops;
static const decoder_ops_t *ntr_codec(const char *ext)
{
    if (!strcasecmp(ext,"wav")) return &wav_ops;
    if (!strcasecmp(ext,"dpg")) return &film_ops;
    if (!strcasecmp(ext,"mod") || !strcasecmp(ext,"xm") || !strcasecmp(ext,"s3m") ||
        !strcasecmp(ext,"nsf") || !strcasecmp(ext,"gbs") || !strcasecmp(ext,"vgm"))
        return &retro_ops;
    return NULL;
}
#endif

bool decoder_supported(const char *path)
{
    const char *ext = extension(path);
#ifdef MUSIC_NTR
    if (ntr_codec(ext)) return true;
#endif
    return strcasecmp(ext, "flac") == 0 || strcasecmp(ext, "mp3") == 0;
}

extern const uint16_t cp949_table[126 * 190];
extern void music_read_tag(music_tags_t *tags, const char *key, uint32_t key_len,
                           const uint8_t *data, uint32_t size, const uint16_t *cp);

void decoder_parse_tag(track_info_t *info, const char *key, const uint8_t *data, uint32_t size)
{
    music_read_tag(&info->tags, key, strlen(key), data, size, cp949_table);
}

#ifdef MUSIC_USB
static const char *cached_path;
static uint8_t *cached_track;
static long cached_size;

void decoder_cache_only(const char *path, uint8_t *bytes, long size)
{
    cached_path=path;
    cached_track=bytes;
    cached_size=size;
}
#endif

static decoder_t *file_open(const char *path, char *err, size_t errlen, uint32_t capacity)
{
    const char *ext = extension(path);
    const decoder_ops_t *ops = NULL;
    if (strcasecmp(ext, "flac") == 0)
        ops = &flac_ops;
    else if (strcasecmp(ext, "mp3") == 0)
        ops = &mp3_ops;
#ifdef MUSIC_NTR
    else ops = ntr_codec(ext);
    if (!ops)
#else
    else
#endif
    {
        snprintf(err, errlen, "Unsupported file type");
        return NULL;
    }

    decoder_t *d = calloc(1, sizeof(*d));
    if (d == NULL)
    {
        snprintf(err, errlen, "Out of memory");
        return NULL;
    }
    d->ops = ops;
#ifdef MUSIC_USB
    if (cached_path)
    {
        if (!cached_track || cached_size<=0 || strcmp(path,cached_path))
        {
            snprintf(err,errlen,"Not the buffered song");
            free(d);
            return NULL;
        }
        d->fd=-1;
        d->lookup_tried=true;
        d->file_size=d->io_len=cached_size;
        d->capacity=(uint32_t)cached_size;
        d->iobuf=cached_track;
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

bool decoder_probe(const char *path, track_info_t *info)
{
    memset(info, 0, sizeof(*info));
    char err[48];
    decoder_t *d = file_open(path, err, sizeof(err), 4096);
    if (!d) return false;
    bool ok;
    if (d->ops == &mp3_ops)
        ok = mp3_probe(d, info);
    else
    {
        flac_tags(d, info);
        ok = info->rate > 0 && info->channels <= 2;
    }
    ok = ok && !d->io_failed;
    decoder_close(d);
    return ok;
}

decoder_t *decoder_open(const char *path, track_info_t *info, char *err, size_t errlen)
{
    decoder_t *d = file_open(path, err, errlen, (block_mode ? decoder_block_kib() : 32) * 1024);
    if (!d) return NULL;
    const decoder_ops_t *ops = d->ops;
    memset(info, 0, sizeof(*info));
    if (!ops->open(d, info))
    {
        snprintf(err, errlen, "%s", d->error[0] ? d->error : "Cannot decode file");
        // mp3_open may already own a Helix decoder and the DTCM synthesis buffer.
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
    if (d->fd<0)
    {
        if (base>=d->file_size) return -1;
        uint32_t remaining=(uint32_t)(d->file_size-base);
        if (bytes>remaining) bytes=remaining;
        memcpy(block,d->iobuf+base,bytes);
        return (long)bytes;
    }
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

bool decoder_prime(decoder_t *d, int channels)
{
    if (!d || channels < 1 || channels > 2) return false;
    if (d->primed) return d->primed == channels;
    if (d->ops->read(d, d->first, 1) != 1 || d->io_failed) return false;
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
    int n = d->ops->read(d, out, max_frames);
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
    return d->ops->read16 != NULL;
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
    return d->ops->seek(d, frame);
}

void decoder_close(decoder_t *d)
{
    if (d == NULL)
        return;
    d->ops->close(d);
#ifdef MUSIC_USB
    if (d->fd<0) { free(d); return; }
#endif
    close(d->fd);
    free(d->iobuf);
    free(d);
}
