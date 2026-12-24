@ TTA hot loops for ARMv5TE. tta.c has the same functions in C.
#include "tta.h"

    .arch armv5te
    .syntax unified
    .arm
    .text

@ int tta_rice(tta_bits_t *bits, tta_rice_t *rice, unsigned channels, int32_t *out, int count)
@ r0 lo  r1 hi  r2 more  r3 input  r4 coder state  r5 out  r6 out end
@ r7 k0  r8 k1  r9 sum0  r10 sum1  r11, r12, lr scratch
@ Stack: +0 bits, +4 input stop, +8 first state, +12 last state's end, +16 out start
    .global tta_rice
    .type tta_rice, %function
    .align 5
tta_rice:
    stmfd   sp!, {r4-r11, lr}
    ldr     r12, [sp, #36]          @ count
    ldr     lr, [r0, #16]           @ stop
    sub     sp, sp, #20
    add     r2, r1, r2, lsl #4
    stmia   sp, {r0, lr}
    str     r1, [sp, #8]
    str     r2, [sp, #12]
    str     r3, [sp, #16]
    mov     r5, r3
    add     r6, r3, r12, lsl #2
    mov     r4, r1
    ldmia   r0, {r0-r3}
    b       .Lrice_next

    .align 5
.Lrice:
    ldmia   r4, {r7-r10}
    ands    r12, r0, #1
    mvn     lr, #0
    bne     .Lrice_high
    @ 0, then k0 bits
    add     r11, r7, #1
    mov     r12, r0, lsr #1
    bic     r12, r12, lr, lsl r7
    subs    r2, r2, r11
    bmi     .Lrice_fill0
    rsb     lr, r11, #32
    mov     r0, r0, lsr r11
    orr     r0, r0, r1, lsl lr
    mov     r1, r1, lsr r11
.Lrice_low:
    sub     r9, r9, r9, lsr #4
    mov     lr, #16
    add     r9, r9, r12
    mov     lr, lr, lsl r7
    cmp     r9, lr
    blo     .Lrice_less0
    cmp     r9, lr, lsl #1
    addhi   r7, r7, #1
.Lrice_store:
    movs    r12, r12, lsr #1
    ldr     r11, [sp, #12]
    adc     r12, r12, #0            @ odd: positive
    rsbcc   r12, r12, #0
    stmia   r4!, {r7-r10}
    cmp     r4, r11
    ldrhs   r4, [sp, #8]
    str     r12, [r5], #4
.Lrice_next:
    cmp     r5, r6
    blo     .Lrice
.Lrice_done:
    ldr     r12, [sp]
    ldr     r11, [sp, #16]
    stmia   r12, {r0-r3}
    sub     r0, r5, r11
    mov     r0, r0, lsr #2
    add     sp, sp, #20
    ldmfd   sp!, {r4-r11, pc}

.Lrice_less0:
    cmp     r7, #0
    subne   r7, r7, #1
    b       .Lrice_store

.Lrice_high:
    @ One or more ones, a 0, then k1 bits
    add     r11, r0, #1
    bics    r11, r11, r0            @ the lowest zero bit
    beq     .Lrice_done             @ 32 ones or more
    clz     r11, r11
    rsb     r11, r11, #32           @ ones + 1
    mov     r12, r0, lsr r11
    bic     r12, r12, lr, lsl r8
    sub     lr, r11, #2
    add     r12, r12, lr, lsl r8
    add     r11, r11, r8            @ bits of this value
    cmp     r11, #32
    bhi     .Lrice_done
    subs    r2, r2, r11
    bmi     .Lrice_fill1
    rsb     lr, r11, #32
    mov     r0, r0, lsr r11
    orr     r0, r0, r1, lsl lr
    mov     r1, r1, lsr r11
.Lrice_sum1:
    sub     r10, r10, r10, lsr #4
    mov     lr, #1
    add     r10, r10, r12
    add     r12, r12, lr, lsl r7
    mov     lr, #16
    mov     lr, lr, lsl r8
    cmp     r10, lr
    blo     .Lrice_less1
    cmp     r10, lr, lsl #1
    addhi   r8, r8, #1
    b       .Lrice_low
.Lrice_less1:
    cmp     r8, #0
    subne   r8, r8, #1
    b       .Lrice_low

@ Take r11 bits, more than hi holds. r2 is already negative
    .macro  FILL back
    ldr     lr, [sp, #4]
    cmp     r3, lr
    addhs   r2, r2, r11
    bhs     .Lrice_done
    rsb     lr, r11, #32
    mov     r0, r0, lsr r11
    orr     r0, r0, r1, lsl lr
    ldr     r1, [r3], #4
    add     lr, r2, #32
    rsb     r2, r2, #0
    orr     r0, r0, r1, lsl lr
    mov     r1, r1, lsr r2
    mov     r2, lr
    b       \back
    .endm
.Lrice_fill0:
    FILL    .Lrice_low
.Lrice_fill1:
    FILL    .Lrice_sum1
    .size tta_rice, .-tta_rice

@ void tta_filterN(tta_filter_t *f, int32_t *x, int count, int step)
@ r0-r7 weights  r8 signs of the weight steps  r9 delay line  r10 x
@ r11 sum  r12, lr scratch. Stack: +0 end of the line, +4 filter
    .macro  SAMPLES shift, step
1:
    ldmia   r9!, {r12, lr}
    mov     r8, r8, lsr #27
    mla     r11, r0, r12, r11
    mla     r11, r1, lr, r11
    ldmia   r9!, {r12, lr}
    mla     r11, r2, r12, r11
    mla     r11, r3, lr, r11
    ldmia   r9!, {r12, lr}
    cmp     r12, #0x80000000        @ carry: negative
    adc     r8, r8, r8
    mla     r11, r4, r12, r11
    cmp     lr, #0x80000000
    adc     r8, r8, r8
    mla     r11, r5, lr, r11
    ldmia   r9!, {r12, lr}
    cmp     r12, #0x80000000
    adc     r8, r8, r8
    mla     r11, r6, r12, r11
    cmp     lr, #0x80000000
    adc     r8, r8, r8
    ldr     r12, [r10]              @ residual
    mla     r11, r7, lr, r11
    mov     r8, r8, lsl #24         @ steps for this sample, tap 0 at the top
    cmp     r12, #0
    beq     2f
    eor     r8, r8, r12, asr #31
    add     r11, r12, r11, asr #\shift
    movs    r12, r8, lsl #1
    addcc   r0, r0, #1
    subcs   r0, r0, #1
    addpl   r1, r1, #1
    submi   r1, r1, #1
    movs    r12, r8, lsl #3
    addcc   r2, r2, #1
    subcs   r2, r2, #1
    addpl   r3, r3, #1
    submi   r3, r3, #1
    movs    r12, r8, lsl #5
    addcc   r4, r4, #1
    subcs   r4, r4, #1
    addpl   r5, r5, #2
    submi   r5, r5, #2
    movs    r12, r8, lsl #7
    addcc   r6, r6, #2
    subcs   r6, r6, #2
    addpl   r7, r7, #4
    submi   r7, r7, #4
    tst     r8, #1
    mvnne   r8, r8
3:
    str     r11, [r10], #\step
    sub     lr, r11, lr
    str     r11, [r9]
    ldr     r12, [r9, #-8]
    str     lr, [r9, #-4]
    sub     lr, lr, r12
    ldr     r12, [r9, #-12]
    str     lr, [r9, #-8]
    sub     lr, lr, r12
    str     lr, [r9, #-12]
    ldr     r12, [sp]
    sub     r9, r9, #28
    mov     r11, #1 << (\shift - 1)
    cmp     r9, r12
    blo     1b
    b       .Lfilter_done
2:
    mov     r11, r11, asr #\shift
    b       3b
    .endm

    .macro  FILTER name, shift
    .global \name
    .type \name, %function
    .align 5
\name:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    add     r9, r0, #36
    add     r12, r9, r2, lsl #2
    str     r12, [sp]
    str     r0, [sp, #4]
    mov     r10, r1
    cmp     r3, #8
    ldmia   r0, {r0-r8}
    mov     r11, #1 << (\shift - 1)
    beq     4f
    SAMPLES \shift, 4
    .align 5
4:
    SAMPLES \shift, 8
    .size \name, .-\name
    .endm

    FILTER  tta_filter9, 9
    FILTER  tta_filter10, 10

.Lfilter_done:
    ldr     r12, [sp, #4]
    stmia   r12, {r0-r8}
    add     r12, r12, #36
    ldmia   r9, {r0-r7}
    stmia   r12, {r0-r7}
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}
    .section .note.GNU-stack,"",%progbits
