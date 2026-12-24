@ Adds the levels of a channel to coefficients: wma_add_levels() of wmapro.c
@ for the ARM946E-S. Results are the same as those of the C code.
    .arch armv5te
    .syntax unified
    .arm
    .text

@ e: place << 16 | level, r3: end of the band, r4: its gain. A place behind the
@ band leaves the loop with the list set back to it.
    .macro fine e, out
    cmp     \e, r3
    bhs     \out
    lsr     r12, \e, #16
    ldr     lr, [r0, r12, lsl #2]
    smlawb  lr, r4, \e, lr
    str     lr, [r0, r12, lsl #2]
    .endm

    .macro whole e, out
    cmp     \e, r3
    bhs     \out
    lsr     r12, \e, #16
    lsl     \e, \e, #16
    ldr     lr, [r0, r12, lsl #2]
    asr     \e, \e, #16
    mla     lr, \e, r4, lr
    str     lr, [r0, r12, lsl #2]
    .endm

@ void wma_add_levels(int32_t *coef, const uint32_t *list, const span_t *band)
    .global wma_add_levels
    .type wma_add_levels, %function
    .align 5
wma_add_levels:
    push    {r4-r6, lr}
    b       2f
    .align 5
1:  sub     r1, r1, #4
    sub     r1, r1, #4
2:  ldmia   r2!, {r3, r4}
    cmp     r3, #0
    popeq   {r4-r6, pc}
    tst     r3, #1
    bne     4f
3:  ldmia   r1!, {r5, r6}
    fine    r5, 1b
    fine    r6, 1b + 4
    ldmia   r1!, {r5, r6}
    fine    r5, 1b
    fine    r6, 1b + 4
    b       3b
4:  ldmia   r1!, {r5, r6}
    whole   r5, 1b
    whole   r6, 1b + 4
    b       4b
    .size wma_add_levels, . - wma_add_levels
