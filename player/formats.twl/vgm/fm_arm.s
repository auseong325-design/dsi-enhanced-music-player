@ Operator loops of the FM engine for ARMv5TE. fm.c has the same in C.
    .arch armv5te
    .syntax unified
    .arm
    .text

@ void fm_*(fm_run_t *run), see fm_kernel.h
@ r0 power  r1 phase  r2 step  r3 wave  r4 attenuation << 3
@ r5 samples left << 8 | feedback shift  r6 old output  r7 out
@ r8 modulation, or the last output  r9 index mask 1FE  r10-r12 scratch
@ lr in, or the output before the last
@ Stack: +0 run, +4 next segment

    .equ PLAIN, 0
    .equ MOD, 1
    .equ FB, 2

@ One sample into \v. \keep is the sample to store while the table answers.
@ The carry flag has the sign.
    .macro  SAMPLE wave, mod, add, v, keep=none, last=r8, prev=lr
    .if \mod == FB
#ifdef MUSIC_NTR
    add     r10, \last, \last, lsl #1      @ FM_THIN, see fm.h
    add     r10, r10, \prev
#else
    add     r10, \last, \prev
#endif
    add     r1, r1, r2
    mov     r10, r10, asr r5
    add     r12, r1, r10, lsl #22
    .elseif \mod == MOD
    mov     r8, r8, asr #1
    add     r1, r1, r2
    add     r12, r1, r8, lsl #22
    .else
    add     r1, r1, r2
    .endif
    .if \wave
    .if \mod == PLAIN
    mov     r10, r1, lsr #22
    .else
    mov     r10, r12, lsr #22
    .endif
    add     r10, r3, r10, lsl #1
    ldrh    r10, [r10]
    .else
    .if \mod == PLAIN
    movs    r10, r1, lsl #1
    .else
    movs    r10, r12, lsl #1
    .endif
    mvnmi   r10, r10
    and     r10, r9, r10, lsr #22
    ldrh    r10, [r3, r10]
    .endif
    .if \mod == MOD
    ldr     r8, [lr], #4
    .endif
    .ifnc \keep, none
    str     \keep, [r7], #4
    .endif
    .if \wave
    movs    r12, r10, lsr #1
    .endif
    add     r10, r10, r4
    and     r12, r9, r10
    ldrh    r12, [r0, r12]
    mov     r10, r10, lsr #9
    .if \add && \mod != FB
    ldr     r6, [r7]
    .endif
    mov     \v, r12, lsr r10
    .if \add && \mod != FB
    addcc   \v, r6, \v
    subcs   \v, r6, \v
    .else
    rsbcs   \v, \v, #0
    .endif
    .endm

    .macro  KERNEL name, wave, mod, add
    .global \name
    .type \name, %function
    .align 5
\name:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    str     r0, [sp]
    mov     r5, #0
    ldr     r6, [r0, #16]
    ldr     r7, [r0, #20]
    .if \mod == MOD
    ldr     lr, [r0, #24]
    ldr     r8, [lr], #4
    .elseif \mod == FB
    ldr     r5, [r0, #36]
    ldr     r8, [r0, #28]
    ldr     lr, [r0, #32]
    .endif
    ldmia   r0, {r1-r3, r10}
    mov     r0, r10
    mov     r9, #0x1fc
    orr     r9, r9, #2
    ldr     r12, [r6], #4
1:  @ Next segment
    str     r6, [sp, #4]
    mov     r4, r12, lsr #13
    and     r12, r12, #255
    orr     r5, r5, r12, lsl #8
    .if \mod == FB
    subs    r5, r5, #0x200
    blt     3f
2:
    .if \add
    SAMPLE  \wave, \mod, \add, lr
    ldr     r6, [r7]
    ldr     r11, [r7, #4]
    add     r6, r6, lr
    SAMPLE  \wave, \mod, \add, r8, r6, lr, r8
    add     r11, r11, r8
    str     r11, [r7], #4
    .else
    SAMPLE  \wave, \mod, \add, lr
    SAMPLE  \wave, \mod, \add, r8, lr, lr, r8
    str     r8, [r7], #4
    .endif
    subs    r5, r5, #0x200
    bge     2b
3:  @ The last one leaves the two outputs the other way round
    tst     r5, #0x100
    beq     4f
    SAMPLE  \wave, \mod, \add, r11
    mov     lr, r8
    mov     r8, r11
    .if \add
    ldr     r6, [r7]
    add     r11, r11, r6
    .endif
    str     r11, [r7], #4
4:
    .else
    subs    r5, r5, #0x400
    blt     3f
2:
    SAMPLE  \wave, \mod, \add, r11
    SAMPLE  \wave, \mod, \add, r11, r11
    SAMPLE  \wave, \mod, \add, r11, r11
    SAMPLE  \wave, \mod, \add, r11, r11
    str     r11, [r7], #4
    subs    r5, r5, #0x400
    bge     2b
3:
    adds    r5, r5, #0x400
    ble     5f
4:
    SAMPLE  \wave, \mod, \add, r11
    str     r11, [r7], #4
    subs    r5, r5, #0x100
    bgt     4b
5:
    .endif
    ldr     r6, [sp, #4]
    and     r5, r5, #255
    ldr     r12, [r6], #4
    cmp     r12, #0
    bne     1b
    ldr     r0, [sp]
    str     r1, [r0]
    str     r6, [r0, #16]
    str     r7, [r0, #20]
    .if \mod == MOD
    sub     lr, lr, #4
    str     lr, [r0, #24]
    .elseif \mod == FB
    str     r8, [r0, #28]
    str     lr, [r0, #32]
    .endif
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}
    .size \name, . - \name
    .endm

    KERNEL  fm_sine_plain_set, 0, PLAIN, 0
    KERNEL  fm_sine_plain_add, 0, PLAIN, 1
    KERNEL  fm_sine_mod_set, 0, MOD, 0
    KERNEL  fm_sine_mod_add, 0, MOD, 1
    KERNEL  fm_sine_fb_set, 0, FB, 0
    KERNEL  fm_sine_fb_add, 0, FB, 1
    KERNEL  fm_wave_plain_set, 1, PLAIN, 0
    KERNEL  fm_wave_plain_add, 1, PLAIN, 1
    KERNEL  fm_wave_mod_set, 1, MOD, 0
    KERNEL  fm_wave_mod_add, 1, MOD, 1
    KERNEL  fm_wave_fb_set, 1, FB, 0
    KERNEL  fm_wave_fb_add, 1, FB, 1

@ void fm_tone_*(fm_run_t *run): one table and a multiply
@ r0 gains  r1 phase  r2 step  r3 wave  r4 gain  r5 samples left
@ r6 r10 sums  r7 out  r8 r12 samples  r9 index mask  r11 scratch  lr in

@ The phase of the next sample. Two instructions of room before the last sample is ready.
    .macro  TURN v, mod, before=none
    add     r1, r1, r2
    .if \mod
    mov     \v, \v, asr #1
    .endif
    .ifnc \before, none
    rsbcs   \before, \before, #0
    .endif
    .if \mod
    add     \v, r1, \v, lsl #22
    .endif
    .endm

    .macro  LOOK v, mod, full
    .if \full
    .if \mod
    and     \v, r9, \v, lsr #21
    .else
    and     \v, r9, r1, lsr #21
    .endif
    ldrsh   \v, [r3, \v]
    .else
    .if \mod
    movs    \v, \v, lsl #1
    .else
    movs    \v, r1, lsl #1
    .endif
    mvnmi   \v, \v
    and     \v, r9, \v, lsr #22
    ldrh    \v, [r3, \v]
    .endif
    .endm

    .macro  PAIR mod, full
    .if \mod
    ldmia   lr!, {r8, r12}
    .endif
    TURN    r8, \mod
    LOOK    r8, \mod, \full
    .if \full
    TURN    r12, \mod
    .else
    TURN    r12, \mod, r8
    .endif
    LOOK    r12, \mod, \full
    ldmia   r7, {r6, r10}
    .if !\full
    rsbcs   r12, r12, #0
    .endif
    smlawb  r6, r4, r8, r6
    smlawb  r10, r4, r12, r10
    stmia   r7!, {r6, r10}
    .endm

    .macro  TONE name, mod, full
    .global \name
    .type \name, %function
    .align 5
\name:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    str     r0, [sp]
    ldr     r6, [r0, #16]
    ldr     r7, [r0, #20]
    ldr     lr, [r0, #24]
    ldmia   r0, {r1-r3, r10}
    mov     r0, r10
    .if \full
    mov     r9, #0x7f0
    orr     r9, r9, #0xe
    .else
    mov     r9, #0x1fc
    orr     r9, r9, #2
    .endif
    ldr     r12, [r6], #4
1:  @ Next segment
    mov     r11, r12, lsr #16
    and     r4, r11, #63
    ldr     r4, [r0, r4, lsl #2]
    mov     r11, r11, lsr #6
    str     r6, [sp, #4]
    mov     r4, r4, lsr r11
    cmp     r12, #0x3800000
    movhs   r4, #0
    and     r5, r12, #255
    subs    r5, r5, #4
    blt     3f
2:
    PAIR    \mod, \full
    PAIR    \mod, \full
    subs    r5, r5, #4
    bge     2b
3:
    tst     r5, #2
    beq     4f
    PAIR    \mod, \full
4:
    tst     r5, #1
    beq     5f
    .if \mod
    ldr     r8, [lr], #4
    .endif
    TURN    r8, \mod
    LOOK    r8, \mod, \full
    ldr     r6, [r7]
    .if !\full
    rsbcs   r8, r8, #0
    .endif
    smlawb  r6, r4, r8, r6
    str     r6, [r7], #4
5:
    ldr     r6, [sp, #4]
    ldr     r12, [r6], #4
    cmp     r12, #0
    bne     1b
    ldr     r0, [sp]
    str     r1, [r0]
    str     r6, [r0, #16]
    str     r7, [r0, #20]
    str     lr, [r0, #24]
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}
    .size \name, . - \name
    .endm

    TONE    fm_tone_plain, 0, 0
    TONE    fm_tone_mod, 1, 0
    TONE    fm_full_plain, 0, 1
    TONE    fm_full_mod, 1, 1
