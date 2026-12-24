@ polyphase32() of polyphase32.c for ARMv5TE: 17 x 32 bit multiplications.

    .arch armv5te
    .syntax unified
    .arm
    .text

@ r0 low output  r1 buffer  r2 window  r3 stride, bytes  r4 high output  r5 plus
@ r6 minus  r7 b  r8 p  r9 q  r10 two coefficients  r11 rows  r12 scratch  lr INT32_MAX
.macro tap i
    ldr     r10, [r2], #4
    ldr     r8, [r1, #4 * \i]
    ldr     r9, [r1, #92 - 4 * \i]
    smlawb  r5, r8, r10, r5
    smlawt  r7, r8, r10, r7
    smlawt  r6, r9, r10, r6
    smlawb  r7, r9, r10, r7
.endm

@ Bits 0-23 to the top, limited
.macro limit to, from
    mov     \to, \from, lsl #8
    cmp     \from, \to, asr #8
    eorne   \to, lr, \from, asr #31
.endm

    .global polyphase32
    .type polyphase32, %function
    .align 5
polyphase32:
    stmfd   sp!, {r4-r11, lr}
    ldr     r12, =polyphase_window
    mov     r3, r2, lsl #2
    mov     r2, r12
    add     r4, r0, r3, lsl #5      @ Row 0 has no high output: written over by row 1
    mvn     lr, #0x80000000
    mov     r11, #16
.Lrow:
    mov     r5, #0
    mov     r6, #0
    mov     r7, #8
    tap     0
    tap     1
    tap     2
    tap     3
    add     r7, r7, r8, asr #1
    add     r6, r6, r9, asr #1
    tap     4
    add     r5, r5, r8
    sub     r6, r6, r9
    sub     r7, r7, r8
    add     r7, r7, r9
    tap     5
    tap     6
    tap     7
    sub     r5, r5, r6
    limit   r12, r5
    str     r12, [r0], r3
    limit   r12, r7
    cmp     r11, #16
    strne   r12, [r4]
    sub     r4, r4, r3
    add     r1, r1, #256
    subs    r11, r11, #1
    bne     .Lrow

    ldmia   r1!, {r4-r7}
    ldmia   r2!, {r8-r11}
    add     r12, r7, #4
    smlawb  r12, r4, r8, r12
    smlawt  r12, r5, r8, r12
    smlawb  r12, r6, r9, r12
    smlawt  r12, r7, r9, r12
    ldmia   r1, {r4-r7}
    smlawb  r12, r4, r10, r12
    smlawt  r12, r5, r10, r12
    smlawb  r12, r6, r11, r12
    smlawt  r12, r7, r11, r12
    limit   r2, r12
    str     r2, [r0]
    ldmfd   sp!, {r4-r11, pc}
    .size polyphase32, . - polyphase32
    .pool
