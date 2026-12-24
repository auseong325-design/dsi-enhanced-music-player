// Compares engine/memory_arm.s with byte loops for all alignments, on QEMU.
#include <stddef.h>
#include <stdint.h>

void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);

static uint8_t a[512], b[512], want[512];

static void fill(uint8_t *p, unsigned seed)
{
    for (unsigned i = 0; i < 512; i++) p[i] = (seed = seed * 1103515245 + 12345) >> 16;
}

static int differ(void)
{
    for (unsigned i = 0; i < 512; i++) if (b[i] != want[i]) return 1;
    return 0;
}

void __attribute__((naked, noreturn)) _start(void) { __asm__ volatile("bl main\nmov r7, #1\nsvc 0\n"); }

int main(void)
{
    unsigned cases = 0;
    for (unsigned n = 0; n < 200; n++)
        for (unsigned x = 0; x < 4; x++)
        {
            for (unsigned y = 0; y < 4; y++, cases++)
            {
                fill(a, n); fill(b, n + 7); fill(want, n + 7);
                for (unsigned i = 0; i < n; i++) want[64 + x + i] = a[64 + y + i];
                if (memcpy(b + 64 + x, a + 64 + y, n) != b + 64 + x || differ()) return 1;
            }
            fill(b, n); fill(want, n);
            for (unsigned i = 0; i < n; i++) want[64 + x + i] = 0xa5;
            if (memset(b + 64 + x, 0x1a5, n) != b + 64 + x || differ()) return 2;
            for (int by = -40; by <= 40; by++, cases++)
            {
                fill(b, n); fill(want, n); fill(a, n);
                for (unsigned i = 0; i < n; i++) want[100 + x + by + i] = a[100 + x + i];
                if (memmove(b + 100 + x + by, b + 100 + x, n) != b + 100 + x + by || differ()) return 3;
            }
        }
    return cases == 200 * 4 * 85 ? 0 : 4;
}
