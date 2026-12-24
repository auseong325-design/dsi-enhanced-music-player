@ The loops of bands.c for the ARM9. tests/arm_aac.c compares both.
#include "bands.h"

    .syntax unified
    .arm
    .arch armv5te
    .text

#define ROW (8 * BANDS_LOW)

    .global bands_predict
    .type bands_predict, %function
bands_predict:
    cmp     r3, #0
    bxeq    lr
    push    {r4-r11, lr}
1:  ldr     r4, [r1, #-ROW]
    ldr     r5, [r1, #4 - ROW]
    ldmia   r2!, {r6, r7}
    ldr     r8, [r1, #-2 * ROW]
    ldr     r9, [r1, #4 - 2 * ROW]
    smulwb  lr, r4, r6
    smulwt  r12, r5, r6
    smlawb  lr, r8, r7, lr
    smlawt  r12, r9, r7, r12
    smulwb  r5, r5, r6
    ldmia   r1!, {r10, r11}
    smlawt  r5, r4, r6, r5
    sub     lr, lr, r12
    smlawb  r5, r9, r7, r5
    subs    r3, r3, #1
    smlawt  r5, r8, r7, r5
    add     r10, r10, lr, lsl #3
    add     r11, r11, r5, lsl #3
    stmia   r0!, {r10, r11}
    bne     1b
    pop     {r4-r11, pc}

    .global bands_energy
    .type bands_energy, %function
bands_energy:
    cmp     r2, #0
    bxeq    lr
    push    {r4-r5, lr}
2:  ldmia   r1!, {r3, r12}
    ldmia   r0, {r4, r5}
    subs    r2, r2, #1
    smlal   r4, r5, r3, r3
    smlal   r4, r5, r12, r12
    stmia   r0!, {r4, r5}
    bne     2b
    pop     {r4-r5, pc}

    .global bands_level
    .type bands_level, %function
bands_level:
    push    {r4-r11, lr}
    ldrd    r4, [sp, #36]               @ Noise, count
    cmp     r5, #0
    popeq   {r4-r11, pc}
3:  ldmia   r1!, {r6, r7}
    ldr     r8, [r2], #4
    ldr     r9, [r3], #4
    ldr     r10, [r4], #4
    smulwt  r6, r6, r8
    smulwt  r7, r7, r8
    smulwb  r11, r9, r10
    smulwt  r12, r9, r10
    and     r8, r8, #255
    subs    r5, r5, #1
    add     r11, r11, r6, lsl r8
    add     r12, r12, r7, lsl r8
    stmia   r0!, {r11, r12}
    bne     3b
    pop     {r4-r11, pc}
