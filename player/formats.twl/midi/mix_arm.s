@ Inner loops of the synthesizer for ARMv5TE. mix.c is the same in C.
#ifdef __arm__
    .syntax unified
    .arch armv5te
    .arm
    .text

@ Kept over the whole loop. In the order of voice_t
part    .req r0
step    .req r2
skip    .req r4
gain    .req r5         @ Q31. The low byte counts groups of four frames
at      .req r6         @ Two (four) samples ahead, the address of the last tap
low     .req r7
band    .req r8
coef    .req r9
@ Then the slope of the gain, r10
bus     .req r1
taps    .req r3

@ Stack: slope and count, frames left over, voice
#define LOCALS 8

.macro enter ahead
    push    {r0, r4-r11, lr}
    mov     r12, r2
    ldmia   r0, {part, step, skip, gain, at, low, band, coef, r10}
    and     r11, r12, #3
    bic     r10, r10, #255
    sub     r10, r10, #1
    push    {r10, r11}
    bic     gain, gain, #255
    orr     gain, gain, r12, lsr #2
    add     at, at, #\ahead
.endm

@ Runs a macro for all frames.
.macro frames one
    tst     gain, #255
    beq     2f
1:  \one
    \one
    \one
    \one
    ldr     r12, [sp]
    add     gain, gain, r12
    tst     gain, #255
    bne     1b
2:  ldr     r12, [sp, #4]
    subs    r12, r12, #1
    bmi     4f
3:  str     r12, [sp, #4]
    \one
    ldr     r12, [sp, #4]
    subs    r12, r12, #1
    bpl     3b
4:
.endm

@ With the filter, or without.
.macro leave ahead, more
    ldr     r12, [sp, #LOCALS]
    sub     at, at, #\ahead
    add     sp, sp, #LOCALS + 4
    stmia   r12, {part, step, skip, gain, at \more}
    pop     {r4-r11, pc}
.endm

@ --- Four taps -------------------------------------------------------------------

.macro sample4
    ldrsh   r7, [at, #-6]
    mov     r8, part, lsr #25
    ldr     r9, [lr, -r8, lsl #2]
    ldr     r8, [taps, r8, lsl #2]
    ldrsh   r10, [at, #-4]
    ldrsh   r12, [at, #-2]
    smulbb  r11, r7, r8
    ldrsh   r7, [at], skip
    smlabt  r11, r10, r8, r11
    adds    part, part, step
    smlabt  r11, r12, r9, r11
    ldr     r10, [bus]
    smlabb  r11, r7, r9, r11
    addcs   at, at, #2
    smlawt  r10, r11, gain, r10
    str     r10, [bus], #4
.endm

    .global midi_mix4
    .type   midi_mix4, %function
midi_mix4:
    enter   4
    add     lr, taps, #127 * 4
    frames  sample4
    leave   4
    .size   midi_mix4, . - midi_mix4

.macro sample4f
    ldrsh   r12, [at, #-6]
    mov     r10, part, lsr #25
    eor     r11, r10, #127
    ldr     r10, [taps, r10, lsl #2]
    ldr     r11, [taps, r11, lsl #2]
    add     low, low, band, lsl #1
    smulbb  lr, r12, r10
    ldrsh   r12, [at, #-4]
    adds    part, part, step
    smlabt  lr, r12, r10, lr
    ldrsh   r12, [at, #-2]
    smulwb  r10, band, coef
    smlabt  lr, r12, r11, lr
    ldrsh   r12, [at], skip
    addcs   at, at, #2
    smlabb  lr, r12, r11, lr
    ldr     r11, [bus]
    smulwt  r12, low, gain
    rsb     lr, low, lr, asr #2
    smlawt  r10, lr, coef, r10
    add     r11, r11, r12, lsl #2
    str     r11, [bus], #4
    add     band, band, r10, lsl #2
.endm

    .global midi_mix4f
    .type   midi_mix4f, %function
midi_mix4f:
    enter   4
    frames  sample4f
    leave   4, ", low, band"
    .size   midi_mix4f, . - midi_mix4f

@ --- Eight taps ------------------------------------------------------------------

@ The sum in r11
.macro taps8
    sub     r7, part, part, lsr #4
    mov     r7, r7, lsr #25
    rsb     lr, r7, #119
    ldrsh   r9, [at, #-14]
    add     r7, taps, r7, lsl #3
    ldrsh   r10, [at, #-12]
    ldmia   r7, {r7, r8}
    ldrsh   r12, [at, #-10]
    smulbb  r11, r9, r7
    ldrsh   r9, [at, #-8]
    smlabt  r11, r10, r7, r11
    add     lr, taps, lr, lsl #3
    smlabb  r11, r12, r8, r11
    ldrsh   r10, [at, #-6]
    smlabt  r11, r9, r8, r11
    ldmia   lr, {r7, r8}
    ldrsh   r12, [at, #-4]
    ldrsh   r9, [at, #-2]
    smlabt  r11, r10, r8, r11
    ldrsh   r10, [at], skip
    smlabb  r11, r12, r8, r11
    adds    part, part, step
    smlabt  r11, r9, r7, r11
    addcs   at, at, #2
    smlabb  r11, r10, r7, r11
.endm

.macro sample8
    taps8
    ldr     r10, [bus]
    smlawt  r10, r11, gain, r10
    str     r10, [bus], #4
.endm

    .global midi_mix8
    .type   midi_mix8, %function
midi_mix8:
    enter   8
    frames  sample8
    leave   8
    .size   midi_mix8, . - midi_mix8

@ The filter is on the stack, above the saved registers.
.macro sample8f
    taps8
    add     lr, sp, #LOCALS + 40
    ldmia   lr, {low, band, coef}
    ldr     r10, [bus]
    add     low, low, band, lsl #1
    smulwb  r12, band, coef
    rsb     r11, low, r11, asr #2
    smlawt  r12, r11, coef, r12
    smulwt  r11, low, gain
    add     band, band, r12, lsl #2
    stmia   lr, {low, band}
    add     r10, r10, r11, lsl #2
    str     r10, [bus], #4
.endm

    .global midi_mix8f
    .type   midi_mix8f, %function
midi_mix8f:
    sub     sp, sp, #12
    enter   8
    add     lr, sp, #LOCALS + 40
    stmia   lr, {low, band, coef}
    frames  sample8f
    ldr     r12, [sp, #LOCALS]
    sub     at, at, #8
    add     lr, sp, #LOCALS + 40
    ldmia   lr, {low, band}
    stmia   r12, {part, step, skip, gain, at, low, band}
    add     sp, sp, #LOCALS + 4
    pop     {r4-r11, lr}
    add     sp, sp, #12
    bx      lr
    .size   midi_mix8f, . - midi_mix8f

@ --- Sums --------------------------------------------------------------------------

@ void midi_pan(const int32_t *bus, int32_t *sum, unsigned frames, const int32_t gain[4])
    .global midi_pan
    .type   midi_pan, %function
midi_pan:
    push    {r4-r11, lr}
    ldmia   r3, {r3, r4, r5, r6}
    push    {r5, r6}
1:  ldmia   r0!, {r9, r10, r11, r12}
    ldmia   r1, {r5, r6, r7, r8}
    smlawt  r5, r9, r3, r5
    smlawt  r6, r9, r4, r6
    smlawt  r7, r10, r3, r7
    smlawt  r8, r10, r4, r8
    stmia   r1!, {r5, r6, r7, r8}
    ldmia   r1, {r5, r6, r7, r8}
    smlawt  r5, r11, r3, r5
    smlawt  r6, r11, r4, r6
    smlawt  r7, r12, r3, r7
    smlawt  r8, r12, r4, r8
    stmia   r1!, {r5, r6, r7, r8}
    ldmia   sp, {r5, r6}
    subs    r2, r2, #4
    add     r3, r3, r5
    add     r4, r4, r6
    bne     1b
    add     sp, sp, #8
    pop     {r4-r11, pc}
    .size   midi_pan, . - midi_pan

@ void midi_send2(const int32_t *bus, int32_t *out, unsigned frames, int gain)
    .global midi_send2
    .type   midi_send2, %function
midi_send2:
    push    {r4-r7, lr}
1:  ldmia   r0!, {r4, r5, r6, r7}
    ldr     r12, [r1]
    mov     r4, r4, asr #1
    add     r4, r4, r5, asr #1
    ldr     lr, [r1, #4]
    smlawb  r12, r4, r3, r12
    mov     r6, r6, asr #1
    add     r6, r6, r7, asr #1
    str     r12, [r1], #4
    smlawb  lr, r6, r3, lr
    subs    r2, r2, #4
    str     lr, [r1], #4
    bne     1b
    pop     {r4-r7, pc}
    .size   midi_send2, . - midi_send2

@ void midi_send1(const int32_t *bus, int32_t *out, unsigned frames, int gain)
    .global midi_send1
    .type   midi_send1, %function
midi_send1:
    push    {r4-r7, lr}
1:  ldmia   r0!, {r4, r5}
    ldmia   r1, {r6, r7}
    smlawb  r6, r4, r3, r6
    smlawb  r7, r5, r3, r7
    subs    r2, r2, #2
    stmia   r1!, {r6, r7}
    bne     1b
    pop     {r4-r7, pc}
    .size   midi_send1, . - midi_send1

@ One channel: the sample six back, and the point after it.
.macro double channel
    ldr     r7, [r0, #-48 + \channel]
    ldr     r8, [r0, #-40 + \channel]
    ldr     r9, [r0, #-56 + \channel]
    ldr     r10, [r0, #-32 + \channel]
    add     r11, r7, r8
    smulwb  r11, r11, r3
    ldr     r8, [r0, #-64 + \channel]
    add     r9, r9, r10
    smlawt  r11, r9, r3, r11
    ldr     r10, [r0, #-24 + \channel]
    ldr     r9, [r0, #-72 + \channel]
    add     r8, r8, r10
    smlawb  r11, r8, r4, r11
    ldr     r10, [r0, #-16 + \channel]
    ldr     r8, [r0, #-80 + \channel]
    add     r9, r9, r10
    smlawt  r11, r9, r4, r11
    ldr     r10, [r0, #-8 + \channel]
    ldr     r9, [r0, #-88 + \channel]
    add     r8, r8, r10
    smlawb  r11, r8, r5, r11
    ldr     r10, [r0, #\channel]
    ldr     r8, [r1, #\channel]
    add     r9, r9, r10
    smlawt  r11, r9, r5, r11
    ldr     r10, [r1, #8 + \channel]
    add     r8, r8, r7
    str     r8, [r1, #\channel]
    add     r10, r10, r11, lsl #1
    str     r10, [r1, #8 + \channel]
.endm

@ void midi_double(const int32_t *x, int32_t *sum, unsigned frames)
    .global midi_double
    .type   midi_double, %function
midi_double:
    push    {r4-r11, lr}
    ldr     r3, =midi_half
    ldmia   r3, {r3, r4, r5}
1:  double  0
    double  4
    add     r0, r0, #8
    add     r1, r1, #16
    subs    r2, r2, #2
    bne     1b
    pop     {r4-r11, pc}
    .size   midi_double, . - midi_double
    .ltorg

@ --- Reverb ------------------------------------------------------------------------

@ void midi_diffuse(int16_t *line, int32_t *x, unsigned frames)
    .global midi_diffuse
    .type   midi_diffuse, %function
midi_diffuse:
    push    {r4-r8, lr}
    mov     r3, #20480
    mvn     lr, #0
    mov     lr, lr, lsr #16
1:
.rept 4
    ldr     r4, [r0]
    ldmia   r1, {r5, r6}
    smulbb  r7, r4, r3
    smultb  r8, r4, r3
    mov     r12, r4, lsl #16
    qdsub   r5, r5, r7
    qdsub   r6, r6, r8
    bic     r4, r4, lr
    smulwb  r7, r5, r3
    smulwb  r8, r6, r3
    bic     r6, r6, lr
    qdadd   r7, r12, r7
    qdadd   r8, r4, r8
    orr     r5, r6, r5, lsr #16
    str     r5, [r0], #4
    stmia   r1!, {r7, r8}
.endr
    subs    r2, r2, #8
    bne     1b
    pop     {r4-r8, pc}
    .size   midi_diffuse, . - midi_diffuse

@ void midi_side(const int16_t *line, int32_t *side, unsigned frames, int sign)
    .global midi_side
    .type   midi_side, %function
midi_side:
    push    {r4-r11, lr}
.macro four a b
    ldr     r8, [r1]
    ldr     r9, [r1, #8]
    ldr     r10, [r1, #16]
    ldr     r11, [r1, #24]
    smlabb  r8, \a, r3, r8
    smlatb  r9, \a, r3, r9
    smlabb  r10, \b, r3, r10
    smlatb  r11, \b, r3, r11
    str     r8, [r1], #8
    str     r9, [r1], #8
    str     r10, [r1], #8
    str     r11, [r1], #8
.endm
1:  ldmia   r0!, {r4, r5, r6, r7}
    four    r4, r5
    four    r6, r7
    subs    r2, r2, #8
    bne     1b
    pop     {r4-r11, pc}
    .size   midi_side, . - midi_side

@ void midi_wet(const int32_t *side, int32_t *sum, int32_t *mid, unsigned frames)
    .global midi_wet
    .type   midi_wet, %function
midi_wet:
    push    {r4-r11, lr}
1:
.rept 2
    ldmia   r0!, {r4, r5, r6, r7}
    ldmia   r1, {r8, r9, r10, r11}
    add     r12, r4, r5
    add     lr, r6, r7
    add     r8, r8, r4, lsl #11
    add     r9, r9, r5, lsl #11
    add     r10, r10, r6, lsl #11
    add     r11, r11, r7, lsl #11
    mov     r12, r12, lsl #13
    mov     lr, lr, lsl #13
    stmia   r1!, {r8, r9, r10, r11}
    stmia   r2!, {r12, lr}
.endr
    subs    r3, r3, #4
    bne     1b
    pop     {r4-r11, pc}
    .size   midi_wet, . - midi_wet

@ int32_t midi_feed(int16_t *line, const int32_t *mid, const int32_t *x, unsigned frames, int32_t state, uint32_t coef)
.macro feed less
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    mvn     lr, #0
    mov     lr, lr, lsr #16
1:
.rept 4
    ldr     r6, [r0]
    ldmia   r1!, {r7, r8}
    ldmia   r2!, {r9, r10}
    mov     r11, r6, lsl #16
    bic     r12, r6, lr
    \less   r11, r11, r7
    \less   r12, r12, r8
    qdsub   r11, r11, r4
    smlawb  r4, r11, r5, r4
    qdsub   r12, r12, r4
    smulwt  r7, r4, r5
    smlawb  r4, r12, r5, r4
    qadd    r7, r7, r7
    smulwt  r8, r4, r5
    qdadd   r7, r9, r7
    qadd    r8, r8, r8
    qdadd   r8, r10, r8
    bic     r8, r8, lr
    orr     r7, r8, r7, lsr #16
    str     r7, [r0], #4
.endr
    subs    r3, r3, #8
    bne     1b
    mov     r0, r4
    pop     {r4-r11, pc}
.endm
    .global midi_feed
    .type   midi_feed, %function
midi_feed:
    feed    qdsub
    .size   midi_feed, . - midi_feed
    .global midi_feed_minus
    .type   midi_feed_minus, %function
midi_feed_minus:
    feed    qdadd
    .size   midi_feed_minus, . - midi_feed_minus
#endif
