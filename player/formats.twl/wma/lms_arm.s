/*
 * Windows Media Audio Lossless decoder
 * Copyright (c) 2007 Baptiste Coudurier, Benjamin Larsson, Ulion
 * Copyright (c) 2008 - 2011 Sascha Sommer, Benjamin Larsson
 * Copyright (c) 2011 Andreas Öman
 * Copyright (c) 2011 - 2012 Mashiat Sarker Shakkhar
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/* DSi music player, 2026-12-23: run_pairs() of lms.c and the stages for all
 * channels of wmalossless.c in ARMv5TE assembly. Both have the same results in
 * the same memory. */
    .arch armv5te
    .syntax unified
    .arm
    .text

@ lms_t
    .set COEF, 0
    .set HEAD, 4
    .set SCALE, 12
    .set UNIT, 16
    .set OLDER, 20
    .set TURN, 32

@ The stack. The first eight words are loaded together, the next three as well.
    .set S_OUT, 0           @ Residues, then head, coef, scale, unit
    .set S_OLDER, 20        @ Then sign, sum
    .set S_END, 32          @ Then coef, half
    .set S_FILTER, 44
    .set S_SIZE, 48

@ In the filter: r2 coefficients  r3 history  r12 first sum  lr second sum
@ r0 scratch  r8-r11 pairs of coefficients

@ Moves a pair of coefficients and sums it up. x: samples, before: the pair
@ before that, m: the moves.
    .macro  PAIR op, c, x, before, m, gain, extra=0
    \op     \c, \c, \m, lsl #\gain
    .if \extra                      @ The low half counts 8, the high one 2
    mov     r0, \m, lsl #16
    \op     \c, \c, r0, asr #14
    \op     \c, \c, r0, asr #15
    .endif
    smlabb  r12, \c, \x, r12
    smlabt  lr, \c, \before, lr
    add     r0, \c, #0x8000
    smlatt  r12, r0, \x, r12
    smlatb  lr, r0, \x, lr
    .endm

    .macro  EIGHT op, a=0, b=0, c=0, d=0, extra=0
    ldmia   r2, {r8-r11}
    ldmia   r3!, {r1, r4, r6, r7}
    PAIR    \op, r8, r1, r5, r4, \a, \extra
    PAIR    \op, r9, r6, r1, r7, \b
    ldmia   r3!, {r1, r4, r5, r7}
    PAIR    \op, r10, r1, r6, r4, \c
    PAIR    \op, r11, r5, r1, r7, \d
    stmia   r2!, {r8-r11}
    .endm

    .macro  ALL op, order
    .if \order == 16
    EIGHT   \op, 1, 0, 0, 0, 1
    .elseif \order == 32
    EIGHT   \op, 3, 1
    .else
    EIGHT   \op, 3, 3, 1, 1
    .endif
    .rept   \order / 8 - 1
    EIGHT   \op
    .endr
    .endm

@ void wma_lmsN(lms_t *f, int32_t *r, uint32_t count)
@ size: bytes in an array of the history
    .macro  LMS order, size
    .if \order == 16
    .set NEAR, 4
    .else
    .set NEAR, \order / 4 - 8
    .endif
    .global wma_lms\order
    .type wma_lms\order, %function
    .align 5
wma_lms\order:
    cmp     r2, #0
    bxeq    lr
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #S_SIZE
    add     r2, r1, r2, lsl #2
    str     r2, [sp, #S_END]
    str     r0, [sp, #S_FILTER]
    ldmia   r0, {r2, r3, r4, r5, r6, r7, r8, r9}
    str     r2, [sp, #S_END + 4]
    mov     r4, #1
    mov     r4, r4, lsl r5
    mov     r4, r4, lsr #1
    str     r4, [sp, #S_END + 8]
    mov     r4, r3                  @ In the order of the stack
    mov     r3, r2
    mov     r2, r4
    str     r1, [sp]
    str     r2, [sp, #4]
    str     r3, [sp, #8]
    str     r5, [sp, #12]
    str     r6, [sp, #16]
    str     r7, [sp, #20]
    str     r8, [sp, #24]
    str     r9, [sp, #28]
    ldr     r9, [r0, #TURN]
    ldr     r10, [r0, #TURN + 4]

@ Which array and which direction. r2 head  r9, r10 the last two residues
1:  cmp     r9, #0
    cmpne   r10, #0
    beq     5f
    teq     r9, r10
    mov     r3, r2
    addmi   r3, r2, #\size
2:  add     r0, sp, #S_END
    ldmia   r0, {r0, r2, r12}
    mov     r5, #0
    cmp     r9, #0
    mov     lr, r12
    blt     3f
    ALL     add, \order
    b       4f
3:  ALL     sub, \order

4:  ldmia   sp, {r1-r8}             @ out head coef scale unit older sign sum
    ldmia   r1, {r9, r10}
    adds    r12, r9, r12, asr r4    @ First sample
    mov     r0, r5
    rsbmi   r0, r5, #0
    moveq   r0, #0
    mov     r11, r12, lsl #16
    teq     r12, r11, asr #16
    bne     7f
14: str     r12, [r1]
    ldr     r3, [r3]
    cmp     r9, #0
    smlabt  r8, r7, r11, r8
    smlabt  lr, r3, r11, lr
    beq     6f
    ldr     r12, [r2, #4 * \size + NEAR]
    ldr     r3, [r2, #4 * \size + \order / 2 - 8]
    sub     r12, r8, r12
    add     r12, r12, r12, lsl #1
    rsb     r12, r3, r12, lsl #1
    ldr     r3, [r2, #4 * \size + \order * 4 - 8]
    add     r12, r12, r8, lsl #1
    sub     r12, r12, r3
    cmp     r9, #0
    addgt   lr, lr, r12
    sublt   lr, lr, r12
6:  adds    r12, r10, lr, asr r4    @ Second sample
    rsbmi   r5, r5, #0
    moveq   r5, #0
    mov     r3, r12, lsl #16
    str     r12, [r1, #4]
    teq     r12, r3, asr #16
    bne     8f
15: tst     r2, #\size - 8
    smlabt  lr, r0, r3, r8
    beq     9f
16: orr     r3, r11, r3, lsr #16
    add     r4, r7, r6, lsl #16
    add     r6, r0, r7, lsl #16
    add     r7, r4, r6
    sub     r11, r4, r6
    sub     r2, r2, #8
    stmia   r2, {r3, r7}
    add     r12, r2, #\size
    stmia   r12, {r3, r11}
    add     r12, r12, #\size
    stmia   r12, {r3, r4}
    add     r12, r12, #\size
    stmia   r12, {r3, r6}
    add     r12, r12, #\size
    stmia   r12, {r8, lr}
    add     r12, sp, #S_OLDER
    stmia   r12, {r0, r5, lr}
    ldr     r3, [sp, #S_END]
    add     r1, r1, #8
    stmia   sp, {r1, r2}
    cmp     r1, r3
    bne     1b

    ldr     r3, [sp, #S_FILTER]
    str     r2, [r3, #HEAD]
    add     r3, r3, #OLDER
    stmia   r3, {r0, r5, lr}
    str     r9, [r3, #TURN - OLDER]
    str     r10, [r3, #TURN - OLDER + 4]
    add     sp, sp, #S_SIZE
    ldmfd   sp!, {r4-r11, pc}

5:  cmp     r9, #0                  @ One of the residues is zero
    addne   r3, r2, #2 * \size
    bne     2b
    movs    r9, r10
    addne   r3, r2, #3 * \size
    bne     2b
    mov     r3, r2                  @ Both are: no moves
    ldr     r2, [sp, #S_END + 4]
    ldr     r12, [sp, #S_END + 8]
    mov     r1, #0
    mov     lr, r12
    mov     r10, #\order / 4
17: ldmia   r3!, {r4-r7}
    ldmia   r2!, {r8, r9}
    subs    r10, r10, #1
    smlabb  r12, r8, r4, r12
    smlabt  lr, r8, r1, lr
    add     r0, r8, #0x8000
    smlatt  r12, r0, r4, r12
    smlatb  lr, r0, r4, lr
    smlabb  r12, r9, r6, r12
    smlabt  lr, r9, r4, lr
    add     r0, r9, #0x8000
    smlatt  r12, r0, r6, r12
    smlatb  lr, r0, r6, lr
    mov     r1, r6
    bne     17b
    b       4b

7:  mov     r11, #0x7f000000        @ Clip the history to 16 bits
    orr     r11, r11, #0x00ff0000
    cmp     r12, #0
    movlt   r11, #0x80000000
    b       14b
8:  mov     r3, #0x7f000000
    orr     r3, r3, #0x00ff0000
    cmp     r12, #0
    movlt   r3, #0x80000000
    b       15b

9:  stmfd   sp!, {r0-r3, r5-r8, lr} @ Back to the end of the arrays
    add     r12, r2, #\size - 4 * \order
    mov     lr, #5
18: .rept   \order / 8
    ldmia   r2!, {r0, r1, r3-r8}
    stmia   r12!, {r0, r1, r3-r8}
    .endr
    add     r2, r2, #\size - 4 * \order
    add     r12, r12, #\size - 4 * \order
    subs    lr, lr, #1
    bne     18b
    ldmfd   sp!, {r0-r3, r5-r8, lr}
    add     r2, r2, #\size - 4 * \order
    b       16b
    .endm

    LMS     16, 256
    LMS     32, 512
    LMS     64, 512

@ void wma_lms_wideN(lms_t *f, int32_t *r, uint32_t count)
@ run_plain() for a scale of at least 1.
@ r0 residues  r1 samples  r2 signs  r3 coefficients  r12 sum  lr residue
    .set BASE, 44
    .set TOP, 48

    .macro  FOUR_WIDE op, first, a=0, b=0, c=0, d=0
    ldmia   r1!, {r4-r7}
    ldmia   r3, {r8-r11}
    .if \first
    mul     r12, r4, r8
    .else
    mla     r12, r4, r8, r12
    .endif
    mla     r12, r5, r9, r12
    mla     r12, r6, r10, r12
    mla     r12, r7, r11, r12
    ldmia   r2!, {r4-r7}
    \op     r8, r8, r4, lsl #\a
    \op     r9, r9, r5, lsl #\b
    \op     r10, r10, r6, lsl #\c
    \op     r11, r11, r7, lsl #\d
    stmia   r3!, {r8-r11}
    .endm

    .macro  ALL_WIDE op, order
    .if \order == 8
    FOUR_WIDE \op, 1, 1
    .elseif \order == 16
    FOUR_WIDE \op, 1, 3, 1
    .elseif \order == 32
    FOUR_WIDE \op, 1, 3, 3, 1, 1
    .else
    FOUR_WIDE \op, 1, 3, 3, 3, 3
    FOUR_WIDE \op, 0, 1, 1, 1, 1
    .endif
    .rept   \order / 4 - 1 - \order / 64
    FOUR_WIDE \op, 0
    .endr
    .endm

@ size: bytes in an array of the history
    .macro  WIDE order, size
    .global wma_lms_wide\order
    .type wma_lms_wide\order, %function
    .align 5
wma_lms_wide\order:
    cmp     r2, #0
    bxeq    lr
    stmfd   sp!, {r0, r4-r11, lr}
    ldr     r5, [r0, #SCALE]
    ldr     r6, [r0, #UNIT]
    ldr     r7, [r0, #TOP]
    add     r8, r1, r2, lsl #2      @ End
    stmfd   sp!, {r5-r8}
    ldmia   r0, {r3, r12}
    mov     r0, r1
    mov     r1, r12
    add     r2, r1, #\size
1:  ldr     lr, [r0]
    cmp     lr, #0
    beq     5f
    blt     2f
    ALL_WIDE add, \order
    b       3f
2:  ALL_WIDE sub, \order
3:  ldmia   sp, {r4-r7}             @ scale unit top end
    movs    r12, r12, asr r4        @ The carry rounds
    adcs    lr, lr, r12
    str     lr, [r0], #4
    rsbmi   r5, r5, #0
    moveq   r5, #0
    mvn     r8, r6
    cmp     lr, r6
    movgt   lr, r6
    cmp     lr, r8
    movlt   lr, r8
    sub     r1, r1, #\order * 4
    tst     r1, #\size - 4
    beq     7f
4:  str     lr, [r1, #-4]!
    str     r5, [r1, #\size]
    add     r2, r1, #\size
    sub     r3, r3, #\order * 4
    cmp     r0, r7
    bne     1b
    ldr     r0, [sp, #16]
    str     r1, [r0, #HEAD]
    add     sp, sp, #20
    ldmfd   sp!, {r4-r11, pc}

5:  mov     r2, #\order / 4         @ Nothing to learn
    mov     r12, #0
6:  ldmia   r1!, {r4-r7}
    ldmia   r3!, {r8-r11}
    subs    r2, r2, #1
    mla     r12, r4, r8, r12
    mla     r12, r5, r9, r12
    mla     r12, r6, r10, r12
    mla     r12, r7, r11, r12
    bne     6b
    b       3b

7:  mov     r2, r1                  @ Back to the end of the arrays
    add     r1, r1, #\size - 4 * \order
    .rept   \order / 4
    add     r4, r2, #\size
    ldmia   r4, {r4, r6, r8, r9}
    add     r10, r1, #\size
    stmia   r10, {r4, r6, r8, r9}
    ldmia   r2!, {r4, r6, r8, r9}
    stmia   r1!, {r4, r6, r8, r9}
    .endr
    sub     r1, r1, #4 * \order
    b       4b
    .endm

    WIDE    8, 256
    WIDE    16, 256
    WIDE    32, 256
    WIDE    64, 512

@ void wma_mc2(int32_t *l, int32_t *r, uint32_t n, int32_t state[9])
@ r3 what the left sample adds to the right one << 16 | scale
@ r4, r5 coefficients for the left channel  r6, r7 for the right one
@ r8, r9 last samples  r10, r11 their signs
    .macro  STEP side
    ldr     r2, [r0]
    smulbb  r12, r4, r8
    add     lr, r4, #0x8000
    smlatt  r12, lr, r8, r12
    smlabb  r12, r5, r9, r12
    add     lr, r5, #0x8000
    smlatt  r12, lr, r9, r12
    cmp     r2, #0
    addgt   r4, r4, r10
    addgt   r5, r5, r11
    sublt   r4, r4, r10
    sublt   r5, r5, r11
    movs    r12, r12, asr r3        @ The carry rounds
    adc     r2, r2, r12
    mov     r12, r3, asr #16
    ldr     lr, [r1]
    mul     r12, r2, r12
    cmp     lr, #0
    smlabb  r12, r6, r8, r12
    add     lr, r6, #0x8000
    smlatt  r12, lr, r8, r12
    smlabb  r12, r7, r9, r12
    add     lr, r7, #0x8000
    smlatt  r12, lr, r9, r12
    addgt   r6, r6, r10
    addgt   r7, r7, r11
    sublt   r6, r6, r10
    sublt   r7, r7, r11
    mov     r11, r10
    ldr     lr, [r1]
    mov     r10, r2, asr #31        @ Sign of the left sample
    cmp     r2, #0
    movgt   r10, #1
    movs    r12, r12, asr r3
    adc     r12, lr, r12
    cmp     lr, #0
    addgt   r3, r3, r10, lsl #16
    sublt   r3, r3, r10, lsl #16
    mov     r9, r8
    mov     r8, r2, lsl #16
    teq     r2, r8, asr #16
    bne     3f
4:  mov     lr, r12, lsl #16
    teq     r12, lr, asr #16
    bne     5f
6:  cmp     r12, #0
    orr     r8, lr, r8, lsr #16
    addgt   r10, r10, #0x10000
    sublt   r10, r10, #0x10000
    .if \side
    sub     r2, r2, r12, asr #1
    add     r12, r12, r2
    .endif
    str     r2, [r0], #4
    str     r12, [r1], #4
    .subsection 1
3:  mov     r8, #0x7f000000         @ Clip the history to 16 bits
    orr     r8, r8, #0x00ff0000
    cmp     r2, #0
    movlt   r8, #0x80000000
    b       4b
5:  mov     lr, #0x7f000000
    orr     lr, lr, #0x00ff0000
    cmp     r12, #0
    movlt   lr, #0x80000000
    b       6b
    .previous
    .endm

    .macro  STEREO name, side
    .global \name
    .type \name, %function
    .align 5
\name:
    add     r2, r0, r2, lsl #2
    stmfd   sp!, {r2-r11, lr}
    ldmia   r3, {r3-r11}
1:  STEP    \side
    STEP    \side
    ldr     r12, [sp]
    cmp     r0, r12
    bne     1b
    ldr     r12, [sp, #4]
    stmia   r12, {r3-r11}
    add     sp, sp, #8
    ldmfd   sp!, {r4-r11, pc}
    .endm

    STEREO  wma_mc2, 0
    STEREO  wma_mc2_side, 1

@ void wma_ac1(int32_t *r, uint32_t n, int32_t coef, uint32_t shift)
@ Adds a share of the sample before. n is a multiple of 4.
    .global wma_ac1
    .type wma_ac1, %function
    .align 5
wma_ac1:
    stmfd   sp!, {r4-r7, lr}
    ldr     r12, [r0, #-4]
1:  ldmia   r0, {r4-r7}
    mul     lr, r12, r2
    add     r4, r4, lr, asr r3
    mul     lr, r4, r2
    add     r5, r5, lr, asr r3
    mul     lr, r5, r2
    add     r6, r6, lr, asr r3
    mul     lr, r6, r2
    add     r7, r7, lr, asr r3
    subs    r1, r1, #4
    mov     r12, r7
    stmia   r0!, {r4-r7}
    bne     1b
    ldmfd   sp!, {r4-r7, pc}

@ void wma_mc2_wide(int32_t *l, int32_t *r, uint32_t n, int32_t state[17])
@ r2 state: r3 as above, the last samples (left, right, twice), coefficients of
@ the left channel, signs, coefficients of the right one.
    .set M_X, 4
    .set M_LEFT, 20
    .set M_SIGNS, 36
    .set M_RIGHT, 52

    .macro  MOVE
    addgt   r8, r8, r4
    addgt   r9, r9, r5
    addgt   r10, r10, r6
    addgt   r11, r11, r7
    sublt   r8, r8, r4
    sublt   r9, r9, r5
    sublt   r10, r10, r6
    sublt   r11, r11, r7
    .endm

    .global wma_mc2_wide
    .type wma_mc2_wide, %function
    .align 5
wma_mc2_wide:
    add     r2, r0, r2, lsl #2
    stmfd   sp!, {r2, r4-r11, lr}
    mov     r2, r3
    ldr     r3, [r2]
1:  ldr     lr, [r0]
    add     r12, r2, #M_X
    ldmia   r12, {r4-r11}           @ Samples and left coefficients
    mul     r12, r4, r8
    mla     r12, r5, r9, r12
    mla     r12, r6, r10, r12
    mla     r12, r7, r11, r12
    add     r4, r2, #M_SIGNS
    ldmia   r4, {r4-r7}
    cmp     lr, #0
    MOVE
    movs    r12, r12, asr r3        @ The carry rounds
    adc     lr, lr, r12
    add     r12, r2, #M_LEFT
    stmia   r12, {r8-r11}
    str     lr, [r0], #4
    add     r12, r2, #M_X
    ldmia   r12, {r4-r7}
    add     r12, r2, #M_RIGHT
    ldmia   r12, {r8-r11}
    mov     r12, r3, asr #16
    mul     r12, lr, r12
    mla     r12, r4, r8, r12
    mla     r12, r5, r9, r12
    mla     r12, r6, r10, r12
    mla     r12, r7, r11, r12
    mov     r6, r4                  @ The new second pair of samples
    mov     r7, r5
    mov     r4, lr
    ldr     lr, [r1]
    movs    r12, r12, asr r3
    adc     r5, lr, r12
    str     r5, [r1], #4
    str     lr, [sp, #-4]!          @ Residue of the right channel
    mvn     r12, #0xff000000        @ Clip to 24 bits
    mov     r12, r12, lsr #1
    mvn     lr, r12
    cmp     r4, r12
    movgt   r4, r12
    cmp     r4, lr
    movlt   r4, lr
    cmp     r5, r12
    movgt   r5, r12
    cmp     r5, lr
    movlt   r5, lr
    add     r12, r2, #M_X
    stmia   r12, {r4-r7}
    mov     r12, r4, asr #31        @ Signs of the new samples
    cmp     r4, #0
    movgt   r12, #1
    mov     lr, r5, asr #31
    cmp     r5, #0
    movgt   lr, #1
    add     r4, r2, #M_SIGNS
    ldmia   r4, {r4-r7}
    stmfd   sp!, {r12, lr}
    ldr     lr, [sp, #8]
    cmp     lr, #0
    addgt   r3, r3, r12, lsl #16
    sublt   r3, r3, r12, lsl #16
    MOVE
    add     r12, r2, #M_RIGHT
    stmia   r12, {r8-r11}
    mov     r6, r4
    mov     r7, r5
    ldmfd   sp!, {r4, r5, r8}
    add     r12, r2, #M_SIGNS
    stmia   r12, {r4-r7}
    ldr     r12, [sp]
    cmp     r0, r12
    bne     1b
    str     r3, [r2]
    add     sp, sp, #4
    ldmfd   sp!, {r4-r11, pc}
