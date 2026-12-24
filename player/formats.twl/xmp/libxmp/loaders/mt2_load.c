/* Loader for MT2, the files of MadTracker 2. The layout and the meaning of the
 * effects are taken from OpenMPT's Load_mt2.cpp (BSD-3-Clause, see
 * LICENSE.openmpt). Plug-ins, automation and samples in other files are not
 * supported. */
#include "loader.h"
#include "../period.h"
#include "decoder.h"

#define MT2_PACKED		0x01
#define MT2_AUTOMATION		0x02
#define MT2_DRUM_AUTOMATION	0x08
#define MT2_MASTER_AUTOMATION	0x10

#define DRUMS		8
#define MAX_ORDERS	256

struct mt2_sample {
	uint8 vol, pan, sync, file;
	int8 note;
};

struct mt2_instrument {
	uint8 data, groups, plugin;
	uint8 vibrato[4];
	uint8 cutoff, resonance;
};

struct mt2_data {
	int version, flags, patterns, tick, lines, legacy, plugins, drum_patterns;
	double precise_tick;
	uint16 drum_sample[DRUMS];
	uint8 order[MAX_ORDERS], drum_order[MAX_ORDERS];
	uint8 last_fxp[XMP_MAX_CHANNELS];
	uint16 pair[MAX_ORDERS];
	struct mt2_instrument ins[255];
	struct mt2_sample smp[256];
};

static int mt2_test(HIO_HANDLE *f, char *t, const int start)
{
	if (hio_read32b(f) != MAGIC4('M','T','2','0'))
		return -1;
	hio_read32b(f);
	if (hio_read16l(f) >> 8 != 2)
		return -1;
	hio_seek(f, 32, SEEK_CUR);
	libxmp_read_title(f, t, 63);
	return 0;
}

static void put_effect(struct xmp_event *e, int fxt, int fxp)
{
	if (fxt == FX_VOLSET) {
		e->vol = MIN(fxp, 64) + 1;
	} else if (e->fxt == 0 && e->fxp == 0) {
		e->fxt = fxt;
		e->fxp = fxp;
	} else if (e->f2t == 0 && e->f2p == 0) {
		e->f2t = fxt;
		e->f2p = fxp;
	}
}

/* Effects as in XM files have the same numbers here. */
static int is_xm_effect(int fxt)
{
	return fxt <= 0x11 || fxt == FX_KEYOFF || fxt == FX_ENVPOS || fxt == FX_PANSLIDE ||
	       fxt == FX_MULTI_RETRIG || fxt == FX_TREMOR || fxt == FX_XF_PORTA;
}

/* c: note, instrument, volume, pan, effect, two parameters */
static void convert(struct mt2_data *d, struct xmp_event *e, const uint8 *c, int chn)
{
	int low = c[5], high = c[6], slide = high << 4 | low >> 4, x = c[2] >> 4;
	struct xmp_event it;

	memset(e, 0, sizeof(*e));
	if (c[0])
		e->note = c[0] > 96 ? XMP_KEY_OFF : c[0] + 12;
	e->ins = c[1];
	slide = MIN(slide, 255);
	switch (c[4]) {
	case 0x00:
		if (!(low | high) || !is_xm_effect(high))
			break;
		put_effect(e, high, low);
		if (high == FX_SPEED)
			d->legacy = 1;
		break;
	case 0x01:
		put_effect(e, FX_PORTA_UP, slide);
		break;
	case 0x02:
		put_effect(e, FX_PORTA_DN, slide);
		break;
	case 0x03:
		put_effect(e, FX_TONEPORTA, slide);
		break;
	case 0x04:
		put_effect(e, FX_VIBRATO, (high & 0xf0) | low >> 4);
		break;
	case 0x08:
		if (low)
			put_effect(e, FX_SETPAN, low);
		else if (high == 1 || high == 2)
			put_effect(e, FX_SURROUND, 1);
		break;
	case 0x0c:
		put_effect(e, FX_VOLSET, high / 2);
		break;
	case 0x0f:
		if (high)
			put_effect(e, FX_S3M_BPM, high);
		else
			put_effect(e, FX_S3M_SPEED, low & 15);
		break;
	case 0x10:			/* as in IT files */
		memset(&it, 0, sizeof(it));
		it.fxt = high;
		it.fxp = low;
		if (high == 1 || high == 20)
			d->legacy = 1;
		libxmp_xlat_it_fx(chn, &it, d->last_fxp, 0);
		put_effect(e, it.fxt, it.fxp);
		break;
	case 0x1d:
		put_effect(e, FX_TREMOR, low);
		break;
	case 0x20:
	case 0x22:
		if (c[4] == 0x22)
			high &= 0xf0;
		put_effect(e, FX_FLT_CUTOFF, MIN((high >> 1) * 6 / 5, 127));
		break;
	case 0x24:
		put_effect(e, FX_REVERSE, 1);
		break;
	case 0x80:
		put_effect(e, FX_TRK_VOL, MIN(high / 2, 64));
		break;
	case 0x9d:
		put_effect(e, FX_OFFSET, high);
		put_effect(e, FX_EXTENDED, EX_DELAY << 4 | MIN(low, 15));
		break;
	}
	if (c[2] >= 0x10 && c[2] <= 0x90)
		put_effect(e, FX_VOLSET, (c[2] - 0x10) / 2);
	else if (x == 10)
		put_effect(e, FX_VSLIDE_DN_2, c[2] & 15);
	else if (x == 11)
		put_effect(e, FX_VSLIDE_UP_2, c[2] & 15);
	else if (x == 12)
		put_effect(e, FX_F_VSLIDE_DN_2, c[2] & 15);
	else if (x == 13)
		put_effect(e, FX_F_VSLIDE_UP_2, c[2] & 15);
	if (c[3])
		put_effect(e, FX_SETPAN, c[3]);
}

static int get_pattern(struct module_data *m, HIO_HANDLE *f, struct mt2_data *d, int num, int chn)
{
	struct xmp_module *mod = &m->mod;
	int rows = hio_read16l(f), row, t, i;
	uint32 size = hio_read32l(f);
	long end;
	uint8 c[7];

	if (hio_error(f) || size > (uint32)hio_size(f) || rows > 1024)
		return -1;
	end = hio_tell(f) + ((size + 1) & ~1);
	rows = rows < 1 ? 1 : MIN(rows, 256);
	for (t = 0; t < chn; t++) {
		if (libxmp_alloc_track(mod, num * chn + t, rows) < 0)
			return -1;
	}
	row = t = 0;
	while (hio_tell(f) < end && t < chn) {
		struct xmp_event *e = &mod->xxt[num * chn + t]->event[row];

		if (d->flags & MT2_PACKED) {
			/* By track. A byte tells which parts follow. */
			int info = hio_read8(f), repeat = 0;

			if (info == 0xff) {
				repeat = hio_read8(f);
				info = hio_read8(f);
			}
			if (hio_error(f))
				break;
			for (i = 0; i < 7; i++)
				c[i] = info >> i & 1 ? hio_read8(f) : 0;
			if (info & 0x7f) {
				convert(d, e, c, t);
				for (i = 1; i <= repeat && row + i < rows; i++)
					e[i] = e[0];
			}
			for (row += repeat + 1; row >= rows; row -= rows)
				t++;
		} else {
			if (hio_read(c, 1, 7, f) != 7)
				break;
			convert(d, e, c, t);
			if (++t == chn) {
				t = 0;
				if (++row == rows)
					break;
			}
		}
	}
	hio_error(f);
	return hio_seek(f, end, SEEK_SET);
}

static int get_drums(struct module_data *m, HIO_HANDLE *f, struct mt2_data *d, int track)
{
	struct xmp_module *mod = &m->mod;
	int i, j, row, rows;
	uint8 c[4];

	for (i = 0; i < d->drum_patterns; i++) {
		rows = hio_read16l(f);
		if (hio_error(f) || rows > 1024)
			return -1;
		for (j = 0; j < DRUMS; j++) {
			if (libxmp_alloc_track(mod, track + i * DRUMS + j, rows < 1 ? 1 : MIN(rows, 256)) < 0)
				return -1;
		}
		for (row = 0; row < rows; row++) {
			for (j = 0; j < DRUMS; j++) {
				struct xmp_event *e;
				if (hio_read(c, 1, 4, f) != 4)
					return -1;
				if (row >= 256 || ~c[0] & 0x80)
					continue;
				e = &mod->xxt[track + i * DRUMS + j]->event[row];
				e->note = 61;
				e->ins = mod->ins - DRUMS + j + 1;
				e->vol = MIN((c[1] + 3) / 4, 64) + 1;
				if (c[0] & 0x1f)
					put_effect(e, FX_EXTENDED, EX_DELAY << 4 | MIN(c[0] & 0x1f, 15));
			}
		}
	}
	return 0;
}

static void get_extra(struct module_data *m, HIO_HANDLE *f, struct mt2_data *d, long end)
{
	struct xmp_module *mod = &m->mod;
	long at, size;
	int i;

	for (at = hio_tell(f); at + 8 <= end; at += 8 + size) {
		uint32 id;

		hio_seek(f, at, SEEK_SET);
		id = hio_read32b(f);
		size = hio_read32l(f);
		if (size < 0 || size > end - at - 8)
			break;
		if (id == MAGIC4('B','P','M','+') && size >= 8) {
			union { uint32 i[2]; double d; } v;
			v.i[0] = hio_read32l(f);
			v.i[1] = hio_read32l(f);
			if (v.d > 1 && v.d < 20000)
				d->precise_tick = v.d;
		} else if (id == MAGIC4('T','R','K','S')) {
			m->mvol = hio_read16l(f) >> 8;
			if (m->mvol == 0)	/* a fade with an envelope */
				m->mvol = 128;
			for (i = 0; i < mod->chn && 2 + (i + 1) * 1030 <= size; i++) {
				mod->xxc[i].vol = hio_read16l(f) >> 9;	/* 64: 0 dB */
				hio_seek(f, 1028, SEEK_CUR);
			}
		} else if (id == MAGIC4('V','S','T','2') && !d->plugins) {
			d->plugins = hio_read32l(f);
		}
	}
	hio_error(f);
}

/* Envelopes over the time of a pattern */
static void skip_automation(HIO_HANDLE *f, struct mt2_data *d, int chn)
{
	int64 count = chn;
	int i;

	if (d->flags & MT2_DRUM_AUTOMATION)
		count += d->drum_patterns ? DRUMS : 0;
	if (d->version >= 0x250)
		count += (uint32)d->plugins;
	if (d->flags & MT2_MASTER_AUTOMATION)
		count++;
	for (count *= d->patterns; count > 0 && !hio_error(f); count--) {
		uint32 flags;

		if (hio_tell(f) + 4 > hio_size(f))
			return;
		if (d->version >= 0x203) {
			flags = hio_read32l(f);
			hio_read32l(f);
		} else {
			flags = hio_read16l(f);
			hio_read16l(f);
		}
		for (i = 0; i < 32; i++) {
			if (flags >> i & 1)
				hio_seek(f, 4 + 64 * 4, SEEK_CUR);
		}
	}
}

enum { ENV_LEVEL, ENV_PITCH, ENV_FILTER };

static void get_envelope(HIO_HANDLE *f, struct xmp_envelope *e, int kind)
{
	int i, count;

	e->flg = hio_read8(f) & 7;		/* on, sustain, loop */
	count = hio_read8(f);
	e->npt = MIN(count, 16);
	e->sus = e->sue = hio_read8(f);
	e->lps = hio_read8(f);
	e->lpe = hio_read8(f);
	hio_seek(f, 3, SEEK_CUR);
	for (i = 0; i < 16; i++) {
		int x = hio_read16l(f), y = hio_read16l(f);
		e->data[i * 2] = MIN(x, 32767);
		y = MIN(y, 64);
		/* The filter has 20 steps per octave, not 24. */
		e->data[i * 2 + 1] = kind == ENV_PITCH ? (y - 32) * 50 :
				     kind == ENV_FILTER ? y * 24 / 5 : y;
	}
	if (e->npt == 0)
		e->flg = 0;
}

/* The frequency in Hz as IT files count it, or 0 for no filter */
static int filter_cutoff(int frequency)
{
	int note, fine, v;

	libxmp_c2spd_to_note(frequency, &note, &fine);
	v = 144 + note * 2 + fine / 64;
	return v < 0 ? 0x80 : v >= 127 ? 0 : v | 0x80;
}

static int get_instruments(struct module_data *m, HIO_HANDLE *f, struct mt2_data *d, int count)
{
	struct xmp_module *mod = &m->mod;
	int i, j;

	for (i = 0; i < 255; i++) {
		struct xmp_instrument *xxi = &mod->xxi[i];
		struct mt2_instrument *in = &d->ins[i];
		uint8 h[106];
		int flags = 0, envelopes = 3, nna;
		uint32 size;
		long end;

		if (hio_read(h, 1, 32, f) != 32)
			return -1;
		size = hio_read32l(f);
		if (size == 32)
			size += 108 + 72 * 4;
		if (d->version > 0x201 && size)
			size += 4;
		if (hio_error(f) || size > (uint32)hio_size(f))
			return -1;
		end = hio_tell(f) + size;
		if (i < count)
			libxmp_instrument_name(mod, i, h, 31);
		if (i >= count || size == 0) {
			hio_seek(f, end, SEEK_SET);
			continue;
		}
		if (hio_read(h, 1, 106, f) != 106)
			return -1;
		if (d->version >= 0x201)
			flags = hio_read16l(f);
		if (d->version >= 0x202)
			envelopes = hio_read32l(f);
		in->data = 1;
		in->groups = MIN(readmem16l(h), 255);
		if (readmem16l(h) > 255)
			return -1;
		for (j = 0; j < 96; j++)
			xxi->map[j + 12].ins = h[2 + j];
		memcpy(in->vibrato, h + 98, 4);
		xxi->rls = readmem16l(h + 102) << 1;
		nna = readmem16l(h + 104);
		/* Kept here until there are subinstruments */
		xxi->vol = nna;
		for (j = 0; j < 4; j++) {
			struct xmp_envelope unused;
			if (~envelopes >> j & 1)
				continue;
			get_envelope(f, j == 0 ? &xxi->aei : j == 1 ? &xxi->pei :
				     j == 2 || ~xxi->fei.flg & XMP_ENVELOPE_ON ? &xxi->fei : &unused,
				     j < 2 ? ENV_LEVEL : j == 2 ? ENV_PITCH : ENV_FILTER);
			if (j == 3 && xxi->fei.flg & XMP_ENVELOPE_ON)
				xxi->fei.flg |= XMP_ENVELOPE_FLT;
		}
		if (~xxi->aei.flg & XMP_ENVELOPE_ON && (nna & 3) != XMP_INST_NNA_FADE)
			xxi->rls = 65535;
		if (flags && hio_read(h, 1, 32, f) == 32) {
			if (flags & 2 && h[1] != 1) {
				in->cutoff = filter_cutoff(readmem16l(h + 2));
				in->resonance = MIN(h[4], 127) | 0x80;
			}
			in->plugin = !!(flags & 4);
		}
		hio_error(f);
		hio_seek(f, end, SEEK_SET);
	}
	return 0;
}

static int get_samples(struct module_data *m, HIO_HANDLE *f, struct mt2_data *d)
{
	struct xmp_module *mod = &m->mod;
	int i;

	for (i = 0; i < 256; i++) {
		uint8 h[32];
		uint32 size;
		long end;

		if (hio_read(h, 1, 32, f) != 32)
			return -1;
		size = hio_read32l(f);
		if (hio_error(f) || size > (uint32)hio_size(f))
			return -1;
		end = hio_tell(f) + size;
		if (i < mod->smp && size) {
			struct xmp_sample *xxs = &mod->xxs[i];
			struct mt2_sample *s = &d->smp[i];
			int v, pan;

			libxmp_copy_adjust(xxs->name, h, 31);
			xxs->len = hio_read32l(f);
			m->xtra[i].c5spd = hio_read32l(f);
			if (hio_read8(f) > 1) {
				xxs->flg |= XMP_SAMPLE_16BIT;
				xxs->len >>= 1;
			}
			if (hio_read8(f) > 1) {
				xxs->flg |= XMP_SAMPLE_STEREO;
				xxs->len >>= 1;
			}
			v = hio_read8(f);
			s->sync = v >> 1 & 1;
			s->file = !!(v & 5);
			v = hio_read8(f);
			if (v == 1 || v == 2)
				xxs->flg |= XMP_SAMPLE_LOOP;
			if (v == 2)
				xxs->flg |= XMP_SAMPLE_LOOP_BIDIR;
			xxs->lps = hio_read32l(f);
			xxs->lpe = hio_read32l(f);
			v = hio_read16l(f) >> 9;
			s->vol = MIN(v, 64);
			pan = hio_read8s(f);
			s->pan = pan == -128 ? 128 : pan + 128;
			s->note = hio_read8s(f);
			if (hio_error(f) || xxs->len < 0 || xxs->len > MAX_SAMPLE_SIZE)
				return -1;
		}
		hio_seek(f, end, SEEK_SET);
	}
	return 0;
}

static void set_sample(struct mt2_data *d, struct xmp_module *mod, struct xmp_subinstrument *sub, int smp)
{
	sub->sid = smp;
	sub->gvl = 64;
	if (smp < mod->smp) {
		sub->vol = d->smp[smp].vol;
		sub->pan = d->smp[smp].pan;
		sub->xpo = 49 - d->smp[smp].note;
	}
}

/* An instrument has groups, each with a sample, and a group for each key. */
static int get_groups(struct module_data *m, HIO_HANDLE *f, struct mt2_data *d, int count)
{
	static const uint8 action[4] = {
		XMP_INST_DCA_CUT, XMP_INST_DCA_FADE, XMP_INST_DCA_OFF, XMP_INST_DCA_FADE
	};
	struct xmp_module *mod = &m->mod;
	int i, j;

	for (i = 0; i < count; i++) {
		struct xmp_instrument *xxi = &mod->xxi[i];
		struct mt2_instrument *in = &d->ins[i];
		int nna = xxi->vol;

		if (!in->data) {
			if (libxmp_alloc_subinstrument(mod, i, 1) < 0)
				return -1;
			xxi->vol = 64;
			xxi->nsm = i < mod->smp;
			set_sample(d, mod, &xxi->sub[0], i);
			continue;
		}
		xxi->vol = 64;
		if (libxmp_alloc_subinstrument(mod, i, in->groups) < 0)
			return -1;
		xxi->nsm = in->plugin ? 0 : in->groups;
		for (j = 0; j < in->groups; j++) {
			struct xmp_subinstrument *sub = &xxi->sub[j];

			set_sample(d, mod, sub, hio_read8(f));
			sub->gvl = hio_read8(f) >> 1;
			sub->fin = hio_read8s(f);
			hio_seek(f, 5, SEEK_CUR);
			sub->nna = nna & 3;
			sub->dct = nna >> 8 & 3;
			sub->dca = action[nna >> 12 & 3];
			sub->vwf = 0;
			sub->vsw = in->vibrato[1];
			sub->vde = in->vibrato[2] << 1;
			sub->vra = in->vibrato[3];
			sub->ifc = in->cutoff;
			sub->ifr = in->cutoff ? in->resonance : 0;
		}
		for (j = 0; j < XMP_MAX_KEYS; j++) {
			int g = xxi->map[j].ins;

			if (j < 12 || j >= 108 || g >= in->groups) {
				xxi->map[j].ins = 0xff;
				continue;
			}
			if (xxi->sub[g].sid < mod->smp && d->smp[xxi->sub[g].sid].sync)
				xxi->map[j].xpo = 60 - j;
		}
		if (hio_error(f))
			return -1;
	}
	return 0;
}

/* The patterns that are played, each with the drum pattern of its position */
static int pair_patterns(struct module_data *m, struct mt2_data *d, int chn, int orders, int restart)
{
	struct xmp_module *mod = &m->mod;
	int i, j, count = 0, empty = mod->trk - 1, drums = d->patterns * chn;

	mod->len = mod->rst = 0;
	for (i = 0; i < orders; i++) {
		int pat = d->order[i], drum = d->drum_order[i], pair;

		if (i == restart)
			mod->rst = mod->len;
		if (pat >= d->patterns)
			continue;
		if (drum >= d->drum_patterns)
			drum = 0xff;
		pair = pat << 8 | drum;
		for (j = 0; j < count && d->pair[j] != pair; j++)
			;
		mod->xxo[mod->len++] = j;
		if (j < count)
			continue;
		d->pair[count++] = pair;
		if (libxmp_alloc_pattern(mod, j) < 0)
			return -1;
		mod->xxp[j]->rows = mod->xxt[pat * chn]->rows;
		for (j = 0; j < mod->chn; j++) {
			mod->xxp[count - 1]->index[j] = j < chn ? pat * chn + j :
				drum == 0xff ? empty : drums + drum * DRUMS + j - chn;
		}
	}
	if (mod->rst >= mod->len)
		mod->rst = 0;
	mod->pat = count;
	return mod->len > 0 ? 0 : -1;
}

static void set_tempo(struct module_data *m, struct mt2_data *d)
{
	struct xmp_module *mod = &m->mod;
	double tick = d->tick, bpm;
	int i;

	if (!d->legacy && d->precise_tick > 0)
		tick = d->precise_tick;
	mod->bpm = 125;
	if (tick <= 1 || tick >= 5000)
		return;
	/* A tick has this many frames at 44100 Hz. The tempo of the effects are
	 * beats per minute, in old files with six ticks and four lines per beat. */
	m->time_factor = d->legacy ? 10 : 240.0 / (mod->spd * d->lines);
	bpm = m->time_factor * 11025 / tick;
	for (i = 32; i < 1000 && i + 0.5 < bpm; i++)
		;
	m->time_factor *= i / bpm;
	mod->bpm = i;
}

static int mt2_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
	struct xmp_module *mod = &m->mod;
	struct mt2_data *d = (struct mt2_data *)hio_scratch(f, sizeof(*d));
	int i, chn, orders, restart, count, drums;
	uint32 extra;
	long at;

	if (d == NULL)
		return -1;
	hio_seek(f, 8, SEEK_SET);
	d->version = hio_read16l(f);
	hio_seek(f, 32, SEEK_CUR);
	libxmp_read_title(f, mod->name, 63);
	hio_seek(f, 106, SEEK_SET);
	orders = hio_read16l(f);
	restart = hio_read16l(f);
	d->patterns = hio_read16l(f);
	chn = hio_read16l(f);
	d->tick = hio_read16l(f);
	mod->spd = hio_read8(f);
	d->lines = hio_read8(f);
	d->flags = hio_read32l(f);
	count = hio_read16l(f);
	mod->smp = hio_read16l(f);
	hio_read(d->order, 1, MAX_ORDERS, f);
	if (hio_error(f) || chn < 1 || chn > 64 || orders > MAX_ORDERS || d->patterns < 1 ||
	    d->patterns > 255 || count > 255 || mod->smp > 256)
		return -1;
	mod->spd = mod->spd < 1 ? 1 : MIN(mod->spd, 31);
	d->lines = d->lines < 1 ? 1 : MIN(d->lines, 32);

	drums = hio_read16l(f) != 0;
	memset(d->drum_order, 0xff, MAX_ORDERS);
	if (drums) {
		d->drum_patterns = hio_read16l(f);
		for (i = 0; i < DRUMS; i++)
			d->drum_sample[i] = hio_read16l(f);
		hio_read(d->drum_order, 1, MAX_ORDERS, f);
		if (d->drum_patterns > 255 || chn + DRUMS > XMP_MAX_CHANNELS || count + DRUMS > 255)
			return -1;
	}
	mod->chn = chn + (drums ? DRUMS : 0);
	mod->ins = count + (drums ? DRUMS : 0);
	m->mvolbase = m->mvol = 128;
	for (i = 0; i < mod->chn; i++)
		mod->xxc[i].pan = 0x80;
	extra = hio_read32l(f);
	at = hio_tell(f);
	if (hio_error(f) || extra > (uint32)(hio_size(f) - at))
		return -1;
	get_extra(m, f, d, at + extra);
	hio_seek(f, at + extra, SEEK_SET);

	/* The instruments after the last one are read, too. */
	i = mod->ins;
	mod->ins = 255;
	if (libxmp_init_instrument(m) < 0)
		return -1;
	mod->ins = i;

	/* Tracks of the patterns, of the drums, and an empty one */
	mod->trk = d->patterns * chn + d->drum_patterns * DRUMS + 1;
	mod->pat = MAX_ORDERS;
	if (libxmp_init_pattern(mod) < 0 || libxmp_alloc_track(mod, mod->trk - 1, 1) < 0)
		return -1;
	for (i = 0; i < d->patterns; i++) {
		if (get_pattern(m, f, d, i, chn) < 0)
			return -1;
		if (!decoder_continue())
			return -1;
	}
	if (get_drums(m, f, d, d->patterns * chn) < 0 || pair_patterns(m, d, chn, orders, restart) < 0)
		return -1;
	libxmp_pack_tracks(m, mod->pat);
	set_tempo(m, d);

	if (d->flags & MT2_AUTOMATION)
		skip_automation(f, d, chn);
	if (get_instruments(m, f, d, count) < 0 || get_samples(m, f, d) < 0 ||
	    get_groups(m, f, d, count) < 0)
		return -1;
	for (i = 0; drums && i < DRUMS; i++) {
		struct xmp_instrument *xxi = &mod->xxi[count + i];

		if (libxmp_alloc_subinstrument(mod, count + i, 1) < 0)
			return -1;
		xxi->nsm = d->drum_sample[i] < mod->smp;
		xxi->vol = 128;		/* volumes above 0 dB */
		set_sample(d, mod, &xxi->sub[0], d->drum_sample[i]);
	}
	for (i = 0; i < mod->smp; i++) {
		if (d->smp[i].file) {
			uint32 size = hio_read32l(f);
			if (size > 4096)
				return -1;
			hio_seek(f, 12 + size, SEEK_CUR);
			mod->xxs[i].len = 0;
		} else if (libxmp_load_sample(m, f, SAMPLE_FLAG_DIFF | SAMPLE_FLAG_SIDE, &mod->xxs[i], NULL) < 0) {
			return -1;
		}
	}

	m->period_type = PERIOD_LINEAR;
	m->c4rate = C4_NTSC_RATE;
	m->quirk |= (QUIRKS_IT | QUIRK_ARPMEM | QUIRK_INSVOL | QUIRK_UNISLD) &
		    ~(QUIRK_MARKER | QUIRK_FINEFX | QUIRK_ITVPOR);
	m->read_event_type = READ_EVENT_IT;
	return 0;
}

const struct format_loader libxmp_loader_mt2 = { "MadTracker 2", mt2_test, mt2_load };
