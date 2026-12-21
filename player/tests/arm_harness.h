// Shared ARM user-mode entry, bounded heap, stack measurement and output.
// The host uses its usual C runtime. Each driver supplies exercise() and main().
#ifndef ARM_HARNESS_H
#define ARM_HARNESS_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

#if defined(__arm__)
static long os(long call,long a,long b,long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = call;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1),"r"(r2),"r"(r7) : "memory");
    return r0;
}

__attribute__((noreturn)) void _exit(int code)
{
    os(248,code,0,0);
    __builtin_unreachable();
}

void __attribute__((naked,noreturn)) _start(void)
{
    __asm__ volatile("bl main\nmov r7,#248\nsvc 0\n");
}

static uint64_t tls[64];
void *__aeabi_read_tp(void) { return tls; }
ssize_t write(int fd,const void *buf,size_t n)
{
    if (fd!=1 && fd!=2) _exit(223);
    return os(4,fd,(long)buf,n);
}

static uint8_t arena[8*1024*1024] __attribute__((aligned(32)));
static size_t used, high;
void *sbrk(ptrdiff_t n)
{
    if (n<-(ptrdiff_t)used || n>(ptrdiff_t)(sizeof(arena)-used)) return (void *)-1;
    void *p=arena+used;
    used+=n;
    if (used>high) high=used;
    return p;
}
void *_sbrk(ptrdiff_t n) { return sbrk(n); }

// This stack is deliberately larger than the target region so a regression
// can be measured and reported. Paint excludes caller setup and reporting.
uint8_t measurement_stack[32768] __attribute__((aligned(32)));
int __attribute__((naked,noinline)) run_case(unsigned which)
{
    __asm__ volatile(
        "push {r4,lr}\n"
        "mov r4,sp\n"
        "ldr sp,=measurement_stack+32768\n"
        "bl exercise\n"
        "mov sp,r4\n"
        "pop {r4,pc}\n");
}
#else
#define run_case exercise
#endif

static void emit(int fd,const void *data, size_t bytes)
{
    const uint8_t *p=data;
    while (bytes)
    {
        ssize_t n=write(fd,p,bytes);
        if (n<=0) _exit(225);
        bytes-=n;
        p+=n;
    }
}

#define REQUIRE(x) do { if (!(x)) return __LINE__; } while (0)

#endif
