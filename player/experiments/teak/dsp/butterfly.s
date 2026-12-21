// Radix-2 butterflies sharing a twiddle. r0/r1 advance 4*half words.
// A0L, A1L = first pair, B0L = Q15 twiddle pointer, B1L = count.
// Exact rounding agrees with the ARM9 spectrum reference. The window
// and per-stage scaling bound both components and the accumulator.
.text
.globl butterfly
.type butterfly,@function
butterfly:
    push y0
    push r0
    push r1
    push r2
    push r3
    push r4
    push r5
    push r6
    mov a0l, r0
    mov a1l, r1
    mov b1l, r5
    mov b0l, r2
    mov [r2++], b0l
    mov [r2], b1l
    mov r1, a0
    sub r0, a0
    add a0, a0
    dec a0, always
    mov a0l, r6
.Lnext:
    mov [r1++], r2
    mov [r1--], r3
    mov b0l, y0
    .short 0x8042   // mpy y0, r2
    .short 0x5b0b   // mov p0, a0
    mov b1l, y0
    .short 0x8043   // mpy y0, r3
    .short 0x5b2b   // mov p0, a1
    add a1, a0
    add 0x4000, a0
    shfi a0, a0, -15
    mov a0l, r4
    .short 0x8042   // mpy y0, r2
    .short 0x5b2b   // mov p0, a1
    mov b0l, y0
    .short 0x8043   // mpy y0, r3
    .short 0x5b0b   // mov p0, a0
    sub a1, a0
    add 0x4000, a0
    shfi a0, a0, -15
    mov a0l, r2
    mov [r0], a0
    mov [r0], a1
    inc a0, always
    inc a1, always
    add r4, a0
    sub r4, a1
    shfi a0, a0, -1
    shfi a1, a1, -1
    mov a0l, [r0++]
    mov a1l, [r1++]
    mov [r0], a0
    mov [r0], a1
    inc a0, always
    inc a1, always
    add r2, a0
    sub r2, a1
    shfi a0, a0, -1
    shfi a1, a1, -1
    mov a0l, [r0]
    mov a1l, [r1]
    mov r0, a0
    mov r1, a1
    add r6, a0
    add r6, a1
    mov a0l, r0
    mov a1l, r1
    mov r5, a0
    dec a0, always
    mov a0l, r5
    cmp 0x0, a0
    br .Lnext, neq
    pop r6
    pop r5
    pop r4
    pop r3
    pop r2
    pop r1
    pop r0
    pop y0
    ret always
