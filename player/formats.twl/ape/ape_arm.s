@ Monkey's Audio hot loops for ARMv5TE. ape.c has the same in C.
#include "ape.h"

    .arch armv5te
    .syntax unified
    .arm
    .text

@ --- Range decoder ------------------------------------------------------------
@
@ int ape_values(ape_range_t *r, uint32_t *sum, int32_t *out0, int32_t *out1, int n)
@ r0 input  r1 table 2^32 / i, rounded up  r2 low  r3 range  r4 state of out0
@ r5 of out1  r6 out0  r7 out1 - out0  r8 end of out0  r9-r12, lr scratch

    .equ    V_R, 0
    .equ    V_SUM, 4
    .equ    V_START, 8
    .equ    V_STOP, 12
    .equ    V_KEEP, 16
    .equ    V_END, 20
    .equ    V_BITS, 24
    .equ    V_RETURN, 28
    .equ    V_SIZE, 36

    .macro  NORMALIZE
    cmp     r3, #0x800000
1:  ldrbls  r10, [r0], #1
    movls   r3, r3, lsl #8
    orrls   r2, r10, r2, lsl #8
    cmpls   r3, #0x800000
    bls     1b
    .endm

    @ Tries two symbols. Their widths are in r12, negative. low is what was left
    @ before them, a and b what is left after each.
    .macro  SYMBOLS low, a, b, even, odd
    smlabb  \a, r10, r12, \low
    smlabt  \b, r10, r12, \a
    cmp     \a, #0
    blt     \even
    cmp     \b, #0
    blt     \odd
    .endm

    @ One value to r10, \sum: its coder state
    .macro  VALUE sum number
    NORMALIZE
    cmp     r3, #0                  @ range / 65536 = 32768
    bmi     .Lv_slow\@
    movs    lr, \sum, lsr #5        @ the expected size
    ldr     r12, .Lwidths
    mov     r10, r3, lsr #16
    moveq   lr, #1
    SYMBOLS r2, r11, r9, .Lv_0\@, .Lv_1\@
    ldr     r12, .Lwidths + 4
    SYMBOLS r9, r2, r11, .Lv_2\@, .Lv_3\@
    ldr     r12, .Lwidths + 8
    SYMBOLS r11, r9, r2, .Lv_4\@, .Lv_5\@
    ldr     r12, .Lwidths + 12
    SYMBOLS r2, r11, r9, .Lv_6\@, .Lv_7\@
    @ A rare one. Back to the start for the careful path.
    ldr     r12, .Lwidths + 16
    mla     r2, r10, r12, r9
.Lv_slow\@:
    ldr     r12, [sp, #V_R]
    ldr     lr, [sp, #V_SUM]
    str     r0, [r12]
    str     r2, [r12, #8]
    str     r3, [r12, #12]
    str     \sum, [lr, #4 * \number]
    mov     r0, r12
    add     r1, lr, #4 * \number
    bl      ape_value
    ldr     r12, [sp, #V_R]
    ldr     lr, [sp, #V_SUM]
    mov     r10, r0
    ldr     r0, [r12]
    ldr     r2, [r12, #8]
    ldr     r3, [r12, #12]
    ldr     r1, [r12, #16]
    ldr     \sum, [lr, #4 * \number]
    cmp     r3, #0
    beq     .Lv_done
    b       .Lv_have\@

    @ range = what the symbol took, low = the rest before it, r12 = symbol * size
.Lv_1\@:
    sub     r3, r11, r9
    mov     r2, r11
    mov     r12, lr
    b       .Lv_base\@
.Lv_2\@:
    sub     r3, r9, r2
    mov     r2, r9
    mov     r12, lr, lsl #1
    b       .Lv_base\@
.Lv_3\@:
    sub     r3, r2, r11
    add     r12, lr, lr, lsl #1
    b       .Lv_base\@
.Lv_4\@:
    sub     r3, r11, r9
    mov     r2, r11
    mov     r12, lr, lsl #2
    b       .Lv_base\@
.Lv_5\@:
    sub     r3, r9, r2
    mov     r2, r9
    add     r12, lr, lr, lsl #2
    b       .Lv_base\@
.Lv_6\@:
    sub     r3, r2, r11
    add     r12, lr, lr, lsl #1
    mov     r12, r12, lsl #1
    b       .Lv_base\@
.Lv_7\@:
    sub     r3, r11, r9
    mov     r2, r11
    rsb     r12, lr, lr, lsl #3
    b       .Lv_base\@
.Lv_0\@:
    sub     r3, r2, r11
    mov     r12, #0

.Lv_base\@:
    NORMALIZE
    sub     r11, lr, #2
    cmp     r11, #508
    bhs     .Lv_other\@
    ldr     r11, [r1, lr, lsl #2]
    umull   r10, r11, r3, r11       @ range / size, at most 1 too large
    mul     r10, r11, lr
    subs    r10, r3, r10
    submi   r11, r11, #1
    mov     r3, r11
    clz     r9, r3
    rsb     r9, r9, #23
    mov     r11, r3, lsr r9         @ 256..511
    ldr     r11, [r1, r11, lsl #2]
    umull   r10, r11, r2, r11       @ low / range, at most 3 too large
    mov     r11, r11, lsr r9
    mul     r10, r11, r3
    subs    r2, r2, r10
2:  submi   r11, r11, #1
    addsmi  r2, r2, r3
    submi   r11, r11, #1
    addsmi  r2, r2, r3
    bmi     2b
.Lv_all\@:
    add     r11, r11, r12
    add     lr, \sum, #16
    movs    r12, r11, lsr #1
    adc     r10, r12, #0            @ its magnitude, odd ones are positive
    sub     \sum, \sum, lr, lsr #5
    add     \sum, \sum, r10
    rsbcc   r10, r10, #0
    b       .Lv_have\@

.Lv_other\@:
    mov     r9, lr
    cmp     lr, #1
    moveq   r11, #0                 @ size 1: nothing further is stored
    blne    .Lv_large
    b       .Lv_all\@
.Lv_have\@:
    .endm

    .align  3
.Lwidths:
    .hword  -19578, -16582, -12257, -7906, -4576, -2366, -1170, -536
    .word   64971

    @ The same for a size from 510 on, in r9. Result in r11. The quotients are
    @ guessed from 8 bits, never too large, and again from the remainder.
    .align 5
.Lv_large:
    str     r12, [sp, #V_KEEP]
    str     lr, [sp, #V_RETURN]
    mov     r10, #0
    cmp     r9, #0x10000
    bhs     .Lv_huge
.Lv_divide:
    str     r10, [sp, #V_BITS]
    clz     lr, r9
    rsb     lr, lr, #23
    mov     r8, r9, lsr lr
    add     r8, r8, #1
    ldr     r8, [r1, r8, lsl #2]
    umull   r11, r10, r3, r8
    mov     r12, r10, lsr lr
    mul     r11, r12, r9
    sub     r3, r3, r11
    umull   r11, r10, r3, r8
    mov     r10, r10, lsr lr
    mul     r11, r10, r9
    add     r12, r12, r10
    sub     r3, r3, r11
    umull   r11, r10, r3, r8
    mov     r10, r10, lsr lr
    mul     r11, r10, r9
    add     r12, r12, r10
    sub     r3, r3, r11
    cmp     r3, r9
    addhs   r12, r12, #1
    mov     r3, r12                 @ range / size, at least 128
    cmp     r3, #512
    blo     .Lv_short
    clz     lr, r3
    rsb     lr, lr, #23
    mov     r8, r3, lsr lr
    add     r8, r8, #1
    ldr     r8, [r1, r8, lsl #2]
    umull   r10, r11, r2, r8
    mov     r11, r11, lsr lr
    mul     r10, r11, r3
    sub     r2, r2, r10
    umull   r10, r12, r2, r8
    mov     r12, r12, lsr lr
    mul     r10, r12, r3
    add     r11, r11, r12
    sub     r2, r2, r10
    cmp     r2, r3
    addhs   r11, r11, #1
    subhs   r2, r2, r3
    cmp     r2, r3
    addhs   r11, r11, #1
    subhs   r2, r2, r3

.Lv_rest:
    ldr     r9, [sp, #V_BITS]
    ldr     r8, [sp, #V_END]
    ldr     r12, [sp, #V_KEEP]
    cmp     r9, #0
    ldreq   pc, [sp, #V_RETURN]
    @ The lower bits of a size with more than 16
    NORMALIZE
    mov     r11, r11, lsl r9
    mov     r3, r3, lsr r9
    clz     lr, r3
    rsb     lr, lr, #23
    mov     r9, r3, lsr lr
    add     r9, r9, #1
    ldr     r9, [r1, r9, lsl #2]
    umull   r10, r9, r2, r9
    mov     r9, r9, lsr lr
    mul     r10, r9, r3
    add     r11, r11, r9
    sub     r2, r2, r10
4:  cmp     r2, r3
    ldrlo   pc, [sp, #V_RETURN]
    add     r11, r11, #1
    sub     r2, r2, r3
    b       4b

.Lv_short:
    ldr     r8, [r1, r3, lsl #2]
    umull   r10, r11, r2, r8
    mul     r10, r11, r3
    subs    r2, r2, r10
    submi   r11, r11, #1
    addmi   r2, r2, r3
    b       .Lv_rest

.Lv_huge:
    clz     r10, r9
    rsb     r10, r10, #16
    mov     r9, r9, lsr r10
    add     r9, r9, #1
    b       .Lv_divide

    .global ape_values
    .type ape_values, %function
    .align 5
ape_values:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #V_SIZE
    ldr     r12, [sp, #V_SIZE + 36]
    ldr     r9, [r0, #4]
    mov     r6, r2
    add     r8, r2, r12, lsl #2
    str     r0, [sp, #V_R]
    str     r1, [sp, #V_SUM]
    str     r2, [sp, #V_START]
    str     r9, [sp, #V_STOP]
    str     r8, [sp, #V_END]
    cmp     r3, #0
    subne   r7, r3, r2
    moveq   r7, #0
    ldmia   r1, {r4, r5}
    ldr     r1, [r0, #16]
    ldr     r2, [r0, #8]
    ldr     r3, [r0, #12]
    ldr     r0, [r0]
.Lv_loop:
    ldr     r9, [sp, #V_STOP]
    cmp     r0, r9
    bhi     .Lv_done
    cmp     r7, #0
    beq     .Lv_first
    VALUE   r5 1
    str     r10, [r6, r7]
.Lv_first:
    VALUE   r4 0
    str     r10, [r6], #4
    cmp     r6, r8
    blo     .Lv_loop
.Lv_done:
    ldr     r12, [sp, #V_R]
    ldr     lr, [sp, #V_SUM]
    str     r0, [r12]
    str     r2, [r12, #8]
    str     r3, [r12, #12]
    str     r4, [lr]
    cmp     r7, #0
    strne   r5, [lr, #4]
    ldr     r12, [sp, #V_START]
    sub     r0, r6, r12
    mov     r0, r0, asr #2
    add     sp, sp, #V_SIZE
    ldmfd   sp!, {r4-r11, pc}
    .size ape_values, . - ape_values

@ --- Adaptive filter ----------------------------------------------------------
@
@ void ape_filter4(ape_filter_t *f, int32_t *v, int n)

    .equ    W, 0                    @ in ape_filter_t
    .equ    POS, 20
    .equ    ORDER, 24
    .equ    SHIFT, 28
    .equ    BIAS, 32
    .equ    AVERAGE, 36
    .equ    HEAD, 40
    .equ    KEPT, 56
    .equ    SUM, 68
    .equ    BYTES, 72
    .equ    OLD, 76
    .equ    CARRY, 80
    .equ    RING, 84

    .equ    F_F, 0                  @ on the stack
    .equ    F_V, 4
    .equ    F_N, 8
    .equ    F_ROUND, 12
    .equ    F_SHIFT, 16
    .equ    F_BIAS, 20
    .equ    F_STEPS, 24             @ step of a sample: value if positive, and bits to flip if not
    .equ    F_XY, 32                @ pointers: x and f of ages 8..5, x and f of the oldest four
    .equ    F_FY, 36
    .equ    F_XO, 40
    .equ    F_FO, 44
    .equ    F_ACC, 48
    .equ    F_PART1, 64             @ parts of the ring: first group of the loop, x, row, loops and mask
    .equ    F_PART2, 80
    .equ    F_SIZE, 100
    .equ    PAIRS, 32               @ v and step of the four samples, below all that

@ One group of four weights at four distances, 27 cycles. x: \a and \b at the
@ start, \t and \a for the next group.
@ r0-r3 sums  r7 weights 0 and 2  r8 weights 1 and 3  r9 steps  r10 weights
@ r11 x  r12 rows  lr mask 0x00ff00ff, loops left in the top byte
    .macro  GROUP a b t op stride multiple
    ldmia   r10, {r7, r8}
    ldr     r9, [r12], #\stride
    smlabb  r0, r7, \a, r0
    smlabt  r1, r7, \a, r1
    smlabt  r0, r8, \a, r0
    smlabb  r1, r8, \b, r1
    smlatb  r0, r7, \b, r0
    .if \multiple
    ldmia   r11!, {\t, \a}
    .else
    ldr     \t, [r11], #4
    ldr     \a, [r11], #4
    .endif
    smlatt  r1, r7, \b, r1
    smlatt  r0, r8, \b, r0
    smlabb  r2, r7, \b, r2
    smlabt  r3, r7, \b, r3
    smlabt  r2, r8, \b, r2
    smlatb  r1, r8, \t, r1
    smlabb  r3, r8, \t, r3
    smlatb  r2, r7, \t, r2
    smlatt  r3, r7, \t, r3
    smlatt  r2, r8, \t, r2
    bic     \b, r9, lr, lsl #8
    smlatb  r3, r8, \a, r3
    \op     r7, r7, \b
    and     \b, lr, r9, lsr #8
    \op     r8, r8, \b
    stmia   r10!, {r7, r8}
    .endm

    @ All weights but the four youngest. r10 weights, r11 x and r12 row of the
    @ ages 8..5, which are kept at half size.
    .macro  PASS name op stride
    .align  5
\name:
    ldr     r9, [r12]
    ldmia   r10, {r7, r8}
    ldmia   r11, {r4, r5, r6, r11}
    smulbb  r0, r7, r4
    smulbt  r1, r7, r4
    smulbb  r2, r7, r5
    smulbt  r3, r7, r5
    smlabt  r0, r8, r4, r0
    smlabb  r1, r8, r5, r1
    smlabt  r2, r8, r5, r2
    smlabb  r3, r8, r6, r3
    smlatb  r0, r7, r5, r0
    smlatt  r1, r7, r5, r1
    smlatb  r2, r7, r6, r2
    smlatt  r3, r7, r6, r3
    smlatt  r0, r8, r5, r0
    smlatb  r1, r8, r6, r1
    smlatt  r2, r8, r6, r2
    smlatb  r3, r8, r11, r3
    bic     r4, r9, lr, lsl #8
    \op     r7, r7, r4
    and     r4, lr, r9, lsr #8
    \op     r8, r8, r4
    stmia   r10!, {r7, r8}
    ldr     r9, [sp, #F_ROUND + PAIRS]
    add     r12, sp, #F_PART1 + PAIRS
    add     r0, r9, r0, lsl #1
    add     r1, r9, r1, lsl #1
    add     r2, r9, r2, lsl #1
    add     r3, r9, r3, lsl #1
    ldmia   r12, {r7, r11, r12, lr}
1:  cmp     r7, #1
    ldmialo r11!, {r4, r5}
    blo     2f
    ldmiahi r11!, {r5, r6}
    bhi     4f
    ldr     r6, [r11], #4
    ldr     r4, [r11], #4
    b       3f
    .align  5
2:  GROUP   r4 r5 r6 \op \stride 0
3:  GROUP   r6 r4 r5 \op \stride 1
4:  GROUP   r5 r6 r4 \op \stride 1
    subs    lr, lr, #0x1000000
    bhs     2b
    ldr     lr, [sp, #F_PART2 + 12 + PAIRS]
    add     r9, sp, #F_PART2 + PAIRS
    cmp     lr, #0
    beq     .Lf_sums
    ldmia   r9, {r7, r11, r12}
    mov     r4, #0
    str     r4, [r9, #12]
    b       1b
    .endm

    PASS    .Lf_up add 32
    PASS    .Lf_down sub 32
    PASS    .Lf_mixed add 4

    @ How to run \n groups: \n becomes the first group in the loop, \c the counter
    .macro  LOOPS n c mask t
    mov     \t, #171
    smulbb  \c, \n, \t
    mov     \c, \c, lsr #9          @ \n / 3
    sub     \n, \n, \c, lsl #1
    subs    \n, \n, \c
    subeq   \c, \c, #1
    rsbne   \n, \n, #3
    orr     \c, \mask, \c, lsl #24
    .endm

    .global ape_filter4
    .type ape_filter4, %function
    .align 5
ape_filter4:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #F_SIZE
    ldr     r3, [r0, #SHIFT]
    ldr     r4, [r0, #OLD]
    str     r0, [sp, #F_F]
    str     r1, [sp, #F_V]
    str     r2, [sp, #F_N]
    str     r3, [sp, #F_SHIFT]
    mov     r12, #1
    sub     r3, r3, #1
    mov     r12, r12, lsl r3
    str     r12, [sp, #F_ROUND]
    adr     r5, .Lsteps
    add     r5, r5, r4, lsl #3
    ldmia   r5, {r6, r7}
    str     r6, [sp, #F_STEPS]
    str     r7, [sp, #F_STEPS + 4]
    @ Without a ring all batches have one part of the same length
    ldr     r3, [r0, #ORDER]
    mov     r9, #0xff
    orr     r9, r9, r9, lsl #16
    mov     r3, r3, lsr #2
    sub     r3, r3, #2
    LOOPS   r3 r5 r9 r10
    mov     r4, #0
    str     r3, [sp, #F_PART1]
    str     r5, [sp, #F_PART1 + 12]
    str     r4, [sp, #F_PART2 + 12]

.Lf_batch:
    ldr     r1, [sp, #F_V]
    add     r12, sp, #F_STEPS
    ldmia   r12, {r10, r11}
    ldmia   r1, {r2, r4, r6, r8}
    cmp     r2, #0
    cmpne   r4, #0
    cmpne   r6, #0
    cmpne   r8, #0
    and     r3, r11, r2, asr #31
    eor     r3, r3, r10
    and     r5, r11, r4, asr #31
    eor     r5, r5, r10
    and     r7, r11, r6, asr #31
    eor     r7, r7, r10
    and     r9, r11, r8, asr #31
    eor     r9, r9, r10
    beq     .Lf_zero
    stmfd   sp!, {r2-r9}
    @ The row for these signs
    eor     r4, r4, r2
    eor     r6, r6, r2
    eor     r8, r8, r2
    mov     r12, r4, lsr #31
    adds    r6, r6, r6
    adc     r12, r12, r12
    adds    r8, r8, r8
    adc     r12, r12, r12
    ldr     r0, [sp, #F_F + PAIRS]
    ldmia   r0, {r3-r9}             @ w x f rows mixed pos order
    mov     r7, #3
    add     r6, r6, r12, lsl #2
.Lf_row:
    ldr     r10, [r0, #BIAS]
    cmp     r2, #0
    str     r10, [sp, #F_BIAS + PAIRS]
    addge   r10, r10, #16
    sublt   r10, r10, #16
    str     r10, [r0, #BIAS]
    ldr     r1, [r0, #RING]
    add     r12, r4, r8, lsl #1     @ x and f of the oldest
    add     lr, r5, r8, lsl #1
    cmp     r1, #0
    bne     .Lf_ring
    add     r10, r12, r9, lsl #1
    sub     r10, r10, #16           @ and of age 8
    add     r11, lr, r9, lsl #1
    sub     r11, r11, #16
    add     r5, sp, #F_XY + PAIRS
    stmia   r5, {r10, r11, r12, lr}
    add     r6, r6, r8, lsl r7
    str     r12, [sp, #F_PART1 + 4 + PAIRS]
    str     r6, [sp, #F_PART1 + 8 + PAIRS]
    sub     r9, r9, #8
    add     r12, r6, r9, lsl r7
    mov     r11, r10
    mov     lr, #0xff
    orr     lr, lr, lr, lsl #16
    b       .Lf_pass

.Lf_ring:
    subs    r1, r8, #8              @ place of age 8
    addmi   r1, r1, r9
    add     r10, r4, r1, lsl #1
    add     r11, r5, r1, lsl #1
    add     r5, sp, #F_XY + PAIRS
    stmia   r5, {r10, r11, r12, lr}
    mov     r11, r10
    @ Two parts: from the oldest to the end of the ring, and from its start
    sub     r0, r9, r8
    mov     lr, r9, lsr #2
    sub     lr, lr, #2
    cmp     lr, r0, lsr #2
    movhi   r0, r0, lsr #2
    movls   r0, lr
    subs    lr, lr, r0
    mov     r9, #0xff
    orr     r9, r9, r9, lsl #16
    mov     r5, #0
    beq     5f
    LOOPS   lr r5 r9 r10
5:
    str     lr, [sp, #F_PART2 + PAIRS]
    str     r4, [sp, #F_PART2 + 4 + PAIRS]
    str     r6, [sp, #F_PART2 + 8 + PAIRS]
    str     r5, [sp, #F_PART2 + 12 + PAIRS]
    LOOPS   r0 r5 r9 r10
    add     lr, r6, r8, lsl r7
    str     r0, [sp, #F_PART1 + PAIRS]
    str     r12, [sp, #F_PART1 + 4 + PAIRS]
    str     lr, [sp, #F_PART1 + 8 + PAIRS]
    str     r5, [sp, #F_PART1 + 12 + PAIRS]
    add     r12, r6, r1, lsl r7
    mov     lr, r9
.Lf_pass:
    mov     r10, r3
    cmp     r7, #0
    beq     .Lf_mixed
    cmp     r2, #0
    bge     .Lf_up
    b       .Lf_down

    @ Steps for the signs + and -: 2 and 4 in halves, or 4 and 4 for old files.
.Lsteps:
    .word   0x00040002, 0xfff8fffc, 0x00040004, 0xfff8fff8

    @ Some of the four are zero: half the sum of two rows, with the zeros taken
    @ as positive and as negative.
.Lf_zero:
    cmp     r2, #0
    moveq   r3, #0
    cmp     r4, #0
    moveq   r5, #0
    cmp     r6, #0
    moveq   r7, #0
    cmp     r8, #0
    moveq   r9, #0
    stmfd   sp!, {r2-r9}
    mov     r0, r2, lsr #31
    adds    r1, r4, r4
    adc     r0, r0, r0
    adds    r1, r6, r6
    adc     r0, r0, r0
    adds    r1, r8, r8
    adc     r0, r0, r0              @ negative ones
    cmp     r2, #1
    movlt   r1, #1
    movge   r1, #0
    cmp     r4, #1
    mov     r1, r1, lsl #1
    orrlt   r1, r1, #1
    cmp     r6, #1
    mov     r1, r1, lsl #1
    orrlt   r1, r1, #1
    cmp     r8, #1
    mov     r1, r1, lsl #1
    orrlt   r1, r1, #1              @ those and zeros
    movs    r10, r0, lsl #29        @ carry: the first is negative
    sbc     r10, r10, r10
    mvn     r10, r10                @ -1 to turn the first row around
    movs    r11, r1, lsl #29
    sbc     r11, r11, r11
    mvn     r11, r11
    eor     r0, r0, r10
    and     r0, r0, #7
    eor     r1, r1, r11
    and     r1, r1, #7
    mov     lr, #0
    sub     lr, lr, r10
    sub     lr, lr, r11             @ 2^5 per lane for each row turned, and 1
    mov     r12, lr, lsl #5
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
    add     lr, lr, r12
    ldr     r12, [sp, #F_F + PAIRS]
    ldmia   r12, {r3-r9}
    ldr     r3, [r12, #RING]
    mov     r2, r7
    cmp     r3, #0
    addeq   r6, r6, r8, lsl #3      @ from the oldest on
    addeq   r2, r2, r8
    add     r0, r6, r0, lsl #2
    add     r1, r6, r1, lsl #2
6:  ldr     r3, [r0], #32
    ldr     r5, [r1], #32
    ldr     r6, [r0], #32
    ldr     r12, [r1], #32
    eor     r3, r3, r10
    eor     r5, r5, r11
    add     r3, r3, r5
    add     r3, r3, lr
    mov     r3, r3, lsr #1
    eor     r6, r6, r10
    eor     r12, r12, r11
    add     r6, r6, r12
    add     r6, r6, lr
    mov     r6, r6, lsr #1
    stmia   r2!, {r3, r6}
    subs    r9, r9, #8
    bne     6b
    ldr     r0, [sp, #F_F + PAIRS]
    ldmia   r0, {r3-r9}
    mov     r6, r7
    mov     r7, #0
    mov     r2, #0
    b       .Lf_row

@ Corrects the four sums for the bias and for the steps of these four samples.
    .align  5
.Lf_sums:
    ldr     lr, [sp, #F_XY + PAIRS]
    ldr     r12, [sp, #F_XO + PAIRS]
    ldmia   lr, {r4-r7}             @ x of ages 8..1
    ldmia   r12, {r8, r9}           @ x of the oldest four
    ldr     r12, [sp, #F_F + PAIRS]
    ldr     r11, [sp, #F_BIAS + PAIRS]
    ldr     r10, [r12, #SUM]
    mov     lr, #0x30000
    sub     lr, lr, #1              @ 2 and -1
    rsb     r11, r11, #0
    mla     r0, r10, r11, r0
    smlabb  r10, r4, lr, r10
    smlabb  r10, r8, lr, r10
    smlabt  r10, r6, lr, r10
    mla     r1, r10, r11, r1
    smlatb  r10, r4, lr, r10
    smlatb  r10, r8, lr, r10
    smlatt  r10, r6, lr, r10
    mla     r2, r10, r11, r2
    smlabb  r10, r5, lr, r10
    smlabb  r10, r9, lr, r10
    smlabt  r10, r7, lr, r10
    mla     r3, r10, r11, r3
    smlatb  r10, r5, lr, r10
    smlatb  r10, r9, lr, r10
    smlatt  r10, r7, lr, r10
    str     r10, [r12, #SUM]
    add     lr, sp, #F_ACC + PAIRS
    ldr     r12, [sp, #F_FY + PAIRS]
    stmia   lr, {r0-r3}
    ldmia   r12, {r8, r9, r10}      @ f of ages 8..3
    smulbt  r0, r8, r4              @ f0 x1
    smultb  r1, r8, r5              @ f1 x2
    smulbb  r2, r8, r5              @ f0 x2
    smlatb  r3, r8, r5, r0
    smlatt  r11, r8, r5, r2
    smlabt  r3, r9, r5, r3
    smlabb  r11, r9, r6, r11
    smlatb  r3, r9, r6, r3          @ sum of f x at distance 1
    smlatt  r11, r9, r6, r11        @ 2
    smulbt  r12, r8, r5
    smlatb  r12, r8, r6, r12
    smlabt  r4, r10, r6, r3
    smlabt  r12, r9, r6, r12
    smlabb  r5, r10, r7, r11
    smlatb  r12, r9, r7, r12        @ 3
    smultb  r6, r10, r7
    rsb     r0, r0, r4, lsl #1      @ changes for the second sample, distance 1
    rsb     r2, r2, r5, lsl #1      @ distance 2
    rsb     r1, r1, r6, lsl #1
    add     r1, r1, r0              @ for the third, distance 1
    ldr     lr, [sp, #F_XO + PAIRS]
    ldr     r10, [sp, #F_FO + PAIRS]
    ldmia   lr, {r4-r7}
    ldmia   r10, {r8, r9}
    smulbt  r10, r8, r4             @ the same for the oldest four
    smultb  lr, r8, r5
    sub     r0, r0, r10
    sub     r1, r1, r10
    add     r4, r10, lr
    sub     r1, r1, lr
    smulbb  r10, r8, r5
    smlabt  r4, r9, r5, r4
    sub     r2, r2, r10
    smlatt  r10, r8, r5, r10
    smlatb  r4, r9, r6, r4
    smlabb  r10, r9, r6, r10
    smulbt  lr, r8, r5
    smlatt  r10, r9, r6, r10
    smlatb  lr, r8, r6, lr
    ldr     r8, [sp, #F_F + PAIRS]
    smlabt  lr, r9, r6, lr
    add     r8, r8, #KEPT
    smlatb  lr, r9, r7, lr
    ldmia   r8, {r5, r6, r7}
    sub     r4, r3, r4
    sub     r10, r11, r10
    sub     lr, r12, lr
    add     r0, r0, r5
    add     r1, r1, r5
    add     r2, r2, r6
    add     r4, r4, r5
    add     r10, r10, r6
    add     lr, lr, r7
    stmia   r8, {r4, r10, lr}
    add     r3, r5, r3, lsl #1
    add     r11, r6, r11, lsl #1
    add     r12, r7, r12, lsl #1
    add     lr, sp, #F_ACC + 4 + PAIRS
    ldr     r5, [sp, #4]
    ldr     r6, [sp, #12]
    ldr     r7, [sp, #20]
    ldmia   lr, {r8, r9, r10}
    cmp     r5, #0
    addgt   r8, r8, r3
    sublt   r8, r8, r3
    addgt   r9, r9, r11
    sublt   r9, r9, r11
    addgt   r10, r10, r12
    sublt   r10, r10, r12
    cmp     r6, #0
    addgt   r9, r9, r0
    sublt   r9, r9, r0
    addgt   r10, r10, r2
    sublt   r10, r10, r2
    cmp     r7, #0
    addgt   r10, r10, r1
    sublt   r10, r10, r1
    stmia   lr, {r8, r9, r10}

@ The four youngest taps, sample by sample.
@ r0-r3 weights  r4, r5 the last four x  r6, r7 f  r11 average  r12 the new f in bytes
    ldr     r12, [sp, #F_F + PAIRS]
    ldr     lr, [sp, #F_XY + PAIRS]
    ldr     r8, [sp, #F_FY + PAIRS]
    add     r9, r12, #HEAD
    ldmia   r9, {r0-r3}
    ldr     r4, [lr, #8]
    ldr     r5, [lr, #12]
    ldr     r6, [r8, #8]
    ldr     r7, [r8, #12]
    ldr     r8, [r12, #OLD]
    ldr     r11, [r12, #AVERAGE]
    ldr     lr, [sp, #F_SHIFT + PAIRS]
    mov     r12, #0x04
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
    ldr     r10, [sp, #F_F + PAIRS]
    cmp     r8, #0
    ldr     r10, [r10, #CARRY]
    bne     .Lf_old
    cmp     r10, #0
    bne     .Lf_whole

    .macro  SAMPLE i left old whole  x0 e0 h0  x1 e1 h1  x2 e2 h2  x3 e3 h3  x e
    ldr     r8, [sp, #F_ACC + 4 * \i + \left]
    ldmfd   sp!, {r9, r10}
    smlab\h0 r8, r0, \x0, r8
    smlab\h1 r8, r1, \x1, r8
    smlab\h2 r8, r2, \x2, r8
    smlab\h3 r8, r3, \x3, r8
    smla\h0\()b r0, \e0, r10, r0
    smla\h1\()b r1, \e1, r10, r1
    smla\h2\()t r2, \e2, r10, r2
    smla\h3\()t r3, \e3, r10, r3
    .ifeq \old
    smla\h3\()t r3, \e3, r10, r3
    .endif
    ldr     r10, [sp, #F_V + \left - 8]
    add     r9, r9, r8, asr lr
    .if \whole                       @ did the rounding overflow?
    mov     r10, #0x80000000
    add     r10, r10, #1 << 14
    cmp     r8, r10
    blt     .Lf_carry\@
.Lf_carried\@:
    ldr     r10, [sp, #F_V + \left - 8]
    .endif
    mov     r8, r9, lsl #16
    str     r9, [r10, #4 * \i]
    cmp     r9, r8, asr #16
    bne     .Lf_clip\@
.Lf_clipped\@:
    orr     \x, r8, \x, lsr #16
    .if \old
    rsb     r8, r9, #0
    mov     r10, r9, asr #31
    orr     r10, r10, r8, lsr #31
    .else
    eor     r8, r9, r9, asr #31
    sub     r8, r8, r9, asr #31
    sub     r8, r8, r11             @ magnitude - average
    add     r10, r8, r8, lsl #1
    cmp     r10, r11
    mov     r10, #1
    movgt   r10, #2                 @ above 4/3 of the average
    cmp     r8, r11, lsl #1
    movgt   r10, #4                 @ above 3
    cmp     r8, #0
    addlt   r8, r8, #15
    add     r11, r11, r8, asr #4
    cmp     r9, #0
    rsblt   r10, r10, #0
    moveq   r10, #0
    .endif
    mov     \e, \e, lsr #16
    add     r12, r12, r10, lsl #8 * \i
    orr     \e, \e, r10, lsl #16
    .subsection 1
    .if \whole
.Lf_carry\@:
    ldr     r10, [sp, #F_ROUND + \left - 8]
    add     r10, r10, #0x80000000
    cmp     r8, r10
    ldrlt   r8, [sp, #F_F + \left - 8]
    ldrlt   r8, [r8, #CARRY]
    addlt   r9, r9, r8
    b       .Lf_carried\@
    .endif
.Lf_clip\@:
    cmp     r9, #0
    mov     r8, #0x80000000
    subgt   r8, r8, #0x10000
    b       .Lf_clipped\@
    .previous
    .endm

    .macro  SAMPLES old whole
    SAMPLE  0 32 \old \whole  r4 r6 b  r4 r6 t  r5 r7 b  r5 r7 t  r4 r6
    SAMPLE  1 24 \old \whole  r4 r6 b  r5 r7 b  r5 r7 t  r4 r6 t  r4 r6
    SAMPLE  2 16 \old \whole  r5 r7 b  r5 r7 t  r4 r6 b  r4 r6 t  r5 r7
    SAMPLE  3 8 \old \whole   r5 r7 b  r4 r6 b  r4 r6 t  r5 r7 t  r5 r7
    .endm

    SAMPLES 0 0
.Lf_store:
    ldr     lr, [sp, #F_F]
    add     r10, lr, #HEAD
    stmia   r10, {r0-r3}
    str     r11, [lr, #AVERAGE]
    ldmia   lr, {r0-r3}             @ w x f rows
    ldr     r8, [lr, #POS]
    ldr     r9, [lr, #ORDER]
    ldr     r10, [lr, #BYTES]
    ldr     r11, [lr, #RING]
    str     r12, [lr, #BYTES]
    cmp     r11, #0
    addeq   r11, r8, r9             @ place of the new ones
    movne   r11, r8
    add     r1, r1, r11, lsl #1
    stmia   r1, {r4, r5}
    add     r2, r2, r11, lsl #1
    stmia   r2, {r6, r7}
    beq     7f
    cmp     r8, #0
    addeq   r1, r1, r9, lsl #1
    stmiaeq r1, {r4, r5}            @ the copy behind the end
    addeq   r2, r2, r9, lsl #1
    stmiaeq r2, {r6, r7}
    moveq   r11, r9
    add     r8, r8, #4
    cmp     r8, r9
    subne   r8, r8, #4
    mvneq   r8, #3                  @ -4
7:  add     r8, r8, #4
    str     r8, [lr, #POS]
    @ The rows of the four samples before these
    sub     r11, r11, #4
    add     r3, r3, r11, lsl #3
    mov     r0, #0x08
    orr     r0, r0, r0, lsl #8
    orr     r0, r0, r0, lsl #16
    mov     r1, r10, lsr #8
    orr     r1, r1, r12, lsl #24
    mov     r2, r10, lsr #16
    orr     r2, r2, r12, lsl #16
    mov     r4, r10, lsr #24
    orr     r4, r4, r12, lsl #8
    add     r5, r10, r1             @ + +
    sub     r9, r10, r1             @ + -
    add     r9, r9, r0
    add     r11, r2, r4             @ + + of the later two
    sub     r12, r2, r4             @ + -
    add     r12, r12, r0
    add     r7, r5, r0, lsl #1
    add     r10, r9, r0, lsl #1
    add     r4, r5, r11
    add     r5, r5, r12
    sub     r6, r7, r12
    sub     r7, r7, r11
    add     r8, r9, r11
    add     r9, r9, r12
    sub     r12, r10, r12
    sub     r11, r10, r11
    mov     r10, r12
    stmia   r3, {r4-r11}
    ldr     r0, [sp, #F_N]
    ldr     r1, [sp, #F_V]
    subs    r0, r0, #4
    add     r1, r1, #16
    str     r0, [sp, #F_N]
    str     r1, [sp, #F_V]
    bgt     .Lf_batch
    add     sp, sp, #F_SIZE
    ldmfd   sp!, {r4-r11, pc}

.Lf_old:
    SAMPLES 1 0
    b       .Lf_store
.Lf_whole:
    SAMPLES 0 1
    b       .Lf_store
    .size ape_filter4, . - ape_filter4

@ --- Last predictor ----------------------------------------------------------
@
@ void ape_stages(ape_stage_t *s, int32_t *v, int n, int kind)
@ r0 stage  r1 v  r12 the other channel  lr sum of the own taps

    .equ    S_B, 36                 @ in ape_stage_t
    .equ    S_SIZE, 84
    .equ    S_SECOND, 4*APE_CHUNK   @ from a value to that of the second channel
    .equ    S_BACK, -S_SIZE - S_B   @ from the middle of a stage to the next one
    .equ    S_FORTH, S_SIZE - S_B
    .equ    S_SAME, -S_B
    .equ    P_END, 8                @ on the stack, the sum of 64 bits before it
    .equ    P_S, 12
    .equ    P_V, 16

    @ Weight \w follows the signs of value \a and input
    .macro  ADAPT w a up down
    cmp     \a, #0
    add\up   \w, \w, #1
    add\down \w, \w, #-1
    .endm

    @ The rest of a value, for one sign of the input. r2-r5 weights  r6-r9 the
    @ values for them, oldest first
    .macro  TAPS up, down, wide, both, at, next
    .if \wide
    smull   r10, lr, r9, r2
    smlal   r10, lr, r8, r3
    smlal   r10, lr, r7, r4
    smlal   r10, lr, r6, r5
    stmia   sp, {r10, lr}
    .else
    mul     lr, r9, r2
    mla     lr, r8, r3, lr
    mla     lr, r7, r4, lr
    mla     lr, r6, r5, lr
    .endif
    .ifnc   \up, no
    ADAPT   r2 r9 \up \down
    ADAPT   r3 r8 \up \down
    ADAPT   r4 r7 \up \down
    ADAPT   r5 r6 \up \down
    .endif
    stmia   r0, {r2-r5, r7-r9}
    add     r0, r0, #S_B
    .if \both
    ldmia   r0, {r2-r11}            @ five weights, four values, the last input
    str     r12, [r0, #36]
    rsb     r11, r11, r11, lsl #5
    sub     r11, r12, r11, asr #5
    sub     r10, r11, r10
    .if \wide
    smull   r12, lr, r11, r2
    smlal   r12, lr, r10, r3
    smlal   r12, lr, r9, r4
    smlal   r12, lr, r8, r5
    smlal   r12, lr, r7, r6
    .else
    mul     r12, r11, r2
    mla     r12, r10, r3, r12
    mla     r12, r9, r4, r12
    mla     r12, r8, r5, r12
    mla     r12, r7, r6, r12
    .endif
    .ifnc   \up, no
    ADAPT   r2 r11 \up \down
    ADAPT   r3 r10 \up \down
    ADAPT   r4 r9 \up \down
    ADAPT   r5 r8 \up \down
    ADAPT   r6 r7 \up \down
    .endif
    stmia   r0, {r2-r6, r8-r11}
    .elseif \wide
    mov     r12, #0
    mov     lr, #0
    .endif
    .if \wide
    ldmia   sp, {r4, r5}
    add     r6, r4, r12, asr #1     @ the sums cut to 32 bits
    mov     r6, r6, asr #10
    movs    lr, lr, asr #1
    mov     r12, r12, rrx
    adds    r12, r12, r4
    adc     lr, lr, r5
    mov     lr, lr, lsl #22
    orr     lr, lr, r12, lsr #10    @ and whole
    ldr     r2, [r1, #\at]
    cmp     r6, lr
    bne     .Ls_choose\@
.Ls_chosen\@:
    add     r2, r2, lr
    .else
    ldr     r2, [r1, #\at]
    .if \both
    add     lr, lr, r12, asr #1
    .endif
    add     r2, r2, lr, asr #10
    .endif
    ldr     r3, [r0, #-4]
    .if \at
    add     r0, r0, #\next
    rsb     r3, r3, r3, lsl #5
    add     r12, r2, r3, asr #5
    str     r2, [r0, #-8 - \next]
    str     r12, [r0, #-4 - \next]
    str     r12, [r1, #\at]
    .else
    rsb     r3, r3, r3, lsl #5
    add     r12, r2, r3, asr #5
    stmdb   r0, {r2, r12}
    add     r0, r0, #\next
    str     r12, [r1], #4
    .endif
    .if \wide
    .subsection 1
.Ls_choose\@:
    stmfd   sp!, {r0, r1}
    mov     r1, r2
    mov     r2, r6
    mov     r3, lr
    sub     r0, r0, #S_B
    bl      ape_choose
    mov     lr, r0
    ldmfd   sp!, {r0, r1}
    ldr     r2, [r1, #\at]
    b       .Ls_chosen\@
    .previous
    .endif
    .endm

    @ One value of the channel at r0, \at: its place from r1 on
    .macro  STAGE wide, both, at, next
    ldmia   r0, {r2-r9}
    ldr     r11, [r1, #\at]
    sub     r8, r9, r8
    cmp     r11, #0
    blt     1f
    beq     2f
    TAPS    gt, lt, \wide, \both, \at, \next
    b       3f
1:  TAPS    lt gt \wide \both \at \next
    b       3f
2:  TAPS    no no \wide \both \at \next
3:
    .endm

    .global ape_stages
    .type ape_stages, %function
    .align 5
ape_stages:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #20
    add     r2, r1, r2, lsl #2
    str     r2, [sp, #P_END]
    ldr     r12, [r0, #S_B - 4]
    tst     r3, #1
    addne   r0, r0, #S_SIZE
    cmp     r3, #1
    blo     .Ls_one
    beq     .Ls_two
    cmp     r3, #2
    beq     .Ls_one_wide

.Ls_two_wide:
    STAGE   1, 1, S_SECOND, S_BACK
    STAGE   1, 1, 0, S_FORTH
    ldr     r2, [sp, #P_END]
    cmp     r1, r2
    blo     .Ls_two_wide
.Ls_end:
    add     sp, sp, #20
    ldmfd   sp!, {r4-r11, pc}

    .align  5
.Ls_two:
    STAGE   0, 1, S_SECOND, S_BACK
    STAGE   0, 1, 0, S_FORTH
    ldr     r2, [sp, #P_END]
    cmp     r1, r2
    blo     .Ls_two
    b       .Ls_end

.Ls_one:
    STAGE   0, 0, 0, S_SAME
    ldr     r2, [sp, #P_END]
    cmp     r1, r2
    blo     .Ls_one
    b       .Ls_end

.Ls_one_wide:
    STAGE   1, 0, 0, S_SAME
    ldr     r2, [sp, #P_END]
    cmp     r1, r2
    blo     .Ls_one_wide
    b       .Ls_end
    .size ape_stages, . - ape_stages

@ --- Output ------------------------------------------------------------------
@
@ uint64_t ape_store16(const int32_t *v, int16_t *out, int n, uint32_t crc, const uint32_t *table)
@ uint32_t ape_store24(const int32_t *v, int32_t *out, int n, uint32_t crc, const uint32_t *table)
@ r0 v  r1 out  r2 frames left  r3 crc  r4 table  r5 left  r6 right  r7 0xff

    .macro  BYTE v shift
    .if \shift
    eor     r12, r3, \v, lsr #\shift
    .else
    eor     r12, r3, \v
    .endif
    and     r12, r7, r12
    ldr     r12, [r4, r12, lsl #2]
    eor     r3, r12, r3, lsr #8
    .endm

    .macro  PAIR
    ldr     r6, [r0, #4*APE_CHUNK]
    ldr     r5, [r0], #4
    add     r12, r6, r6, lsr #31
    sub     r5, r5, r12, asr #1
    add     r6, r5, r6
    .endm

    .global ape_store16
    .type ape_store16, %function
    .align 5
ape_store16:
    stmfd   sp!, {r4-r9, lr}
    ldr     r4, [sp, #28]
    mov     r7, #0xff
    mov     r8, #0
1:  PAIR
    BYTE    r5 0
    BYTE    r5 8
    mov     r9, r5, lsl #16
    teq     r5, r9, asr #16
    orrne   r8, r8, #1
    BYTE    r6 0
    BYTE    r6 8
    mov     lr, r6, lsl #16
    teq     r6, lr, asr #16
    orrne   r8, r8, #1
    orr     lr, lr, r9, lsr #16
    str     lr, [r1], #4
    subs    r2, r2, #1
    bgt     1b
    mov     r0, r3
    mov     r1, r8
    ldmfd   sp!, {r4-r9, pc}
    .size ape_store16, . - ape_store16

    .global ape_store24
    .type ape_store24, %function
    .align 5
ape_store24:
    stmfd   sp!, {r4-r9, lr}
    ldr     r4, [sp, #28]
    mov     r7, #0xff
1:  PAIR
    BYTE    r5 0
    BYTE    r5 8
    BYTE    r5 16
    mov     r8, r5, lsl #8
    BYTE    r6 0
    BYTE    r6 8
    BYTE    r6 16
    mov     r9, r6, lsl #8
    stmia   r1!, {r8, r9}
    subs    r2, r2, #1
    bgt     1b
    mov     r0, r3
    ldmfd   sp!, {r4-r9, pc}
    .size ape_store24, . - ape_store24
