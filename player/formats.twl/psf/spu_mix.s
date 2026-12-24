// Inner loops of the sound chip. spu_mix.c has the same in C.
#ifdef __arm__
#include "spu.h"
    .syntax unified
    .arm
    .cpu arm946e-s

    .macro function name
    .section .text.\name, "ax", %progbits
    .global \name
    .type \name, %function
    .balign 32
\name:
    .endm

// void spu_adpcm(uint32_t *buf, const uint8_t *in, uint32_t predict, uint32_t scale)
//
// Samples stay in the upper half of a register, where additions saturate.
// r4 last sample  r5 the one before  r6 input  r9 rounding  r10, r11 masks
    .macro sample new, last, place
    smlatb  r7, \last, r2, r9
    .if \place < 28
    and     r8, r10, r6, lsl #(28-\place)
    .else
    and     r8, r10, r6
    .endif
    smlatt  r7, \new, r2, r7
    smlawb  r7, r8, r3, r7
    qadd    r7, r7, r7
    qadd    \new, r7, r7
    .endm

    .macro four place
    sample  r5, r4, \place
    sample  r4, r5, (\place+4)
    and     r12, r4, r11
    orr     r12, r12, r5, lsr #16
    sample  r5, r4, (\place+8)
    sample  r4, r5, (\place+12)
    and     lr, r4, r11
    orr     lr, lr, r5, lsr #16
    stmia   r0!, {r12, lr}
    .endm

    function spu_adpcm
    push    {r4-r11, lr}
    ldr     r12, [r0, #14 * 4]
    ldr     r4, [r0, #30 * 4]
    str     r12, [r0], #16 * 4
    str     r4, [r0], #4
    mov     r5, r4, lsl #16
    mov     r9, #0x2000
    mov     r10, #0xf0000000
    mov     r11, r10, asr #12
    ldr     r6, [r1], #4
    b       2f
1:  ldr     r6, [r1], #4
    four    0
2:  four    16
    tst     r1, #15
    bne     1b
    // The odd places are done. Now the pairs between them.
    sub     r0, r0, #15 * 4         // Word 16
    sub     r1, r0, #15 * 4         // Word 1
    ldr     r2, [r0], #4
    mov     r3, #2
3:  ldmia   r0!, {r4-r10}
    mov     r2, r2, lsr #16
    orr     r2, r2, r4, lsl #16
    mov     r4, r4, lsr #16
    orr     r4, r4, r5, lsl #16
    mov     r5, r5, lsr #16
    orr     r5, r5, r6, lsl #16
    mov     r6, r6, lsr #16
    orr     r6, r6, r7, lsl #16
    mov     r7, r7, lsr #16
    orr     r7, r7, r8, lsl #16
    mov     r8, r8, lsr #16
    orr     r8, r8, r9, lsl #16
    mov     r9, r9, lsr #16
    orr     r9, r9, r10, lsl #16
    stmia   r1!, {r2, r4-r9}
    mov     r2, r10
    subs    r3, r3, #1
    bne     3b
    mov     r2, r2, lsr #16
    str     r2, [r1]
    pop     {r4-r11, pc}
    .size spu_adpcm, . - spu_adpcm

// void spu_voice(int32_t *out, const uint32_t *buf, uint32_t pos,
//                uint32_t step, int n, const spu_gain_t *g)
//
// r0 sums  r1 samples  r2 position << 14  r3 step << 14 | frames left
// r5 weights  r6 level  r7 its change  r8 volumes, left in the lower half
    .macro frame sum
    and     r9, r2, #0xff0 << 14
    add     r9, r5, r9, lsr #15
    ldrd    r10, r11, [r9]
    movs    r9, r2, lsr #27
    add     r9, r1, r9, lsl #2
    addcs   r9, r9, #64
    ldmia   r9, {r9, r12}
    add     r2, r2, r3                  // The count stays below the position
    smulbb  \sum, r9, r10
    smlatt  \sum, r9, r10, \sum
    smlabb  \sum, r12, r11, \sum
    smlatt  \sum, r12, r11, \sum
    smulwt  \sum, \sum, r6
    .endm

    .macro frames
    frame   r4
    frame   lr
    ldmia   r0, {r9-r12}
    add     r6, r6, r7, lsl #1
    smlawb  r9, r4, r8, r9
    smlawt  r10, r4, r8, r10
    smlawb  r11, lr, r8, r11
    smlawt  r12, lr, r8, r12
    stmia   r0!, {r9-r12}
    .endm

    function spu_voice
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r12, [sp, #40]
    mov     r2, r2, lsl #14
    ldmia   r12, {r5-r9}
    orr     r3, r4, r3, lsl #14
    mov     r8, r8, lsl #16
    mov     r9, r9, lsl #16
    orr     r8, r9, r8, lsr #16
    subs    r4, r4, #4
    blt     2f
1:  frames
    frames
    sub     r3, r3, #4
    tst     r3, #0x7c
    bne     1b
2:  tst     r3, #2
    beq     3f
    frames
3:  tst     r3, #1
    popeq   {r4-r11, pc}
    frame   r4
    ldmia   r0, {r9, r10}
    smlawb  r9, r4, r8, r9
    smlawt  r10, r4, r8, r10
    stmia   r0, {r9, r10}
    pop     {r4-r11, pc}
    .size spu_voice, . - spu_voice

// void spu_fir(int32_t *out, const uint32_t *x, const uint32_t *middle, int n,
//              int32_t volume)
//
// Two sums at a time, r12 and lr. r4-r8 have the ten weights.
    function spu_fir
    push    {r4-r11, lr}
    adr     r4, weights
    ldmia   r4, {r4-r8}
1:  ldr     r9, [r2], #4
    mov     r12, r9, lsl #16
    mov     r12, r12, asr #2
    mov     lr, r9, asr #16
    mov     lr, lr, lsl #14
    ldmia   r1!, {r9-r11}
    smlabb  r12, r9, r4, r12
    smlatb  lr, r9, r4, lr
    smlatt  r12, r9, r4, r12
    smlabt  lr, r10, r4, lr
    smlabb  r12, r10, r5, r12
    smlatb  lr, r10, r5, lr
    smlatt  r12, r10, r5, r12
    smlabt  lr, r11, r5, lr
    smlabb  r12, r11, r6, r12
    smlatb  lr, r11, r6, lr
    smlatt  r12, r11, r6, r12
    ldmia   r1!, {r9-r11}
    smlabt  lr, r9, r6, lr
    smlabb  r12, r9, r7, r12
    smlatb  lr, r9, r7, lr
    smlatt  r12, r9, r7, r12
    smlabt  lr, r10, r7, lr
    smlabb  r12, r10, r8, r12
    smlatb  lr, r10, r8, lr
    smlatt  r12, r10, r8, r12
    smlabt  lr, r11, r8, lr
    smlabt  r12, r11, r8, r12
    smlatt  lr, r11, r8, lr
    smlatb  r12, r11, r8, r12
    ldmia   r1!, {r9-r11}
    smlabb  lr, r9, r8, lr
    smlabt  r12, r9, r7, r12
    smlatt  lr, r9, r7, lr
    smlatb  r12, r9, r7, r12
    smlabb  lr, r10, r7, lr
    smlabt  r12, r10, r6, r12
    smlatt  lr, r10, r6, lr
    smlatb  r12, r10, r6, r12
    smlabb  lr, r11, r6, lr
    smlabt  r12, r11, r5, r12
    smlatt  lr, r11, r5, lr
    smlatb  r12, r11, r5, r12
    ldmia   r1, {r9, r10}
    ldr     r11, [sp, #36]
    sub     r1, r1, #32
    smlabb  lr, r9, r5, lr
    smlabt  r12, r9, r4, r12
    smlatt  lr, r9, r4, lr
    smlatb  r12, r9, r4, r12
    smlabb  lr, r10, r4, lr
    smulwb  r12, r12, r11
    smulwb  lr, lr, r11
    stmia   r0!, {r12, lr}
    subs    r3, r3, #2
    bgt     1b
    pop     {r4-r11, pc}
weights:
    .hword  -1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246
    .size spu_fir, . - spu_fir

// void spu_reflect(const uint32_t *in, const uint32_t *from, uint32_t *to,
//                  int n, uint32_t walls, int32_t old)
    .macro pair in, from, to
    smulbb  r10, \from, r4
    mov     \to, \in, lsl #16
    qdadd   r10, \to, r10
    qsub    r10, r10, r5
    smultt  r10, r10, r4
    qdadd   r5, r5, r10
    smultb  r10, \from, r4
    mov     \to, r5, lsr #16
    qdadd   r10, \in, r10
    qsub    r10, r10, r5
    smultt  r10, r10, r4
    qdadd   r5, r5, r10
    and     r10, r5, r11
    orr     \to, \to, r10
    .endm

    function spu_reflect
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    mov     r11, #0xff000000
    orr     r11, r11, #0xff0000
1:  ldmia   r1!, {r6, r7}
    ldmia   r0!, {r8, r9}
    pair    r8, r6, r12
    pair    r9, r7, lr
    stmia   r2!, {r12, lr}
    subs    r3, r3, #4
    bgt     1b
    pop     {r4-r11, pc}
    .size spu_reflect, . - spu_reflect

// void spu_comb(int32_t *out, const uint32_t *const from[4], int n,
//               const uint32_t volumes[2])
    function spu_comb
    push    {r4-r11, lr}
    ldmia   r1, {r4-r7}
    ldmia   r3, {r8, r9}
1:  ldr     r10, [r4], #4
    ldr     r11, [r5], #4
    ldr     r12, [r6], #4
    ldr     lr, [r7], #4
    smulbb  r1, r10, r8
    smultb  r3, r10, r8
    smlabt  r1, r11, r8, r1
    smlatt  r3, r11, r8, r3
    smlabb  r1, r12, r9, r1
    smlatb  r3, r12, r9, r3
    smlabt  r1, lr, r9, r1
    smlatt  r3, lr, r9, r3
    qadd    r1, r1, r1
    qadd    r3, r3, r3
    qadd    r1, r1, r1
    qadd    r3, r3, r3
    stmia   r0!, {r1, r3}
    subs    r2, r2, #2
    bgt     1b
    pop     {r4-r11, pc}
    .size spu_comb, . - spu_comb

// void spu_allpass(int32_t *v, const uint32_t *from, uint32_t *to, int n, int32_t gain)
    function spu_allpass
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
1:  ldmia   r1!, {r5, r6}
    ldmia   r0, {r7-r10}
    smulbb  r12, r5, r4
    mov     lr, r5, lsl #16
    qdsub   r7, r7, r12
    smultb  r12, r7, r4
    mov     r11, r7, lsr #16
    qdadd   r7, lr, r12
    smultb  r12, r5, r4
    qdsub   r8, r8, r12
    smultb  r12, r8, r4
    mov     lr, r8, lsr #16
    orr     r11, r11, lr, lsl #16
    qdadd   r8, r5, r12
    smulbb  r12, r6, r4
    mov     r5, r6, lsl #16
    qdsub   r9, r9, r12
    smultb  r12, r9, r4
    mov     lr, r9, lsr #16
    qdadd   r9, r5, r12
    smultb  r12, r6, r4
    qdsub   r10, r10, r12
    smultb  r12, r10, r4
    mov     r5, r10, lsr #16
    orr     lr, lr, r5, lsl #16
    qdadd   r10, r6, r12
    stmia   r2!, {r11, lr}
    stmia   r0!, {r7-r10}
    subs    r3, r3, #4
    bgt     1b
    pop     {r4-r11, pc}
    .size spu_allpass, . - spu_allpass

// void spu_split(const int32_t *wet, int32_t *dry, int n, uint32_t *const to[4])
//
// A sum, 2^26 is full scale, as a sample in the lower or upper half
    .macro clip to, from, free, top, shift
    mov     \free, \from, asr #26
    teq     \free, \from, asr #31
    mov     \to, \from, \shift
    eorne   \to, \top, \free, asr #31
    .endm

    function spu_split
    push    {r4-r11, lr}
    ldmia   r3, {r3-r6}
    add     r3, r3, #2
    add     r5, r5, #2
    add     r6, r6, #2
    mov     r12, #0x7f00
    orr     r12, r12, #0xff
1:  ldmia   r0!, {r7-r10}
    ldmia   r1, {r11, lr}
    add     r11, r11, r7
    add     lr, lr, r8
    stmia   r1!, {r11, lr}
    ldmia   r1, {r11, lr}
    add     r11, r11, r9
    add     lr, lr, r10
    stmia   r1!, {r11, lr}
    clip    r7, r7, lr, r12, "asr #11"
    clip    r8, r8, lr, r12, "asr #11"
    clip    r9, r9, lr, r12, "asr #11"
    clip    r10, r10, lr, r12, "asr #11"
    strh    r7, [r3], #2
    strh    r8, [r5], #2
    strh    r9, [r4], #2
    strh    r10, [r6], #2
    subs    r2, r2, #2
    bgt     1b
    pop     {r4-r11, pc}
    .size spu_split, . - spu_split

// void spu_pack(uint32_t *out, const int32_t *v, int n)
    function spu_pack
    push    {r4, r5, lr}
    mov     lr, #0xff000000
    orr     lr, lr, #0xff0000
1:  ldmia   r1!, {r3, r4, r5, r12}
    qadd    r3, r3, r3
    qadd    r4, r4, r4
    qadd    r5, r5, r5
    qadd    r12, r12, r12
    qadd    r3, r3, r3
    qadd    r4, r4, r4
    qadd    r5, r5, r5
    qadd    r12, r12, r12
    and     r4, r4, lr
    and     r12, r12, lr
    orr     r3, r4, r3, lsr #16
    orr     r12, r12, r5, lsr #16
    stmia   r0!, {r3, r12}
    subs    r2, r2, #4
    bgt     1b
    pop     {r4, r5, pc}
    .size spu_pack, . - spu_pack

// int32_t spu_pack_odd(uint32_t *out, const int32_t *v, int n)
    function spu_pack_odd
    push    {r4-r9, lr}
    mov     lr, #0xff000000
    orr     lr, lr, #0xff0000
    mov     r3, #0
    ldrh    r4, [r0]
1:  ldmia   r1!, {r5-r8}
    eor     r9, r5, r5, asr #31
    orr     r3, r3, r9
    eor     r9, r6, r6, asr #31
    orr     r3, r3, r9
    eor     r9, r7, r7, asr #31
    orr     r3, r3, r9
    eor     r9, r8, r8, asr #31
    orr     r3, r3, r9
    and     r5, r5, lr
    and     r7, r7, lr
    orr     r5, r5, r4
    orr     r7, r7, r6, lsr #16
    mov     r4, r8, lsr #16
    stmia   r0!, {r5, r7}
    subs    r2, r2, #4
    bgt     1b
    strh    r4, [r0]
    mov     r0, r3, asr #16
    pop     {r4-r9, pc}
    .size spu_pack_odd, . - spu_pack_odd

// void spu_echo(int32_t *dry, const spu_echo_t *e, int n)
    function spu_echo
    push    {r4-r11, lr}
    mov     r6, r2
    ldmia   r1, {r1-r5}
    ldr     lr, [r4], #4
1:  ldmia   r0, {r7-r10}
    ldr     r11, [r1], #4
    ldr     r12, [r3], #4
    add     r7, r7, r11, asr #2
    ldr     r11, [r2], #4
    add     r10, r10, r11, asr #2
    smultt  r11, lr, r5
    add     r8, r8, r11, asr #4
    smulbb  r11, r12, r5
    add     r9, r9, r11, asr #4
    stmia   r0!, {r7-r10}
    ldmia   r0, {r7-r10}
    ldr     r11, [r1], #4
    ldr     lr, [r4], #4
    add     r7, r7, r11, asr #2
    ldr     r11, [r2], #4
    add     r10, r10, r11, asr #2
    smulbt  r11, lr, r5
    add     r8, r8, r11, asr #4
    smultb  r11, r12, r5
    add     r9, r9, r11, asr #4
    stmia   r0!, {r7-r10}
    subs    r6, r6, #2
    bgt     1b
    pop     {r4-r11, pc}
    .size spu_echo, . - spu_echo

// void spu_output(int16_t *out, int32_t *dry, int n, const int32_t level[2],
//                 const int32_t step[2])
    function spu_output
    push    {r1, r2, r4-r11, lr}
    ldr     r12, [sp, #44]
    ldmia   r3, {r3, r4}
    ldmia   r12, {r5, r6}
    mvn     r7, #0x80000000
1:  ldmia   r1!, {r8-r11}
    clip    r8, r8, lr, r7, "lsl #5"
    clip    r9, r9, lr, r7, "lsl #5"
    clip    r10, r10, lr, r7, "lsl #5"
    clip    r11, r11, lr, r7, "lsl #5"
    mov     lr, #0xff000000
    orr     lr, lr, #0xff0000
    smultt  r8, r8, r3
    add     r3, r3, r5
    smultt  r9, r9, r4
    add     r4, r4, r6
    smultt  r10, r10, r3
    add     r3, r3, r5
    smultt  r11, r11, r4
    add     r4, r4, r6
    mov     r8, r8, lsl #1
    and     r9, lr, r9, lsl #1
    orr     r8, r9, r8, lsr #16
    mov     r10, r10, lsl #1
    and     r11, lr, r11, lsl #1
    orr     r9, r11, r10, lsr #16
    stmia   r0!, {r8, r9}
    subs    r2, r2, #2
    bgt     1b
    pop     {r0, r1}
    mov     r2, #0
    mov     r3, #0
    mov     r4, #0
    mov     r5, #0
    mov     r6, #0
    mov     r7, #0
    mov     r8, #0
    mov     r9, #0
2:  stmia   r0!, {r2-r9}
    subs    r1, r1, #4
    bgt     2b
    pop     {r4-r11, pc}
    .size spu_output, . - spu_output
#endif
