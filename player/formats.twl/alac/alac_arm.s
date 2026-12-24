@ ALAC hot loops for ARMv5TE. alac.c has the same functions in C.
    .arch armv5te
    .syntax unified
    .arm
    .text

@ int alac_rice(alac_bits_t *b, int32_t *out, int count, const alac_rice_t *r)
@ r0 current word  r1 next word  r2 bits used of r0  r3 input
@ r4 out  r5 out end  r6 mean  r7 pb  r8 1 after a zero run  r9 kb
@ r10-r12, lr scratch. Stack: +0 b, +4 last word that may be read, +8 32 - width

    .macro  WINDOW to, t
    rsb     \t, r2, #32
    mov     \to, r0, lsl r2
    orr     \to, \to, r1, lsr \t
    .endm

    .macro  REFILL t
    ldr     \t, [sp, #4]
    mov     r0, r1
    sub     r2, r2, #32
    cmp     r3, \t
    movhi   r1, #0
    ldrls   r1, [r3]
    add     r3, r3, #4
    eor     \t, r1, r1, ror #16
    bic     \t, \t, #0xff0000
    mov     r1, r1, ror #8
    eor     r1, r1, \t, lsr #8
    .endm

    .global alac_rice
    .type alac_rice, %function
    .align 5
alac_rice:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    mov     r4, r1
    add     r5, r1, r2, lsl #2
    ldmia   r0, {r10-r12}           @ data, pos, end
    str     r0, [sp]
    ldmia   r3, {r6, r7, r9, lr}
    rsb     lr, lr, #32
    str     lr, [sp, #8]
    add     r12, r12, #7
    add     r12, r10, r12, lsr #3
    add     r12, r12, #4
    str     r12, [sp, #4]
    add     r3, r10, r11, lsr #3
    and     r2, r11, #7
    and     r12, r3, #3
    add     r2, r2, r12, lsl #3
    bic     r3, r3, #3
    REFILL  r12                     @ first word to r1
    REFILL  r12
    add     r2, r2, #64
    mov     r8, #0
    cmp     r4, r5
    bhs     .Lrice_done
.Lrice:
    mov     r10, r6, lsr #9
    add     r10, r10, #3
    clz     r10, r10
    rsb     r10, r10, #31           @ k
    cmp     r10, r9
    movhi   r10, r9
    WINDOW  r11, lr
    mvn     r12, r11
    clz     r12, r12                @ ones
    cmp     r12, #9
    bhs     .Lrice_escape
    mov     r11, r11, lsl r12
    rsb     lr, r10, #32
    mov     r11, r11, lsl #1
    add     r2, r2, r12
    mov     r11, r11, lsr lr
    rsb     lr, r12, r12, lsl r10
    cmp     r11, #2                 @ below: one bit less
    add     r2, r2, r10
    subhs   r11, r11, #1
    addhs   lr, lr, r11
    addhs   r2, r2, #1
    cmp     r2, #32
    bhs     .Lrice_refill
.Lrice_value:
    add     r12, lr, r8
    mul     r10, r6, r7
    mov     r8, #0
    mla     r6, r12, r7, r6
    movs    r12, r12, lsr #1
    mvncs   r12, r12
    sub     r6, r6, r10, lsr #9
    cmp     lr, #0x10000
    str     r12, [r4], #4
    movhs   r6, #0x10000
    subhs   r6, r6, #1
    cmp     r6, #128
    blo     .Lrice_quiet
    cmp     r4, r5
    blo     .Lrice
.Lrice_done:
    ldmia   sp, {r0}
    ldr     r12, [r0]
    sub     r3, r3, #8
    sub     r3, r3, r12
    add     r2, r2, r3, lsl #3
    str     r2, [r0, #4]
    mov     r0, #0
.Lrice_exit:
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}

.Lrice_refill:
    REFILL  r12
    b       .Lrice_value

.Lrice_escape:
    @ Nine ones, then the plain value
    add     r2, r2, #9
    cmp     r2, #32
    blo     1f
    REFILL  r12
1:  WINDOW  r11, lr
    ldr     r12, [sp, #8]
    mov     lr, r11, lsr r12
    add     r2, r2, #32
    sub     r2, r2, r12
    cmp     r2, #32
    blo     .Lrice_value
    b       .Lrice_refill

.Lrice_quiet:
    @ The number of zeros that follow
    cmp     r4, r5
    bhs     .Lrice_done
    clz     r10, r6
    add     r12, r6, #16
    sub     r10, r10, #24
    add     r10, r10, r12, lsr #6   @ k
    mvn     r6, #0
    mvn     lr, r6, lsl r10
    bic     r6, lr, r6, lsl r9      @ m
    WINDOW  r11, lr
    mvn     r12, r11
    clz     r12, r12
    cmp     r12, #9
    bhs     2f
    mov     r11, r11, lsl r12
    rsb     lr, r10, #32
    mov     r11, r11, lsl #1
    mov     r11, r11, lsr lr
    mul     lr, r12, r6
    add     r2, r2, r12
    add     r2, r2, r10
    cmp     r11, #2
    subhs   r11, r11, #1
    addhs   lr, lr, r11
    addhs   r2, r2, #1
    b       3f
2:  mov     r11, r11, lsl #9
    mov     lr, r11, lsr #16
    add     r2, r2, #25
3:  cmp     r2, #32
    blo     4f
    REFILL  r12
4:  mov     r6, #0                  @ mean
    add     r12, lr, #1
    cmp     r12, #0x10000
    movlo   r8, #1
    sub     r12, r5, r4
    cmp     lr, r12, lsr #2
    mvnhi   r0, #0
    bhi     .Lrice_exit
    subs    lr, lr, #1
    bmi     6f
5:  str     r6, [r4], #4
    subs    lr, lr, #1
    bpl     5b
6:  cmp     r4, r5
    blo     .Lrice
    b       .Lrice_done
    .size alac_rice, .-alac_rice

@ void alac_lpc(int32_t *x, const int32_t *end, int32_t *coef, int order, int up, int shift)
@ r0 x, behind the taps read so far  r1 weights, the same  r2 up  r3 shift
@ r4-r11 scratch  r12 sum, then the sample  lr oldest sample
@ Stack: +0 end of x, +4 rounding

    .macro  TAP2
    ldmia   r0!, {r4, r5}
    ldmia   r1!, {r8, r9}
    sub     r4, r4, lr
    sub     r5, r5, lr
    mla     r12, r4, r8, r12
    mla     r12, r5, r9, r12
    .endm

    .macro  TAP4 first
    .if \first
    ldmia   r0!, {lr}
    .endif
    ldmia   r0!, {r4-r7}
    ldmia   r1!, {r8-r11}
    sub     r4, r4, lr
    sub     r5, r5, lr
    sub     r6, r6, lr
    sub     r7, r7, lr
    mla     r12, r4, r8, r12
    mla     r12, r5, r9, r12
    mla     r12, r6, r10, r12
    mla     r12, r7, r11, r12
    .endm

    @ One step on weight i: r4 what is left of the residual, r9 rounding
    .macro  STEP i, n, negative
    ldr     r5, [r0, #4 * (\i - \n)]
    ldr     r6, [r1, #4 * (\i - \n)]
    .if \negative
    subs    r5, r5, lr
    .else
    subs    r5, lr, r5
    .endif
    subgt   r6, r6, #1
    addlt   r6, r6, #1
    rsblt   r5, r5, #0
    .if \negative
    add     r5, r5, r9
    .endif
    .if \i < \n - 1
    str     r6, [r1, #4 * (\i - \n)]
    mov     r5, r5, lsr r3
    .if \i == 0
    subs    r4, r4, r5
    .elseif \i == 1
    subs    r4, r4, r5, lsl #1
    .elseif \i == 2
    add     r5, r5, r5, lsl #1
    subs    r4, r4, r5
    .elseif \i == 3
    subs    r4, r4, r5, lsl #2
    .elseif \i == 4
    add     r5, r5, r5, lsl #2
    subs    r4, r4, r5
    .elseif \i == 5
    add     r5, r5, r5, lsl #1
    subs    r4, r4, r5, lsl #1
    .elseif \i == 6
    rsb     r5, r5, r5, lsl #3
    subs    r4, r4, r5
    .endif
    ble     8f
    .else
    str     r6, [r1, #-4]
    .endif
    .endm

    .macro  STEPS n, negative
    STEP    0, \n, \negative
    STEP    1, \n, \negative
    STEP    2, \n, \negative
    STEP    3, \n, \negative
    .if \n > 4
    STEP    4, \n, \negative
    .endif
    .if \n > 5
    STEP    5, \n, \negative
    .endif
    .if \n > 6
    STEP    6, \n, \negative
    .endif
    .if \n > 7
    STEP    7, \n, \negative
    .endif
    .endm

    .macro  LPC n
    .align 5
.Llpc\n:
    TAP4    1
    .if \n == 5 || \n == 7
    ldr     r4, [r0], #4
    ldr     r8, [r1], #4
    sub     r4, r4, lr
    mla     r12, r4, r8, r12
    .endif
    .if \n == 6 || \n == 7
    TAP2
    .endif
    .if \n == 8
    TAP4    0
    .endif
    ldr     r4, [r0]                @ residual
    add     r12, lr, r12, asr r3
    ldr     r9, [sp, #4]
    add     r12, r12, r4
    mov     r12, r12, lsl r2
    cmp     r4, #0
    mov     r12, r12, asr r2
    str     r12, [r0]
    beq     8f
    blt     7f
    STEPS   \n, 0
    b       8f
7:  rsb     r4, r4, #0
    STEPS   \n, 1
8:  ldr     r5, [sp]
    ldr     r12, [sp, #4]
    sub     r0, r0, #4 * \n
    sub     r1, r1, #4 * \n
    cmp     r0, r5
    add     r12, r12, #1
    mov     r12, r12, lsr #1
    blo     .Llpc\n
    b       .Llpc_done
    .endm

    .global alac_lpc
    .type alac_lpc, %function
alac_lpc:
    stmfd   sp!, {r4-r11, lr}
    ldr     r4, [sp, #36]           @ up
    sub     sp, sp, #12
    sub     r1, r1, r3, lsl #2
    sub     r1, r1, #4
    str     r1, [sp]                @ x of the first sample past the end
    cmp     r0, r1
    bhs     .Llpc_done
    mov     r1, r2
    mov     r2, r4
    mov     r5, r3
    ldr     r3, [sp, #52]
    mvn     r4, #0
    mvn     r12, r4, lsl r3
    str     r12, [sp, #4]           @ rounding, all ones
    add     r12, r12, #1
    mov     r12, r12, lsr #1        @ half of 1 << shift
    cmp     r5, #5
    blt     .Llpc4
    beq     .Llpc5
    cmp     r5, #7
    blt     .Llpc6
    beq     .Llpc7
    b       .Llpc8
.Llpc_done:
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}
    LPC     4
    LPC     5
    LPC     6
    LPC     7
    LPC     8
    .size alac_lpc, .-alac_lpc
    .section .note.GNU-stack,"",%progbits
