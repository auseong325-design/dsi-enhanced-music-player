// Runs the lossless decoders as ARM code under qemu-arm: lossless.arm FILE OUT
// decodes FILE to Q31, with seeks in between. Built by lossless.py.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "decoder.h"
#include "tags.h"

// The console's memory without cache misses
static uint8_t quick[8704] __attribute__((aligned(32)));
static int taken;
void *fast_take(unsigned bytes) { return taken || bytes > sizeof(quick) ? 0 : (taken = 1, quick); }
void fast_give(void *p) { if (p == quick) taken = 0; }

static long os(long call, long a, long b, long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = call;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}

void __attribute__((naked, noreturn)) _start(void)
{
    __asm__ volatile("mov r0, sp\nbic sp, sp, #7\nbl begin\n");
}

__attribute__((noreturn)) void _exit(int code) { for (;;) os(248, code, 0, 0); }
static uint64_t tls[64];
void *__aeabi_read_tp(void) { return tls; }
static uint8_t arena[24 << 20] __attribute__((aligned(32)));
static size_t used;
void *sbrk(ptrdiff_t n)
{
    if (n > (ptrdiff_t)(sizeof(arena) - used)) return (void *)-1;
    void *p = arena + used;
    used += n;
    return p;
}
void *_sbrk(ptrdiff_t n) { return sbrk(n); }

static void say(const char *text) { os(4, 2, (long)text, strlen(text)); }

// snprintf is only used for error texts here.
int snprintf(char *out, size_t size, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const char *text = !strcmp(format, "%s") ? va_arg(args, const char *) : format;
    va_end(args);
    size_t n = strlen(text);
    if (size) memcpy(out, text, n < size ? n + 1 : size - 1), out[size - 1] = 0;
    return n;
}

static uint8_t *file;
volatile uint32_t decoder_bad_frames;
bool (*decoder_poll)(void);

size_t dio_read(decoder_t *d, void *dst, size_t n)
{
    size_t left = d->file_size - d->io_pos;
    if (n > left) n = left;
    memcpy(dst, file + d->io_pos, n);
    d->io_pos += n;
    return n;
}
const uint8_t *dio_view(decoder_t *d, size_t n, void *scratch)
{
    long at = d->io_pos;
    if (at / 32768 != (at + (long)n - 1) / 32768) return dio_read(d, scratch, n) == n ? scratch : NULL;
    if (n > (size_t)(d->file_size - at)) return NULL;
    d->io_pos += n;
    return file + at;
}
int dio_seek(decoder_t *d, long offset, int whence)
{
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? d->io_pos : d->file_size;
    if (offset < -base || offset > d->file_size - base) return -1;
    d->io_pos = base + offset;
    return 0;
}
long dio_tell(decoder_t *d) { return d->io_pos; }
long format_tags(decoder_t *d, track_info_t *info, long *end) { *end = d->file_size; dio_seek(d, 0, SEEK_SET); return 0; }
void format_tag(track_info_t *info, const char *key, int encoding, const void *text, uint32_t n) {}

size_t format_split(const char *path, unsigned *song) { *song = 0; return strlen(path); }
// Songs with a second file are not tested here.
FILE *fopen(const char *path, const char *mode) { return NULL; }
size_t fread(void *to, size_t size, size_t n, FILE *f) { return 0; }
int fseek(FILE *f, long at, int whence) { return -1; }
long ftell(FILE *f) { return -1; }
int fclose(FILE *f) { return 0; }
int setvbuf(FILE *f, char *buf, int mode, size_t size) { return 0; }

static int run(int argc, char **argv)
{
    static int32_t pcm[1024 * 2], again[1024 * 2];
    static decoder_t d;
    static track_info_t info;
    if (argc != 3) return 1;
    long fd = os(5, (long)argv[1], 0, 0);
    if (fd < 0) return 2;
    d.file_size = os(19, fd, 0, SEEK_END);
    os(19, fd, 0, SEEK_SET);
    file = aligned_alloc(32, (d.file_size + 31) & ~31);
    if (!file) return 3;
    for (long at = 0, n; at < d.file_size; at += n)
        if ((n = os(3, fd, (long)file + at, d.file_size - at)) <= 0) return 4;
    const char *dot = strrchr(argv[1], '.');
#ifdef HAVE_TTA
    extern const decoder_ops_t tta_ops;
    if (!strcmp(dot, ".tta")) d.ops = &tta_ops;
#endif
#ifdef HAVE_WV
    extern const decoder_ops_t wv_ops;
    if (!strcmp(dot, ".wv")) d.ops = &wv_ops;
#endif
#ifdef HAVE_APE
    extern const decoder_ops_t ape_ops;
    if (!strcmp(dot, ".ape")) d.ops = &ape_ops;
#endif
#ifdef HAVE_ALAC
    extern const decoder_ops_t alac_test_ops;
    if (!strcmp(dot, ".alac")) d.ops = &alac_test_ops;
#endif
    d.path = argv[1];
    if (!d.ops || !d.ops->open(&d, &info)) { say(d.error); return 5; }
    long out = os(5, (long)argv[2], 01 | 0100 | 01000, 0644);
    if (out < 0) return 6;
    int size = info.channels * 4;
    uint64_t all = 0;
    for (int block = 0;; block++)
    {
        int n = 1 + block * 397 % 1024;
        if (d.ops->read) n = d.ops->read(&d, pcm, n);
        else
        {
            n = d.ops->read16(&d, (int16_t *)pcm, n);
            for (int i = n * info.channels - 1; i >= 0; i--) pcm[i] = ((int16_t *)pcm)[i] * 65536;
        }
        if (n < 0) return 7;
        if (!n) break;
        all += n;
        if (os(4, out, (long)pcm, n * size) != n * size) return 8;
    }
    // One seek back, against what was written.
    uint64_t to = all / 2;
    if (d.ops->seek(&d, to) != to) return 9;
    int n = d.ops->read ? d.ops->read(&d, pcm, 500) : d.ops->read16(&d, (int16_t *)pcm, 500);
    if (!d.ops->read) for (int i = n * info.channels - 1; i >= 0; i--) pcm[i] = ((int16_t *)pcm)[i] * 65536;
    os(6, out, 0, 0);
    out = os(5, (long)argv[2], 0, 0);
    os(19, out, (long)to * size, SEEK_SET);
    if (n <= 0 || os(3, out, (long)again, n * size) != n * size || memcmp(pcm, again, n * size)) { say("seek"); return 10; }
    d.ops->close(&d);
    return 0;
}

__attribute__((noreturn, used)) void begin(long *stack)
{
    _exit(run((int)stack[0], (char **)(stack + 1)));
}
