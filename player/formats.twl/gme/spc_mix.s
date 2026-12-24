@ Loops of the Super Nintendo's sound chip for ARMv5TE. spc_dsp.c has the same in C.
@ After Spc_Dsp of Game_Music_Emu 0.6.6, Copyright (C) 2007 Shay Green, LGPL 2.1 or later (LICENSE).
    .arch armv5te
    .syntax unified
    .arm
    .text

@ Limits \x to 16 bits. \max is 32767.
    .macro  CLAMP x, max, t
    mov     \t, \x, asr #15
    teq     \t, \x, asr #31
    eorne   \x, \max, \x, asr #31
    .endm

@ int spc_mix(const int32_t *in, uint32_t pos, uint32_t pitch, const run_t *q)
@ r1 position  r2 pitch  r3 to  r4 level | samples left << 16
@ r5 volumes  r6 gauss  r7 gauss + 510  r8 mask  r0, r9-r12, lr scratch
@ Stack: in, envelope
    .global spc_mix
    .type   spc_mix, %function
    .balign 32
spc_mix:
    push    {r4-r11, lr}
    ldmia   r3, {r3, r5, r9}
    ldr     r6, =spc_gauss
    mov     r8, #0x3fc
    add     r7, r6, #1020
    ldr     r4, [r9], #4
    str     r9, [sp, #-4]!
    str     r0, [sp, #-4]!
    cmp     r4, #0
    bmi     2f
    .macro  MIX fall
1:  and     r9, r8, r1, lsr #2
    ldr     lr, [sp]
    mov     r10, r1, lsr #12
    ldr     r0, [r6, r9]                @ Factors of the first two
    ldr     r9, [r7, -r9]               @ and of the last two, the other way round
    add     lr, lr, r10, lsl #2
    ldmia   lr, {r10, r11, r12, lr}
    add     r1, r1, r2
    smulbb  r10, r10, r0
    smlabt  r10, r11, r0, r10
    smlabt  r10, r12, r9, r10
    smlabb  r10, lr, r9, r10
    ldmia   r3, {r11, r12}
    mov     r10, r10, asr #11
    smulbb  r0, r10, r4
    .if \fall
    sub     r4, r4, #8
    .endif
    mov     r0, r0, asr #11
    smlabb  r11, r0, r5, r11
    smlabt  r12, r0, r5, r12
    subs    r4, r4, #1 << 16
    stmia   r3!, {r11, r12}
    bpl     1b
    .endm
    MIX     0
    ldr     r9, [sp, #4]
    ldr     r4, [r9], #4
    str     r9, [sp, #4]
    cmp     r4, #0
    bpl     1b
    tst     r4, #1 << 30
    bne     3f
2:  bic     r4, r4, #1 << 31
    MIX     1                           @ Always the last
3:  add     sp, sp, #8
    pop     {r4-r11, pc}
    .ltorg
    .size   spc_mix, . - spc_mix

@ void spc_decode(int32_t *to, const uint8_t *p, unsigned header, int groups)
@ r0 to  r1 p  r2 shift  r3 groups << 2  r4 the last sample  r5 the one before
@ r6 nibbles  r7 32767  r8 mask  r9, r10 scratch
    .macro  DECODE filter
1:  ldrb    r6, [r1], #1
    ldrb    r9, [r1], #1
    mov     r6, r6, lsl #24
    orr     r6, r6, r9, lsl #16
2:  and     r9, r8, r6
    mov     r9, r9, asr r2
    .if \filter == 1
    rsb     r10, r4, #0
    add     r9, r9, r4, asr #1
    add     r9, r9, r10, asr #5
    .elseif \filter == 2
    add     r9, r9, r4
    sub     r9, r9, r5, asr #1
    sub     r10, r4, r4, lsl #2
    add     r9, r9, r5, asr #5
    add     r9, r9, r10, asr #6
    .elseif \filter == 3
    add     r9, r9, r4
    mov     r5, r5, asr #1
    sub     r10, r4, r4, lsl #3
    sub     r9, r9, r5
    add     r10, r10, r10
    add     r10, r10, r4
    add     r5, r5, r5, lsl #1
    add     r9, r9, r10, asr #7
    add     r9, r9, r5, asr #4
    .endif
    .if \filter
    mov     r5, r4
    CLAMP   r9, r7, r10
    .endif
    mov     r4, r9, lsl #17
    mov     r4, r4, asr #16
    mov     r6, r6, lsl #4
    str     r4, [r0], #4
    adds    r3, r3, #1 << 30
    bcc     2b
    subs    r3, r3, #1
    bne     1b
    pop     {r4-r10, pc}
    .endm

    .global spc_decode
    .type   spc_decode, %function
spc_decode:
    push    {r4-r10, lr}
    ldmdb   r0, {r5, r9}
    ldr     r7, =32767
    mov     r8, #0xf0000000
    mov     r4, r9
    mov     r10, r2, lsr #4
    and     r9, r2, #12
    cmp     r10, #12
    rsb     r2, r10, #29
    movhi   r2, #20                     @ Only the sign
    movhi   r8, #0x80000000
    add     pc, pc, r9
    nop
    b       d0
    b       d1
    b       d2
    b       d3
d0: DECODE  0
d1: DECODE  1
d2: DECODE  2
d3: DECODE  3
    .ltorg
    .size   spc_decode, . - spc_decode

@ void spc_echo(const echo_t *e, uint32_t *hist, uint32_t *ram, const int32_t (*dry)[2], bool write)
@ r0 hist  r1 ram  lr dry  r2, r3 echo  r9-r12 factors, then scratch
@ Stack: copy of *e
    .macro  ECHO write
1:  ldr     r4, [r1], #4
    ldmia   sp, {r9-r12}
    str     r4, [r0, #28]
    ldmia   r0!, {r5-r8}
    smulbb  r2, r5, r9
    smultb  r3, r5, r9
    smlabt  r2, r6, r9, r2
    smlatt  r3, r6, r9, r3
    smlabb  r2, r7, r10, r2
    smlatb  r3, r7, r10, r3
    smlabt  r2, r8, r10, r2
    smlatt  r3, r8, r10, r3
    ldmia   r0, {r5-r7}
    sub     r0, r0, #12
    smlabb  r2, r5, r11, r2
    smlatb  r3, r5, r11, r3
    smlabt  r2, r6, r11, r2
    smlatt  r3, r6, r11, r3
    smlabb  r2, r7, r12, r2
    smlatb  r3, r7, r12, r3
    smlabt  r2, r4, r12, r2
    smlatt  r3, r4, r12, r3
    ldr     r7, [lr, #SPC_BLOCK * 8]
    ldr     r8, [lr, #SPC_BLOCK * 8 + 4]
    ldmia   lr!, {r5, r6}
    ldr     r9, =32767
    .if \write
    ldr     r10, [sp, #16]
    add     r5, r5, r7
    add     r6, r6, r8
    mul     r11, r2, r10
    mul     r12, r3, r10
    mov     r11, r11, asr #14
    add     r11, r11, r7, asr #7
    mov     r12, r12, asr #14
    add     r12, r12, r8, asr #7
    CLAMP   r11, r9, r4
    CLAMP   r12, r9, r4
    mov     r11, r11, lsl #16
    mov     r12, r12, lsl #16
    orr     r12, r12, r11, lsr #16
    str     r12, [r1, #-4]
    .else
    add     r5, r5, r7
    add     r6, r6, r8
    .endif
    add     r4, sp, #20
    ldmia   r4, {r7, r8, r10, r11, r12}
    mul     r5, r7, r5
    mul     r6, r8, r6
    mla     r5, r2, r10, r5
    mla     r6, r3, r11, r6
    mov     r5, r5, asr #14
    mov     r6, r6, asr #14
    CLAMP   r5, r9, r4
    CLAMP   r6, r9, r4
    mov     r5, r5, lsl #16
    mov     r6, r6, lsl #16
    orr     r6, r6, r5, lsr #16
    ldr     r4, [sp, #40]
    str     r6, [r12], #4
    str     r12, [sp, #36]
    cmp     lr, r4
    blo     1b
    add     sp, sp, #44
    pop     {r4-r11, pc}
    .endm

    .equ    SPC_BLOCK, 32
    .global spc_echo
    .type   spc_echo, %function
spc_echo:
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]
    mov     lr, r3
    sub     sp, sp, #44
    ldmia   r0!, {r4-r11}
    stmia   sp, {r4-r11}
    ldmia   r0, {r4-r6}
    add     r7, sp, #32
    stmia   r7, {r4-r6}
    mov     r0, r1
    mov     r1, r2
    cmp     r12, #0
    beq     3f
    ECHO    1
3:  ECHO    0
    .ltorg
    .size   spc_echo, . - spc_echo
