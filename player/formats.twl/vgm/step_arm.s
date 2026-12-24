@ Mixing loops for ARMv5TE. step.c has the same in C.
    .arch armv5te
    .syntax unified
    .arm
    .text

@ void step_add(int32_t *out, const int16_t *kernel, int32_t delta)
    .global step_add
    .type step_add, %function
    .align 5
step_add:
    stmfd   sp!, {r4-r10, lr}
    .rept 2
    ldmia   r1!, {r3-r6}
    ldmia   r0, {r7-r10}
    smlabb  r7, r3, r2, r7
    smlatb  r8, r3, r2, r8
    smlabb  r9, r4, r2, r9
    smlatb  r10, r4, r2, r10
    stmia   r0!, {r7-r10}
    ldmia   r0, {r7-r10}
    smlabb  r7, r5, r2, r7
    smlatb  r8, r5, r2, r8
    smlabb  r9, r6, r2, r9
    smlatb  r10, r6, r2, r10
    stmia   r0!, {r7-r10}
    .endr
    ldmfd   sp!, {r4-r10, pc}
    .size step_add, . - step_add

@ void mix_sum_*(int32_t *sum, const int32_t *bus, const int32_t (*lr)[2], int16_t *out, int n), n is even
@ r0 sums  r1 bus  r2 streams  r3 out  r4 r5 sums  r6 r7 DC  r8-r11 scratch
@ r12 frames  lr mask of the upper half
#ifdef MUSIC_NTR
    .equ STRIDE, (168 + 16) * 4     @ MIX_STRIDE words
#else
    .equ STRIDE, (256 + 16) * 4
#endif
    .macro  FRAME buses
    .if \buses > 1
    ldr     r10, [r1, #STRIDE]
    ldr     r11, [r1, #2 * STRIDE]
    .endif
    .if \buses
    ldr     r8, [r1], #4
    .endif
    .if \buses > 1
    add     r4, r4, r10
    add     r5, r5, r11
    .endif
    .if \buses
    add     r4, r4, r8
    add     r5, r5, r8
    .endif
    ldmia   r2!, {r8, r9}
    qadd    r8, r8, r4
    qadd    r9, r9, r5
    sub     r8, r8, r6
    sub     r9, r9, r7
    add     r6, r6, r8, asr #11
    add     r7, r7, r9, asr #11
    qadd    r8, r8, r8
    qadd    r9, r9, r9
    qadd    r8, r8, r8
    qadd    r9, r9, r9
    and     r9, r9, lr
    orr     r8, r9, r8, lsr #16
    str     r8, [r3], #4
    .endm

    .macro  SUMS name, buses
    .global \name
    .type \name, %function
    .align 5
\name:
    stmfd   sp!, {r4-r11, lr}
    ldmia   r0, {r4-r7}
    ldr     r12, [sp, #36]
    mov     lr, #0xff000000
    orr     lr, lr, #0xff0000
1:
    FRAME   \buses
    FRAME   \buses
    subs    r12, r12, #2
    bne     1b
    stmia   r0, {r4-r7}
    ldmfd   sp!, {r4-r11, pc}
    .size \name, . - \name
    .endm

    SUMS    mix_sum_none, 0
    SUMS    mix_sum_both, 1
    SUMS    mix_sum_all, 3

@ fir_t
    .equ F_OUT, 0
    .equ F_IN, 4
    .equ F_ROWS, 8
    .equ F_TAPS, 12
    .equ F_N, 16
    .equ F_PHASE, 20
    .equ F_UP, 24
    .equ F_WHOLE, 28
    .equ F_PART, 32

@ int fir_stereo(fir_t *f), taps is a multiple of 4 up to 48
@ r0 row  r1 left  r2 right  r3 r4 factors  r5-r8 input  r9 in  r10 phase
@ r11 f  r12 lr scratch. Stack: +0 start of the loop
    .global fir_stereo
    .type fir_stereo, %function
    .align 5
fir_stereo:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #4
    mov     r11, r0
    ldr     r12, [r11, #F_TAPS]
    adr     r1, 3f
    add     r2, r12, r12, lsl #2
    sub     r1, r1, r2, lsl #1      @ 10 words of code for 4 taps
    str     r1, [sp]
    ldr     r9, [r11, #F_IN]
    ldr     r10, [r11, #F_PHASE]
1:
    ldr     r12, [r11, #F_TAPS]
    ldr     r0, [r11, #F_ROWS]
    mul     r3, r10, r12
    add     r0, r0, r3, lsl #1
    mov     r1, #0
    mov     r2, #0
    mov     r12, r9
    ldr     pc, [sp]
2:
    .rept 12
    ldmia   r0!, {r3, r4}
    ldmia   r12!, {r5-r8}
    smlabb  r1, r5, r3, r1
    smlatb  r2, r5, r3, r2
    smlabt  r1, r6, r3, r1
    smlatt  r2, r6, r3, r2
    smlabb  r1, r7, r4, r1
    smlatb  r2, r7, r4, r2
    smlabt  r1, r8, r4, r1
    smlatt  r2, r8, r4, r2
    .endr
3:
    ldr     r12, [r11, #F_OUT]
    ldr     r5, [r11, #F_WHOLE]
    ldmia   r12, {r3, r4}
    ldr     r6, [r11, #F_PART]
    add     r3, r3, r1
    add     r4, r4, r2
    stmia   r12!, {r3, r4}
    ldr     r7, [r11, #F_UP]
    str     r12, [r11, #F_OUT]
    ldr     r8, [r11, #F_N]
    add     r9, r9, r5, lsl #2
    add     r10, r10, r6
    cmp     r10, r7
    subhs   r10, r10, r7
    addhs   r9, r9, #4
    subs    r8, r8, #1
    str     r8, [r11, #F_N]
    bne     1b
    str     r10, [r11, #F_PHASE]
    ldr     r0, [r11, #F_IN]
    sub     r0, r9, r0
    mov     r0, r0, lsr #2
    add     sp, sp, #4
    ldmfd   sp!, {r4-r11, pc}
    .size fir_stereo, . - fir_stereo

@ int fir_mono(fir_t *f)
@ r0 row  r1 sum  r3 r4 factors  r5 r6 input  r7 word before  r9 in
@ r10 phase  r11 f  r12 scratch. Stack: +0 starts of both loops
    .global fir_mono
    .type fir_mono, %function
    .align 5
fir_mono:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    mov     r11, r0
    ldr     r12, [r11, #F_TAPS]
    adr     r1, 3f
    add     r2, r12, r12, lsl #1
    sub     r1, r1, r2, lsl #1      @ 6 words of code for 4 taps
    adr     r3, 5f
    rsb     r2, r12, r12, lsl #3
    sub     r3, r3, r2              @ 7 words
    stmia   sp, {r1, r3}
    ldr     r9, [r11, #F_IN]
    ldr     r10, [r11, #F_PHASE]
1:
    ldr     r12, [r11, #F_TAPS]
    ldr     r0, [r11, #F_ROWS]
    mul     r3, r10, r12
    add     r0, r0, r3, lsl #1
    mov     r1, #0
    mov     r12, r9
    tst     r9, #2
    ldreq   pc, [sp]
    ldr     r7, [r12, #-2]!
    add     r12, r12, #4
    ldr     pc, [sp, #4]
    .rept 12
    ldmia   r0!, {r3, r4}
    ldmia   r12!, {r5, r6}
    smlabb  r1, r5, r3, r1
    smlatt  r1, r5, r3, r1
    smlabb  r1, r6, r4, r1
    smlatt  r1, r6, r4, r1
    .endr
3:
    b       6f
    .rept 12
    ldmia   r0!, {r3, r4}
    ldmia   r12!, {r5, r6}
    smlatb  r1, r7, r3, r1
    smlabt  r1, r5, r3, r1
    smlatb  r1, r5, r4, r1
    smlabt  r1, r6, r4, r1
    mov     r7, r6
    .endr
5:
6:
    ldr     r12, [r11, #F_OUT]
    ldr     r5, [r11, #F_WHOLE]
    ldmia   r12, {r3, r4}
    ldr     r6, [r11, #F_PART]
    add     r3, r3, r1
    add     r4, r4, r1
    stmia   r12!, {r3, r4}
    ldr     r7, [r11, #F_UP]
    str     r12, [r11, #F_OUT]
    ldr     r8, [r11, #F_N]
    add     r9, r9, r5, lsl #1
    add     r10, r10, r6
    cmp     r10, r7
    subhs   r10, r10, r7
    addhs   r9, r9, #2
    subs    r8, r8, #1
    str     r8, [r11, #F_N]
    bne     1b
    str     r10, [r11, #F_PHASE]
    ldr     r0, [r11, #F_IN]
    sub     r0, r9, r0
    mov     r0, r0, lsr #1
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}
    .size fir_mono, . - fir_mono

@ void pcm_mix(int32_t *left, int32_t *right, const int16_t *in, int32_t l, int32_t r, int n)
@ r3 r4 levels  r5 left to do  r6-r11 lr sums and samples
    .global pcm_mix
    .type pcm_mix, %function
    .align 5
pcm_mix:
    stmfd   sp!, {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    tst     r2, #2
    beq     1f
    ldrsh   r6, [r2], #2
    subs    r5, r5, #1
    blt     4f
    ldr     r7, [r0]
    ldr     r8, [r1]
    smlawb  r7, r3, r6, r7
    smlawb  r8, r4, r6, r8
    str     r7, [r0], #4
    str     r8, [r1], #4
1:
    subs    r5, r5, #2
    blt     3f
2:
    ldr     r6, [r2], #4
    ldmia   r0, {r7, r8}
    ldmia   r1, {r9, r10}
    smlawb  r7, r3, r6, r7
    smlawt  r8, r3, r6, r8
    smlawb  r9, r4, r6, r9
    smlawt  r10, r4, r6, r10
    stmia   r0!, {r7, r8}
    stmia   r1!, {r9, r10}
    subs    r5, r5, #2
    bge     2b
3:
    tst     r5, #1
    beq     4f
    ldrsh   r6, [r2]
    ldr     r7, [r0]
    ldr     r8, [r1]
    smlawb  r7, r3, r6, r7
    smlawb  r8, r4, r6, r8
    str     r7, [r0]
    str     r8, [r1]
4:
    ldmfd   sp!, {r4-r11, pc}
    .size pcm_mix, . - pcm_mix

@ void pcm_fetch(int16_t *out, const uint8_t *in, uint32_t at, uint32_t step, unsigned flip, int n)
    .global pcm_fetch
    .type pcm_fetch, %function
    .align 5
pcm_fetch:
    stmfd   sp!, {r4-r7, lr}
    ldr     r4, [sp, #20]
    ldr     r5, [sp, #24]
    mov     r4, r4, lsl #8
    subs    r5, r5, #4
    blt     2f
1:
    .rept 2
    ldrb    r6, [r1, r2, lsr #16]
    add     r2, r2, r3
    ldrb    r7, [r1, r2, lsr #16]
    add     r2, r2, r3
    eor     r6, r4, r6, lsl #8
    eor     r7, r4, r7, lsl #8
    strh    r6, [r0], #2
    strh    r7, [r0], #2
    .endr
    subs    r5, r5, #4
    bge     1b
2:
    adds    r5, r5, #4
    ldmfdeq sp!, {r4-r7, pc}
3:
    ldrb    r6, [r1, r2, lsr #16]
    add     r2, r2, r3
    eor     r6, r4, r6, lsl #8
    strh    r6, [r0], #2
    subs    r5, r5, #1
    bgt     3b
    ldmfd   sp!, {r4-r7, pc}
    .size pcm_fetch, . - pcm_fetch
