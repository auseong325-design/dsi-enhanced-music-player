@ Kernels of the inverse MDCT for ARMv5TE. mdct.c has the same functions in C
@ and explains them. All arrays hold words.
    .arch armv5te
    .syntax unified
    .arm
    .text

    .macro  FUNCTION name
    .global \name
    .type \name, %function
    .align 5
\name:
    .endm

@ hi = (a c + b s) >> 32
    .macro  SUM hi, a, c, b, s
    smull   lr, \hi, \a, \c
    smlal   lr, \hi, \b, \s
    .endm

@ void wma_rotate_in(in, out, w, rev, n, shift)
@ r0 in up  r12 in down  r1 out  r2 w  r3 rev  r5 shift, index
@ [sp] last pair of out  [sp, #4] shift
FUNCTION wma_rotate_in
    ldr     r12, [sp]
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #8
    add     r4, r1, r12, lsl #2
    sub     r4, r4, #8
    ldr     r5, [sp, #48]
    str     r4, [sp]
    str     r5, [sp, #4]
    add     r12, r0, r12, lsl #2
1:  ldmia   r2!, {r8, r9}
    ldr     r4, [r0], #4            @ a
    ldr     r7, [r12, #-4]!         @ b
    ldr     r5, [sp, #4]
    ldrh    r6, [r3], #2
    SUM     r10, r4, r8, r7, r9
    rsb     r4, r4, #0
    mov     r6, r6, lsr r5
    SUM     r11, r7, r8, r4, r9
    add     lr, r1, r6, lsl #3
    stmia   lr, {r10, r11}
    ldmia   r2!, {r8, r9}
    ldr     r4, [r0], #4            @ d
    ldr     r7, [r12, #-4]!         @ c
    ldr     r5, [sp]
    SUM     r10, r7, r9, r4, r8
    rsb     r7, r7, #0
    sub     r5, r5, r6, lsl #3
    SUM     r11, r4, r9, r7, r8
    cmp     r0, r12
    stmia   r5, {r10, r11}
    blo     1b
    add     sp, sp, #8
    ldmfd   sp!, {r4-r11, pc}

@ Four complex numbers r2-r9 to r2-r5, r10-r12, lr
    .macro  FOUR
    add     r2, r2, r4
    sub     r4, r2, r4, lsl #1
    add     r3, r3, r5
    sub     r5, r3, r5, lsl #1
    add     r6, r6, r8
    sub     r8, r6, r8, lsl #1
    add     r7, r7, r9
    sub     r9, r7, r9, lsl #1
    add     r2, r2, r6
    sub     r10, r2, r6, lsl #1
    add     r3, r3, r7
    sub     r11, r3, r7, lsl #1
    add     r4, r4, r9
    sub     r12, r4, r9, lsl #1
    sub     r5, r5, r8
    add     lr, r5, r8, lsl #1
    .endm

@ void wma_fft4(z, n)
FUNCTION wma_fft4
    stmfd   sp!, {r4-r11, lr}
1:  ldmia   r0, {r2-r9}
    FOUR
    subs    r1, r1, #4
    stmia   r0!, {r2-r5, r10-r12, lr}
    bne     1b
    ldmfd   sp!, {r4-r11, pc}

@ void wma_fft8(z, n)
@ r0 first half  r12 second half  r1 sqrt(1/2)  [sp] end
FUNCTION wma_fft8
    stmfd   sp!, {r4-r11, lr}
    add     r2, r0, r1, lsl #3
    str     r2, [sp, #-4]!
    str     r0, [sp, #-4]!
1:  ldmia   r0, {r2-r9}
    FOUR
    subs    r1, r1, #4
    stmia   r0!, {r2-r5, r10-r12, lr}
    bne     1b
    ldr     r0, [sp], #4
    ldr     r1, =0x5a827999
2:  add     r12, r0, #32
    ldmia   r0, {r2-r5}
    ldmia   r12, {r6-r9}
    add     r10, r8, r9
    sub     r11, r9, r8
    smull   lr, r8, r1, r10
    smull   lr, r9, r1, r11
    add     r2, r2, r6
    sub     r6, r2, r6, lsl #1
    add     r3, r3, r7
    sub     r7, r3, r7, lsl #1
    add     r4, r4, r8, lsl #1
    sub     r8, r4, r8, lsl #2
    add     r5, r5, r9, lsl #1
    sub     r9, r5, r9, lsl #2
    stmia   r0!, {r2-r5}
    stmia   r12!, {r6-r9}
    ldmia   r0, {r2-r5}
    ldmia   r12, {r6-r9}
    sub     r10, r9, r8
    add     r11, r8, r9
    smull   lr, r8, r1, r10
    smull   lr, r9, r1, r11
    add     r2, r2, r7
    sub     r10, r2, r7, lsl #1
    sub     r3, r3, r6
    add     r7, r3, r6, lsl #1
    mov     r6, r10
    add     r4, r4, r8, lsl #1
    sub     r8, r4, r8, lsl #2
    sub     r5, r5, r9, lsl #1
    add     r9, r5, r9, lsl #2
    stmia   r0, {r2-r5}
    stmia   r12!, {r6-r9}
    ldr     r10, [sp]
    mov     r0, r12
    cmp     r0, r10
    blo     2b
    add     sp, sp, #4
    ldmfd   sp!, {r4-r11, pc}
    .ltorg

@ void wma_fft_pass(z, w, quarter, groups)
@ r0 z  r1 w  r2 bytes per quarter  [sp] end of w, start of w, groups
FUNCTION wma_fft_pass
    stmfd   sp!, {r4-r11, lr}
    add     r4, r2, r2, lsl #1
    add     r4, r1, r4, lsl #3
    mov     r2, r2, lsl #3
    sub     sp, sp, #12
    str     r4, [sp]
    str     r1, [sp, #4]
1:  str     r3, [sp, #8]
2:  add     r12, r2, r2, lsl #1
    ldr     r4, [r12, r0]!          @ Fourth quarter
    ldr     r5, [r12, #4]
    ldmia   r1!, {r6, r7}
    SUM     r8, r4, r6, r5, r7
    rsb     r4, r4, #0
    SUM     r9, r5, r6, r4, r7
    ldr     r4, [r12, -r2]!         @ Third
    ldr     r5, [r12, #4]
    ldmia   r1!, {r6, r7}
    SUM     r10, r4, r6, r5, r7
    rsb     r4, r4, #0
    SUM     r11, r5, r6, r4, r7
    ldr     r4, [r12, -r2]!         @ Second
    ldr     r5, [r12, #4]
    ldmia   r1!, {r6, r7}
    add     r8, r8, r10
    add     r9, r9, r11
    SUM     r12, r4, r6, r5, r7
    rsb     r4, r4, #0
    SUM     r3, r5, r6, r4, r7
    ldmia   r0, {r4, r5}
    rsb     r10, r8, r10, lsl #1
    rsb     r11, r9, r11, lsl #1
    add     r4, r4, r12, lsl #1
    add     r5, r5, r3, lsl #1
    sub     r6, r4, r12, lsl #2
    sub     r7, r5, r3, lsl #2
    add     r4, r4, r8, lsl #1
    add     r5, r5, r9, lsl #1
    add     r12, r0, r2
    stmia   r0!, {r4, r5}
    sub     r4, r4, r8, lsl #2
    sub     r5, r5, r9, lsl #2
    add     r6, r6, r11, lsl #1
    sub     r7, r7, r10, lsl #1
    stmia   r12, {r6, r7}
    add     r12, r12, r2
    sub     r6, r6, r11, lsl #2
    add     r7, r7, r10, lsl #2
    stmia   r12, {r4, r5}
    add     r12, r12, r2
    ldr     lr, [sp]
    stmia   r12, {r6, r7}
    cmp     r1, lr
    bne     2b
    ldr     r3, [sp, #8]
    ldr     r1, [sp, #4]
    add     r0, r0, r2
    add     r0, r0, r2, lsl #1
    subs    r3, r3, #1
    bne     1b
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}

@ void wma_rotate_out(z, w, n)
@ r0 z up  r3 z down  r1 w
FUNCTION wma_rotate_out
    stmfd   sp!, {r4-r11, lr}
    add     r3, r0, r2, lsl #2
    sub     r3, r3, #8
1:  ldmia   r0, {r4, r5}
    ldmia   r3, {r6, r7}
    ldmia   r1!, {r8-r11}
    rsb     r2, r4, #0
    SUM     r12, r5, r8, r2, r9
    SUM     r2, r4, r8, r5, r9
    rsb     r4, r6, #0
    SUM     r8, r7, r11, r4, r10
    rsb     r9, r2, #0
    SUM     r2, r6, r11, r7, r10
    rsb     lr, r2, #0
    stmia   r0!, {r12, lr}
    stmia   r3, {r8, r9}
    sub     r3, r3, #8
    cmp     r0, r3
    blo     1b
    ldmfd   sp!, {r4-r11, pc}

@ void wma_window(at, w, n)
@ r0 up  r3 down  r1 w
FUNCTION wma_window
    stmfd   sp!, {r4-r11, lr}
    add     r3, r0, r2, lsl #2
1:  ldmia   r0, {r4, r5}
    ldmdb   r3, {r6, r7}
    ldmia   r1!, {r8-r11}
    smull   r12, lr, r4, r8
    rsb     r2, r7, #0
    smlal   r12, lr, r2, r9
    smull   r12, r2, r4, r9
    smlal   r12, r2, r7, r8
    mov     r4, lr, lsl #1
    mov     r7, r2, lsl #1
    smull   r12, lr, r5, r10
    rsb     r2, r6, #0
    smlal   r12, lr, r2, r11
    smull   r12, r2, r5, r11
    smlal   r12, r2, r6, r10
    mov     r5, lr, lsl #1
    mov     r6, r2, lsl #1
    stmia   r0!, {r4, r5}
    stmdb   r3!, {r6, r7}
    cmp     r0, r3
    blo     1b
    ldmfd   sp!, {r4-r11, pc}

@ Q27 to Q31 with saturation. r12 0x7fffffff
    .macro  FULL v
    mov     lr, \v, lsl #4
    teq     \v, lr, asr #4
    moveq   \v, lr
    eorne   \v, r12, \v, asr #31
    .endm

@ void mdct_store1(out, a, n)
FUNCTION mdct_store1
    stmfd   sp!, {r4-r7, lr}
    mvn     r12, #0x80000000
    subs    r2, r2, #4
    blt     2f
1:  ldmia   r1!, {r4-r7}
    FULL    r4
    FULL    r5
    FULL    r6
    FULL    r7
    subs    r2, r2, #4
    stmia   r0!, {r4-r7}
    bge     1b
2:  adds    r2, r2, #4
    ble     4f
3:  ldr     r4, [r1], #4
    FULL    r4
    subs    r2, r2, #1
    str     r4, [r0], #4
    bne     3b
4:  ldmfd   sp!, {r4-r7, pc}

@ void mdct_store2(out, a, b, n)
FUNCTION mdct_store2
    stmfd   sp!, {r4-r11, lr}
    mvn     r12, #0x80000000
    subs    r3, r3, #4
    blt     2f
1:  ldmia   r1!, {r4, r6, r8, r10}
    ldmia   r2!, {r5, r7, r9, r11}
    FULL    r4
    FULL    r5
    FULL    r6
    FULL    r7
    FULL    r8
    FULL    r9
    FULL    r10
    FULL    r11
    subs    r3, r3, #4
    stmia   r0!, {r4-r11}
    bge     1b
2:  adds    r3, r3, #4
    ble     4f
3:  ldr     r4, [r1], #4
    ldr     r5, [r2], #4
    FULL    r4
    FULL    r5
    subs    r3, r3, #1
    stmia   r0!, {r4, r5}
    bne     3b
4:  ldmfd   sp!, {r4-r11, pc}

@ void wma_pack16(int16_t *out, const int32_t *a, const int32_t *b, int n)
FUNCTION wma_pack16
    stmfd   sp!, {r4-r11, lr}
    mvn     r12, #0xff000000
    bic     r12, r12, #0x00ff0000
    subs    r3, r3, #4
    blt     2f
1:  ldmia   r1!, {r4-r7}
    ldmia   r2!, {r8-r11}
    and     r4, r4, r12
    orr     r4, r4, r8, lsl #16
    and     r5, r5, r12
    orr     r5, r5, r9, lsl #16
    and     r6, r6, r12
    orr     r6, r6, r10, lsl #16
    and     r7, r7, r12
    orr     r7, r7, r11, lsl #16
    subs    r3, r3, #4
    stmia   r0!, {r4-r7}
    bge     1b
2:  adds    r3, r3, #4
    ble     4f
3:  ldr     r4, [r1], #4
    ldr     r5, [r2], #4
    subs    r3, r3, #1
    strh    r4, [r0], #2
    strh    r5, [r0], #2
    bne     3b
4:  ldmfd   sp!, {r4-r11, pc}
