// Short presses between two looks of the main loop (arm9/source/presses.h).
#include <stdio.h>
#include <stdlib.h>
#include "../arm9/source/presses.h"

#define OK(x) do { if (!(x)) { printf("line %d: %s (seed %u, frame %d)\n", __LINE__, #x, seed, frame); return 1; } } while (0)
enum { KEYS = 12, FRAMES = 4000 };
static unsigned seed;
static int frame;

// Random fingers and random turns. most: frames of the longest turn. early: the interrupt comes before the look of its frame.
static int fingers(int most, int early)
{
    presses_t p = {0};
    int left[KEYS], starts[KEYS] = {0};
    uint32_t real = 0, held = 0, owed = 0;
    for (int k = 0; k < KEYS; k++) left[k] = 3 + rand() % 40;
    int turn = 1;
    for (frame = 0; frame < FRAMES; frame++)
    {
        for (int k = 0; k < KEYS; k++)
            if (!--left[k])
            {
                real ^= 1u << k;
                if (real >> k & 1) starts[k]++;
                left[k] = 3 + rand() % (real >> k & 1 ? 12 : 60);
            }
        if (early) presses_frame(&p, real);
        if (!--turn)
        {
            const uint32_t down = real & ~held, before = held;
            held = real;
            presses_look(&p, down, held);
            const uint32_t went = down | p.down;
            for (int k = 0; k < KEYS; k++)
            {
                const uint32_t b = 1u << k;
                // Whatever began since the last look is handed on, once; a key held at both looks stays as it was.
                OK(!!(went & b) == (starts[k] && !(before & held & b)));
                starts[k] = 0;
            }
            OK(!(p.down & (down | held)));                              // never twice
            OK(p.up == (owed & ~(held | went)));                        // each one ends at the next look
            OK(most > 1 || !(p.down | p.up));                           // a quick loop sees no difference
            owed = p.down;
            turn = 1 + rand() % most;
        }
        if (!early) presses_frame(&p, real);
    }
    return 0;
}

int main(void)
{
    // One finger, by hand: X for five frames in a turn of twelve.
    presses_t p = {0};
    presses_look(&p, 0, 0);
    for (int i = 0; i < 12; i++) presses_frame(&p, i >= 3 && i < 8 ? 4 : 0);
    presses_look(&p, 0, 0);
    OK(p.down == 4 && !p.up);
    presses_frame(&p, 0);
    presses_look(&p, 0, 0);
    OK(!p.down && p.up == 4);
    presses_frame(&p, 0);
    presses_look(&p, 0, 0);
    OK(!p.down && !p.up);
    // The look saw it first and it was gone before the next interrupt.
    presses_look(&p, 4, 4);
    for (int i = 0; i < 5; i++) presses_frame(&p, 0);
    presses_look(&p, 0, 0);
    OK(!p.down && !p.up);
    // The interrupt saw it, then the look: that is an ordinary press.
    presses_frame(&p, 4); presses_frame(&p, 4);
    presses_look(&p, 4, 4);
    OK(!p.down);
    // Pressed again before its release was handed on: the release waits for the real one.
    presses_look(&p, 0, 0);
    presses_frame(&p, 4); presses_frame(&p, 0); presses_frame(&p, 0);
    presses_look(&p, 0, 0);
    OK(p.down == 4);
    presses_frame(&p, 4);
    presses_look(&p, 4, 4);
    OK(!p.down && !p.up);
    // A contact that bounces within a frame is no press.
    presses_look(&p, 0, 0);
    presses_frame(&p, 4);
    presses_look(&p, 0, 0);
    OK(!p.down);
    static const int turns[] = {1, 2, 3, 6, 15, 40};
    for (seed = 1; seed <= 200; seed++)
    {
        srand(seed);
        for (unsigned t = 0; t < sizeof(turns) / sizeof(*turns); t++)
            if (fingers(turns[t], 0) || fingers(turns[t], 1)) return 1;
    }
    puts("presses: passed");
    return 0;
}
