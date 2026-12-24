@ GameCube and Wii ADPCM for ARMv5TE. stream.c has the same function in C.

    .arch armv5te
    .syntax unified
    .arm
    .text

@ void stream_dsp_frames(const uint8_t *src, int16_t *out, int frames, int step, const int16_t *coef, stream_hist_t *h)
@ r0 src  r1 out  r2 frames  r3 step in bytes  r4 coefficient pair  r5, r6 last two samples
@ r7 data word  r8 shift  r9 0xf0000000  r10 0x7fff  r11 1024  r12, lr scratch

@ One sample into \b, from the nibble that ends up on top after the shift.
.macro sample a, b, left
    smlabb  r12, r4, \a, r11
    and     lr, r9, r7, lsl #\left
    smlatb  r12, r4, \b, r12
    add     r12, r12, lr, asr r8
    mov     \b, r12, asr #11
    add     lr, \b, #0x8000
    cmp     lr, #0x10000
    eorhs   \b, r10, \b, asr #31
    strh    \b, [r1], r3
.endm

    .global stream_dsp_frames
    .type stream_dsp_frames, %function
    .align 5
stream_dsp_frames:
    stmfd   sp!, {r4-r11, lr}
    subs    r2, r2, #1
    bmi     .Ldone
    ldr     r12, [sp, #40]
    mov     r3, r3, lsl #1
    ldmia   r12, {r5, r6}
    mov     r9, #0xf0000000
    mov     r10, #0x7f00
    orr     r10, r10, #0xff
    mov     r11, #1024
    .align 5
.Lframe:
    ldr     r7, [r0], #4
    ldr     lr, [sp, #36]
    and     r12, r7, #0x70
    and     r8, r7, #15
    ldr     r4, [lr, r12, lsr #2]
    rsb     r8, r8, #17
    pld     [r0, #28]
    sample  r5, r6, 16
    sample  r6, r5, 20
    sample  r5, r6, 8
    sample  r6, r5, 12
    sample  r5, r6, 0
    sample  r6, r5, 4
    ldr     r7, [r0], #4
    sample  r5, r6, 24
    sample  r6, r5, 28
    sample  r5, r6, 16
    sample  r6, r5, 20
    sample  r5, r6, 8
    sample  r6, r5, 12
    sample  r5, r6, 0
    sample  r6, r5, 4
    subs    r2, r2, #1
    bpl     .Lframe
    ldr     r12, [sp, #40]
    stmia   r12, {r5, r6}
.Ldone:
    ldmfd   sp!, {r4-r11, pc}
    .size stream_dsp_frames, . - stream_dsp_frames
