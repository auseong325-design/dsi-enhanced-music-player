@ WavPack hot loops for ARMv5TE. wv.c has the plain versions in C.
#include "wv.h"

    .arch armv5te
    .syntax unified
    .arm
    .text

@ int wv_words(wv_words_t *w, int32_t *out, int count, int first, int stereo)
@ r0 bits  r1 how many  r2 input  r3 stop  r4 medians  r5 to the other channel's
@ r6 out  r7 out end  r8 held  r9 code  r10 low  r11 highest code  r12, lr scratch
@ Stack: +0 w, +4 out start

    @ At least 16 bits
    .macro  FILL t
    cmp     r1, #16
    ldrhlo  \t, [r2], #2
    orrlo   r0, r0, \t, lsl r1
    addlo   r1, r1, #16
    .endm

    .global wv_words
    .type wv_words, %function
    .align 5
wv_words:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    stmia   sp, {r0, r1}
    mov     r6, r1
    add     r7, r1, r2, lsl #2
    ldr     r5, [sp, #48]
    add     r4, r0, #20
    ldr     r8, [r0, #16]
    add     r12, r4, r5
    cmp     r3, #0
    eor     r5, r4, r12
    eorne   r4, r4, r5
    ldmia   r0, {r0-r3}
    cmp     r8, #2
    beq     .Lw_zero
.Lw_next:
    cmp     r6, r7
    bhs     .Lw_done
    cmp     r8, #0
    bne     1f
    @ Both first medians below 2: runs of zeros
    eor     r12, r4, r5
    ldr     lr, [r4]
    ldr     r12, [r12]
    orr     lr, lr, r12
    cmp     lr, #2
    blo     .Lw_done
1:  cmp     r2, r3
    bhs     .Lw_done
    FILL    r12
    add     r12, r0, #1
    bic     r12, r12, r0            @ the lowest zero bit
    clz     r12, r12
    rsb     r12, r12, #32           @ ones + 1
    cmp     r12, #16
    bhi     .Lw_done
    mov     r0, r0, lsr r12
    sub     r1, r1, r12
    sub     r12, r12, #1
    movs    r12, r12, lsr #1
    add     r12, r12, r8
    movcs   r8, #1
    movcc   r8, #2
    cmp     r12, #1
    bhs     .Lw_above
.Lw_first:
    ldr     lr, [r4]
    mov     r10, #0
    mov     r11, lr, lsr #4
    add     r12, lr, #126
    mov     r12, r12, lsr #7
    sub     lr, lr, r12, lsl #1
    str     lr, [r4]
.Lw_code:
    @ A value up to r11
    clz     lr, r11
    rsbs    r12, lr, #31            @ bits - 1
    bmi     .Lw_none
    FILL    lr
    cmp     r12, #15
    mvn     lr, #1
    bhs     .Lw_long
    mvn     r9, #0
    bic     r9, r0, r9, lsl r12
    mov     r0, r0, lsr r12
    sub     r1, r1, r12
.Lw_extra:
    mvn     lr, lr, lsl r12
    sub     lr, lr, r11
    cmp     r9, lr                  @ short codes are a bit less
    rsbhs   r9, lr, r9, lsl #1
    subhs   r1, r1, #1
    movshs  r0, r0, lsr #1
    addcs   r9, r9, #1
.Lw_sign:
    movs    r0, r0, lsr #1
    add     r9, r9, r10
    sub     r1, r1, #1
    mvncs   r9, r9
    eor     r4, r4, r5
    str     r9, [r6], #4
    cmp     r8, #2
    bne     .Lw_next
.Lw_zero:
    cmp     r6, r7
    bhs     .Lw_done
    mov     r8, #0
    b       .Lw_first

.Lw_none:
    FILL    lr
    mov     r9, #0
    b       .Lw_sign

.Lw_long:
    @ 15 bits, then the rest
    mov     r9, r0, lsl #17
    mov     r0, r0, lsr #15
    sub     r1, r1, #15
    mov     r9, r9, lsr #17
    FILL    lr
    sub     r12, r12, #15
    mvn     lr, #0
    bic     lr, r0, lr, lsl r12
    orr     r9, r9, lr, lsl #15
    mov     r0, r0, lsr r12
    sub     r1, r1, r12
    add     r12, r12, #15
    FILL    lr
    mvn     lr, #1
    b       .Lw_extra

.Lw_above:
    ldmia   r4, {r9, r10, r11}
    add     lr, r9, #128
    mov     lr, lr, lsr #7
    add     lr, lr, lr, lsl #2
    add     lr, lr, r9              @ first median, up
    str     lr, [r4]
    mov     r9, r9, lsr #4
    bhi     1f
    add     r12, r10, #62
    mov     r12, r12, lsr #6
    sub     lr, r10, r12, lsl #1
    str     lr, [r4, #4]
    mov     r11, r10, lsr #4
    add     r10, r9, #1
    b       .Lw_code
1:  add     lr, r10, #64
    mov     lr, lr, lsr #6
    add     lr, lr, lr, lsl #2
    add     lr, lr, r10
    str     lr, [r4, #4]
    add     r10, r9, r10, lsr #4
    add     r10, r10, #2
    subs    r12, r12, #2
    bne     2f
    add     lr, r11, #30
    mov     lr, lr, lsr #5
    sub     lr, r11, lr, lsl #1
    str     lr, [r4, #8]
    mov     r11, r11, lsr #4
    b       .Lw_code
2:  add     lr, r11, #32
    mov     lr, lr, lsr #5
    add     lr, lr, lr, lsl #2
    add     lr, lr, r11
    str     lr, [r4, #8]
    mov     r11, r11, lsr #4
    add     lr, r11, #1
    mla     r10, lr, r12, r10
    b       .Lw_code

.Lw_done:
    ldmia   sp, {r9, r10}
    stmia   r9, {r0-r2}
    str     r8, [r9, #16]
    sub     r0, r6, r10
    mov     r0, r0, lsr #2
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, pc}
    .size wv_words, .-wv_words

@ int32_t *wv_stereo(int32_t *x, int32_t *end, wv_term_t *t, int wide)
@ r0 x  r1 end  r3, r4 weights * 8  r5 delta * 8  r6 1  r2, r7-r11 samples
@ r12, lr scratch. Stack: +0 t
@ out = in + round(weight * s / 1024) as (weight * 8) * (s * 16) >> 16, and the last bit later

    .macro  CHECK a, b
    .if WIDE
    add     r12, \a, #0x08000000
    .ifnb \b
    add     lr, \b, #0x08000000
    orr     r12, r12, lr
    .endif
    tst     r12, #0xf0000000
    bne     .Lpass_done
    .endif
    .endm

    .macro  APPLY in, s, w, clip=0
    movs    r12, \s, lsl #4
    smlawb  lr, r12, \w, r6
    cmpne   \in, #0
    beq     9f
    teq     \in, \s
    addpl   \w, \w, r5
    submi   \w, \w, r5
    .if \clip
    cmp     \w, #8192
    movgt   \w, #8192
    cmn     \w, #8192
    movlt   \w, r7
    .endif
9:  add     \in, \in, lr, asr #1
    .endm

    .macro  LINEAR to, a, b, half
    .if \half
    sub     \to, \a, \b
    add     \to, \a, \to, asr #1
    .else
    rsb     \to, \b, \a, lsl #1
    .endif
    .endm

    .macro  STEREO_1718 half
    ldmdb   r0, {r8-r11}            @ x[-2], x[-1]
    .align 5
1:  LINEAR  r2, r10, r8, \half
    LINEAR  r7, r11, r9, \half
    CHECK   r2, r7
    ldmia   r0, {r8, r9}
    APPLY   r8, r2, r3
    APPLY   r9, r7, r4
    stmia   r0!, {r8, r9}
    LINEAR  r2, r8, r10, \half
    LINEAR  r7, r9, r11, \half
    CHECK   r2, r7
    ldmia   r0, {r10, r11}
    APPLY   r10, r2, r3
    APPLY   r11, r7, r4
    stmia   r0!, {r10, r11}
    cmp     r0, r1
    blo     1b
    b       .Lpass_done
    .endm

    .macro  STEREO_LOOPS
    cmp     r8, #17
    beq     .Lst17\@
    bgt     .Lst18\@
    cmn     r8, #2
    beq     .Lst_2\@
    blt     .Lst_3\@
    cmp     r8, #0
    blt     .Lst_1\@
.Lst_plain\@:
    sub     r2, r0, r8, lsl #3
    .align 5
1:
    .rept 2
    ldmia   r2!, {r8, r9}
    CHECK   r8, r9
    ldmia   r0, {r10, r11}
    APPLY   r10, r8, r3
    APPLY   r11, r9, r4
    stmia   r0!, {r10, r11}
    .endr
    cmp     r0, r1
    blo     1b
    b       .Lpass_done
.Lst17\@:
    STEREO_1718 0
.Lst18\@:
    STEREO_1718 1

.Lst_1\@:
    @ Left from the last right, right from this left
    ldr     r8, [r0, #-4]
    .align 5
1:  CHECK   r8
    ldmia   r0, {r10, r11}
    .if WIDE
    mov     r2, r3
    .endif
    APPLY   r10, r8, r3, 1
    .if WIDE
    add     r12, r10, #0x08000000
    tst     r12, #0xf0000000
    movne   r3, r2
    bne     .Lpass_done
    .endif
    APPLY   r11, r10, r4, 1
    stmia   r0!, {r10, r11}
    mov     r8, r11
    cmp     r0, r1
    blo     1b
    b       .Lpass_done

.Lst_2\@:
    @ Right from the last left, left from this right
    ldr     r8, [r0, #-8]
    .align 5
1:  CHECK   r8
    ldmia   r0, {r10, r11}
    .if WIDE
    mov     r2, r4
    .endif
    APPLY   r11, r8, r4, 1
    .if WIDE
    add     r12, r11, #0x08000000
    tst     r12, #0xf0000000
    movne   r4, r2
    bne     .Lpass_done
    .endif
    APPLY   r10, r11, r3, 1
    stmia   r0!, {r10, r11}
    mov     r8, r10
    cmp     r0, r1
    blo     1b
    b       .Lpass_done

.Lst_3\@:
    @ Each from the last one of the other
    ldmdb   r0, {r8, r9}
    .align 5
1:  CHECK   r8, r9
    ldmia   r0, {r10, r11}
    APPLY   r10, r9, r3, 1
    APPLY   r11, r8, r4, 1
    stmia   r0!, {r10, r11}
    CHECK   r10, r11
    ldmia   r0, {r8, r9}
    APPLY   r8, r11, r3, 1
    APPLY   r9, r10, r4, 1
    stmia   r0!, {r8, r9}
    cmp     r0, r1
    blo     1b
    b       .Lpass_done
    .endm

    .macro  MONO_1718 half
    ldmdb   r0, {r8, r9}
    .align 5
1:  LINEAR  r2, r9, r8, \half
    CHECK   r2
    ldr     r8, [r0]
    APPLY   r8, r2, r3
    str     r8, [r0], #4
    LINEAR  r2, r8, r9, \half
    CHECK   r2
    ldr     r9, [r0]
    APPLY   r9, r2, r3
    str     r9, [r0], #4
    cmp     r0, r1
    blo     1b
    b       .Lpass_done
    .endm

    .macro  MONO_LOOPS
    cmp     r8, #17
    beq     .Lmo17\@
    bhi     .Lmo18\@
    sub     r2, r0, r8, lsl #2
    .align 5
1:
    .rept 2
    ldr     r8, [r2], #4
    CHECK   r8
    ldr     r10, [r0]
    APPLY   r10, r8, r3
    str     r10, [r0], #4
    .endr
    cmp     r0, r1
    blo     1b
    b       .Lpass_done
.Lmo17\@:
    MONO_1718 0
.Lmo18\@:
    MONO_1718 1
    .endm

    .macro  ENTER
    stmfd   sp!, {r2, r4-r11, lr}
    cmp     r0, r1
    bhs     .Lpass_none
    ldmia   r2, {r8, r9, r10, r11}  @ term, delta, weights
    cmp     r3, #0
    mov     r5, r9, lsl #3
    mov     r3, r10, lsl #3
    mov     r4, r11, lsl #3
    mov     r6, #1
    mvn     r7, #0
    mov     r7, r7, lsl #13
    .endm

    .global wv_stereo
    .type wv_stereo, %function
    .align 5
wv_stereo:
    ENTER
    bne     .Lstereo_wide
    .set WIDE, 0
    STEREO_LOOPS
.Lstereo_wide:
    .set WIDE, 1
    STEREO_LOOPS
    .size wv_stereo, .-wv_stereo

    .global wv_mono
    .type wv_mono, %function
    .align 5
wv_mono:
    ENTER
    bne     .Lmono_wide
    .set WIDE, 0
    MONO_LOOPS
.Lmono_wide:
    .set WIDE, 1
    MONO_LOOPS

.Lpass_done:
    ldr     r2, [sp]
    mov     r3, r3, asr #3
    mov     r4, r4, asr #3
    add     r2, r2, #8
    stmia   r2, {r3, r4}
.Lpass_none:
    ldmfd   sp!, {r2, r4-r11, pc}
    .size wv_mono, .-wv_mono
    .section .note.GNU-stack,"",%progbits
