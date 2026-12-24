@ Mixer kernels for ARMv5TE. mixer.c has the same functions in C.

    .arch armv5te
    .syntax unified
    .arm
    .text

@ void nds_filter(const int16_t *src, int32_t *out, int n, uint32_t position, uint32_t step, const int16_t *kernel)
@ r0 src  r1 out  r2 frames  r3 position  r4 step  r5 kernel
@ r6-r9 taps  r10, r11 samples  r12 sum  lr place
@ The first sample of a frame can sit in the upper half of its word.
.macro frame odd, back
    movs    lr, r3, lsr #24         @ Carry: odd
    mov     r12, r3, lsr #12
    and     r12, r12, #0x7f0
    add     r12, r5, r12
    add     lr, r0, lr, lsl #2
    ldmia   r12, {r6-r9}
    ldmia   lr!, {r10, r11}
    add     r3, r3, r4
    bcs     \odd
    smulbb  r12, r6, r10
    smlatt  r12, r6, r10, r12
    smlabb  r12, r7, r11, r12
    smlatt  r12, r7, r11, r12
    ldmia   lr, {r10, r11}
    smlabb  r12, r8, r10, r12
    smlatt  r12, r8, r10, r12
    smlabb  r12, r9, r11, r12
    smlatt  r12, r9, r11, r12
\back:
.endm

.macro oddframe odd, back
\odd:
    smulbt  r12, r6, r10
    smlatb  r12, r6, r11, r12
    smlabt  r12, r7, r11, r12
    ldmia   lr, {r10, r11, lr}
    smlatb  r12, r7, r10, r12
    smlabt  r12, r8, r10, r12
    smlatb  r12, r8, r11, r12
    smlabt  r12, r9, r11, r12
    smlatb  r12, r9, lr, r12
    b       \back
.endm

    .global nds_filter
    .type nds_filter, %function
    .align 5
nds_filter:
    stmfd   sp!, {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    tst     r2, #1
    beq     .Lfilter_even
    frame   .Lodd0, .Lback0
    str     r12, [r1], #4
.Lfilter_even:
    subs    r2, r2, #2
    bmi     .Lfilter_done
    .align 5
.Lfilter:
    frame   .Lodd1, .Lback1
    str     r12, [r1], #4
    frame   .Lodd2, .Lback2
    subs    r2, r2, #2
    str     r12, [r1], #4
    bpl     .Lfilter
.Lfilter_done:
    ldmfd   sp!, {r4-r11, pc}
    oddframe .Lodd0, .Lback0
    oddframe .Lodd1, .Lback1
    oddframe .Lodd2, .Lback2
    .size nds_filter, . - nds_filter

@ int32_t nds_voice8(const int16_t *src, int32_t *mix, int n, uint32_t position, uint32_t step, const int16_t *kernel, uint32_t gains)
@ r0 src  r1 mix  r2 frames  r3 position  r4 step  r5 kernel  r6 gains
@ r7, r8 taps  r9, r10 samples  r11 taps' place  r12 sum  lr samples' place
@ The low bits of r2 are a mask for the place in the kernel, the frames count from bit 20.
.macro place, scale
    movs    lr, r3, lsr #24         @ Carry: odd
    and     r11, r2, r3, lsr #\scale
    add     r11, r5, r11
    add     lr, r0, lr, lsl #2
    ldmia   r11!, {r7, r8}
    ldmia   lr!, {r9, r10}
    add     r3, r3, r4
.endm
.macro add_to_mix
    ldmia   r1, {r7, r8}
    smlawb  r7, r12, r6, r7
    smlawt  r8, r12, r6, r8
    stmia   r1!, {r7, r8}
.endm

.macro voice8 odd, back
    place   12
    bcs     \odd
    smulbb  r12, r7, r9
    smlatt  r12, r7, r9, r12
    smlabb  r12, r8, r10, r12
    smlatt  r12, r8, r10, r12
    ldmia   lr, {r9, r10}
    ldmia   r11, {r7, r8}
    smlabb  r12, r7, r9, r12
    smlatt  r12, r7, r9, r12
    smlabb  r12, r8, r10, r12
    smlatt  r12, r8, r10, r12
\back:
    add_to_mix
.endm
.macro oddvoice8 odd, back
\odd:
    smulbt  r12, r7, r9
    smlatb  r12, r7, r10, r12
    smlabt  r12, r8, r10, r12
    ldmia   lr, {r9, r10, lr}
    smlatb  r12, r8, r9, r12
    ldmia   r11, {r7, r8}
    smlabt  r12, r7, r9, r12
    smlatb  r12, r7, r10, r12
    smlabt  r12, r8, r10, r12
    smlatb  r12, r8, lr, r12
    b       \back
.endm

    .global nds_voice8
    .type nds_voice8, %function
    .align 5
nds_voice8:
    stmfd   sp!, {r4-r11, lr}
    add     r4, sp, #36
    ldmia   r4, {r4-r6}
    mov     r2, r2, lsl #20
    orr     r2, r2, #0x7f0
    tst     r2, #1 << 20
    beq     .Lvoice8_even
    voice8  .Lodd3, .Lback3
.Lvoice8_even:
    subs    r2, r2, #2 << 20
    bmi     .Lvoice8_done
    .align 5
.Lvoice8:
    voice8  .Lodd4, .Lback4
    voice8  .Lodd5, .Lback5
    subs    r2, r2, #2 << 20
    bpl     .Lvoice8
.Lvoice8_done:
    mov     r0, r12
    ldmfd   sp!, {r4-r11, pc}
    oddvoice8 .Lodd3, .Lback3
    oddvoice8 .Lodd4, .Lback4
    oddvoice8 .Lodd5, .Lback5
    .size nds_voice8, . - nds_voice8

@ The same with four taps, on the samples 2 to 5 of the eight.
.macro voice4 odd, back
    place   13
    bcs     \odd
    smulbb  r12, r7, r9
    smlatt  r12, r7, r9, r12
    smlabb  r12, r8, r10, r12
    smlatt  r12, r8, r10, r12
\back:
    add_to_mix
.endm
.macro oddvoice4 odd, back
\odd:
    ldr     lr, [lr]
    smulbt  r12, r7, r9
    smlatb  r12, r7, r10, r12
    smlabt  r12, r8, r10, r12
    smlatb  r12, r8, lr, r12
    b       \back
.endm

    .global nds_voice4
    .type nds_voice4, %function
    .align 5
nds_voice4:
    stmfd   sp!, {r4-r11, lr}
    add     r4, sp, #36
    ldmia   r4, {r4-r6}
    add     r0, r0, #4
    mov     r2, r2, lsl #20
    orr     r2, r2, #0x3f8
    tst     r2, #1 << 20
    beq     .Lvoice4_even
    voice4  .Lodd6, .Lback6
.Lvoice4_even:
    subs    r2, r2, #2 << 20
    bmi     .Lvoice4_done
    .align 5
.Lvoice4:
    voice4  .Lodd7, .Lback7
    voice4  .Lodd8, .Lback8
    subs    r2, r2, #2 << 20
    bpl     .Lvoice4
.Lvoice4_done:
    mov     r0, r12
    ldmfd   sp!, {r4-r11, pc}
    oddvoice4 .Lodd6, .Lback6
    oddvoice4 .Lodd7, .Lback7
    oddvoice4 .Lodd8, .Lback8
    .size nds_voice4, . - nds_voice4

@ void nds_pan(const int32_t *in, int32_t *mix, int n, int32_t gain[4])
@ r0 in  r1 mix  r2 frames  r3 gain  r4, r5 gains  r6, r7 their steps
    .global nds_pan
    .type nds_pan, %function
    .align 5
nds_pan:
    stmfd   sp!, {r4-r11, lr}
    ldmia   r3, {r4-r7}
    tst     r2, #1
    beq     .Lpan_even
    ldr     r8, [r0], #4
    ldmia   r1, {r10, r11}
    smlawt  r10, r8, r4, r10
    smlawt  r11, r8, r5, r11
    add     r4, r4, r6
    add     r5, r5, r7
    stmia   r1!, {r10, r11}
.Lpan_even:
    subs    r2, r2, #2
    bmi     .Lpan_done
    orrs    r8, r6, r7
    beq     .Lsteady
    .align 5
.Lglide:
    ldmia   r0!, {r8, r9}
    ldmia   r1, {r10-r12, lr}
    smlawt  r10, r8, r4, r10
    smlawt  r11, r8, r5, r11
    add     r4, r4, r6
    add     r5, r5, r7
    smlawt  r12, r9, r4, r12
    smlawt  lr, r9, r5, lr
    add     r4, r4, r6
    add     r5, r5, r7
    stmia   r1!, {r10-r12, lr}
    subs    r2, r2, #2
    bpl     .Lglide
    b       .Lpan_done
    .align 5
.Lsteady:
    ldmia   r0!, {r8, r9}
    ldmia   r1, {r10-r12, lr}
    smlawt  r10, r8, r4, r10
    smlawt  r11, r8, r5, r11
    smlawt  r12, r9, r4, r12
    smlawt  lr, r9, r5, lr
    subs    r2, r2, #2
    stmia   r1!, {r10-r12, lr}
    bpl     .Lsteady
.Lpan_done:
    stmia   r3, {r4, r5}
    ldmfd   sp!, {r4-r11, pc}
    .size nds_pan, . - nds_pan

@ int nds_round(const int32_t *mix, int16_t *out, int n)
@ r0 mix  r1 out  r2 samples left  r3 limit  r4-r7 samples  r8 rounding and offset  r9 offset  r10 samples
    .global nds_round
    .type nds_round, %function
    .align 5
nds_round:
    stmfd   sp!, {r4-r10, lr}
    mov     r10, r2
    mov     r3, #49152 << 11
    mov     r8, #24576 << 11
    add     r8, r8, #1024
    mov     r9, #24576
    subs    r2, r2, #4
    bmi     .Lround_done
    .align 5
.Lround:
    ldmia   r0!, {r4-r7}
    add     r4, r4, r8
    add     r5, r5, r8
    add     r6, r6, r8
    add     r7, r7, r8
    cmp     r4, r3
    cmplo   r5, r3
    cmplo   r6, r3
    cmplo   r7, r3
    bhs     .Lround_done
    rsb     r4, r9, r4, lsr #11
    rsb     r5, r9, r5, lsr #11
    rsb     r6, r9, r6, lsr #11
    rsb     r7, r9, r7, lsr #11
    strh    r4, [r1], #2
    strh    r5, [r1], #2
    strh    r6, [r1], #2
    strh    r7, [r1], #2
    subs    r2, r2, #4
    bpl     .Lround
.Lround_done:
    add     r2, r2, #4
    sub     r0, r10, r2
    ldmfd   sp!, {r4-r10, pc}
    .size nds_round, . - nds_round

@ void nds_adpcm(const uint8_t *src, int16_t *out, int n, const uint32_t (*rows)[8], int32_t state[2])
@ r0 src  r1 out  r2 samples  r3 rows  r4 value  r5 row  r6 word  r7 mask  r10 32767
@ A row has the eight changes of one step size, each with the offset of the next row.
.macro sample
    and     r8, r7, r6, lsl #2
    ldr     r8, [r5, r8]
    movs    r6, r6, lsr #4          @ Carry: down
    mov     r9, r8, lsl #16
    add     r5, r3, r8, lsr #16
    addcc   r4, r4, r9, lsr #16
    subcs   r4, r4, r9, lsr #16
    cmp     r4, r10
    movgt   r4, r10
    cmn     r4, r10                 @ The decoder ends at -32767
    rsblt   r4, r10, #0
    strh    r4, [r1], #2
.endm

    .global nds_adpcm
    .type nds_adpcm, %function
    .align 5
nds_adpcm:
    stmfd   sp!, {r4-r10, lr}
    ldr     lr, [sp, #32]
    ldmia   lr, {r4, r5}
    mov     r7, #0x1c
    mov     r10, #0x7f00
    orr     r10, r10, #0xff
    add     r5, r3, r5, lsl #5
    subs    r2, r2, #8
    bmi     .Ladpcm_done
    .align 5
.Ladpcm:
    ldr     r6, [r0], #4
    .rept 8
    sample
    .endr
    subs    r2, r2, #8
    bpl     .Ladpcm
.Ladpcm_done:
    sub     r5, r5, r3
    mov     r5, r5, lsr #5
    stmia   lr, {r4, r5}
    ldmfd   sp!, {r4-r10, pc}
    .size nds_adpcm, . - nds_adpcm
