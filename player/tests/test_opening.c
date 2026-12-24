// The picture at the start (arm9/source/opening.twl.c), painted on the host:
// nothing outside the screen, lines that only grow, colours that only come
// in, and at the end the artwork with no line left over.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "opening.h"

#define SIZE (OPENING_W * OPENING_H)
static struct { uint8_t before[512], line[SIZE], between[512], art[SIZE], after[512]; } mem;

static int sum(uint16_t c)
{
    return (c & 31) + (c >> 5 & 31) + (c >> 10 & 31);
}

static int count(const uint8_t *p, int from, int to)
{
    int n = 0;
    for (int i = from; i < to; i++) n += p[i] != 0;
    return n;
}

static void paint(const char *version)
{
    memset(&mem, 0xa5, sizeof(mem));
    opening_paint(mem.line, mem.art, version);
    for (int i = 0; i < 512; i++) assert(mem.before[i] == 0xa5 && mem.between[i] == 0xa5 && mem.after[i] == 0xa5);
}

int main(int argc, char **argv)
{
    const char *odd[] = { "", "1", "1.0.0", "0.0.0-dev", "10.20.30-preview.40", "?? 가나 ~", "0123456789.0123456789-0123456789.0123456789-0123456789" };
    for (unsigned i = 0; i < sizeof(odd) / sizeof(*odd); i++)
    {
        paint(odd[i]);
        assert(!count(mem.art, SIZE - OPENING_W * 4, SIZE));        // clear of the lower edge
    }
    paint("");
    const int bare = count(mem.art, 0, SIZE);
    paint(argc > 1 ? argv[1] : "1.0.0");
    const int lines = count(mem.line, 0, SIZE), art = count(mem.art, 0, SIZE), end = opening_length();
    assert(lines > 1000 && bare > 5000 && art > bare + 20);
    assert(end > 40 && end <= 60);                                  // about a second, no more
    uint16_t c[256] = {0}, last[256] = {0};
    int drawn = 0, coloured = 0, before = 16;
    for (int f = 0; f <= end; f++)
    {
        const int strength = opening_palette(f, c);
        assert(strength >= 0 && strength <= before);
        before = strength;
        int now = 0, lit = 0;
        for (int i = 0; i < SIZE; i++)
        {
            now += mem.line[i] && c[mem.line[i]];
            const uint16_t is = mem.art[i] ? c[mem.art[i]] : 0;
            lit += is != 0;
        }
        assert(now >= drawn && lit >= coloured);
        assert(!lit || drawn >= lines * 95 / 100);                 // colour waits for the last strokes
        drawn = now;
        coloured = lit;
        if (f == end - 1) memcpy(last, c, sizeof(c));
    }
    assert(drawn == lines && coloured == art && before == 0);       // all colours in, no line shows any more
    for (int i = 0; i < 256; i++) assert(sum(c[i]) >= sum(last[i]) || c[i] == last[i]);
    uint16_t later[256] = {0};
    for (int f = end + 1; f < end + 200; f++)
    {
        assert(opening_palette(f, later) == 0);
        for (int i = 60; i < 256; i++) assert(later[i] == c[i]);
    }
    printf("%s opening PASS: %d line pixels, %d of artwork, %d frames\n",
#ifdef MUSIC_NTR
           "DS",
#else
           "DSi",
#endif
           lines, art, end);
}
