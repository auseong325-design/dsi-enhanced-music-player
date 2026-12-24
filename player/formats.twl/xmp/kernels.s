@ Inner loops of the mixer in ARMv5TE. The C versions in kernels.c are the reference,
@ results are the same bit for bit.
#ifdef __arm__
    .syntax unified
    .arm
    .text

    .macro  begin name
    .global \name
    .type   \name, %function
    .balign 32
\name:
    .endm

@ ---- Interpolation ----
@ r0 out, r1 sample, r2 fraction, r4 step of the fraction, r5 volumes, r6 table.
@ The low 9 bits of r2 count up to the end of the run: 23 bits of fraction are enough.
@ Two loops each: "up" for steps below one keeps the samples around the position in
@ registers and loads one when the position moves on. "any" loads all of them for every
@ frame and has the whole step in lr.
@ wide: 16-bit samples. direct: adds to the stereo output, else stores a mono run.

    .macro  load reg, index, wide
    .if \wide
    ldrsh   \reg, [r1, #(\index) * 2]
    .else
    ldrsb   \reg, [r1, #(\index)]
    .endif
    .endm

    .macro  advance wide
    adds    r2, r2, r4
    .if \wide
    add     r1, r1, lr
    addcs   r1, r1, #2
    .else
    adc     r1, r1, lr
    .endif
    .endm

    .macro  output direct, v, a, b
    .if \direct
    ldmia   r0, {\a, \b}
    smlawb  \a, \v, r5, \a
    smlawt  \b, \v, r5, \b
    stmia   r0!, {\a, \b}
    .else
    str     \v, [r0], #4
    .endif
    .endm

    .macro  output2 direct, v, w, a, b, c, d
    .if \direct
    ldmia   r0, {\a, \b, \c, \d}
    smlawb  \a, \v, r5, \a
    smlawt  \b, \v, r5, \b
    smlawb  \c, \w, r5, \c
    smlawt  \d, \w, r5, \d
    stmia   r0!, {\a, \b, \c, \d}
    .else
    stmia   r0!, {\v, \w}
    .endif
    .endm

    @ up: r7 this sample << 14, r8 the next one, r9 the difference << 15
    .macro  linear_first wide
    load    r7, 0, \wide
    load    r8, 1, \wide
    add     r1, r1, #(2 << \wide)
    mov     r7, r7, lsl #(22 - 8 * \wide)
    rsb     r9, r7, r8, lsl #(22 - 8 * \wide)
    mov     r9, r9, lsl #1
    .endm
    .macro  linear_value v, wide
    mov     \v, r2, lsr #17
    smlawb  \v, r9, \v, r7
    adds    r2, r2, r4
    movcs   r7, r8, lsl #(22 - 8 * \wide)
    .if \wide
    ldrshcs r8, [r1], #2
    .else
    ldrsbcs r8, [r1], #1
    .endif
    rsbcs   r9, r7, r8, lsl #(22 - 8 * \wide)
    movcs   r9, r9, lsl #1
    .endm
    .macro  linear_up1 wide, direct
    linear_value r10, \wide
    output  \direct, r10, r11, r12
    .endm
    .macro  linear_up2 wide, direct
    linear_value r6, \wide
    linear_value r10, \wide
    output2 \direct, r6, r10, r3, r11, r12, lr
    .endm

    .macro  linear_load v, wide
    load    \v, 0, \wide
    load    r8, 1, \wide
    mov     r10, r2, lsr #17
    advance \wide
    mov     \v, \v, lsl #(22 - 8 * \wide)
    rsb     r8, \v, r8, lsl #(22 - 8 * \wide)
    mov     r8, r8, lsl #1
    smlawb  \v, r8, r10, \v
    .endm
    .macro  linear_any1 wide, direct
    linear_load r7, \wide
    output  \direct, r7, r11, r12
    .endm
    .macro  linear_any2 wide, direct
    linear_load r6, \wide
    linear_load r7, \wide
    output2 \direct, r6, r7, r3, r9, r11, r12
    .endm

    @ up: r7 and r8 the samples -1..2 in pairs
    .macro  spline_next wide, cond
    mov\cond r7, r7, lsr #16
    orr\cond r7, r7, r8, lsl #16
    mov\cond r8, r8, lsr #16
    .if \wide
    ldrh\cond r9, [r1], #2
    orr\cond r8, r8, r9, lsl #16
    .else
    ldrb\cond r9, [r1], #1
    orr\cond r8, r8, r9, lsl #24
    .endif
    .endm
    .macro  spline_first wide
    sub     r1, r1, #(1 << \wide)
    .rept   4
    spline_next \wide, al
    .endr
    .endm
    .macro  spline_value v, wide
    mov     r11, r2, lsr #25
    add     r11, r6, r11, lsl #3
    ldmia   r11, {r11, r12}
    adds    r2, r2, r4
    smulbb  \v, r7, r11
    smlatt  \v, r7, r11, \v
    smlabb  \v, r8, r12, \v
    smlatt  \v, r8, r12, \v
    spline_next \wide, cs
    .endm
    .macro  spline_up1 wide, direct
    spline_value r10, \wide
    output  \direct, r10, r11, r12
    .endm
    .macro  spline_up2 wide, direct
    spline_value r3, \wide
    spline_value r10, \wide
    output2 \direct, r3, r10, r9, r11, r12, lr
    .endm

    .macro  spline_load v, wide
    mov     r11, r2, lsr #25
    add     r11, r6, r11, lsl #3
    load    r7, -1, \wide
    load    r8, 0, \wide
    load    r9, 1, \wide
    load    r10, 2, \wide
    ldmia   r11, {r11, r12}
    advance \wide
    smulbb  r7, r7, r11
    smlabt  r7, r8, r11, r7
    smlabb  r7, r9, r12, r7
    .if \wide
    smlabt  \v, r10, r12, r7
    .else
    smlabt  r7, r10, r12, r7
    mov     \v, r7, lsl #8
    .endif
    .endm
    .macro  spline_any1 wide, direct
    spline_load r3, \wide
    output  \direct, r3, r11, r12
    .endm
    .macro  spline_any2 wide, direct
    spline_load r3, \wide
    .if \direct
    str     r3, [sp, #-4]!
    .else
    str     r3, [r0], #4
    .endif
    spline_load r3, \wide
    .if \direct
    ldr     r7, [sp], #4
    output2 1, r7, r3, r8, r9, r10, r11
    .else
    str     r3, [r0], #4
    .endif
    .endm

    .macro  rounds one, two, wide, direct
    tst     r2, #1
    beq     1f
    \one \wide, \direct
1:  tst     r2, #2
    beq     2f
    \two \wide, \direct
2:  movs    r11, r2, lsl #23
    beq     4f
3:  \two   \wide, \direct
    \two   \wide, \direct
    tst     r2, #0x1fc
    bne     3b
4:
    .endm

    @ up, any: the registers that have the last value
    .macro  interpolator name, kind, up, any, wide, direct
    begin   \name
    .if \direct
    ldr     r12, [sp]
    .endif
    push    {r4-r11, lr}
    ldmia   r2, {r2, r4, r5, r6}
    mov     r4, r4, lsr #9
    mov     r2, r2, lsr #9
    mov     r4, r4, lsl #9
    rsb     r3, r3, #512
    add     r2, r3, r2, lsl #9
    movs    lr, r5
    add     r4, r4, #1
    mov     r5, r12
    bne     5f
    \kind\()_first \wide
    rounds  \kind\()_up1, \kind\()_up2, \wide, \direct
    mov     r0, \up
    pop     {r4-r11, pc}
5:
    .if \wide
    mov     lr, lr, lsl #1
    .endif
    rounds  \kind\()_any1, \kind\()_any2, \wide, \direct
    mov     r0, \any
    pop     {r4-r11, pc}
    .size   \name, . - \name
    .endm

    interpolator xmp_linear8, linear, r10, r7, 0, 0
    interpolator xmp_linear16, linear, r10, r7, 1, 0
    interpolator xmp_spline8, spline, r10, r3, 0, 0
    interpolator xmp_spline16, spline, r10, r3, 1, 0
    interpolator xmp_linear8_mix, linear, r10, r7, 0, 1
    interpolator xmp_linear16_mix, linear, r10, r7, 1, 1
    interpolator xmp_spline8_mix, spline, r10, r3, 0, 1
    interpolator xmp_spline16_mix, spline, r10, r3, 1, 1

@ ---- Windowed sinc ----
@ r0 out, r1 sample, r2 fraction, r4 its step, r5 table. The count is on the stack.
@ up: r6-r9 the samples -3..4 in pairs

    .macro  shift_in wide
    mov     r6, r6, lsr #16
    orr     r6, r6, r7, lsl #16
    mov     r7, r7, lsr #16
    orr     r7, r7, r8, lsl #16
    mov     r8, r8, lsr #16
    orr     r8, r8, r9, lsl #16
    .if \wide
    ldrsh   r3, [r1], #2
    mov     r9, r9, lsr #16
    orr     r9, r9, r3, lsl #16
    .else
    ldrsb   r3, [r1], #1
    mov     r9, r9, lsr #16
    orr     r9, r9, r3, lsl #24
    .endif
    .endm

    .macro  sinc_up wide
    mov     r3, r2, lsr #26
    add     r3, r5, r3, lsl #4
    ldmia   r3!, {r10, r11}
    smulbb  r12, r6, r10
    smlatt  r12, r6, r10, r12
    smlabb  r12, r7, r11, r12
    smlatt  r12, r7, r11, r12
    ldmia   r3!, {r10, r11}
    smlabb  r12, r8, r10, r12
    smlatt  r12, r8, r10, r12
    smlabb  r12, r9, r11, r12
    smlatt  r12, r9, r11, r12
    ldmia   r3!, {r10, r11}
    smulbb  lr, r6, r10
    smlatt  lr, r6, r10, lr
    smlabb  lr, r7, r11, lr
    smlatt  lr, r7, r11, lr
    ldmia   r3, {r10, r11}
    smlabb  lr, r8, r10, lr
    smlatt  lr, r8, r10, lr
    smlabb  lr, r9, r11, lr
    smlatt  lr, r9, r11, lr
    mov     r3, r2, lsl #6
    mov     r3, r3, lsr #17
    sub     lr, lr, r12
    mov     lr, lr, lsl #1
    smlawb  r12, lr, r3, r12
    adds    r2, r2, r4
    str     r12, [r0], #4
    bcc     9f
    shift_in \wide
9:
    .endm

    .macro  sinc_function name, wide
    begin   \name
    push    {r3-r11, lr}
    ldmia   r2, {r2, r4, r5, r6}
    cmp     r5, #0
    bne     5f
    mov     r5, r6
    sub     r1, r1, #(3 << \wide)
    mov     r12, #8
1:  shift_in \wide
    subs    r12, r12, #1
    bne     1b
2:  sinc_up \wide
    ldr     r3, [sp]
    subs    r3, r3, #1
    str     r3, [sp]
    bne     2b
    pop     {r3-r11, pc}
    @ Steps of one and more: r3 count, r5 step, r6 table
5:
    .if \wide
    mov     r5, r5, lsl #1
    .endif
6:  mov     r7, r2, lsr #26
    add     r7, r6, r7, lsl #4
    .irp    index, -3, -1, 1, 3
    load    r8, \index, \wide
    load    r9, \index + 1, \wide
    ldr     r11, [r7, #16]
    ldr     r10, [r7], #4
    .if \index == -3
    smulbb  lr, r8, r11
    smulbb  r12, r8, r10
    .else
    smlabb  lr, r8, r11, lr
    smlabb  r12, r8, r10, r12
    .endif
    smlabt  lr, r9, r11, lr
    smlabt  r12, r9, r10, r12
    .endr
    mov     r8, r2, lsl #6
    sub     lr, lr, r12
    mov     r8, r8, lsr #17
    .if \wide
    mov     lr, lr, lsl #1
    .else
    mov     lr, lr, lsl #9
    mov     r12, r12, lsl #8
    .endif
    adds    r2, r2, r4
    .if \wide
    add     r1, r1, r5
    addcs   r1, r1, #2
    .else
    adc     r1, r1, r5
    .endif
    smlawb  r12, lr, r8, r12
    subs    r3, r3, #1
    str     r12, [r0], #4
    bne     6b
    pop     {r3-r11, pc}
    .size   \name, . - \name
    .endm

    sinc_function xmp_sinc8, 0
    sinc_function xmp_sinc16, 1

@ ---- Filter ----
@ r4 and r5 the last two outputs, r6 -a0, r7 b1. The new output replaces the older one.
    .macro  filter in, new, old
    qdsub   r8, \new, \in
    qsub    \old, \new, \old
    smull   r9, r10, r8, r6
    smlal   r9, r10, \old, r7
    qdadd   \old, \new, r10
    .endm

@ void xmp_filter(int32_t *buf, int n, mix_filter_t *f)
    begin   xmp_filter
    push    {r4-r11, lr}
    ldmia   r2, {r4-r7}
    tst     r1, #1
    beq     1f
    ldr     r3, [r0]
    filter  r3, r4, r5
    mov     r3, r5, asr #1
    str     r3, [r0], #4
    mov     r3, r4
    mov     r4, r5
    mov     r5, r3
1:  movs    r1, r1, lsr #1
    beq     3f
2:  ldmia   r0, {r3, r12}
    filter  r3, r4, r5
    filter  r12, r5, r4
    mov     r3, r5, asr #1
    mov     r12, r4, asr #1
    subs    r1, r1, #1
    stmia   r0!, {r3, r12}
    bne     2b
3:  stmia   r2, {r4, r5}
    pop     {r4-r11, pc}
    .size   xmp_filter, . - xmp_filter

@ int32_t xmp_filter_mix(int32_t *out, const int32_t *in, int n, uint32_t volume, mix_filter_t *f)
    begin   xmp_filter_mix
    ldr     r12, [sp]
    push    {r4-r11, lr}
    ldmia   r12, {r4-r7}
    tst     r2, #1
    beq     1f
    ldr     r8, [r1], #4
    filter  r8, r4, r5
    ldmia   r0, {r11, r12}
    mov     r8, r5, asr #1
    smlawb  r11, r8, r3, r11
    smlawt  r12, r8, r3, r12
    stmia   r0!, {r11, r12}
    mov     r8, r4
    mov     r4, r5
    mov     r5, r8
1:  movs    r2, r2, lsr #1
    beq     3f
2:  ldmia   r1!, {r8, lr}
    filter  r8, r4, r5
    ldmia   r0, {r11, r12}
    mov     r8, r5, asr #1
    smlawb  r11, r8, r3, r11
    smlawt  r12, r8, r3, r12
    stmia   r0!, {r11, r12}
    filter  lr, r5, r4
    ldmia   r0, {r11, r12}
    mov     r8, r4, asr #1
    smlawb  r11, r8, r3, r11
    smlawt  r12, r8, r3, r12
    subs    r2, r2, #1
    stmia   r0!, {r11, r12}
    bne     2b
3:  ldr     r12, [sp, #36]
    mov     r0, r4, asr #1
    stmia   r12, {r4, r5}
    pop     {r4-r11, pc}
    .size   xmp_filter_mix, . - xmp_filter_mix

@ ---- Volume ----
@ void xmp_mix(int32_t *out, const int32_t *in, int n, uint32_t volume)
    begin   xmp_mix
    push    {r4-r11}
    ands    r12, r2, #3
    beq     2f
1:  ldr     r4, [r1], #4
    ldmia   r0, {r8, r9}
    subs    r12, r12, #1
    smlawb  r8, r4, r3, r8
    smlawt  r9, r4, r3, r9
    stmia   r0!, {r8, r9}
    bne     1b
2:  movs    r2, r2, lsr #2
    beq     4f
3:  ldmia   r1!, {r4-r7}
    ldmia   r0, {r8-r11}
    smlawb  r8, r4, r3, r8
    smlawt  r9, r4, r3, r9
    smlawb  r10, r5, r3, r10
    smlawt  r11, r5, r3, r11
    stmia   r0!, {r8-r11}
    ldmia   r0, {r8-r11}
    smlawb  r8, r6, r3, r8
    smlawt  r9, r6, r3, r9
    smlawb  r10, r7, r3, r10
    smlawt  r11, r7, r3, r11
    subs    r2, r2, #1
    stmia   r0!, {r8-r11}
    bne     3b
4:  pop     {r4-r11}
    bx      lr
    .size   xmp_mix, . - xmp_mix

@ void xmp_mix_ramp(int32_t *out, const int32_t *in, int n, mix_ramp_t *v)
    begin   xmp_mix_ramp
    push    {r3-r11, lr}
    ldmia   r3, {r4-r7}
    tst     r2, #1
    beq     1f
    ldr     r8, [r1], #4
    ldmia   r0, {r9, r10}
    smlawt  r9, r8, r4, r9
    add     r4, r4, r6
    smlawt  r10, r8, r5, r10
    add     r5, r5, r7
    stmia   r0!, {r9, r10}
1:  movs    r2, r2, lsr #1
    beq     3f
2:  ldmia   r1!, {r3, r8}
    ldmia   r0, {r9-r12}
    smlawt  r9, r3, r4, r9
    add     r4, r4, r6
    smlawt  r10, r3, r5, r10
    add     r5, r5, r7
    smlawt  r11, r8, r4, r11
    add     r4, r4, r6
    smlawt  r12, r8, r5, r12
    add     r5, r5, r7
    subs    r2, r2, #1
    stmia   r0!, {r9-r12}
    bne     2b
3:  pop     {r3}
    stmia   r3, {r4, r5}
    pop     {r4-r11, pc}
    .size   xmp_mix_ramp, . - xmp_mix_ramp
#endif
