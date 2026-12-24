@ memcpy, memmove and memset for the ARM9 (ARMv5TE): eight words at a time. The
@ libraries bring word loops that take three times as long on a full cache line.
@ Copies between different word alignments shift whole words into place. Video
@ memory ignores byte writes, so halfword aligned copies use no bytes.

	.text
	.arm
	.align 2

	.global memmove
	.type memmove, %function
memmove:
	sub	r3, r0, r1
	cmp	r3, r2
	blo	backward			@ The end of the source is overwritten first
	.global memcpy
	.type memcpy, %function
memcpy:
	mov	r12, r0				@ Destination, r0 stays the result
	cmp	r2, #16
	blo	bytes_up
	eor	r3, r0, r1
	tst	r3, #1
	bne	bytes_first
	tst	r12, #1				@ Align the destination
	ldrneb	r3, [r1], #1
	subne	r2, r2, #1
	strneb	r3, [r12], #1
	tst	r12, #2
	ldrneh	r3, [r1], #2
	subne	r2, r2, #2
	strneh	r3, [r12], #2
	tst	r1, #2
	bne	shifted

words_up:
	push	{r4-r10, lr}
	subs	r2, r2, #64
	blo	2f
1:	ldmia	r1!, {r3-r10}
	stmia	r12!, {r3-r10}
	ldmia	r1!, {r3-r10}
	subs	r2, r2, #64
	stmia	r12!, {r3-r10}
	bhs	1b
2:	tst	r2, #32
	ldmneia	r1!, {r3-r10}
	stmneia	r12!, {r3-r10}
	tst	r2, #16
	ldmneia	r1!, {r3-r6}
	stmneia	r12!, {r3-r6}
	tst	r2, #8
	ldmneia	r1!, {r3-r4}
	stmneia	r12!, {r3-r4}
	tst	r2, #4
	ldrne	r3, [r1], #4
	strne	r3, [r12], #4
	tst	r2, #2
	ldrneh	r3, [r1], #2
	strneh	r3, [r12], #2
	tst	r2, #1
	ldrneb	r3, [r1]
	strneb	r3, [r12]
	pop	{r4-r10, pc}

bytes_first:
1:	tst	r12, #3
	ldrneb	r3, [r1], #1
	subne	r2, r2, #1
	strneb	r3, [r12], #1
	bne	1b
shifted:					@ Destination aligned, source not
	push	{r4-r11, lr}
	and	r11, r1, #3
	bic	r1, r1, #3
	ldr	r3, [r1], #4
	cmp	r11, #2
	beq	2f
	bhi	3f

	.macro	merge right, left
	subs	r2, r2, #16
	blo	9f
8:	ldmia	r1!, {r4-r7}
	mov	r8, r3, lsr #\right
	orr	r8, r8, r4, lsl #\left
	mov	r9, r4, lsr #\right
	orr	r9, r9, r5, lsl #\left
	mov	r10, r5, lsr #\right
	orr	r10, r10, r6, lsl #\left
	mov	lr, r6, lsr #\right
	orr	lr, lr, r7, lsl #\left
	mov	r3, r7
	subs	r2, r2, #16
	stmia	r12!, {r8-r10, lr}
	bhs	8b
9:	and	r2, r2, #15
	sub	r1, r1, #4
	add	r1, r1, r11
	pop	{r4-r11, lr}
	b	bytes_up
	.endm

	merge	8, 24
2:	merge	16, 16
3:	merge	24, 8

bytes_up:					@ r2 < 16, or a small tail
	orr	r3, r12, r1
	tst	r3, #1
	bne	2f
	tst	r3, #2
	bne	1f
0:	subs	r2, r2, #4
	ldrhs	r3, [r1], #4
	strhs	r3, [r12], #4
	bhi	0b
	bxeq	lr
	and	r2, r2, #3
1:	subs	r2, r2, #2			@ Both halfword aligned
	ldrhsh	r3, [r1], #2
	strhsh	r3, [r12], #2
	bhi	1b
	bxeq	lr
	tst	r2, #1
	ldrneb	r3, [r1]
	strneb	r3, [r12]
	bx	lr
2:	subs	r2, r2, #1
	ldrhsb	r3, [r1], #1
	strhsb	r3, [r12], #1
	bhi	2b
	bx	lr

backward:
	add	r1, r1, r2
	add	r12, r0, r2
	eor	r3, r12, r1
	tst	r3, #3
	bne	bytes_down
	cmp	r2, #16
	blo	bytes_down
1:	tst	r12, #3
	ldrneb	r3, [r1, #-1]!
	subne	r2, r2, #1
	strneb	r3, [r12, #-1]!
	bne	1b
	push	{r4-r10, lr}
	subs	r2, r2, #32
	blo	2f
1:	ldmdb	r1!, {r3-r10}
	subs	r2, r2, #32
	stmdb	r12!, {r3-r10}
	bhs	1b
2:	tst	r2, #16
	ldmnedb	r1!, {r3-r6}
	stmnedb	r12!, {r3-r6}
	tst	r2, #8
	ldmnedb	r1!, {r3-r4}
	stmnedb	r12!, {r3-r4}
	tst	r2, #4
	ldrne	r3, [r1, #-4]!
	strne	r3, [r12, #-4]!
	and	r2, r2, #3
	pop	{r4-r10, lr}
bytes_down:
	cmp	r2, #0
	bxeq	lr
1:	ldrb	r3, [r1, #-1]!
	subs	r2, r2, #1
	strb	r3, [r12, #-1]!
	bne	1b
	bx	lr
	.size memmove, . - memmove

	.global memset
	.type memset, %function
memset:
	mov	r12, r0
	and	r1, r1, #255
	orr	r1, r1, r1, lsl #8
	orr	r1, r1, r1, lsl #16
	cmp	r2, #8
	blo	3f
	tst	r12, #1
	subne	r2, r2, #1
	strneb	r1, [r12], #1
	tst	r12, #2
	subne	r2, r2, #2
	strneh	r1, [r12], #2
	push	{r4-r8, lr}
	mov	r3, r1
	mov	r4, r1
	mov	r5, r1
	mov	r6, r1
	mov	r7, r1
	mov	r8, r1
	mov	lr, r1
	subs	r2, r2, #64
	blo	2f
1:	stmia	r12!, {r1, r3-r8, lr}
	subs	r2, r2, #64
	stmia	r12!, {r1, r3-r8, lr}
	bhs	1b
2:	tst	r2, #32
	stmneia	r12!, {r1, r3-r8, lr}
	tst	r2, #16
	stmneia	r12!, {r1, r3-r5}
	tst	r2, #8
	stmneia	r12!, {r1, r3}
	tst	r2, #4
	strne	r1, [r12], #4
	tst	r2, #2
	strneh	r1, [r12], #2
	tst	r2, #1
	strneb	r1, [r12]
	pop	{r4-r8, pc}
3:	subs	r2, r2, #1
	strhsb	r1, [r12], #1
	bhi	3b
	bx	lr
	.size memset, . - memset
