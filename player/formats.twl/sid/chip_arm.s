@ The sums of chip.c for the ARM9: ARMv5TE, ARM state.
    .syntax unified
    .arch armv5te
    .arm

@ void sid_kernel(int32_t *out, const int16_t *row, int32_t delta)
@ out[k] += row[k] * delta for 16 k
    .section .text.sid_kernel, "ax", %progbits
    .align 5
    .global sid_kernel
    .type sid_kernel, %function
sid_kernel:
    push    {r4-r8, lr}
    .rept 4
    ldmia   r1!, {r3, r12}
    ldmia   r0, {r4-r7}
    smlabb  r4, r3, r2, r4
    smlatb  r5, r3, r2, r5
    smlabb  r6, r12, r2, r6
    smlatb  r7, r12, r2, r7
    stmia   r0!, {r4-r7}
    .endr
    pop     {r4-r8, pc}
    .size sid_kernel, . - sid_kernel

@ int32_t sid_ramp(int32_t *out, int n, int32_t level, int32_t slope, int32_t gain)
@ out[i] += (level >> 16) * gain, level += slope. Returns the level.
    .section .text.sid_ramp, "ax", %progbits
    .align 5
    .global sid_ramp
    .type sid_ramp, %function
sid_ramp:
    ldr     r12, [sp]
    push    {r4-r6, lr}
    subs    r1, r1, #4
    blt     2f
1:  ldmia   r0, {r4-r6, lr}
    smlatb  r4, r2, r12, r4
    add     r2, r2, r3
    smlatb  r5, r2, r12, r5
    add     r2, r2, r3
    smlatb  r6, r2, r12, r6
    add     r2, r2, r3
    smlatb  lr, r2, r12, lr
    add     r2, r2, r3
    stmia   r0!, {r4-r6, lr}
    subs    r1, r1, #4
    bge     1b
2:  adds    r1, r1, #4
    beq     4f
3:  ldr     r4, [r0]
    smlatb  r4, r2, r12, r4
    add     r2, r2, r3
    subs    r1, r1, #1
    str     r4, [r0], #4
    bne     3b
4:  mov     r0, r2
    pop     {r4-r6, pc}
    .size sid_ramp, . - sid_ramp

@ void sid_flat(int32_t *out, int n, int32_t value)
@ out[i] += value
    .section .text.sid_flat, "ax", %progbits
    .align 5
    .global sid_flat
    .type sid_flat, %function
sid_flat:
    push    {r4-r5, lr}
    subs    r1, r1, #4
    blt     2f
1:  ldmia   r0, {r3-r5, r12}
    add     r3, r3, r2
    add     r4, r4, r2
    add     r5, r5, r2
    add     r12, r12, r2
    stmia   r0!, {r3-r5, r12}
    subs    r1, r1, #4
    bge     1b
2:  adds    r1, r1, #4
    beq     4f
3:  ldr     r3, [r0]
    subs    r1, r1, #1
    add     r3, r3, r2
    str     r3, [r0], #4
    bne     3b
4:  pop     {r4-r5, pc}
    .size sid_flat, . - sid_flat

@ void sid_walk(walk_t *w)
@ out[i] += table[phase], linear between the entries, * gain
    .section .text.sid_walk, "ax", %progbits
    .align 5
    .global sid_walk
    .type sid_walk, %function
sid_walk:
    push    {r0, r4-r10, lr}
    ldmia   r0, {r1-r7}             @ out, table, phase, inc, bits, gain, n
    rsb     r8, r5, #32
1:  mov     r9, r3, lsr r8
    add     r9, r2, r9, lsl #1
    ldrsh   r10, [r9]
    ldrsh   r9, [r9, #2]
    mov     r12, r3, lsl r5
    mov     r12, r12, lsr #17
    sub     r9, r9, r10
    smulbb  r9, r9, r12
    ldr     r12, [r1]
    add     r3, r3, r4
    add     r10, r10, r9, asr #15
    smlabb  r12, r10, r6, r12
    subs    r7, r7, #1
    str     r12, [r1], #4
    bne     1b
    pop     {r0, r4-r9}
    str     r3, [r0, #8]
    pop     {r10, pc}
    .size sid_walk, . - sid_walk
