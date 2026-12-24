// Reads up to 4 MiB in the player's own pieces, then small pieces from places
// far apart. Only the time inside the reads counts, and the sound is looked at
// right behind each one, before anything can refill it.
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cardtest.h"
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

enum { PIECE = 65536, PIECES = 64, SMALL = 4096, SEEKS = 48, SMALLEST = 65536 };
enum { PATIENCE = 6 };      // seconds of reading for either part, on a very slow card

static void look(card_report_t *r, uint32_t before, void (*sound)(card_sound_t *))
{
    card_sound_t s;
    sound(&s);
    if (!s.on) return;
    r->music = true;
    if (s.waiting < r->low_ms) r->low_ms = s.waiting;
    r->gaps = s.gaps - before;
}

bool cardtest_run(const char *path, card_report_t *r, void (*sound)(card_sound_t *), bool (*step)(unsigned percent))
{
    *r = (card_report_t){.low_ms = UINT32_MAX};
    uint8_t *data = aligned_alloc(32, PIECE);
    const int fd = data ? open(path, O_RDONLY) : -1;
    const off_t end = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
    card_sound_t s;
    sound(&s);
    const uint32_t before = s.gaps;
    bool good = end >= SMALLEST && lseek(fd, 0, SEEK_SET) == 0;
    uint64_t bytes = 0, time = 0;
    off_t at = 0;
    for (int i = 0; good && i < PIECES && time < (uint64_t)TICKS * PATIENCE; i++)
    {
        if (!step((unsigned)i * 70 / PIECES)) { r->cancelled = true; break; }
        if (end - at < PIECE)       // a short file again from the start
        {
            at = 0;
            if (lseek(fd, 0, SEEK_SET) != 0) { good = false; break; }
        }
        const uint32_t t = clock_ticks();
        good = read(fd, data, PIECE) == PIECE;
        time += clock_ticks() - t;
        bytes += PIECE;
        at += PIECE;
        look(r, before, sound);
    }
    if (time) r->kib_s = (uint32_t)(bytes * TICKS / 1024 / time);
    uint32_t place = 20011, most = 0;
    int seeks = 0;
    for (time = 0; good && !r->cancelled && seeks < SEEKS && time < (uint64_t)TICKS * PATIENCE; seeks++)
    {
        if (!step(70 + (unsigned)seeks * 30 / SEEKS)) { r->cancelled = true; break; }
        place = place * 1103515245u + 12345;
        const off_t to = (off_t)((uint64_t)(place >> 1) * (uint32_t)(end / SMALL) >> 31) * SMALL;
        const uint32_t t = clock_ticks();
        good = lseek(fd, to, SEEK_SET) == to && read(fd, data, SMALL) == SMALL;
        const uint32_t took = clock_ticks() - t;
        time += took;
        if (took > most) most = took;
        look(r, before, sound);
    }
    if (seeks) r->seek_us = (uint32_t)(time * 1000000 / TICKS / seeks);
    r->seek_max_us = (uint32_t)((uint64_t)most * 1000000 / TICKS);
    if (fd >= 0) close(fd);
    free(data);
    r->failed = !good;
    return good && !r->cancelled;
}

// A FLAC with 24 bits and 96 kHz takes up to 550 KiB a second, the largest
// films that play about as much with their sound, and MP3 never more than 40.
unsigned cardtest_verdict(const card_report_t *r)
{
    if (r->failed) return CARD_BROKEN;
    if (r->gaps) return CARD_GAPS;
    if (r->kib_s >= 1200 && r->seek_max_us < 150000) return CARD_GOOD;
    return r->kib_s >= 600 && r->seek_max_us < 400000 ? CARD_FAIR : CARD_SLOW;
}
