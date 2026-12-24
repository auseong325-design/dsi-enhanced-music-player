// tests/test_pocket.c without an operating system: see arm_pocket.sh.
#include "arm_harness.h"
#include <stdio.h>

int exercise(unsigned which) { return (int)which; }
ssize_t read(int fd, void *to, size_t n) { (void)fd; (void)to; (void)n; return 0; }
off_t lseek(int fd, off_t to, int from) { (void)fd; (void)to; (void)from; return -1; }
int close(int fd) { (void)fd; return 0; }

#define NO_LOOK
#define main pocket_main
#include "test_pocket.c"
#undef main

int main(void)
{
    char name[] = "test_pocket", *args[] = {name, NULL};
    const int bad = pocket_main(1, args);
    fflush(stdout);
    return bad;
}
