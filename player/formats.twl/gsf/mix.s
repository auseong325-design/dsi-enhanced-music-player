// The inner loop of the MP2K mixer, see mp2k_voice in mp2k.c.
#ifdef __arm__
    .syntax unified
    .arm
    .cpu arm946e-s
    .section .text.mp2k_voice, "ax", %progbits

// r0 output, r1 line, r2 position, r3 step, then on the stack: frames, volumes
    .global mp2k_voice
    .type mp2k_voice, %function
    .balign 32
mp2k_voice:
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]
    sub     r10, r1, #1024          // The kernel
    add     r12, r0, r12, lsl #3
    str     r12, [sp, #36]          // The end
1:  and     lr, r2, #0xfc00
    add     lr, r10, lr, lsr #6
    movs    r12, r2, lsr #17
    add     r12, r1, r12, lsl #2
    addcs   r12, r12, #496          // An odd place: the second line
    ldmia   lr, {r4-r7}
    ldmia   r12, {r8, r9, r12, lr}
    smulbb  r11, r8, r4
    smlatt  r11, r8, r4, r11
    smlabb  r11, r9, r5, r11
    smlatt  r11, r9, r5, r11
    smlabb  r11, r12, r6, r11
    smlatt  r11, r12, r6, r11
    ldr     r12, [sp, #40]
    smlabb  r11, lr, r7, r11
    smlatt  r11, lr, r7, r11
    ldr     lr, [sp, #36]
    ldmia   r0, {r8, r9}
    add     r2, r2, r3
    smlawt  r8, r11, r12, r8
    smlawb  r9, r11, r12, r9
    stmia   r0!, {r8, r9}
    cmp     r0, lr
    blo     1b
    pop     {r4-r11, pc}
    .size mp2k_voice, . - mp2k_voice
#endif
