@ Equalizer biquad for the ARM9 (ARMv5TE). Must match biquad() in eq.c bit
@ for bit (the qemu self-test compares them). Runs from main RAM. The
@ small loop stays in the instruction cache and saves ITCM for FIR data.
@
@ void eq_biquad(int32_t *x, int n, const int32_t *c, int32_t *s)
@   x: one channel of interleaved stereo Q29 frames (stride 8), in place;
@   n >= 1 frames; c: b0, b1, b2, -a1, -a2 (Q28); s: x1, x2, y1, y2, error.
@   Peaking filters have b1 = a1, so b1*x1 - a1*y1 = -a1 * (y1 - x1): four
@   multiplies per sample. Direct form I, 64-bit sum, first-order error
@   feedback (the low 28 bits of each sum go into the next one), output
@   saturated to int32 when the sum leaves +-2^59.
@   Unrolled twice with the history registers swapping roles (no moves).

	.text
	.arm
	.align 2

	.global eq_biquad
	.type eq_biquad, %function
eq_biquad:
	push	{r3-r11, lr}			@ [sp] = s
	ldr	r4, [r2]			@ b0
	ldr	r6, [r2, #8]			@ b2
	ldr	r7, [r2, #12]			@ -a1
	ldr	r8, [r2, #16]			@ -a2
	ldmia	r3, {r9-r12}			@ x1, x2, y1, y2
	ldr	r3, [r3, #16]			@ carried error
	add	r1, r0, r1, lsl #3		@ end

	@ Sample A: x1 = r9, x2 = r10, y1 = r11, y2 = r12
.Leq_a:
	mov	lr, #0
	smlal	r3, lr, r6, r10			@ b2 * x2
	subs	r5, r11, r9			@ y1 - x1
	ldr	r10, [r0]			@ in (x2 is dead)
	bvs	.Leq_wide_a
.Leq_mul_a:
	smlal	r3, lr, r7, r5			@ -a1 * (y1 - x1)
	smlal	r3, lr, r8, r12			@ -a2 * y2
	smlal	r3, lr, r4, r10			@ b0 * in
	mov	r5, lr, asr #27
	teq	r5, lr, asr #31
	bne	.Leq_sat_a
	mov	r12, r3, lsr #28		@ y = sum >> 28 (y2 is dead)
	orr	r12, r12, lr, lsl #4
	bic	r3, r3, #0xF0000000		@ error = low 28 bits
.Leq_st_a:
	str	r12, [r0], #8
	cmp	r0, r1
	beq	.Leq_end_a

	@ Sample B: x1 = r10, x2 = r9, y1 = r12, y2 = r11
	mov	lr, #0
	smlal	r3, lr, r6, r9			@ b2 * x2
	subs	r5, r12, r10			@ y1 - x1
	ldr	r9, [r0]			@ in
	bvs	.Leq_wide_b
.Leq_mul_b:
	smlal	r3, lr, r7, r5
	smlal	r3, lr, r8, r11			@ -a2 * y2
	smlal	r3, lr, r4, r9			@ b0 * in
	mov	r5, lr, asr #27
	teq	r5, lr, asr #31
	bne	.Leq_sat_b
	mov	r11, r3, lsr #28
	orr	r11, r11, lr, lsl #4
	bic	r3, r3, #0xF0000000
.Leq_st_b:
	str	r11, [r0], #8
	cmp	r0, r1
	bne	.Leq_a

	@ Back in the A layout: x1 = r9, x2 = r10, y1 = r11, y2 = r12
	pop	{r2}
	stmia	r2, {r9-r12}
	str	r3, [r2, #16]
	pop	{r4-r11, pc}

.Leq_end_a:					@ B layout: x1 = r10, x2 = r9, y1 = r12, y2 = r11
	pop	{r2}
	str	r10, [r2]
	str	r9, [r2, #4]
	str	r12, [r2, #8]
	str	r11, [r2, #12]
	str	r3, [r2, #16]
	pop	{r4-r11, pc}

@ The difference y1 - x1 can need 33 bits at opposite rails.
@ Correct the high word by +/- a1 before multiplying the low word.
.Leq_wide_a:
	cmp	r5, #0
	addlt	lr, lr, r7
	subge	lr, lr, r7
	b	.Leq_mul_a
.Leq_wide_b:
	cmp	r5, #0
	addlt	lr, lr, r7
	subge	lr, lr, r7
	b	.Leq_mul_b
.Leq_sat_a:
	mvn	r12, #0x80000000		@ INT32_MAX
	cmp	lr, #0
	movlt	r12, #0x80000000		@ INT32_MIN
	mov	r3, #0
	b	.Leq_st_a
.Leq_sat_b:
	mvn	r11, #0x80000000
	cmp	lr, #0
	movlt	r11, #0x80000000
	mov	r3, #0
	b	.Leq_st_b
	.size eq_biquad, . - eq_biquad
