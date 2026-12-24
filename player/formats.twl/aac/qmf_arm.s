@ The filter banks of qmf.c for the ARM9. tests/formats/aac_arm.c compares both.
#include "qmf.h"

    .syntax unified
    .arm
    .arch armv5te
    .text

#define ROW (8 * QMF_WIDTH)
#define FOLD 1280
#define ENTER (FOLD + 768)
#define TURNS (ENTER + 340)
#define LEAVE (TURNS + 256)
#define PASS4 (LEAVE + 128)
#define PASS16 (PASS4 + 48)
#define PASS8 (PASS16 + 192)

@ (re + i im) times the factors w. The result is in t and im. re and u are free afterwards.
.macro TURN re, im, w, t, u
    smulwt  \t, \im, \w
    smulwb  \u, \re, \w
    smulwt  \re, \re, \w
    sub     \t, \u, \t
    smlawb  \im, \im, \w, \re
.endm

@ r0: values, r1: factors, r2: count of steps
.macro PASS q
1:  ldr     r3, [r0, #8 * \q]
    ldr     r4, [r0, #8 * \q + 4]
    ldr     lr, [r1], #4
    ldr     r5, [r0, #16 * \q]
    ldr     r6, [r0, #16 * \q + 4]
    TURN    r3, r4, lr, r7, r8
    ldr     lr, [r1], #4
    ldr     r9, [r0, #24 * \q]
    ldr     r10, [r0, #24 * \q + 4]
    TURN    r5, r6, lr, r3, r8
    ldr     lr, [r1], #4
    ldr     r11, [r0]
    ldr     r12, [r0, #4]
    TURN    r9, r10, lr, r5, r8
    sub     r11, r11, r7, lsl #1
    add     r7, r11, r7, lsl #2
    sub     r12, r12, r4, lsl #1
    add     r4, r12, r4, lsl #2
    add     r3, r3, r5
    sub     r5, r3, r5, lsl #1
    add     r6, r6, r10
    sub     r10, r6, r10, lsl #1
    sub     r8, r11, r3, lsl #1
    sub     r9, r12, r6, lsl #1
    add     r11, r11, r3, lsl #1
    add     r12, r12, r6, lsl #1
    add     r3, r7, r10, lsl #1
    sub     r6, r4, r5, lsl #1
    sub     r7, r7, r10, lsl #1
    add     r4, r4, r5, lsl #1
    str     r11, [r0, #16 * \q]
    str     r12, [r0, #16 * \q + 4]
    str     r3, [r0, #8 * \q]
    str     r6, [r0, #8 * \q + 4]
    str     r7, [r0, #24 * \q]
    str     r4, [r0, #24 * \q + 4]
    stmia   r0!, {r8, r9}
    subs    r2, r2, #1
    bne     1b
.endm

@ Four values from r0 + offset: sums without rotations in r3 r12, r8 r9, r4 r5, r6 r7
.macro FOUR offset
    ldr     r4, [r0, #\offset]
    ldr     r5, [r0, #\offset + 4]
    ldr     r6, [r0, #\offset + 128]
    ldr     r7, [r0, #\offset + 132]
    ldr     r8, [r0, #\offset + 64]
    ldr     r9, [r0, #\offset + 68]
    ldr     r10, [r0, #\offset + 192]
    ldr     r11, [r0, #\offset + 196]
    add     r4, r4, r6
    sub     r6, r4, r6, lsl #1
    add     r5, r5, r7
    sub     r7, r5, r7, lsl #1
    add     r8, r8, r10
    sub     r10, r8, r10, lsl #1
    add     r9, r9, r11
    sub     r11, r9, r11, lsl #1
    add     r3, r4, r8
    add     r12, r5, r9
    sub     r4, r4, r8
    sub     r5, r5, r9
    sub     r8, r6, r11
    add     r9, r7, r10
    add     r6, r6, r11
    sub     r7, r7, r10
.endm

@ void qmf_analyse(const qmf_t *q, const int32_t *t, cpx_t *w)
    .global qmf_analyse
    .type qmf_analyse, %function
qmf_analyse:
    push    {r0, r2, r4-r11, lr}
    sub     sp, sp, #516
    add     r0, r0, #FOLD
    add     r1, r1, #4 * (QMF_PAST + 31 - 288)
    add     r1, r1, #4 * 288
    add     r2, sp, #256
    mov     r12, #32
2:  ldmia   r0!, {r3-r7, lr}
    ldr     r10, [r1]
    ldr     r11, [r1, #-128]
    smulwb  r8, r10, r3
    ldr     r10, [r1, #-256]
    smulwt  r9, r11, r3
    ldr     r11, [r1, #-384]
    smlawb  r8, r10, r4, r8
    ldr     r10, [r1, #-512]
    smlawt  r9, r11, r4, r9
    ldr     r11, [r1, #-640]
    smlawb  r8, r10, r5, r8
    ldr     r10, [r1, #-768]
    smlawt  r9, r11, r5, r9
    ldr     r11, [r1, #-896]
    smlawb  r8, r10, r6, r8
    ldr     r10, [r1, #-1024]
    smlawt  r9, r11, r6, r9
    ldr     r11, [r1, #-1152]
    smlawb  r8, r10, r7, r8
    sub     r1, r1, #4
    smlawt  r9, r11, r7, r9
    smulwb  r11, r8, lr
    smulwt  r10, r9, lr
    smulwt  r8, r8, lr
    sub     r10, r11, r10
    smlawb  r11, r9, lr, r8
    subs    r12, r12, #1
    stmia   r2!, {r10, r11}
    bne     2b

    add     r0, sp, #256
    mov     r2, sp
    ldr     r1, =0x10f81000             @ Steps to the next start, in reversed order of bits
    ldr     lr, =0x5a82                 @ sqrt(1/2)
3:  FOUR    0
    str     r3, [r2]
    str     r12, [r2, #4]
    str     r8, [r2, #8]
    str     r9, [r2, #12]
    str     r4, [r2, #16]
    str     r5, [r2, #20]
    str     r6, [r2, #24]
    str     r7, [r2, #28]
    FOUR    32
    ldmia   r2, {r10, r11}
    add     r10, r10, r3
    sub     r3, r10, r3, lsl #1
    add     r11, r11, r12
    sub     r12, r11, r12, lsl #1
    str     r3, [r2, #32]
    str     r12, [r2, #36]
    stmia   r2!, {r10, r11}
    sub     r3, r8, r9
    add     r9, r8, r9
    smulwb  r3, r3, lr
    ldmia   r2, {r10, r11}
    smulwb  r9, r9, lr
    add     r10, r10, r3, lsl #1
    sub     r3, r10, r3, lsl #2
    add     r11, r11, r9, lsl #1
    sub     r9, r11, r9, lsl #2
    str     r3, [r2, #32]
    str     r9, [r2, #36]
    stmia   r2!, {r10, r11}
    ldmia   r2, {r10, r11}
    add     r3, r6, r7
    sub     r7, r6, r7
    sub     r10, r10, r5
    add     r5, r10, r5, lsl #1
    add     r11, r11, r4
    sub     r4, r11, r4, lsl #1
    str     r5, [r2, #32]
    str     r4, [r2, #36]
    stmia   r2!, {r10, r11}
    smulwb  r3, r3, lr
    ldmia   r2, {r10, r11}
    smulwb  r7, r7, lr
    sub     r10, r10, r3, lsl #1
    add     r3, r10, r3, lsl #2
    add     r11, r11, r7, lsl #1
    sub     r7, r11, r7, lsl #2
    str     r3, [r2, #32]
    str     r7, [r2, #36]
    stmia   r2, {r10, r11}
    add     r2, r2, #40
    cmp     r1, #0
    add     r0, r0, r1, asr #24
    mov     r1, r1, lsl #8
    bne     3b

    mov     r0, sp
    ldr     r1, [sp, #516]
    add     r1, r1, #PASS8 & 0xff00
    add     r1, r1, #PASS8 & 0xff
    mov     r2, #8
    PASS    8

    ldr     r1, [sp, #516]
    ldr     r2, [sp, #520]
    mov     r0, sp
    add     r3, sp, #256
    add     r1, r1, #LEAVE & 0xff00
    add     r1, r1, #LEAVE & 0xff
    add     r12, r1, #128
    mov     lr, #16
4:  ldmia   r0!, {r4, r5}
    ldr     r6, [r1], #4
    ldmdb   r3!, {r7, r8}
    smulwt  r10, r5, r6
    smulwb  r11, r4, r6
    smulwt  r4, r4, r6
    sub     r10, r11, r10
    smlawb  r11, r5, r6, r4
    ldr     r9, [r12, #-4]!
    mov     r10, r10, asr #2
    mov     r11, r11, asr #2
    smulwt  r4, r8, r9
    smulwb  r5, r7, r9
    smulwt  r7, r7, r9
    sub     r5, r5, r4
    smlawb  r4, r8, r9, r7
    mov     r5, r5, asr #2
    subs    lr, lr, #1
    mov     r4, r4, asr #2
    stmia   r2!, {r10, r11}
    stmia   r2!, {r4, r5}
    bne     4b
    add     sp, sp, #524
    pop     {r4-r11, pc}
    .ltorg

@ void qmf_transform(const qmf_t *q, const cpx_t *bands, cpx_t *row)
    .global qmf_transform
    .type qmf_transform, %function
qmf_transform:
    push    {r0, r2, r4-r11, lr}
    sub     sp, sp, #516
    add     r0, r0, #ENTER
    mov     r2, sp
    ldr     r3, [r0], #4
5:  add     r12, r1, r3
    rsb     r3, r3, #504
    add     r3, r1, r3
    ldmia   r12, {r4, r5}
    ldr     r6, [r12, #256]
    ldr     r7, [r12, #260]
    ldmia   r3, {r8, r9}
    ldr     r10, [r3, #-256]
    ldr     r11, [r3, #-252]
    ldr     lr, [r0], #4
    TURN    r4, r5, lr, r3, r12
    ldr     lr, [r0], #4
    TURN    r9, r8, lr, r4, r12         @ Real and imaginary part change places
    ldr     lr, [r0], #4
    TURN    r6, r7, lr, r9, r12
    ldr     lr, [r0], #4
    TURN    r11, r10, lr, r6, r12
    sub     r3, r3, r8
    add     r8, r3, r8, lsl #1
    add     r5, r5, r4
    sub     r4, r5, r4, lsl #1
    sub     r9, r9, r10
    add     r10, r9, r10, lsl #1
    add     r7, r7, r6
    sub     r6, r7, r6, lsl #1
    add     r11, r3, r9
    add     r12, r5, r7
    sub     r3, r3, r9
    sub     r5, r5, r7
    sub     r9, r8, r6
    add     r7, r4, r10
    add     r8, r8, r6
    sub     r4, r4, r10
    str     r9, [r2, #8]
    str     r7, [r2, #12]
    str     r3, [r2, #16]
    str     r5, [r2, #20]
    str     r8, [r2, #24]
    str     r4, [r2, #28]
    ldr     r3, [r0], #4
    stmia   r2, {r11, r12}
    add     r2, r2, #32
    cmn     r3, #1
    bne     5b

    mov     r0, sp
    mov     r12, #4
    str     r12, [sp, #512]
6:  ldr     r1, [sp, #516]
    mov     r2, #4
    add     r1, r1, #PASS4 & 0xff00
    add     r1, r1, #PASS4 & 0xff
    PASS    4
    ldr     r12, [sp, #512]
    add     r0, r0, #96
    subs    r12, r12, #1
    str     r12, [sp, #512]
    bne     6b
    mov     r0, sp
    mov     r2, #16                     @ r1 goes on to the factors of this pass
    PASS    16

    ldr     r1, [sp, #516]
    ldr     r2, [sp, #520]
    mov     r0, sp
    add     r1, r1, #TURNS & 0xff00
    add     r1, r1, #TURNS & 0xff
    mov     lr, #32
7:  ldmia   r0!, {r4-r7}
    ldmia   r1!, {r8, r9}
    smulwb  r12, r4, r8
    smulwt  r3, r5, r8
    smulwt  r4, r4, r8
    sub     r3, r3, r12
    smlawb  r4, r5, r8, r4
    smulwt  r5, r7, r9
    smulwb  r12, r6, r9
    smulwt  r6, r6, r9
    sub     r5, r5, r12
    smlawb  r6, r7, r9, r6
    subs    lr, lr, #1
    stmia   r2!, {r3-r6}
    bne     7b
    add     sp, sp, #524
    pop     {r4-r11, pc}

@ void qmf_window(const qmf_t *q, const cpx_t *row, unsigned count, int32_t *out, unsigned stride)
@ All rows for one factor after the other: loads the factors once and stays in the cache.
    .global qmf_window
    .type qmf_window, %function
qmf_window:
    push    {r4-r11, lr}
    ldr     lr, [sp, #36]
    add     r1, r1, #5 * ROW
    mov     r12, #64
    mov     lr, lr, lsl #2
    push    {r1, r2, r3, r12, lr}
8:  ldmia   sp, {r1, r2, r3}
    ldmia   r0!, {r4-r8}
    ldr     lr, [sp, #16]
    mov     lr, lr, lsl #6
9:  ldr     r10, [r1, #4 * ROW]
    ldr     r11, [r1, #3 * ROW + 4]
    smulwb  r9, r10, r4
    ldr     r10, [r1, #2 * ROW]
    smlawt  r9, r11, r4, r9
    ldr     r11, [r1, #ROW + 4]
    smlawb  r9, r10, r5, r9
    ldr     r10, [r1]
    smlawt  r9, r11, r5, r9
    ldr     r11, [r1, #4 - ROW]
    smlawb  r9, r10, r6, r9
    ldr     r10, [r1, #-2 * ROW]
    smlawt  r9, r11, r6, r9
    ldr     r11, [r1, #4 - 3 * ROW]
    smlawb  r9, r10, r7, r9
    ldr     r10, [r1, #-4 * ROW]
    smlawt  r9, r11, r7, r9
    ldr     r11, [r1, #4 - 5 * ROW]
    smlawb  r9, r10, r8, r9
    add     r1, r1, #ROW
    smlawt  r9, r11, r8, r9
    mov     r12, r9, lsl #8
    teq     r9, r12, asr #8
    mvnne   r12, #0x80000000
    eorne   r12, r12, r9, asr #31
    subs    r2, r2, #1
    str     r12, [r3], lr
    bne     9b
    ldmia   sp, {r1, r2, r3, r12, lr}
    add     r1, r1, #8
    add     r3, r3, lr
    subs    r12, r12, #1
    stmia   sp, {r1, r2, r3, r12}
    bne     8b
    add     sp, sp, #20
    pop     {r4-r11, pc}
