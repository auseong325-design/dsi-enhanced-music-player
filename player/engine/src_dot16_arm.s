@ ARM946E-S ITCM polyphase FIR. Match the portable resampler.c reference.
@ The packed path consumes one L|R word per tap. The Q31 path uses 64-bit
@ accumulators, with one coefficient read shared between the two channels.
@ Both paths use the same phase advance, mirror, dither, saturation and store.
@ Mono computes the left channel once and duplicates the final sample.

	.section .itcm.text.src_asm,"ax",%progbits
	.arm
	.align 2

	@ src_run_t offsets (checked in resampler.c)
	.equ R_PHASE, 20
	.equ R_POS, 24
	.equ R_OUT, 32
	.equ R_COUNT, 36
	.equ R_RNG, 40
	.equ R_HEAD, 44
	.equ R_CLIP, 48
	.equ R_FLAGS, 52
	.equ R_RIGHT, 56

	@ Q29 accumulator in \reg -> s16 in \reg.
	@ Uses r5 = headroom, r6 = rng (updated), r7 = flags, r8 = clip count
	@ (updated), r11 = 32767, r2 = 16383; clobbers r9, r10.
	.macro QUANT reg, wide=0
	cmp	r5, #32768
	beq	1f
	smull	r9, r10, \reg, r5		@ (int32)((int64)acc * headroom >> 15)
	mov	\reg, r9, lsr #15
	orr	\reg, \reg, r10, lsl #17
1:	tst	r7, #2				@ no dither?
	.if \wide
	movne	r9, #0
	.endif
	bne	2f
	eor	r6, r6, r6, lsl #13		@ xorshift32
	eor	r6, r6, r6, lsr #17
	eor	r6, r6, r6, lsl #5
	and	r9, r2, r6
	and	r10, r2, r6, lsr #16
	sub	r9, r9, r10
	.if \wide
2:	add	r9, r9, #8192
	@ One saturating add avoids wrapping an EQ impulse near either
	@ int32 rail. These overflows are already outside s16 full scale.
	qadd	\reg, \reg, r9
	.else
	add	\reg, \reg, r9
2:	add	\reg, \reg, #8192
	.endif
	mov	r9, \reg, asr #29
	teq	r9, \reg, asr #31		@ fits signed 16 bits after >>14?
	moveq	\reg, \reg, asr #14
	eorne	\reg, r11, \reg, asr #31
	addne	r8, r8, #1
	.endm

	@ r0 = coefficient pointer, r1 = packed input / left input,
	@ r2 = groups of four, r3:r4 = high words of left and right.
	@ Mono Q31 uses r4 as the low word. Packed needs no low words.
	.macro DOT4 reverse, stereo, deep
	.if \reverse
	ldmdb	r0!, {r5-r8}
	.else
	ldmia	r0!, {r5-r8}
	.endif
	ldmia	r1!, {r9-r12}
	.if \reverse
	MAC4	r8, r7, r6, r5, \stereo, \deep
	.else
	MAC4	r5, r6, r7, r8, \stereo, \deep
	.endif
	.endm

	.macro MAC4 c0, c1, c2, c3, stereo, deep
	.if \deep
	smlal	r4, r3, r9, \c0
	smlal	r4, r3, r10, \c1
	smlal	r4, r3, r11, \c2
	smlal	r4, r3, r12, \c3
	.else
	smlawb	r3, \c0, r9, r3
	.if \stereo
	smlawt	r4, \c0, r9, r4
	.endif
	smlawb	r3, \c1, r10, r3
	.if \stereo
	smlawt	r4, \c1, r10, r4
	.endif
	smlawb	r3, \c2, r11, r3
	.if \stereo
	smlawt	r4, \c2, r11, r4
	.endif
	smlawb	r3, \c3, r12, r3
	.if \stereo
	smlawt	r4, \c3, r12, r4
	.endif
	.endif
	.endm

	.macro DOT_LOOP reverse, stereo, deep
	@ 48/96 taps are multiples of eight. 76 starts with four.
	tst	r2, #1
	bne	2f
1:	DOT4	\reverse, \stereo, \deep
2:	DOT4	\reverse, \stereo, \deep
	subs	r2, r2, #2
	bgt	1b
	b	.Lout
	.endm

	@ Q31 stereo. Low/high = r5/r3 (L), r6/r4 (R). r7 is the
	@ right input pointer. Borrow lr here and restore it from [sp, #4].
	.macro PAIR c0, c1
	ldmia	r1!, {r12, lr}
	smlal	r5, r3, r12, \c0
	smlal	r5, r3, lr, \c1
	ldmia	r7!, {r12, lr}
	smlal	r6, r4, r12, \c0
	smlal	r6, r4, lr, \c1
	.endm

	.macro DEEP4 reverse
	.if \reverse
	ldmdb	r0!, {r8-r11}
	PAIR	r11, r10
	PAIR	r9, r8
	.else
	ldmia	r0!, {r8-r11}
	PAIR	r8, r9
	PAIR	r10, r11
	.endif
	.endm

	.macro DEEP_LOOP reverse
	tst	r2, #1
	bne	2f
1:	DEEP4	\reverse
2:	DEEP4	\reverse
	subs	r2, r2, #2
	bgt	1b
	ldr	lr, [sp, #4]
	b	.Lout
	.endm

	.global src_run_arm
	.type src_run_arm, %function
src_run_arm:
	push	{r0, r4-r11, lr}
	mov	lr, r0
	ldr	r4, [lr, #R_COUNT]
	str	r4, [sp, #-4]!			@ initial request
.Louter:
	ldmia	lr, {r0-r7}			@ coef,x,taps,L,M,phase,pos,last
	ldr	r8, [lr, #R_COUNT]
	cmp	r6, r7
	bgt	.Ldone
	cmp	r8, #0
	ble	.Ldone
	sub	r8, r8, #1
	str	r8, [lr, #R_COUNT]
	ldr	r7, [lr, #R_FLAGS]
	add	r1, r1, r6, lsl #2
	mov	r8, r6				@ original position for Q31 right
	cmp	r5, r3, asr #1
	movle	r9, r5
	subgt	r9, r3, r5
	addgt	r9, r9, #1			@ first address after mirrored row
	orrgt	r7, r7, #16			@ local reverse flag
	mul	r10, r2, r9
	add	r0, r0, r10, lsl #2
	mov	r2, r2, lsr #2
	add	r5, r5, r4
	@ Generator guarantees 0 < M <= 3L. Advance by 0..3 input frames.
	cmp	r5, r3, lsl #1
	subge	r5, r5, r3, lsl #1
	addge	r6, r6, #2
	cmp	r5, r3
	subge	r5, r5, r3
	addge	r6, r6, #1
	str	r5, [lr, #R_PHASE]
	str	r6, [lr, #R_POS]
	mov	r3, #0
	mov	r4, #0
	tst	r7, #8
	bne	.Ldeep
	tst	r7, #1
	bne	.Lmono
	tst	r7, #16
	bne	.Lstereo_rev
	DOT_LOOP 0, 1, 0
.Lstereo_rev:
	DOT_LOOP 1, 1, 0
.Lmono:
	tst	r7, #16
	bne	.Lmono_rev
	DOT_LOOP 0, 0, 0
.Lmono_rev:
	DOT_LOOP 1, 0, 0

.Ldeep:
	tst	r7, #1
	bne	.Ldeep_mono
	mov	r5, #0
	mov	r6, #0
	tst	r7, #16
	ldr	r7, [lr, #R_RIGHT]
	add	r7, r7, r8, lsl #2
	bne	.Ldeep_rev
	DEEP_LOOP 0
.Ldeep_rev:
	DEEP_LOOP 1
.Ldeep_mono:
	tst	r7, #16
	bne	.Ldeep_mono_rev
	DOT_LOOP 0, 0, 1
.Ldeep_mono_rev:
	DOT_LOOP 1, 0, 1

.Lout:
	ldr	r7, [lr, #R_FLAGS]
	ldr	r1, [lr, #R_OUT]
	tst	r7, #4
	bne	.Lraw
	ldr	r5, [lr, #R_HEAD]
	ldr	r6, [lr, #R_RNG]
	ldr	r8, [lr, #R_CLIP]
	mov	r11, #0x7F00
	orr	r11, r11, #0xFF
	mov	r2, r11, lsr #1
	QUANT	r3
	tst	r7, #1
	movne	r4, r3
	bne	.Lstore
	QUANT	r4
.Lstore:
	str	r6, [lr, #R_RNG]
	str	r8, [lr, #R_CLIP]
	strh	r3, [r1], #2
	strh	r4, [r1], #2
	str	r1, [lr, #R_OUT]
	b	.Louter

.Lraw:
	tst	r7, #1
	movne	r4, r3
	stmia	r1!, {r3, r4}
	str	r1, [lr, #R_OUT]
	b	.Louter

.Ldone:
	ldr	r0, [sp], #8
	sub	r0, r0, r8
	pop	{r4-r11, pc}
	.size src_run_arm, . - src_run_arm

	@ Post-EQ Q29 -> s16. Only steady, non-boosted gain. r0 points to
	@ a src_run_t with x, out, count (>0), headroom, rng, flags, clipped.
	.global src_quant_arm
	.type src_quant_arm, %function
src_quant_arm:
	push	{r0, r4-r11, lr}
	ldr	r1, [r0, #R_OUT]
	ldr	lr, [r0, #R_COUNT]
	ldr	r5, [r0, #R_HEAD]
	ldr	r6, [r0, #R_RNG]
	ldr	r7, [r0, #R_FLAGS]
	ldr	r8, [r0, #R_CLIP]
	ldr	r0, [r0, #4]
	mov	r11, #0x7F00
	orr	r11, r11, #0xFF
	mov	r2, r11, lsr #1
.Lquant:
	ldmia	r0!, {r3,r4}
	QUANT	r3, 1
	tst	r7, #1
	movne	r4, r3
	bne	.Lquant_store
	QUANT	r4, 1
.Lquant_store:
	strh	r3, [r1], #2
	strh	r4, [r1], #2
	subs	lr, lr, #1
	bne	.Lquant
	pop	{r0}
	str	r6, [r0, #R_RNG]
	str	r8, [r0, #R_CLIP]
	pop	{r4-r11, pc}
	.size src_quant_arm, . - src_quant_arm
