@ ARM7TDMI. Read a 76-frame span into WRAM, expand signed stereo,
@ then filter 48 frames. The hot loop keeps the register save/restore
@ outside the packet. See mirror.arm.c for the portable equivalent.
	.text
	.arm
	.align 2

	.macro TWO a, b
	ldmia	r1!, {r4, r6, r11, r12}
	mla	r3, r4, \a, r3
	mla	r5, r6, \a, r5
	mla	r3, r11, \b, r3
	mla	r5, r12, \b, r5
	.endm

	.macro WING rev
	.rept 2
	.if \rev
	ldmdb	r0!, {r7-r10}
	TWO	r10, r9
	TWO	r8, r7
	.else
	ldmia	r0!, {r7-r10}
	TWO	r7, r8
	TWO	r9, r10
	.endif
	.endr
	.endm

	.macro FILTER rev
	.if \rev
	add	r0, r0, #64
	.endif
	WING	\rev
	add	r1, r1, #96
	WING	\rev
	sub	r1, r1, #160
	.if \rev
	add	r0, r0, #160
	.endif
	@ Widen the two Q18 partial sums to Q30.
	mov	r4, r3, asr #20
	mov	r3, r3, lsl #12
	mov	r6, r5, asr #20
	mov	r5, r5, lsl #12
	.rept 6
	.if \rev
	ldmdb	r0!, {r7-r10}
	.else
	ldmia	r0!, {r7-r10}
	.endif
	mla	r7, r8, r2, r7
	mla	r9, r10, r2, r9
	ldmia	r1!, {r10-r12, lr}
	.if \rev
	smlal	r3, r4, r9, r10
	smlal	r5, r6, r9, r11
	smlal	r3, r4, r7, r12
	smlal	r5, r6, r7, lr
	.else
	smlal	r3, r4, r7, r10
	smlal	r5, r6, r7, r11
	smlal	r3, r4, r9, r12
	smlal	r5, r6, r9, lr
	.endif
	.endr
	.endm

	.global mirror_fir
	.type mirror_fir,%function
mirror_fir:
	@ r0 = bank, r1 = window, r2 = Q16 source position, r3 = increment
	push	{r4-r11, lr}
	ldr	r4, [sp, #36]		@ stereo output
	ldr	r5, [sp, #40]		@ fade
	add	r6, r4, #192		@ output limit
	mov	r7, #0			@ clip count
	push	{r0-r7}
.Lnext:
	ldmia	sp, {r0-r3}
	add	r3, r2, r3
	str	r3, [sp, #8]
	mov	r3, r2, lsr #16
	add	r1, r1, r3, lsl #3
	tst	r2, #0x8000
	and	r3, r2, #0x7f00
	eorne	r3, r3, #0x7f00
	add	r3, r3, r3, lsl #2
	add	r0, r0, r3, lsr #3	@ row stride 160
	and	r2, r2, #255
	sub	r2, r2, #128
	rsbne	r2, r2, #0
	mov	r3, #0x20000
	mov	r5, #0x20000
	bne	.Lreverse
	FILTER	0
	b	.Lrounded
.Lreverse:
	FILTER	1
.Lrounded:
	mov	r0, r3, lsr #30
	orr	r0, r0, r4, lsl #2
	mov	r1, r5, lsr #30
	orr	r1, r1, r6, lsl #2
	add	r3, sp, #16
	ldmia	r3, {r4-r7}
	@ Signed 16-bit saturation before the startup ramp.
	mov	r8, #0x8000
	sub	r8, r8, #1
	mov	r2, r0, asr #15
	cmp	r2, r0, asr #31
	eorne	r0, r8, r0, asr #31
	addne	r7, r7, #1
	mov	r2, r1, asr #15
	cmp	r2, r1, asr #31
	eorne	r1, r8, r1, asr #31
	addne	r7, r7, #1
	cmp	r5, #128
	bhs	.Lstore
	mul	r2, r0, r5
	mul	r8, r1, r5
	mov	r0, r2, asr #7
	mov	r1, r8, asr #7
	add	r5, r5, #1
.Lstore:
	strh	r0, [r4], #2
	strh	r1, [r4], #2
	cmp	r4, r6
	stmia	r3, {r4-r7}
	bne	.Lnext
	mov	r0, r7
	add	sp, sp, #32
	pop	{r4-r11, lr}
	bx	lr
	.size mirror_fir, . - mirror_fir

	.global mirror_copy
	.type mirror_copy,%function
mirror_copy:
	@ r0, r1 = aligned L and R. r2 = window. r3 = positive pair count.
	push	{r4-r9}
.Lcopy:
	ldr	r8, [r0], #4
	ldr	r9, [r1], #4
	mov	r4, r8, lsl #16
	mov	r5, r9, lsl #16
	mov	r6, r8, asr #16
	mov	r7, r9, asr #16
	mov	r4, r4, asr #16
	mov	r5, r5, asr #16
	stmia	r2!, {r4-r7}
	subs	r3, r3, #1
	bne	.Lcopy
	pop	{r4-r9}
	bx	lr
	.size mirror_copy, . - mirror_copy
	.section .note.GNU-stack,"",%progbits
