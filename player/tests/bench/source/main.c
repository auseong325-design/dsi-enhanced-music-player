// Decoder cost on the console. Decodes the start of every song in sd:/bench
// (or fat:/bench) from memory-resident code with nothing else running, and
// writes the share of the ARM9 to bench.txt next to the songs.
#include <dirent.h>
#include <errno.h>
#include <fat.h>
#include <malloc.h>
#include <nds.h>
#include <stdio.h>
#include <string.h>
#include "decoder.h"
#include "profile.h"
#include "resampler.h"

volatile unsigned int prof_acc[PROF_COUNT];
unsigned int prof_max_io, prof_max_decode, prof_max_ui, prof_window_ui;
unsigned int prof_ticks(void) { return cpuGetTiming(); }
static uint32_t began;
// Bus cycles since start(), without the time spent waiting for the card.
static void start(void) { prof_acc[PROF_IO] = 0; began = cpuGetTiming(); }
static uint32_t stop(void) { return cpuGetTiming() - began - prof_acc[PROF_IO]; }

enum { SECONDS = 4, STEP = 2048 };
static int32_t pcm[STEP * 2] ALIGN(32);
static resampler_t filter;


static uint32_t mallocated(void) { return mallinfo().uordblks; }

// The deepest use of the DTCM stack since paint().
static __attribute__((noinline)) void paint(void)
{
    extern uint8_t __sbss_end[];
    uint32_t *top = (uint32_t *)__builtin_frame_address(0) - 32;
    for (volatile uint32_t *p = (uint32_t *)__sbss_end; p < top; p++) *p = 0x5a17c0de;
}
static unsigned depth(void)
{
    extern uint8_t __sbss_end[], __sp_usr[];
    uint32_t *p = (uint32_t *)__sbss_end;
    while (*p == 0x5a17c0de) p++;
    return (unsigned)(__sp_usr - (uint8_t *)p);
}

static void song(const char *path, const char *name, FILE *out)
{
    static track_info_t info;
    char err[80];
    uint32_t heap = mallocated();
    paint();
    start();
    decoder_t *d = decoder_open(path, &info, err, sizeof(err));
    uint32_t open = stop();
    if (!d)
    {
        fprintf(out, "%-32s open failed: %s\n", name, err);
        return;
    }
    uint32_t held = mallocated() - heap, worst = 0;
    uint64_t total = 0, frames = 0, mixed = 0;
    bool narrow = info.bits <= 16 && decoder_has_read16(d);
    while (frames < (uint64_t)info.rate * SECONDS)
    {
        start();
        int n = narrow ? decoder_read16(d, (int16_t *)pcm, STEP) : decoder_read(d, pcm, STEP);
        uint32_t t = stop();
        if (n <= 0) break;
        // The slowest call, against the time the same audio plays for.
        uint32_t share = (uint64_t)t * info.rate * 100 / ((uint64_t)BUS_CLOCK * n);
        if (n >= 64 && share > worst) worst = share;
        total += t;
        frames += n;
    }
    decoder_seek(d, info.total_frames ? info.total_frames / 2 : info.rate * 30);
    start();
    decoder_seek(d, info.total_frames ? info.total_frames * 3 / 4 : info.rate * 60);
    if (narrow) decoder_read16(d, (int16_t *)pcm, 1); else decoder_read(d, pcm, 1);
    uint32_t seek = stop();
    // The filter to the output rate, for the whole cost of a song.
    if (resampler_init(&filter, info.rate > 96000 ? info.rate / 2 : info.rate, info.channels, info.bits, 30000))
    {
        static int16_t made[STEP * 2 * 2];
        memset(pcm, 0, sizeof(pcm));
        start();
        for (int i = 0; i < 40; i++)
        {
            int space = resampler_input_space(&filter);
            resampler_push(&filter, pcm, space < STEP ? space : STEP);
            for (int n; (n = resampler_pull(&filter, made, STEP * 2)) > 0;) mixed += n;
        }
        mixed = mixed ? (uint64_t)stop() * OUT_RATE_NUM * 1000 / OUT_RATE_DEN / mixed / BUS_CLOCK : 0;
    }
    unsigned share = frames ? total * info.rate * 1000 / ((uint64_t)BUS_CLOCK * frames) : 0;
    fprintf(out, "%-32s %-7s %6d Hz %d ch %2d bit  cpu %3u.%u%%  worst %3lu%%  filter %2lu.%lu%%  open %4lu ms  seek %4lu ms  heap %4lu KiB  stack %u%s\n",
            name, info.codec, info.rate, info.channels, info.bits, share / 10, share % 10, (unsigned long)worst,
            (unsigned long)mixed / 10, (unsigned long)mixed % 10,
            (unsigned long)(open / (BUS_CLOCK / 1000)), (unsigned long)(seek / (BUS_CLOCK / 1000)),
            (unsigned long)(held >> 10), depth(), decoder_bad_frames ? "  BAD FRAMES" : "");
    decoder_bad_frames = 0;
    decoder_close(d);
    uint32_t left = mallocated();
    if (left > heap + 64) fprintf(out, "%-32s leaks %lu bytes\n", name, (unsigned long)(left - heap));
}

int main(void)
{
    defaultExceptionHandler();
    consoleDemoInit();
    setCpuClock(true);
    if (!fatInitDefault()) { printf("No card: %s, DSi mode %d\n", strerror(errno), isDSiMode()); while (1) swiWaitForVBlank(); }
    cpuStartTiming(0);
    char dir[32], path[128];
    snprintf(dir, sizeof(dir), "%sbench", fatGetDefaultDrive());
    snprintf(path, sizeof(path), "%s/bench.txt", dir);
    FILE *out = fopen(path, "w");
    if (!out) { printf("Cannot write %s: %s\n", path, strerror(errno)); while (1) swiWaitForVBlank(); }
    DIR *list = opendir(dir);
    static char names[200][64];
    int count = 0;
    for (struct dirent *e; list && count < 200 && (e = readdir(list));)
        if (e->d_type != DT_DIR && strlen(e->d_name) < 64 && decoder_supported(e->d_name)) strcpy(names[count++], e->d_name);
    if (list) closedir(list);
    fprintf(out, "ARM9 at %s MHz, %d songs\n", isDSiMode() ? "134" : "67", count);
    for (int i = 0; i < count; i++)
    {
        printf("%s\n", names[i]);
        snprintf(path, sizeof(path), "%s/%.63s", dir, names[i]);
        song(path, names[i], out);
        fflush(out);
    }
    fprintf(out, "done\n");
    fclose(out);
    printf("Done. bench/bench.txt\n");
#ifdef BENCH_EXIT
    systemShutDown();
#endif
    while (1) swiWaitForVBlank();
}
