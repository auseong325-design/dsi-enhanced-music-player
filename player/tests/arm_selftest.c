// Cross-check of the ARM-specific code paths (built exactly as for the ARM9:
// -mcpu=arm946e-s -marm, Helix ARM assembly, SMLAL resampler, dr_flac) run
// under qemu-arm, against the same source built for the host.
//
//   arm_selftest mp3  <in.mp3>  <out.raw>   Helix frames -> s16 (as decoded)
//   arm_selftest mp3r <in.mp3>  <out.raw>   Helix -> resampler -> s16 @47.6k
//   arm_selftest flacr <in.flac> <out.raw>  dr_flac -> resampler -> s16 @47.6k
//   arm_selftest mp3e / flace ...           the same through the equalizer
//                                           (presets changing as it plays)
//
// On ARM there is no OS library: file I/O and exit go straight to Linux
// system calls (qemu-arm user mode), and picolibc provides memory functions.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "flac_config.h"
#include "eq.h"
#include "mp3dec.h"
#include "resampler.h"

// ---------------------------------------------------------------------------
// Minimal platform layer

// Normally in engine/decoder.c (not linked here): dr_flac's bad-frame hook.
volatile uint32_t decoder_bad_frames;

#if defined(__arm__)
static long sys3(long n, long a, long b, long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = n;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}
static int os_open(const char *p, int wr) { return sys3(5, (long)p, wr ? (0x41 | 0x200) : 0, 0644); }
static long os_read(int fd, void *b, long n) { return sys3(3, fd, (long)b, n); }
static long os_write(int fd, const void *b, long n) { return sys3(4, fd, (long)b, n); }
static void os_close(int fd) { sys3(6, fd, 0, 0); }
static void os_exit(int code) { sys3(248, code, 0, 0); for (;;); }

// Heap for picolibc's malloc.
static char heap[64 * 1024 * 1024];
static char *heap_top = heap;
void *sbrk(ptrdiff_t inc)
{
    if (heap_top + inc > heap + sizeof(heap))
        return (void *)-1;
    void *p = heap_top;
    heap_top += inc;
    return p;
}
void *_sbrk(ptrdiff_t inc) { return sbrk(inc); }

// POSIX hooks picolibc's stdio/abort reference (not otherwise used).
typedef long ssize_t_;
ssize_t_ read(int fd, void *b, unsigned long n) { return os_read(fd, b, (long)n); }
ssize_t_ write(int fd, const void *b, unsigned long n) { return os_write(fd, b, (long)n); }
long lseek(int fd, long off, int whence) { return sys3(19, fd, off, whence); }
int close(int fd) { os_close(fd); return 0; }
void _exit(int code) { os_exit(code); }

int main(int argc, char **argv);


__attribute__((naked, noreturn)) void _start(void)
{
    __asm__ volatile(
        "ldr r0, [sp]\n"
        "add r1, sp, #4\n"
        "bl main\n"
        "mov r7, #248\n"
        "svc #0\n");
}
#else
#include <fcntl.h>
#include <unistd.h>
static int os_open(const char *p, int wr) { return wr ? open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644) : open(p, O_RDONLY); }
static long os_read(int fd, void *b, long n) { return read(fd, b, n); }
static long os_write(int fd, const void *b, long n) { return write(fd, b, n); }
static void os_close(int fd) { close(fd); }
static void os_exit(int code) { _exit(code); }
#endif

static void puts_err(const char *s)
{
    os_write(2, s, strlen(s));
}

static void die(const char *s)
{
    puts_err(s);
    puts_err("\n");
    os_exit(2);
}

static uint8_t *load(const char *path, long *size)
{
    int fd = os_open(path, 0);
    if (fd < 0)
        die("cannot open input");
    long cap = 1 << 20, n = 0;
    uint8_t *buf = malloc(cap);
    while (1)
    {
        if (n == cap)
        {
            cap *= 2;
            buf = realloc(buf, cap);
            if (buf == NULL)
                die("out of memory");
        }
        long r = os_read(fd, buf + n, cap - n);
        if (r <= 0)
            break;
        n += r;
    }
    os_close(fd);
    *size = n;
    return buf;
}

static int out_fd;

static void emit(const void *p, long bytes)
{
    const uint8_t *b = p;
    while (bytes > 0)
    {
        long w = os_write(out_fd, b, bytes);
        if (w <= 0)
            die("write failed");
        b += w;
        bytes -= w;
    }
}

// ---------------------------------------------------------------------------
// Resampler sink: interleaved Q31 in, s16 @ 47.605 kHz out

static resampler_t rs;
static int16_t rsout[4096 * 2];

// Equalizer between the resampler's Q29 output and the quantizer, in
// 256-frame steps like the player. The preset changes every ~0.5 s.
static bool use_eq;
static eq_t eq;
static int32_t q29[256 * 2];
static long eq_frames;

static int pull_eq(void)
{
    int m = resampler_pull_q29(&rs, q29, 256);
    if (m <= 0)
        return m;
    long before = eq_frames;
    eq_frames += m;
    if (before / 24000 != eq_frames / 24000)
        eq_set(&eq, eq_presets[(eq_frames / 24000) % eq_preset_count].gain);
    eq_process(&eq, q29, m, rs.channels);
    resampler_quantize(&rs, q29, rsout, m);
    return m;
}

static void rs_feed(const int32_t *in, int frames)
{
    while (frames > 0)
    {
        int space = resampler_input_space(&rs);
        int n = frames < space ? frames : space;
        resampler_push(&rs, in, n);
        in += n * rs.channels;
        frames -= n;
        int m;
        while ((m = use_eq ? pull_eq() : resampler_pull(&rs, rsout, 4096)) > 0)
            emit(rsout, m * 4);
    }
}

// ---------------------------------------------------------------------------

// Synthetic resampler cases that real files rarely reach: clipping at unity
// headroom, mono, no dither, and the 64-bit (24-bit source) path.
static void run_synth(void)
{
    static const struct { int rate, ch, bits, headroom, dither; } cases[] = {
        { 44100, 2, 16, 32768, 1 },   // square wave at full scale: clips
        { 48000, 1, 16, 23198, 0 },   // mono, -3 dB, plain rounding
        { 44100, 2, 24, 32768, 1 },   // 64-bit path
        { 96000, 2, 24, 29205, 1 },   // 64-bit path, 96 taps, mirrored phases
        { 88200, 2, 16, 29205, 1 },   // 16-bit path, 96 taps
    };
    static int32_t in[1000 * 2];
    uint32_t lcg = 12345;
    for (unsigned k = 0; k < sizeof(cases) / sizeof(cases[0]); k++)
    {
        if (!resampler_init(&rs, cases[k].rate, cases[k].ch, cases[k].bits, cases[k].headroom))
            die("unsupported rate");
        rs.no_dither = !cases[k].dither;
        for (int blk = 0; blk < 40; blk++)
        {
            for (int i = 0; i < 1000 * cases[k].ch; i++)
            {
                lcg = lcg * 1664525u + 1013904223u;
                int32_t v;
                if (k == 0)
                    v = ((blk * 1000 + i / 2) / 50) & 1 ? 0x7FFF0000 : (int32_t)0x80000000;
                else
                    v = (int32_t)(lcg & 0xFFFFFF00u) >> 1;   // +-0.5 FS noise
                if (cases[k].bits <= 16)
                    v &= (int32_t)0xFFFF0000;
                in[i] = v;
            }
            rs_feed(in, 1000);
        }
        int16_t clip[2] = { (int16_t)rs.clipped, (int16_t)(rs.clipped >> 16) };
        emit(clip, sizeof(clip));
    }
}

static void run_mp3(const uint8_t *data, long size, int resample)
{
    HMP3Decoder h = MP3InitDecoder();
    static int16_t pcm[1152 * 2];
    static int32_t q31[1152 * 2];
    unsigned char *p = (unsigned char *)data;
    int left = (int)size;
    int inited = 0;

    while (left > 0)
    {
        int off = MP3FindSyncWord(p, left);
        if (off < 0)
            break;
        p += off;
        left -= off;
        int err = MP3Decode(h, &p, &left, pcm, 0);
        if (err == ERR_MP3_INDATA_UNDERFLOW)
            break;
        if (err != ERR_MP3_NONE)
        {
            if (err != ERR_MP3_MAINDATA_UNDERFLOW)
            {
                p++;
                left--;
            }
            continue;
        }
        MP3FrameInfo fi;
        MP3GetLastFrameInfo(h, &fi);
        if (!resample)
        {
            emit(pcm, fi.outputSamps * 2);
            continue;
        }
        if (!inited)
        {
            if (!resampler_init(&rs, fi.samprate, fi.nChans, 16, 29205))
                die("unsupported rate");
            inited = 1;
        }
        for (int i = 0; i < fi.outputSamps; i++)
            q31[i] = (int32_t)pcm[i] << 16;
        rs_feed(q31, fi.outputSamps / fi.nChans);
    }
    MP3FreeDecoder(h);
}

static void run_flac(const uint8_t *data, long size)
{
    drflac *f = drflac_open_memory(data, size, NULL);
    if (f == NULL)
        die("bad flac");
    if (!resampler_init(&rs, f->sampleRate, f->channels, f->bitsPerSample, 29205))
        die("unsupported rate");
    static int32_t buf[4096 * 2];
    uint64_t n;
    while ((n = drflac_read_pcm_frames_s32(f, 4096, (drflac_int32 *)buf)) > 0)
        rs_feed(buf, (int)n);
    drflac_close(f);
}

int main(int argc, char **argv)
{
    if (argc < 4)
        die("usage: arm_selftest mp3|mp3r|flacr <in> <out>");
    long size;
    uint8_t *data = load(argv[2], &size);
    out_fd = os_open(argv[3], 1);
    if (out_fd < 0)
        die("cannot open output");

    eq_init(&eq);
    eq_set(&eq, eq_presets[1].gain);
    use_eq = argv[1][strlen(argv[1]) - 1] == 'e';
    if (!strcmp(argv[1], "mp3"))
        run_mp3(data, size, 0);
    else if (!strcmp(argv[1], "mp3r"))
        run_mp3(data, size, 1);
    else if (!strcmp(argv[1], "mp3e"))
        run_mp3(data, size, 1);
    else if (!strcmp(argv[1], "flacr") || !strcmp(argv[1], "flace"))
        run_flac(data, size);
    else if (!strcmp(argv[1], "synth"))
        run_synth();
    else
        die("unknown mode");

    os_close(out_fd);
    os_exit(0);
    return 0;
}
