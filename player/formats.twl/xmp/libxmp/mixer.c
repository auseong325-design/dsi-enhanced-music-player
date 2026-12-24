/* Software mixer. Written for this port, it replaces libxmp's mixer.c and mix_*.c.
 *
 * Voice handling (loops, sample swaps, reverse play, volumes, pan law) follows libxmp
 * and its test cases. Different here:
 * - Positions are 32.32 fixed point. Skipping frames ends in the same state as
 *   mixing them, so a seek is exact.
 * - Output is mixed in blocks that stay in the data cache, not in whole ticks.
 * - Interpolation by load: windowed sinc, 4-point spline or linear, the best for
 *   the loudest voices. With far too many voices the quietest are not mixed.
 * - Volumes ramp over 128 frames, new notes over 16. The last output of a voice
 *   that is cut fades out through one shared decay.
 * The inner loops are in kernels.s and kernels.c. */
#include "common.h"
#include "virtual.h"
#include "mixer.h"
#include "period.h"
#include "player.h"	/* for set_sample_end() */
#include "../kernels.h"

#define PITCH_LIMIT	2110664		/* period 1 */
#define RAMP_VOLUME	7		/* log2 of frames */
#define RAMP_NOTE	4
#define FIXED(x)	((int64)(x) << 32)

/* Cycles per output frame for a voice, measured with the player's share */
enum { MIX_LINEAR, MIX_SPLINE, MIX_SINC };
#define COST_LINEAR	26
#define COST_SPLINE	11		/* on top of linear */
#define COST_SINC	52
#define COST_FILTER	16
/* BUDGET: better interpolation, for the loudest voices first, up to here.
 * LIMIT: beyond it the quietest voices are not mixed. */
#ifdef MUSIC_NTR
#define BUDGET		700
#define LIMIT		950
#else
#define BUDGET		1000
#define LIMIT		1300
#endif
#define SPLINE_STEP	0x180000000LL	/* above, a spline only adds aliases */

static void add_fade(int32 *fade, int32 v)
{
	int64 sum = (int64)*fade + v;

	CLAMP(sum, -(1 << 28), 1 << 28);
	*fade = (int32)sum;
}

/* The voice stops here: let its last output fade. */
void libxmp_mixer_cut(struct context_data *ctx, struct mixer_voice *vi)
{
	struct mixer_data *s = &ctx->s;

	add_fade(&s->fade_l, (int32)((int64)vi->last * (vi->vol_l >> 16) >> 16));
	add_fade(&s->fade_r, (int32)((int64)vi->last_r * (vi->vol_r >> 16) >> 16));
	vi->last = vi->last_r = 0;
	vi->vol_l = vi->vol_r = 0;
	vi->ramp = 0;
}

static void anticlick(struct context_data *ctx, struct mixer_voice *vi)
{
	libxmp_mixer_cut(ctx, vi);
	vi->flags |= ANTICLICK;
}

static void set_sample_end(struct context_data *ctx, int voc, int end)
{
	struct player_data *p = &ctx->p;
	struct module_data *m = &ctx->m;
	struct mixer_voice *vi = &p->virt.voice_array[voc];
	struct channel_data *xc;

	if ((uint32)voc >= p->virt.maxvoc || vi->chn < 0)
		return;

	xc = &p->xc_data[vi->chn];

	if (end) {
		SET_NOTE(NOTE_SAMPLE_END);
		vi->active = 0;
		if (HAS_QUIRK(QUIRK_RSTCHN)) {
			libxmp_virt_resetvoice(ctx, voc, 0);
		}
	} else {
		RESET_NOTE(NOTE_SAMPLE_END);
	}
}

static int has_active_sustain_loop(const struct mixer_voice *vi, const struct xmp_sample *xxs)
{
	return (xxs->flg & XMP_SAMPLE_SLOOP) && (~vi->flags & VOICE_RELEASE);
}

static int has_active_loop(const struct mixer_voice *vi, const struct xmp_sample *xxs)
{
	return (xxs->flg & XMP_SAMPLE_LOOP) || has_active_sustain_loop(vi, xxs);
}

/* Update the voice endpoints based on current sample loop state. */
static void adjust_voice_end(struct context_data *ctx, struct mixer_voice *vi)
{
	const struct xmp_sample *xxs = &ctx->m.mod.xxs[vi->smp];
	const struct extra_sample_data *xtra = &ctx->m.xtra[vi->smp];

	vi->flags &= ~VOICE_BIDIR;

	if (has_active_sustain_loop(vi, xxs)) {
		vi->start = xtra->sus;
		vi->end = xtra->sue;
		if (xxs->flg & XMP_SAMPLE_SLOOP_BIDIR) vi->flags |= VOICE_BIDIR;

	} else if (xxs->flg & XMP_SAMPLE_LOOP) {
		vi->start = xxs->lps;
		if ((xxs->flg & XMP_SAMPLE_LOOP_FULL) && (~vi->flags & SAMPLE_LOOP)) {
			vi->end = xxs->len;
		} else {
			vi->end = xxs->lpe;
			if (xxs->flg & XMP_SAMPLE_LOOP_BIDIR) vi->flags |= VOICE_BIDIR;
		}
	} else {
		vi->start = 0;
		vi->end = xxs->len;
	}
	/* A seek or sample change can leave broken loops of synth instruments. */
	if (vi->end > xxs->len)
		vi->end = xxs->len;
	if (vi->start >= vi->end) {
		vi->start = 0;
		vi->end = MAX(xxs->len, 1);
	}
}

/* The position has reached the end of a loop: wrap it. */
static void loop_reposition(struct context_data *ctx, struct mixer_voice *vi)
{
	int64 start, end, len;

	if (~vi->flags & SAMPLE_LOOP) {
		vi->flags |= SAMPLE_LOOP;
		adjust_voice_end(ctx, vi);
	}
	start = FIXED(vi->start);
	end = FIXED(vi->end);
	len = end - start;

	if (~vi->flags & VOICE_BIDIR) {
		if (~vi->flags & VOICE_REVERSE) {
			if (vi->pos >= end) {
				vi->pos -= len;
				if (vi->pos >= end)
					vi->pos = start + (vi->pos - start) % len;
			}
		} else {
			if (vi->pos <= start) {
				vi->pos += len;
				if (vi->pos <= start)
					vi->pos = end - (start - vi->pos) % len;
			}
		}
	} else {
		/* Bidirectional loop: count the distance from the start on, forward
		 * first, then back. OpenMPT Bidi-Loops.it: "In Impulse Tracker's
		 * software mixer, ping-pong loops are shortened by one sample." */
		int64 period = 2 * len - FIXED(ctx->s.bidir_adjust);
		int64 at = vi->flags & VOICE_REVERSE ? period - (vi->pos - start) : vi->pos - start;

		if (period <= 0)
			period = len;
		if (at >= period)
			at = at < 2 * period ? at - period : at % period;
		if (at < len) {
			vi->flags &= ~VOICE_REVERSE;
			vi->pos = start + at;
		} else {
			vi->flags |= VOICE_REVERSE;
			vi->pos = start + period - at;
		}
	}
}

static void hotswap_sample(struct context_data *ctx, struct mixer_voice *vi, int voc, int smp)
{
	int vol = vi->vol;
	int pan = vi->pan;
	libxmp_mixer_setpatch(ctx, voc, smp, 0);
	vi->flags |= SAMPLE_LOOP;
	vi->vol = vol;
	vi->pan = pan;
}

static void update_step(struct context_data *ctx, struct mixer_voice *vi)
{
	int64 step;

	if (vi->step_pitch == vi->pitch && vi->step_smp == vi->smp + 1)
		return;
	step = libxmp_pitch_to_step(vi->pitch, ctx->m.xtra[vi->smp].scale);
	/* Below 0.001 and above 32767 the voice waits. */
	vi->step = step < 4294967 || step > FIXED(SHRT_MAX) ? 0 : step;
	vi->step_pitch = vi->pitch;
	vi->step_smp = vi->smp + 1;
}

/* Length of a tick in 1/65536 frames */
uint32 libxmp_mixer_ticksize(struct context_data *ctx, int bpm)
{
	struct mixer_data *s = &ctx->s;
	struct module_data *m = &ctx->m;
	double calc;

	if (bpm != s->tick_bpm) {
		if (bpm < 1)
			bpm = 1;
		calc = m->time_factor * m->rrate / 1000.0 * s->freq * 65536.0 / bpm;
		/* A tick is at least 64 frames, at most a second. */
		if (!(calc > 64 * 65536.0))
			calc = 64 * 65536.0;
		if (calc > s->freq * 65536.0)
			calc = s->freq * 65536.0;
		s->tick_size = (uint32)calc;
		s->tick_bpm = bpm;
	}
	return s->tick_size;
}

/* The loudest voices whose cost fits: those above level, and at level the first
 * few. As one number, level * 256 + 255 - few: more means fewer voices. */
#define LEVELS		32
struct load {
	uint16 cost[LEVELS];
	uint8 count[LEVELS];
};

static int threshold(const struct load *load, int *budget)
{
	int i, left = *budget;

	for (i = LEVELS - 1; i > 0; i--) {
		if (load->cost[i] > left) {
			*budget = 0;
			return i * 256 + 255 - (left > 0 ? left * load->count[i] / load->cost[i] : 0);
		}
		left -= load->cost[i];
	}
	*budget = left;
	return 0;
}

static int is_loud(int *few, int threshold, int level)
{
	return level > threshold >> 8 || (level == threshold >> 8 && --*few >= 0);
}

/* A higher threshold counts at once, a lower one after a while. */
static void set_threshold(struct mixer_data *s, int i, int value)
{
	if (value >= s->threshold[i]) {
		s->threshold[i] = value;
		s->wait[i] = 12;
	} else if (--s->wait[i] <= 0) {
		s->threshold[i] = value;
		s->wait[i] = 12;
	}
}

/* In steps of about 3 dB, 0 for silence */
static int loudness(const struct mixer_voice *vi, int vol_l, int vol_r)
{
	int v = MAX(MAX(abs(vol_l), abs(vol_r)), MAX(abs(vi->vol_l), abs(vi->vol_r)) >> 16);
	int bit;

	if (v < 2)
		return v;
	bit = 31 - __builtin_clz(v);
	return bit * 2 + (v >> (bit - 1) & 1);
}

/* All voices at full level in the same direction must fit into 32 bits: lowers
 * the volume of far too many loud ones. */
#define HEADROOM	160000
static int safe_volume(const struct player_data *p, int amp)
{
	int voc, total = 0;

	for (voc = 0; voc < p->virt.maxvoc; voc++) {
		const struct mixer_voice *vi = &p->virt.voice_array[voc];

		if (vi->chn >= 0 && vi->vol) {
			int pan = vi->pan == PAN_SURROUND ? 0 : abs(vi->pan);
			int vol = abs(vi->vol * amp >> 8) * (0x80 + pan) >> 9;
			total += MIN(vol, 32767) << !!vi->filter.on;
		}
	}
	return total > HEADROOM ? (int)((int64)amp * HEADROOM / total) : amp;
}

/* Turns the state of the player into volumes, steps and an interpolation
 * method for the frames of the next tick. */
void libxmp_mixer_prepare(struct context_data *ctx)
{
	struct player_data *p = &ctx->p;
	struct mixer_data *s = &ctx->s;
	struct module_data *m = &ctx->m;
	struct mixer_voice *vi;
	struct load all, spline, sinc;
	int few[3], i, budget, spent = 0, voices = 0, voc;
	int amp = s->amp;

	memset(&all, 0, sizeof(all));
	memset(&spline, 0, sizeof(spline));
	memset(&sinc, 0, sizeof(sinc));
	for (i = 0; i < 3; i++)
		few[i] = 255 - (s->threshold[i] & 255);

	s->tick_frac += libxmp_mixer_ticksize(ctx, p->bpm);
	s->ticksize = s->tick_frac >> 16;
	s->tick_frac &= 0xffff;

	/* OpenMPT Bidi-Loops.it */
	s->bidir_adjust = IS_PLAYER_MODE_IT() ? 1 : 0;

	/* Mix volume (S3M and IT) */
	if (m->mvolbase > 0 && m->mvol != m->mvolbase)
		amp = amp * m->mvol / m->mvolbase;
	amp = safe_volume(p, amp);

	for (voc = 0; voc < p->virt.maxvoc; voc++) {
		int vol, vol_l, vol_r, shift, level;

		vi = &p->virt.voice_array[voc];
		if (vi->chn < 0)
			continue;

		if (vi->pitch > PITCH_LIMIT) {
			libxmp_virt_resetvoice(ctx, voc, 1);
			continue;
		}
		if (vi->pos < 0)
			vi->pos = 0;

		/* Sample is paused - skip channel unless a new sample is queued. */
		if (vi->flags & SAMPLE_PAUSED) {
			if ((~vi->flags & SAMPLE_QUEUED) || vi->queued.smp < 0) {
				vi->flags &= ~SAMPLE_QUEUED;
				vi->step = 0;
				vi->step_smp = 0;
				libxmp_mixer_cut(ctx, vi);
				continue;
			}
			hotswap_sample(ctx, vi, voc, vi->queued.smp);
			adjust_voice_end(ctx, vi);
			vi->pos = FIXED(vi->start);
		} else {
			adjust_voice_end(ctx, vi);
		}
		update_step(ctx, vi);
		if (vi->step == 0) {
			libxmp_mixer_cut(ctx, vi);
			continue;
		}

		vol = vi->vol * amp >> 8;
		if (vi->pan == PAN_SURROUND) {
			vol_l = vol * 0x80;
			vol_r = -vol_l;
		} else {
			vol_l = vol * (0x80 - vi->pan);
			vol_r = vol * (0x80 + vi->pan);
		}
		vol_l >>= 9;
		vol_r >>= 9;
		CLAMP(vol_l, -32767, 32767);
		CLAMP(vol_r, -32767, 32767);

		if (vi->filter.cutoff >= 0xfe && vi->filter.resonance == 0)
			vi->filter.on = 0;

		level = loudness(vi, vol_l, vol_r);
		if (level) {
			int cost = COST_LINEAR + (vi->filter.on ? COST_FILTER : 0);
			int extra = vi->step < SPLINE_STEP ? COST_SPLINE : 0;

			voices++;
			spent += cost;
			all.cost[level] += cost;
			all.count[level]++;
			spline.cost[level] += extra;
			spline.count[level]++;
			sinc.cost[level] += COST_SINC - extra;
			sinc.count[level]++;
			vi->quality = is_loud(&few[2], s->threshold[2], level) ? MIX_SINC :
				is_loud(&few[1], s->threshold[1], level) && extra ? MIX_SPLINE : MIX_LINEAR;
			if (!is_loud(&few[0], s->threshold[0], level))
				vol_l = vol_r = 0;
		}

		vol_l = XMP_ASL(vol_l, 16);
		vol_r = XMP_ASL(vol_r, 16);
		if (vol_l != vi->vol_l || vol_r != vi->vol_r) {
			shift = vi->flags & ANTICLICK ? RAMP_NOTE : RAMP_VOLUME;
			vi->to_l = vol_l;
			vi->to_r = vol_r;
			vi->inc_l = (vol_l >> shift) - (vi->vol_l >> shift);
			vi->inc_r = (vol_r >> shift) - (vi->vol_r >> shift);
			vi->ramp = 1 << shift;
		} else {
			vi->ramp = 0;
		}
		vi->flags &= ~ANTICLICK;
	}
	s->voices = voices;

	/* What the next tick may use */
	budget = LIMIT;
	set_threshold(s, 0, threshold(&all, &budget));
	budget = BUDGET - spent;
	set_threshold(s, 1, threshold(&spline, &budget));
	set_threshold(s, 2, threshold(&sinc, &budget));
}

/* Frames until the distance is covered, at most n. dist > 0 */
static int frames_until(int64 dist, int64 step, int n)
{
	int count, bit;

	if (step * (n - 1) < dist)
		return n;
	if (n > MIX_BLOCK)
		return (int)((dist - 1) / step) + 1;
	dist--;
	for (count = 1, bit = MIX_BLOCK / 2; bit; bit >>= 1) {
		if (dist >= step * bit) {
			dist -= step * bit;
			count += bit;
		}
	}
	return count;
}

/* Interpolation reads up to 3 samples before and 4 after a position, which may
 * be one before the loop when it plays backwards. Near the ends of a loop those
 * must come from the other end, so they are put in place for one run and
 * restored after it. */
#define BEFORE	4
#define AFTER	5
struct seam {
	int before, after;
	int16 saved[2][BEFORE + AFTER];
};

static int planes(const struct xmp_sample *xxs)
{
	return xxs->flg & XMP_SAMPLE_STEREO ? 2 : 1;
}

/* The sample that plays i samples after the end of a loop, or before its start
 * for a negative i */
static int loop_sample(const struct mixer_voice *vi, int i, int adjust)
{
	int len = vi->end - vi->start, period = len;

	if (vi->flags & VOICE_BIDIR)
		period = MAX(2 * len - adjust, 1);
	if (i >= 0)
		i += len;
	i %= period;
	if (i < 0)
		i += period;
	return vi->start + (i < len ? i : 2 * len - 1 - i);
}

static void wrap_loop(const struct mixer_voice *vi, const struct xmp_sample *xxs, struct seam *seam, int adjust)
{
	int plane, i;

	for (plane = 0; plane < planes(xxs); plane++) {
		int origin = plane * SAMPLE_PLANE(xxs);
		int16 *saved = seam->saved[plane];
		for (i = 0; i < seam->before + seam->after; i++) {
			int k = i < seam->after ? i : seam->after - 1 - i;
			int to = k < 0 ? vi->start + k : vi->end + k;
			int from = loop_sample(vi, k, adjust);
			if (xxs->flg & XMP_SAMPLE_16BIT) {
				int16 *d = (int16 *)xxs->data + origin;
				*saved++ = d[to];
				d[to] = d[from];
			} else {
				int8 *d = (int8 *)xxs->data + origin;
				*saved++ = d[to];
				d[to] = d[from];
			}
		}
	}
}

static void unwrap_loop(const struct mixer_voice *vi, const struct xmp_sample *xxs, const struct seam *seam)
{
	int plane, i;

	for (plane = 0; plane < planes(xxs); plane++) {
		int origin = plane * SAMPLE_PLANE(xxs);
		const int16 *saved = seam->saved[plane];
		for (i = 0; i < seam->before + seam->after; i++) {
			int to = origin + (i < seam->after ? vi->end + i : vi->start - 1 - (i - seam->after));
			if (xxs->flg & XMP_SAMPLE_16BIT)
				((int16 *)xxs->data)[to] = *saved++;
			else
				((int8 *)xxs->data)[to] = (int8)*saved++;
		}
	}
}

/* One channel of a sample, or both at once: first the part with a volume ramp,
 * then the rest. */
static void mix_plane(int32 *mono, struct mixer_voice *vi, const struct xmp_sample *xxs, int64 pos, int32 *out, int n, int plane, int left, int right)
{
	static mix_fetch_t *const fetch[3][2] = {
		{ xmp_linear8, xmp_linear16 }, { xmp_spline8, xmp_spline16 }, { xmp_sinc8, xmp_sinc16 },
	};
	static mix_direct_t *const direct[2][2] = {
		{ xmp_linear8_mix, xmp_linear16_mix }, { xmp_spline8_mix, xmp_spline16_mix },
	};
	int64 step = vi->flags & VOICE_REVERSE ? -vi->step : vi->step;
	int is16 = !!(xxs->flg & XMP_SAMPLE_16BIT);
	const uint8 *data = xxs->data + ((size_t)(plane * SAMPLE_PLANE(xxs)) << is16);
	int quality = vi->quality;
	int ramp = MIN(vi->ramp, n);
	int32 vol_l = ramp == vi->ramp && ramp ? vi->to_l : vi->vol_l;
	int32 vol_r = ramp == vi->ramp && ramp ? vi->to_r : vi->vol_r;
	uint32 volume = (left ? (uint32)vol_l >> 16 : 0) | (right ? (uint32)vol_r & 0xffff0000u : 0);
	int32 last = 0;
	mix_filter_t filter;
	mix_run_t run;

	run.step_frac = (uint32)step;
	run.step = (int32)(step >> 32);
	run.table = quality < MIX_SINC ? xmp_spline :
		vi->step < 0x120000000LL ? xmp_sinc_full :
		vi->step < 0x1a0000000LL ? xmp_sinc_mid : xmp_sinc_low;
	filter.y[0] = vi->filter.y[plane][0];
	filter.y[1] = vi->filter.y[plane][1];
	filter.a0 = vi->filter.a0;
	filter.b1 = vi->filter.b1;

	while (n > 0) {
		int count = ramp ? ramp : n;
		const uint8 *at = data + (ptrdiff_t)(pos >> 32) * (1 << is16);

		run.frac = (uint32)pos;
		if (!ramp && !vi->filter.on && quality < MIX_SINC) {
			last = direct[quality][is16](out, at, &run, count, volume);
			break;
		}
		fetch[quality][is16](mono, at, &run, count);
		if (vi->filter.on == 1) {
			filter.y[0] = filter.y[1] = mono[0] * 2;
			vi->filter.on = 2;
		}
		if (ramp) {
			mix_ramp_t vol;
			vol.l = left ? vi->vol_l : 0;
			vol.inc_l = left ? vi->inc_l : 0;
			vol.r = right ? vi->vol_r : 0;
			vol.inc_r = right ? vi->inc_r : 0;
			if (vi->filter.on)
				xmp_filter(mono, count, &filter);
			xmp_mix_ramp(out, mono, count, &vol);
			last = mono[count - 1];
			if (!volume)
				break;
		} else if (vi->filter.on) {
			last = xmp_filter_mix(out, mono, count, volume, &filter);
		} else {
			xmp_mix(out, mono, count, volume);
			last = mono[count - 1];
		}
		ramp = 0;
		pos += step * count;
		out += count * 2;
		n -= count;
	}
	vi->filter.y[plane][0] = filter.y[0];
	vi->filter.y[plane][1] = filter.y[1];
	if (left)
		vi->last = last;
	if (right)
		vi->last_r = last;
}

/* Mixes n frames of a voice that stays inside its loop or sample. */
static void mix_run(struct context_data *ctx, struct mixer_voice *vi, const struct xmp_sample *xxs, int32 *out, int n)
{
	struct seam seam;
	int32 *mono = ctx->mono;
	int64 step = vi->flags & VOICE_REVERSE ? -vi->step : vi->step;
	/* Sample i lasts from i to i + 1, also backwards. */
	int64 pos = vi->flags & VOICE_REVERSE && !ctx->s.bidir_adjust ? vi->pos - FIXED(1) : vi->pos;
	int first = (int)(pos >> 32);
	int last = (int)((pos + step * (n - 1)) >> 32);
	int filter = vi->filter.on;

	seam.before = seam.after = 0;
	if (has_active_loop(vi, xxs)) {
		if (MAX(first, last) + AFTER >= vi->end)
			seam.after = AFTER;
		if ((vi->flags & SAMPLE_LOOP) && MIN(first, last) - BEFORE < vi->start)
			seam.before = BEFORE;
		if (seam.before + seam.after)
			wrap_loop(vi, xxs, &seam, ctx->s.bidir_adjust);
	}

	/* A stereo sample plays its left half on the left only. */
	if (planes(xxs) == 1) {
		mix_plane(mono, vi, xxs, pos, out, n, 0, 1, 1);
	} else {
		mix_plane(mono, vi, xxs, pos, out, n, 0, 1, 0);
		vi->filter.on = filter;
		mix_plane(mono, vi, xxs, pos, out, n, 1, 0, 1);
	}

	if (seam.before + seam.after)
		unwrap_loop(vi, xxs, &seam);
}

/* Volume of the voice n frames later */
static void ramp_volume(struct mixer_voice *vi, int n)
{
	if (vi->ramp > n) {
		vi->vol_l += vi->inc_l * n;
		vi->vol_r += vi->inc_r * n;
		vi->ramp -= n;
	} else if (vi->ramp) {
		vi->vol_l = vi->to_l;
		vi->vol_r = vi->to_r;
		vi->ramp = 0;
	}
}

/* Adds the decay of cut voices to n frames. What is left goes on later. */
static void play_fade(struct mixer_data *s, int32 *out, int n)
{
	int32 l = s->fade_l, r = s->fade_r;

	for (; n > 0; n--, out += 2) {
		out[0] += l;
		out[1] += r;
		l -= l >> 6;
		r -= r >> 6;
	}
	/* 64 stays 64 here, that is far below 16 bits. */
	s->fade_l = l >= -64 && l <= 64 ? 0 : l;
	s->fade_r = r >= -64 && r <= 64 ? 0 : r;
}

/* Cuts a voice in the middle of a block. */
static void cut_here(struct context_data *ctx, struct mixer_voice *vi, int32 *out, int n)
{
	struct mixer_data *s = &ctx->s;
	int32 l = s->fade_l, r = s->fade_r;

	s->fade_l = s->fade_r = 0;
	libxmp_mixer_cut(ctx, vi);
	if (out && (s->fade_l | s->fade_r))
		play_fade(s, out, n);
	add_fade(&s->fade_l, l);
	add_fade(&s->fade_r, r);
}

/* Advances a voice by n frames, mixed into out unless that is NULL. */
static void play_voice(struct context_data *ctx, int voc, int32 *out, int n)
{
	struct player_data *p = &ctx->p;
	struct xmp_module *mod = &ctx->m.mod;
	struct mixer_voice *vi = &p->virt.voice_array[voc];
	const struct xmp_sample *xxs = &mod->xxs[vi->smp];
	int split = p->xc_data[vi->chn].split;

	while (n > 0) {
		int64 start = FIXED(vi->start), end = FIXED(vi->end);
		int count = 0, looped;

		if (~vi->flags & VOICE_REVERSE) {
			if (vi->pos < end)
				count = frames_until(end - vi->pos, vi->step, n);
		} else {
			if (vi->pos > start)
				count = frames_until(vi->pos - start, vi->step, n);
		}
		looped = has_active_loop(vi, xxs) && !split;

		if (count) {
			if (out && (vi->ramp || (vi->vol_l | vi->vol_r))) {
				mix_run(ctx, vi, xxs, out, count);
				out += count * 2;
			} else if (out) {
				vi->last = vi->last_r = 0;
				out += count * 2;
			}
			ramp_volume(vi, count);
			n -= count;
			/* A loop without mixing: straight to the last lap. */
			if (!out && n > 0 && looped && (vi->flags & (SAMPLE_LOOP | SAMPLE_QUEUED)) == SAMPLE_LOOP) {
				count += n;
				n = 0;
			}
			if (~vi->flags & VOICE_REVERSE)
				vi->pos += vi->step * count;
			else
				vi->pos -= vi->step * count;
		}

		if (~vi->flags & VOICE_REVERSE ? vi->pos < end : vi->pos > start)
			return;

		if (vi->flags & SAMPLE_QUEUED) {
			/* Protracker sample swap */
			int volume_l = vi->ramp ? vi->to_l : vi->vol_l;
			int volume_r = vi->ramp ? vi->to_r : vi->vol_r;

			cut_here(ctx, vi, out, n);
			if (vi->queued.smp < 0 ||
			    (!has_active_loop(vi, xxs) &&
			     !(mod->xxs[vi->queued.smp].flg & XMP_SAMPLE_LOOP))) {
				/* Invalid samples and one-shots that are being
				 * replaced by one-shots (OpenMPT PTStoppedSwap.mod)
				 * stop the current sample. If the current sample is
				 * looped, it needs to be paused. */
				vi->flags &= ~SAMPLE_QUEUED;
				vi->flags |= SAMPLE_PAUSED;
				vi->step = 0;
				vi->step_smp = 0;
				set_sample_end(ctx, voc, 1);
				return;
			}
			hotswap_sample(ctx, vi, voc, vi->queued.smp);
			adjust_voice_end(ctx, vi);
			update_step(ctx, vi);
			xxs = &mod->xxs[vi->smp];
			vi->pos = FIXED(vi->start);
			vi->to_l = volume_l;
			vi->to_r = volume_r;
			vi->inc_l = volume_l >> RAMP_NOTE;
			vi->inc_r = volume_r >> RAMP_NOTE;
			vi->ramp = 1 << RAMP_NOTE;
			if (vi->step == 0)
				return;
		} else if (looped) {
			loop_reposition(ctx, vi);
		} else {
			/* One-shot samples do not loop. */
			cut_here(ctx, vi, out, n);
			vi->step = 0;
			vi->step_smp = 0;
			set_sample_end(ctx, voc, 1);
			return;
		}
	}
}

/* Adds n frames of all voices to out, at most MIX_BLOCK and what is left of
 * the tick. Without out just what is left of the tick, volume ramps and the
 * fades of cut voices are dropped then. */
void libxmp_mixer_render(struct context_data *ctx, int32 *out, int n)
{
	struct player_data *p = &ctx->p;
	int voc;

	if (!out)
		ctx->s.fade_l = ctx->s.fade_r = 0;
	else if (ctx->s.fade_l | ctx->s.fade_r)
		play_fade(&ctx->s, out, n);
	for (voc = 0; voc < p->virt.maxvoc; voc++) {
		struct mixer_voice *vi = &p->virt.voice_array[voc];
		if (vi->chn < 0 || !vi->step)
			continue;
		if (!out) {
			int64 pos = vi->pos + vi->step * n;
			ramp_volume(vi, INT_MAX);
			if ((~vi->flags & VOICE_REVERSE) && pos < FIXED(vi->end)) {
				vi->pos = pos;
				continue;
			}
		}
		play_voice(ctx, voc, out, n);
	}
	if (!out)
		ctx->s.fade_l = ctx->s.fade_r = 0;
}

/* The same without output. */
void libxmp_mixer_skip(struct context_data *ctx, int n)
{
	libxmp_mixer_render(ctx, NULL, n);
}

void libxmp_mixer_voicepos(struct context_data *ctx, int voc, int64 pos, int ac)
{
	struct player_data *p = &ctx->p;
	struct module_data *m = &ctx->m;
	struct mixer_voice *vi = &p->virt.voice_array[voc];

	/* Position changes e.g. retrigger make the new sample take effect
	 * if queued (OpenMPT InstrSwapRetrigger.mod). */
	if (vi->flags & SAMPLE_QUEUED) {
		vi->flags &= ~SAMPLE_QUEUED;
		if (vi->queued.smp < 0) {
			vi->flags |= SAMPLE_PAUSED;
		} else if (vi->smp != vi->queued.smp) {
			hotswap_sample(ctx, vi, voc, vi->queued.smp);
		}
		vi->flags |= SAMPLE_LOOP;
	}

	vi->pos = pos;

	adjust_voice_end(ctx, vi);

	if (vi->pos >= FIXED(vi->end)) {
		vi->pos = FIXED(vi->end);
		/* Restart forward sample loops. */
		if ((~vi->flags & VOICE_REVERSE) && has_active_loop(vi, &m->mod.xxs[vi->smp]))
			loop_reposition(ctx, vi);
	} else if ((vi->flags & VOICE_REVERSE) && vi->pos == 0) {
		/* Hack: 0 maps to the end for reversed samples. */
		vi->pos = FIXED(vi->end);
	}

	if (ac) {
		anticlick(ctx, vi);
		/* The filter starts anew, too. */
		vi->filter.on = !!vi->filter.on;
	}
}

int64 libxmp_mixer_getvoicepos(struct context_data *ctx, int voc)
{
	return ctx->p.virt.voice_array[voc].pos;
}

void libxmp_mixer_setpatch(struct context_data *ctx, int voc, int smp, int ac)
{
	struct mixer_voice *vi = &ctx->p.virt.voice_array[voc];

	vi->smp = smp;
	vi->vol = 0;
	vi->pan = 0;
	vi->flags &= ~(SAMPLE_LOOP | SAMPLE_QUEUED | SAMPLE_PAUSED | VOICE_REVERSE | VOICE_BIDIR);
	vi->step = 0;
	vi->step_smp = 0;
	vi->filter.on = !!vi->filter.on;

	set_sample_end(ctx, voc, 0);
	vi->active = 1;

	libxmp_mixer_voicepos(ctx, voc, 0, ac);
}

/**
 * Replace the current playing sample when it reaches the end of its
 * sample loop, a la Protracker 1/2. The new sample will begin playing
 * at the start of its loop if it is looped, the start of the sample if
 * it is a one-shot, and it will not play and instead pause the channel
 * if both the original and the new sample are one-shots or if the new
 * sample is empty/invalid/-1.
 */
void libxmp_mixer_queuepatch(struct context_data *ctx, int voc, int smp)
{
	struct mixer_voice *vi = &ctx->p.virt.voice_array[voc];

	if (smp != vi->smp || (vi->flags & SAMPLE_PAUSED)) {
		vi->queued.smp = smp;
		vi->flags |= SAMPLE_QUEUED;
	}
}

void libxmp_mixer_setpitch(struct context_data *ctx, int voc, int pitch)
{
	ctx->p.virt.voice_array[voc].pitch = pitch;
}

void libxmp_mixer_setvol(struct context_data *ctx, int voc, int vol)
{
	struct mixer_voice *vi = &ctx->p.virt.voice_array[voc];

	if (vol == 0) {
		anticlick(ctx, vi);
	}

	vi->vol = vol;
}

void libxmp_mixer_release(struct context_data *ctx, int voc, int rel)
{
	struct mixer_voice *vi = &ctx->p.virt.voice_array[voc];

	if (rel) {
		/* Cancel voice reverse when releasing an active sustain loop,
		 * unless the main loop is bidirectional. This is done both for
		 * bidirectional sustain loops and for forward sustain loops
		 * that have been reversed with MPT S9F Play Backward. */
		if (~vi->flags & VOICE_RELEASE) {
			const struct xmp_sample *xxs = &ctx->m.mod.xxs[vi->smp];

			if (has_active_sustain_loop(vi, xxs) &&
			    (~xxs->flg & XMP_SAMPLE_LOOP_BIDIR))
				vi->flags &= ~VOICE_REVERSE;
		}
		vi->flags |= VOICE_RELEASE;
	} else {
		vi->flags &= ~VOICE_RELEASE;
	}
}

void libxmp_mixer_reverse(struct context_data *ctx, int voc, int rev)
{
	struct mixer_voice *vi = &ctx->p.virt.voice_array[voc];

	/* Don't reverse samples that have already ended */
	if (!vi->active) {
		return;
	}

	if (rev) {
		vi->flags |= VOICE_REVERSE;
	} else {
		vi->flags &= ~VOICE_REVERSE;
	}
}

void libxmp_mixer_setfilter(struct context_data *ctx, int voc, int cutoff, int resonance)
{
	struct mixer_voice *vi = &ctx->p.virt.voice_array[voc];

	if (!vi->filter.on || cutoff != vi->filter.cutoff || resonance != vi->filter.resonance) {
		vi->filter.cutoff = cutoff;
		vi->filter.resonance = resonance;
		/* See OpenMPT env-flt-max.it */
		if (cutoff >= 0xfe && resonance == 0) {
			vi->filter.on = 0;
			return;
		}
		libxmp_filter_setup(ctx->s.freq, cutoff, resonance, &vi->filter.a0, &vi->filter.b1);
		if (!vi->filter.on)
			vi->filter.on = 1;
	}
}

void libxmp_mixer_setpan(struct context_data *ctx, int voc, int pan)
{
	ctx->p.virt.voice_array[voc].pan = pan;
}

int libxmp_mixer_numvoices(struct context_data *ctx, int num)
{
	struct mixer_data *s = &ctx->s;

	if (num > s->numvoc || num < 0) {
		return s->numvoc;
	} else {
		return num;
	}
}

int libxmp_mixer_on(struct context_data *ctx)
{
	struct mixer_data *s = &ctx->s;
	int i, chn = ctx->m.mod.chn;

	/* Formats without a mix volume: a little quieter with more channels. */
	s->amp = 4096;
	if (ctx->m.mvolbase <= 0) {
		for (i = 8; i < chn; i++)
			s->amp -= s->amp / (4 * i + 2);
	}
	s->mix = 100;
	s->bidir_adjust = 0;
	/* Start with splines, sinc after the first tick. */
	s->threshold[0] = s->threshold[1] = 0;
	s->threshold[2] = LEVELS * 256;
	s->wait[0] = s->wait[1] = s->wait[2] = 0;
	s->fade_l = s->fade_r = 0;
	s->ticksize = 0;
	s->tick_frac = 0;
	s->tick_bpm = 0;
	for (i = 0; i < ctx->m.mod.smp; i++)
		ctx->m.xtra[i].scale = libxmp_step_scale(ctx->m.xtra[i].c5spd, s->freq);
	return 0;
}
