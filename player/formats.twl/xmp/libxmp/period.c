/* Periods, notes and pitch bends. Same functions and formulas as libxmp's
 * period.c, but table driven: libm costs thousands of cycles per call on an
 * ARM9 without FPU, and the player needs several calls per channel and tick. */
#include "common.h"
#include "period.h"
#include "../pitch_tables.h"

#define OCTAVE		153600		/* pitch bend units per octave */
#define LOG_BASE	461087120	/* log2(PERIOD_BASE) in Q25 */
#define LOG_C4		437207701	/* log2(8363) in Q25 */
#define LOG_CSPD	269435541	/* log2(8363 / 32) in Q25 */

/* v * 2^e for v > 0 and results far from the limits of a double */
static double scale(uint32 v, int e)
{
	union { double d; uint64 u; } x;
	x.d = v;
	x.u += (int64)e << 52;
	return x.d;
}

static double times(double d, int e)
{
	union { double d; uint64 u; } x;
	x.d = d;
	x.u += (int64)e << 52;
	return x.d;
}

/* log2(x) in Q25, x > 0 and normal */
static int32 log2q(double d)
{
	union { double d; uint64 u; } x;
	uint32 m, i;
	int32 r, r2, r3;
	int e;

	x.d = d;
	e = (int)(x.u >> 52 & 0x7ff) - 1023;
	m = 0x80000000u | (uint32)(x.u >> 21 & 0x7fffffff);	/* 1.31 */
	i = m >> 25 & 63;
	r = (int32)((((uint64)m * log_inv[i]) >> 30) - (1LL << 32));	/* 0.32 */
	r2 = (int32)((int64)r * r >> 32);
	r3 = (int32)((int64)r2 * r >> 32);
	r = r - r2 / 2 + r3 / 3;
	return e * (1 << 25) + log_base[i] + (int32)((((int64)r * 1549082005 >> 30) + 64) >> 7);
}

/* floor(k / n) and the remainder */
static int split(int k, int n, int *rem)
{
	int o = k / n;
	int r = k - o * n;
	if (r < 0) {
		r += n;
		o--;
	}
	*rem = r;
	return o;
}

/* 2^(k / 1536) = result * 2^(*e) */
static uint32 exp2_fine(int k, int *e)
{
	int r;
	*e = split(k, 1536, &r) - 30;
	return (uint32)((uint64)pitch_semi[r >> 7] * pitch_fine[r & 127] >> 31);
}

/* Get period from note */
double libxmp_note_to_period(struct context_data *ctx, int n, int f, double adj)
{
	struct module_data *m = &ctx->m;
	double per;
	int e;
	uint32 v;

	/* Broken files only: keep the powers of two inside the double range. */
	CLAMP(n, -1000, 1000);
	CLAMP(f, -100000, 100000);

	switch (m->period_type) {
	case PERIOD_LINEAR:
		per = ((240 - n) * 128 - f) * 0.125;		/* Linear */
		break;
	case PERIOD_CSPD:
		v = exp2_fine(n * 128, &e);			/* Hz */
		per = scale(v, e - 5) * 8363.0 + f;
		break;
	default:						/* Amiga */
		v = exp2_fine(-(n * 128 + f), &e);
		per = scale(v, e) * PERIOD_BASE;
	}

	if (adj > 0.1) {
		per *= adj;
	}
	return per;
}

/* Get note from period */
/* This function is used only by the MOD loader */
int libxmp_period_to_note(int p)
{
	int v;

	if (p <= 0) {
		return 0;
	}
	v = (int)((12LL * (LOG_BASE - log2q(p)) + (1 << 24)) >> 25);
	return v + 1;
}

/* Get pitchbend from base note and amiga period */
int libxmp_period_to_bend(struct context_data *ctx, double p, int n, double adj)
{
	struct module_data *m = &ctx->m;
	int64 d;

	if (n == 0 || p < 0.1) {
		return 0;
	}
	if (p > 1e9) {
		p = 1e9;
	}
	CLAMP(n, -1000, 1000);

	if (m->period_type == PERIOD_LINEAR) {
		return (int)(((240 - n) * 16 - p) * 800.0);
	}
	d = log2q(p);
	if (adj > 0.1) {
		d -= log2q(adj);
	}
	d = m->period_type == PERIOD_CSPD ? d - LOG_CSPD : LOG_BASE - d;
	return (int)((d * OCTAVE + (1 << 24)) >> 25) - n * (OCTAVE / 12);
}

/* Convert finetune = 1200 * log2(C2SPD/8363)) */
void libxmp_c2spd_to_note(int c2spd, int *n, int *f)
{
	int c;

	if (c2spd <= 0) {
		*n = *f = 0;
		return;
	}

	c = (int)((int64)(log2q(c2spd) - LOG_C4) * 1536 / (1 << 25));
	*n = c / 128;
	*f = c % 128;
}

/* 2^(pitch / OCTAVE) in Q24, pitch at most 8 octaves above zero */
static uint64 exp2_pitch(int pitch)
{
	int r, rest, e;
	uint32 v;

	e = split(pitch, OCTAVE, &r);
	rest = r % 100;
	v = exp2_fine(r / 100, &r);			/* Q30, 1..2 */
	v += (uint32)((uint64)v * (rest * 19382u) >> 32);	/* 2^32 * ln(2) / OCTAVE */
	e -= 6;
	return e >= 0 ? (uint64)v << e : e > -32 ? v >> -e : 0;
}

/* Sample frames per output frame in 32.32, for a pitch in 1/12800 semitones
 * above note 0 and a sample that plays c5spd frames per second at note 60. */
int64 libxmp_pitch_to_step(int pitch, uint32 rate_scale)
{
	CLAMP(pitch, -10 * OCTAVE, 20 * OCTAVE);
	if (pitch > 8 * OCTAVE) {
		return (int64)(exp2_pitch(pitch - 12 * OCTAVE) * rate_scale >> 12);
	}
	return (int64)(exp2_pitch(pitch) * rate_scale >> 24);
}

/* c5spd / (32 * output rate) in Q32 */
uint32 libxmp_step_scale(double c5spd, int rate)
{
	double d;
	if (!(c5spd > 0)) {
		return 0;
	}
	d = times(c5spd, 27) / rate;
	return d < 4294967295.0 ? (uint32)d : 0xffffffffu;
}

/* Gravis Ultrasound frequency increments in steps of Hz/1024, where Hz is the
 * current rate of the card and is dependent on the active channel count.
 * For <=14 channels, the rate is 44100. For 15 to 32 channels, the rate is
 * round(14 * 44100 / active_channels).
 */
static const float GUS_rates[19] = {
	/* <= 14 */ 44100.0f,
	/* 15-20 */ 41160.0f,  38587.5f,  36317.65f, 34300.0f, 32494.74f, 30870.0f,
	/* 21-26 */ 29400.0f,  28063.64f, 26843.48f, 25725.0f, 24696.0f,  23746.15f,
	/* 27-32 */ 22866.67f, 22050.0f,  21289.66f, 20580.0f, 19916.13f, 19294.75f
};

/* Get a Gravis Ultrasound frequency offset in Hz for a given number of steps.
 */
double libxmp_gus_frequency_steps(int num_steps, int num_channels_active)
{
	CLAMP(num_channels_active, 14, 32);
	return (num_steps * GUS_rates[num_channels_active - 14]) / 1024.0;
}
