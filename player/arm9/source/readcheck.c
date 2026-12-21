// Compare four DLDI/SD read sizes without issuing an unaligned transfer.
// Timing excludes CRC calculation, drawing, and time spent changing files.
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#ifdef __NDS__
#include <nds.h>
#define TICKS BUS_CLOCK
#define clock_ticks cpuGetTiming
#else
#include <time.h>
#define TICKS 1000000u
static uint32_t clock_ticks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * TICKS + t.tv_nsec / 1000);
}
#endif
#include "readcheck.h"
#include "storage.h"

static bool expected_crc(const char *path, uint32_t *value)
{
    static char list[544], line[544];
    static uint8_t block[4096] __attribute__((aligned(32)));
    const char *slash = strrchr(path, '/');
    if (!slash || slash - path >= 512) return false;
    memcpy(list, path, slash - path + 1);
    strcpy(list + (slash - path) + 1, "CRC32.txt");
    int fd = open(list, O_RDONLY);
    if (fd < 0) return false;
    int k = 0;
    bool found = false;
    for (unsigned b = 0; b < 256 && !found; b++)
    {
        int n = (int)read(fd, block, sizeof(block));
        if (n < 0) break;
        for (int j = 0; j <= n; j++)
        {
            if (j == n && n == (int)sizeof(block)) break;
            if (j == n || block[j] == '\n')
            {
                if (k >= 10 && k < (int)sizeof(line))
                {
                    line[k] = 0;
                    char *p;
                    uint32_t v = strtoul(line, &p, 16);
                    bool valid = p == line + 8 && (*p == ' ' || *p == '\t');
                    while (*p == ' ' || *p == '\t' || *p == '*') p++;
                    p[strcspn(p, "\r")] = 0;
                    if (valid && !strcasecmp(p, slash + 1))
                    {
                        *value = v;
                        found = true;
                        break;
                    }
                }
                k = 0;
            }
            else if (k < (int)sizeof(line)) line[k++] = block[j];
        }
        if (n != (int)sizeof(block)) break;
    }
    close(fd);
    return found;
}

static void append(char *out, int len, const char *fmt, ...)
{
    int used = (int)strlen(out);
    if (used >= len - 1) return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(out + used, len - used, fmt, args);
    va_end(args);
}

bool readcheck_run(const char *path, read_report_t *report, readcheck_progress progress)
{
    if (!report) return false;
    *report = (read_report_t){0};
    if (!path) return false;
    uint8_t *buf = aligned_alloc(32, 128 * 1024);
    if (!buf)
    {
        report->no_memory = true;
        return false;
    }
    uint32_t ref = 0, size = 0;
    bool have_ref = expected_crc(path, &ref), ok = true, cancel = false;
    for (int p = 0; p < 4; p++)
    {
        uint32_t cap = 16384u << p, done = 0, count = 0, crc = 0, worst = 0;
        static uint32_t hist[256];
        memset(hist, 0, sizeof(hist));
        uint64_t total = 0;
        int fd = open(path, O_RDONLY);
        off_t end = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
        bool good = end > 0 && (uint64_t)end <= UINT32_MAX && lseek(fd, 0, SEEK_SET) == 0;
        if (!p && good) size = (uint32_t)end;
        good = good && size == (uint32_t)end;
        while (good && done < size)
        {
            if (progress && !progress(p, done, size))
            {
                cancel = true;
                break;
            }
            uint32_t t = clock_ticks();
            ssize_t n = read(fd, buf, cap);
            uint32_t dt = clock_ticks() - t;
            if (n <= 0 || (size_t)n != (size - done < cap ? size - done : cap))
            {
                good = false;
                break;
            }
            total += dt;
            if (dt > worst) worst = dt;
            // Upper bucket endpoint, milliseconds, saturated at 255.
            uint32_t ms = ((uint64_t)dt * 1000 + TICKS - 1) / TICKS;
            hist[ms < 255 ? ms : 255]++;
            count++;
            crc = store_crc(crc, buf, n);
            done += n;
        }
        if (fd >= 0 && close(fd) < 0) good = false;
        if (cancel) break;
        if (!have_ref && !p) ref = crc;
        unsigned i = 0;
        uint32_t rank = (count * 95 + 99) / 100;
        for (; i < 255 && rank > hist[i]; i++) rank -= hist[i];
        uint64_t speed = total ? ((uint64_t)done * TICKS / 1024) / total : 0;
        report->rows[p] = (read_result_t){
            .kib_s = speed > UINT32_MAX ? UINT32_MAX : (uint32_t)speed,
            .p95_ms = i, .max_us = (uint64_t)worst * 1000000 / TICKS,
            .crc = crc, .state = !good ? READ_IO_ERROR : ref == crc ? READ_OK : READ_CRC_ERROR
        };
        ok = ok && good && ref == crc;
    }
    free(buf);
    report->bytes = size;
    report->reference = ref;
    report->pc = have_ref;
    report->cancelled = cancel;
    report->ok = ok && !cancel;
    return report->ok;
}

void readcheck_format(const read_report_t *report, char *out, int len)
{
    if (!out || len < 1 || !report) return;
    out[0] = 0;
    if (report->no_memory)
    {
        snprintf(out, len, "Out of memory");
        return;
    }
    append(out, len, "KiB  KiB/s   p95 ms   max ms\n");
    if (report->pc) append(out, len, "PC %08lX\n", (unsigned long)report->reference);
    for (int p = 0; p < 4; p++)
    {
        const read_result_t *r = &report->rows[p];
        if (r->state == READ_NONE) break;
        unsigned long us = r->max_us;
        append(out, len, "%3d %7lu %4u%s %6lu.%03lu\n", 16 << p, (unsigned long)r->kib_s,
               (unsigned)r->p95_ms, r->p95_ms == 255 ? "+" : " ", us / 1000, us % 1000);
        append(out, len, "    %08lX  %s\n", (unsigned long)r->crc,
               r->state == READ_IO_ERROR ? "READ ERROR" : r->state == READ_OK ? "OK" : "CRC ERROR");
    }
    append(out, len, "%lu bytes\n%s", (unsigned long)report->bytes,
           report->cancelled ? "Cancelled" : !report->ok ? "FAILED" :
           report->pc ? "All reads match PC" : "Reads agree (no PC CRC)");
}
