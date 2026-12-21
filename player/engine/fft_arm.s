@ ARM946E-S: stages 2..10 of a 1024-point, Q15, stereo FFT.
@ r0 = aligned {s16 real, s16 imaginary} bins in bit-reversed order
@      after the first butterfly, r1 = 257-entry quarter wave.
@ The reference in analyzer.c uses the same rounding at each stage.
@ No twiddle scratch or callouts. Preserve the caller's registers (40 B).
    .syntax unified
    .text
    .arm
    .align 2
    .global fft_stages_arm9
    .type fft_stages_arm9, %function
fft_stages_arm9:
    push    {r1,r4-r11,lr}
    add     r3,r0,#4096              @ end of bins
    mov     r2,#16                   @ butterfly group size in bytes
    mov     r6,#16384                @ Q15 rounding
.Lstage:
    mov     r12,#0
    sub     lr,r3,#4096
.Lphase:
    ldr     r9,[sp]                  @ sine quarter wave
    bic     r8,r12,#512
    rsb     r7,r8,#512
    ldrh    r10,[r9,r7]              @ c
    ldrh    r11,[r9,r8]              @ s
    tst     r12,#512
    rsbne   r7,r11,#0                @ second quadrant (-s, c)
    movne   r11,r10
    movne   r10,r7
    mov     r5,r10,lsl #16
    mov     r4,r5,lsr #16
    orr     r4,r4,r11,lsl #16        @ packed (c, s)
    rsbs    r7,r11,#0
    addne   r5,r5,#65536             @ -s borrows iff s != 0
    add     r5,r5,r7                 @ packed (-s, c)
    mov     r0,lr
    add     r1,r0,r2,lsr #1
.Lpair:
    ldr     r7,[r1]                  @ b in one word
    ldrsh   r8,[r0]
    ldrsh   r9,[r0,#2]
    smlabb  r10,r7,r4,r6
    smlabb  r11,r7,r5,r6
    smlatt  r10,r7,r4,r10            @ bx*c + by*s + 16384
    smlatt  r11,r7,r5,r11            @ by*c - bx*s + 16384
    add     r8,r8,#1
    add     r9,r9,#1
    add     r7,r8,r10,asr #15
    sub     r8,r8,r10,asr #15
    add     r10,r9,r11,asr #15
    sub     r9,r9,r11,asr #15
    mov     r7,r7,asr #1
    mov     r8,r8,asr #1
    mov     r10,r10,asr #1
    mov     r9,r9,asr #1
    strh    r10,[r0,#2]
    strh    r9,[r1,#2]
    strh    r7,[r0],r2
    strh    r8,[r1],r2
    cmp     r0,r3
    blo     .Lpair
    add     lr,lr,#4
    clz     r7,r2
    sub     r7,r7,#18                @ 13 - log2(group size)
    mov     r8,#1
    add     r12,r12,r8,lsl r7        @ phase += 8192/group size
    cmp     r12,#1024
    blo     .Lphase
    mov     r2,r2,lsl #1
    cmp     r2,#4096
    bls     .Lstage
    pop     {r1,r4-r11,pc}
    .size fft_stages_arm9, . - fft_stages_arm9
