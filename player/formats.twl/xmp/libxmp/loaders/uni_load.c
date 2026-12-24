/* Loader for UNI, the song files that MikMod's converter wrote (UN04 to UN06),
 * and APUN, APlayer's variant of it. Written for this player from the layout of
 * the files. A track is a stream of rows: a byte with the length and the repeat
 * count of a row, then opcodes with their operands. */
#include "loader.h"

struct uni_header {
	int version;		/* 4, 5, 6 or 0x100 and up */
	int flags;
	int positions;
	int samples;
	int initvolume;
	uint8 order[256];
	uint8 pan[32];
};

#define UNI_XM_PERIODS	0x01
#define UNI_LINEAR	0x02
#define UNI_INSTRUMENTS	0x04
#define UNI_NNA		0x08

/* The opcodes of the latest version */
enum {
	OP_NOTE = 1, OP_INSTRUMENT,
	OP_PT0, OP_PTC = OP_PT0 + 12, OP_PTD, OP_PTE, OP_PTF,
	OP_S3M_A, OP_S3M_D, OP_S3M_E, OP_S3M_F, OP_S3M_I, OP_S3M_Q, OP_S3M_R, OP_S3M_T,
	OP_S3M_U, OP_KEYOFF, OP_KEYFADE, OP_VOLUME_COLUMN,
	OP_XM_4, OP_XM_6, OP_XM_A, OP_XM_E1, OP_XM_E2, OP_XM_EA, OP_XM_EB, OP_XM_G,
	OP_XM_H, OP_XM_L, OP_XM_P, OP_XM_X1, OP_XM_X2,
	OP_IT_G, OP_IT_H, OP_IT_I, OP_IT_M, OP_IT_N, OP_IT_P, OP_IT_T, OP_IT_U, OP_IT_W,
	OP_IT_Y, OP_IT_Z, OP_IT_S, OP_ULT_9, OP_MED_SPEED, OP_MED_F1, OP_MED_F2,
	OP_MED_F3, OP_OKT_ARPEGGIO, OP_LAST
};

/* MIN would read twice from a file. */
static int least(int a, int b)
{
	return a < b ? a : b;
}

static int is_big(const struct uni_header *h)
{
	return h->version >= 6;
}

static int get16(HIO_HANDLE *f, const struct uni_header *h)
{
	return is_big(h) ? hio_read16b(f) : hio_read16l(f);
}

/* Reads a string with its length in front. Without a buffer it is skipped. */
static void get_string(HIO_HANDLE *f, char *s, int size)
{
	int len = hio_read16l(f), i, n = 0;

	for (i = 0; i < len; i++) {
		int c = hio_read8(f);
		if (hio_error(f))
			break;
		if (s && n < size - 1)
			s[n++] = c;
	}
	if (s)
		s[n] = 0;
}

static int get_header(HIO_HANDLE *f, struct uni_header *h, struct xmp_module *mod)
{
	uint8 id[4];

	if (hio_read(id, 1, 4, f) < 4)
		return -1;
	if (!memcmp(id, "APUN", 4)) {
		h->version = hio_read16b(f);
		if (h->version < 0x101 || h->version > 0x106)
			return -1;
	} else {
		if (memcmp(id, "UN0", 3) || id[3] < '4' || id[3] > '6')
			return -1;
		h->version = id[3] - '0';
		if (h->version == 6)
			hio_read8(f);
	}
	if (is_big(h)) {
		h->flags = hio_read16b(f);
		mod->chn = hio_read8(f);
		hio_read8(f);				/* voices */
		h->positions = hio_read16b(f);
		mod->pat = hio_read16b(f);
		mod->trk = hio_read16b(f);
		mod->ins = hio_read16b(f);
		h->samples = hio_read16b(f);
		mod->rst = hio_read16b(f);
		mod->spd = hio_read8(f);
		mod->bpm = hio_read8(f);
		h->initvolume = hio_read8(f);
		if (h->version >= 0x106)
			hio_read16b(f);			/* limit between speed and tempo */
	} else {
		mod->chn = hio_read8(f);
		h->positions = hio_read16l(f);
		mod->rst = h->version == 5 ? hio_read16l(f) : 0;
		mod->pat = hio_read16l(f);
		mod->trk = hio_read16l(f);
		mod->ins = hio_read16l(f);
		mod->spd = hio_read8(f);
		mod->bpm = hio_read8(f);
		hio_read(h->order, 1, 256, f);
		hio_read(h->pan, 1, 32, f);
		h->flags = (hio_read8(f) & (UNI_XM_PERIODS | UNI_LINEAR)) | UNI_INSTRUMENTS;
	}
	if (hio_error(f) || mod->chn < 1 || mod->chn > (is_big(h) ? XMP_MAX_CHANNELS : 32) ||
	    h->positions < 1 || h->positions > XMP_MAX_MOD_LENGTH ||
	    mod->pat < 1 || mod->pat > 256 || mod->trk > 256 * 64 || mod->ins > 255)
		return -1;
	return 0;
}

static int uni_test(HIO_HANDLE *f, char *t, const int start)
{
	struct uni_header *h = (struct uni_header *)hio_scratch(f, sizeof(*h));
	struct xmp_module *mod = (struct xmp_module *)hio_scratch(f, sizeof(*mod));

	if (h == NULL || mod == NULL || get_header(f, h, mod) < 0)
		return -1;
	get_string(f, t, XMP_NAME_SIZE);
	return 0;
}

/* Signed deltas and the like. Returns the flags for libxmp_load_sample, or -1. */
static int sample_flags(const struct uni_header *h, int flags, struct xmp_sample *xxs, int *own_pan)
{
	int load = 0, loop, bidi, sustain = 0, is_signed, delta, big = 0, stereo = 0;

	if (h->version == 4) {
		*own_pan = flags & 64;
		is_signed = flags & 32;
		bidi = flags & 16;
		loop = flags & 8;
		delta = flags & 4;
	} else if (h->version == 5) {
		*own_pan = flags & 64;
		bidi = flags & 32;
		loop = flags & 16;
		big = flags & 8;
		delta = flags & 4;
		is_signed = flags & 2;
		xxs->flg = flags & 1 ? XMP_SAMPLE_16BIT : 0;
	} else {
		is_signed = flags & 2;
		stereo = flags & 4;
		xxs->flg = flags & 1 ? XMP_SAMPLE_16BIT : 0;
		if (h->version >= 0x102) {
			int up = h->version >= 0x104 ? 2 : 0;
			if (flags & 0x20)	/* packed like in IT files */
				return -1;
			big = flags & 0x08;
			delta = flags & 0x10;
			loop = flags & 0x40 << up;
			bidi = flags & 0x80 << up;
			sustain = flags & 0x200 << up;
			*own_pan = flags & 0x400 << up;
		} else {
			delta = flags & 0x08;
			big = flags & 0x10;
			loop = flags & 0x20;
			bidi = flags & 0x40;
			sustain = flags & 0x80;
			*own_pan = flags & 0x200;
		}
	}
	if (loop)
		xxs->flg |= XMP_SAMPLE_LOOP;
	if (loop && bidi)
		xxs->flg |= XMP_SAMPLE_LOOP_BIDIR;
	if (sustain)
		xxs->flg |= XMP_SAMPLE_SLOOP;
	if (stereo)
		xxs->flg |= XMP_SAMPLE_STEREO;
	if (stereo)
		load |= SAMPLE_FLAG_INTERLEAVED;
	if (!is_signed)
		load |= SAMPLE_FLAG_UNS;
	if (delta)
		load |= SAMPLE_FLAG_DIFF;
	if (big)
		load |= SAMPLE_FLAG_BIGEND;
	return load;
}

static void get_envelope(HIO_HANDLE *f, const struct uni_header *h, struct xmp_envelope *e, int is_pitch)
{
	int i, points, flags = hio_read8(f);

	points = hio_read8(f);
	e->sus = hio_read8(f);
	e->sue = is_big(h) ? hio_read8(f) : e->sus;
	e->lps = hio_read8(f);
	e->lpe = hio_read8(f);
	e->npt = least(points, h->version < 6 ? 12 : XMP_MAX_ENV_POINTS);
	e->flg = flags & (XMP_ENVELOPE_ON | XMP_ENVELOPE_SUS | XMP_ENVELOPE_LOOP);
	if (is_big(h) && e->flg & XMP_ENVELOPE_SUS)
		e->flg |= XMP_ENVELOPE_SLOOP;
	if (h->version < 6)
		points = 12;
	else if (h->version >= 0x100)
		points = 32;
	for (i = 0; i < points; i++) {
		int x = (int16)get16(f, h), y = (int16)get16(f, h);
		if (i < e->npt) {
			e->data[i * 2] = x;
			e->data[i * 2 + 1] = is_pitch ? (y - 32) * 50 : y >> 2;
		}
	}
	if (e->npt < 1)
		e->flg = 0;
}

static void set_pitch(struct module_data *m, const struct uni_header *h,
		      struct xmp_subinstrument *sub, int speed)
{
	if (h->flags & UNI_XM_PERIODS)
		sub->fin = speed - 128;
	else if (speed > 0)
		m->xtra[sub->sid].c5spd = speed;
}

/* Versions 4 and 5 keep the samples in the instruments, as XM files do. */
static int get_instruments(struct module_data *m, HIO_HANDLE *f, struct uni_header *h, uint16 *flags)
{
	struct xmp_module *mod = &m->mod;
	int i, j, own_pan;

	mod->smp = 0;
	for (i = 0; i < mod->ins; i++) {
		struct xmp_instrument *xxi = &mod->xxi[i];
		int count = hio_read8(f), first = mod->smp;
		uint8 vibrato[4];

		for (j = 0; j < 96; j++)
			xxi->map[j + 12].ins = hio_read8(f);
		get_envelope(f, h, &xxi->aei, 0);
		get_envelope(f, h, &xxi->pei, 0);
		hio_read(vibrato, 1, 4, f);
		xxi->rls = hio_read16l(f) << 1;
		get_string(f, xxi->name, sizeof(xxi->name));
		if (hio_error(f) || first + count > 1024)
			return -1;
		if (count == 0)
			continue;
		if (libxmp_realloc_samples(m, first + count) < 0 ||
		    libxmp_alloc_subinstrument(mod, i, count) < 0)
			return -1;
		xxi->nsm = count;
		for (j = 0; j < count; j++) {
			struct xmp_subinstrument *sub = &xxi->sub[j];
			struct xmp_sample *xxs = &mod->xxs[first + j];
			int speed = hio_read16l(f), load;

			sub->sid = first + j;
			sub->xpo = hio_read8s(f);
			sub->vol = least(hio_read8(f), 64);
			sub->pan = hio_read8(f);
			xxs->len = hio_read32l(f);
			xxs->lps = hio_read32l(f);
			xxs->lpe = hio_read32l(f);
			load = sample_flags(h, hio_read16l(f), xxs, &own_pan);
			get_string(f, xxs->name, sizeof(xxs->name));
			if (hio_error(f) || load < 0 || xxs->len < 0 || xxs->len > MAX_SAMPLE_SIZE)
				return -1;
			flags[sub->sid] = load;
			if (!own_pan)
				sub->pan = XMP_INST_NO_DEFAULT_PAN;
			set_pitch(m, h, sub, speed);
			sub->vwf = vibrato[0];
			sub->vsw = vibrato[1];
			sub->vde = vibrato[2] << 2;
			sub->vra = vibrato[3];
		}
	}
	return mod->smp > 0 ? 0 : -1;
}

/* Later versions have a list of samples, and instruments only if needed. */
static int get_samples6(struct module_data *m, HIO_HANDLE *f, struct uni_header *h,
			uint16 *flags, struct xmp_subinstrument *subs)
{
	struct xmp_module *mod = &m->mod;
	int i, own_pan;

	for (i = 0; i < mod->smp; i++) {
		struct xmp_sample *xxs = &mod->xxs[i];
		struct xmp_subinstrument *sub = &subs[i];
		int load = sample_flags(h, hio_read16b(f), xxs, &own_pan), vibrato;

		sub->sid = i;
		set_pitch(m, h, sub, hio_read32b(f));
		sub->vol = least(hio_read8(f), 64);
		sub->pan = hio_read16b(f);
		if (!own_pan)
			sub->pan = XMP_INST_NO_DEFAULT_PAN;
		else
			sub->pan = least(sub->pan, 255);
		xxs->len = hio_read32b(f);
		xxs->lps = hio_read32b(f);
		xxs->lpe = hio_read32b(f);
		m->xtra[i].sus = hio_read32b(f);
		m->xtra[i].sue = hio_read32b(f);
		sub->gvl = least(hio_read8(f), 64);
		vibrato = hio_read8(f);			/* 1: as in IT files */
		sub->vwf = hio_read8(f);
		sub->vsw = hio_read8(f);
		sub->vde = hio_read8(f) << (vibrato & 1 ? 1 : 2);
		sub->vra = hio_read8(f);
		get_string(f, xxs->name, sizeof(xxs->name));
		if (hio_error(f) || load < 0 || xxs->len < 0 || xxs->len > MAX_SAMPLE_SIZE)
			return -1;
		flags[i] = load;
	}
	return 0;
}

static int get_instruments6(struct module_data *m, HIO_HANDLE *f, struct uni_header *h,
			    const struct xmp_subinstrument *subs)
{
	struct xmp_module *mod = &m->mod;
	uint16 *number = (uint16 *)hio_scratch(f, 120 * sizeof(uint16));
	uint8 *index = (uint8 *)hio_scratch(f, mod->smp);
	static const uint8 action[4] = { XMP_INST_DCA_CUT, XMP_INST_DCA_OFF, XMP_INST_DCA_FADE, 0 };
	int i, j, count;

	if (number == NULL || index == NULL)
		return -1;
	for (i = 0; i < mod->ins; i++) {
		struct xmp_instrument *xxi = &mod->xxi[i];
		int flags = hio_read8(f), nna = hio_read8(f), dca = hio_read8(f), dct = hio_read8(f);
		int volume = hio_read8(f), pan = hio_read16b(f), variation;

		hio_read16b(f);				/* pitch to pan */
		variation = hio_read16b(f);
		xxi->rls = hio_read16b(f) << 1;
		get_envelope(f, h, &xxi->aei, 0);
		get_envelope(f, h, &xxi->pei, 0);
		get_envelope(f, h, &xxi->fei, 1);
		for (j = 0; j < 120; j++)
			number[j] = h->version >= 0x103 ? hio_read16b(f) : hio_read8(f);
		memset(index, 0xff, mod->smp);
		for (count = j = 0; j < 120; j++) {
			int note = hio_read8(f);
			if (j + 12 >= XMP_MAX_KEYS)
				continue;
			xxi->map[j + 12].ins = 0xff;
			if (number[j] >= mod->smp || note >= 120)
				continue;
			if (index[number[j]] == 0xff)
				index[number[j]] = count++;
			xxi->map[j + 12].ins = index[number[j]];
			xxi->map[j + 12].xpo = note - j;
		}
		get_string(f, xxi->name, sizeof(xxi->name));
		if (hio_error(f))
			return -1;
		if (count == 0)
			continue;
		if (libxmp_alloc_subinstrument(mod, i, count) < 0)
			return -1;
		xxi->nsm = count;
		for (j = 0; j < mod->smp; j++) {
			struct xmp_subinstrument *sub;
			if (index[j] == 0xff)
				continue;
			sub = &xxi->sub[index[j]];
			*sub = subs[j];
			sub->gvl = sub->gvl * least(volume, 64) >> 6;
			if (flags & 1)
				sub->pan = least(pan, 255);
			sub->rvv = (variation >> 8) | (variation & 0xff) << 8;
			sub->nna = nna & 3;
			sub->dct = dct & 3;
			sub->dca = action[dca & 3];
		}
	}
	return 0;
}

static void put_effect(struct xmp_event *e, int fxt, int fxp)
{
	if (fxt == FX_VOLSET) {
		e->vol = least(fxp, 64) + 1;
	} else if (e->fxt == 0 && e->fxp == 0) {
		e->fxt = fxt;
		e->fxp = fxp;
	} else if (e->f2t == 0 && e->f2p == 0) {
		e->f2t = fxt;
		e->f2p = fxp;
	}
}

/* Sxy of IT files */
static void put_special(struct xmp_event *e, int fxp)
{
	static const uint8 ex[16] = {
		0, EX_GLISS, 0, EX_VIBRATO_WF, EX_TREMOLO_WF, 0, EX_PATT_DELAY, 0,
		0, 0, 0, EX_PATTERN_LOOP, EX_CUT, EX_DELAY, EX_PATT_DELAY, 0
	};
	int x = fxp >> 4, y = fxp & 15;

	if (x == 5)
		put_effect(e, FX_PANBRELLO_WF, y & 3);
	else if (x == 7)
		put_effect(e, FX_IT_INSTFUNC, y);
	else if (x == 8)
		put_effect(e, FX_SETPAN, y * 0x11);
	else if (x == 9 && y < 2)
		put_effect(e, FX_SURROUND, y);
	else if (x == 10)
		put_effect(e, FX_HIOFFSET, y);
	else if (ex[x])
		put_effect(e, FX_EXTENDED, ex[x] << 4 | y);
}

static const uint8 fx_table[OP_LAST] = {
	[OP_S3M_A] = FX_S3M_SPEED, [OP_S3M_D] = FX_VOLSLIDE, [OP_S3M_E] = FX_PORTA_DN,
	[OP_S3M_F] = FX_PORTA_UP, [OP_S3M_I] = FX_TREMOR, [OP_S3M_Q] = FX_MULTI_RETRIG,
	[OP_S3M_R] = FX_TREMOLO, [OP_S3M_T] = FX_S3M_BPM, [OP_S3M_U] = FX_FINE_VIBRATO,
	[OP_XM_4] = FX_VIBRATO, [OP_XM_6] = FX_VIBRA_VSLIDE, [OP_XM_A] = FX_VOLSLIDE,
	[OP_XM_E1] = FX_EXTENDED, [OP_XM_E2] = FX_EXTENDED, [OP_XM_EA] = FX_EXTENDED,
	[OP_XM_EB] = FX_EXTENDED, [OP_XM_G] = FX_GLOBALVOL, [OP_XM_H] = FX_GVOL_SLIDE,
	[OP_XM_L] = FX_ENVPOS, [OP_XM_P] = FX_PANSLIDE, [OP_XM_X1] = FX_XF_PORTA,
	[OP_XM_X2] = FX_XF_PORTA, [OP_IT_G] = FX_TONEPORTA, [OP_IT_H] = FX_VIBRATO,
	[OP_IT_I] = FX_TREMOR, [OP_IT_M] = FX_TRK_VOL, [OP_IT_N] = FX_TRK_VSLIDE,
	[OP_IT_P] = FX_IT_PANSLIDE, [OP_IT_T] = FX_IT_BPM, [OP_IT_U] = FX_FINE_VIBRATO,
	[OP_IT_W] = FX_GVOL_SLIDE, [OP_IT_Y] = FX_PANBRELLO,
};

static void put_op(const struct uni_header *h, struct xmp_event *e, int op, const uint8 *arg)
{
	int fxp = arg[0];

	switch (op) {
	case OP_NOTE:
		if (h->version < 6 && fxp == 96)
			e->note = XMP_KEY_OFF;
		else if (fxp < 108)
			e->note = fxp + 13;
		return;
	case OP_INSTRUMENT:
		if (fxp < 255)
			e->ins = fxp + 1;
		return;
	case OP_KEYOFF:
		e->note = XMP_KEY_OFF;
		return;
	case OP_KEYFADE:
		if (fxp)
			put_effect(e, FX_KEYOFF, fxp);	/* at this tick */
		else
			e->note = XMP_KEY_FADE;
		return;
	case OP_VOLUME_COLUMN:
		/* As in IT files: volume, pan, slide, pitch down and up, glide, vibrato */
		fxp = arg[1];
		switch (arg[0]) {
		case 1:
			put_effect(e, FX_VOLSET, fxp);
			return;
		case 2:
			put_effect(e, FX_SETPAN, fxp);
			return;
		case 3:
			put_effect(e, FX_VOLSLIDE, fxp);
			return;
		case 4:
			put_effect(e, FX_PORTA_DN, fxp);
			return;
		case 5:
			put_effect(e, FX_PORTA_UP, fxp);
			return;
		case 6:
			put_effect(e, FX_TONEPORTA, fxp);
			return;
		case 7:
			put_effect(e, FX_VIBRATO, fxp);
			return;
		}
		return;
	case OP_PTD:
		put_effect(e, FX_IT_BREAK, fxp);
		return;
	case OP_PTE:
		if (fxp >> 4 == EX_SETPAN)
			put_effect(e, FX_SETPAN, (fxp & 15) * 0x11);
		else
			put_effect(e, FX_EXTENDED, fxp);
		return;
	case OP_XM_E1:
	case OP_XM_X1:
		fxp = EX_F_PORTA_UP << 4 | (fxp & 15);
		break;
	case OP_XM_E2:
	case OP_XM_X2:
		fxp = EX_F_PORTA_DN << 4 | (fxp & 15);
		break;
	case OP_XM_EA:
		fxp = EX_F_VSLIDE_UP << 4 | (fxp & 15);
		break;
	case OP_XM_EB:
		fxp = EX_F_VSLIDE_DN << 4 | (fxp & 15);
		break;
	case OP_XM_G:
		fxp = least(fxp, 64) << is_big(h);
		break;
	case OP_IT_S:
		put_special(e, fxp);
		return;
	case OP_ULT_9:			/* in units of four frames */
		put_effect(e, FX_OFFSET, least((arg[0] << 8 | arg[1]) >> 6, 255));
		return;
	case OP_MED_F1:
		put_effect(e, FX_EXTENDED, EX_RETRIG << 4 | 3);
		return;
	case OP_MED_F2:
		put_effect(e, FX_EXTENDED, EX_DELAY << 4 | 3);
		return;
	case OP_MED_F3:
		put_effect(e, FX_EXTENDED, EX_RETRIG << 4 | 2);
		return;
	}
	if (op >= OP_PT0 && op <= OP_PTF) {
		if (op != OP_PT0 || fxp)
			put_effect(e, op - OP_PT0, fxp);
	} else if (fx_table[op]) {
		put_effect(e, fx_table[op], fxp);
	}
}

/* The number of an opcode in the latest version, 0 if there is none. */
static int translate_op(const struct uni_header *h, int op)
{
	static const uint8 late[] = { OP_S3M_T, OP_XM_A, OP_XM_G, OP_XM_H, OP_XM_P };

	if (h->version < 6) {
		if (op >= 25)
			op = op < 30 ? late[op - 25] : 0;
	} else {
		if (op >= OP_XM_6 && h->version < 0x105)
			op++;
		if (op >= OP_IT_T && h->version < 0x103)
			op++;
		if (op >= OP_IT_Z && h->version < 0x102)
			op++;
	}
	return op < OP_LAST ? op : 0;
}

static int operands(int op)
{
	switch (op) {
	case OP_KEYOFF:
	case OP_MED_F1:
	case OP_MED_F2:
	case OP_MED_F3:
		return 0;
	case OP_VOLUME_COLUMN:
	case OP_IT_Z:
	case OP_ULT_9:
	case OP_MED_SPEED:
	case OP_OKT_ARPEGGIO:
		return 2;
	}
	return 1;
}

/* Returns whether there are effects of S3M files, or -1. */
static int get_track(const struct uni_header *h, struct xmp_track *t, const uint8 *p, int len)
{
	int row = 0, at = 0, s3m = 0;

	while (at < len && p[at]) {
		int count = (p[at] >> 5) + 1, end = at + (p[at] & 31);
		struct xmp_event e;

		memset(&e, 0, sizeof(e));
		if (end == at || end > len)
			return -1;
		for (at++; at < end;) {
			int op = translate_op(h, p[at++]);
			if (op == 0 || at + operands(op) > end)
				return -1;
			put_op(h, &e, op, p + at);
			at += operands(op);
			if (op >= OP_S3M_A && op <= OP_S3M_U)
				s3m = 1;
		}
		while (count-- > 0 && row < t->rows)
			t->event[row++] = e;
	}
	return s3m;
}

static int get_patterns(struct module_data *m, HIO_HANDLE *f, struct uni_header *h)
{
	struct xmp_module *mod = &m->mod;
	int stored = mod->trk, i, j, s3m = 0, longest = 0;
	uint16 *rows;
	uint8 *data = (uint8 *)hio_scratch(f, 65536);

	/* One more for the tracks that are missing */
	mod->trk++;
	rows = (uint16 *)hio_scratch(f, mod->trk * sizeof(*rows));
	if (data == NULL || rows == NULL || libxmp_init_pattern(mod) < 0)
		return -1;
	for (i = 0; i < mod->pat; i++) {
		if (libxmp_alloc_pattern(mod, i) < 0)
			return -1;
		mod->xxp[i]->rows = get16(f, h);
		if (hio_error(f) || mod->xxp[i]->rows < 1 || mod->xxp[i]->rows > 256)
			return -1;
		longest = MAX(longest, mod->xxp[i]->rows);
	}
	for (i = 0; i < mod->pat; i++) {
		for (j = 0; j < mod->chn; j++) {
			int t = least(get16(f, h), stored);
			mod->xxp[i]->index[j] = t;
			rows[t] = MAX(rows[t], mod->xxp[i]->rows);
		}
	}
	for (i = 0; i < stored; i++) {
		int len = get16(f, h), r;
		if (hio_read(data, 1, len, f) != len)
			return -1;
		if (libxmp_alloc_track(mod, i, MAX(rows[i], 1)) < 0)
			return -1;
		r = get_track(h, mod->xxt[i], data, len);
		if (r < 0)
			return -1;
		s3m |= r;
	}
	if (libxmp_alloc_track(mod, stored, longest) < 0)
		return -1;
	return s3m;
}

static int uni_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
	struct xmp_module *mod = &m->mod;
	struct uni_header *h = (struct uni_header *)hio_scratch(f, sizeof(*h));
	uint16 *flags = (uint16 *)hio_scratch(f, 1024 * sizeof(uint16));
	int i, j, s3m;

	m->c4rate = C4_NTSC_RATE;
	if (h == NULL || flags == NULL || get_header(f, h, mod) < 0)
		return -1;
	get_string(f, mod->name, XMP_NAME_SIZE);
	if (h->version < 0x102)
		get_string(f, NULL, 0);			/* the format before */
	get_string(f, NULL, 0);			/* comment */

	if (is_big(h)) {
		for (i = 0; i < h->positions; i++) {
			int pattern = h->version >= 0x100 ? hio_read16b(f) : hio_read8(f);
			h->order[i] = least(pattern, 255);
		}
		for (i = 0; i < mod->chn; i++)
			mod->xxc[i].pan = least(hio_read16b(f), 255);
		for (i = 0; i < mod->chn; i++)
			mod->xxc[i].vol = least(hio_read8(f), 64);
	} else {
		for (i = 0; i < mod->chn; i++)
			mod->xxc[i].pan = h->pan[i];
	}
	for (i = 0; i < h->positions && h->order[i] != 255; i++)
		mod->xxo[i] = h->order[i];
	mod->len = i;
	if (mod->rst >= mod->len)
		mod->rst = 0;

	if (is_big(h)) {
		struct xmp_subinstrument *subs;

		mod->smp = h->samples;
		if (mod->smp < 1 || mod->smp > 1024)
			return -1;
		if (~h->flags & UNI_INSTRUMENTS)
			mod->ins = least(mod->smp, 255);
		subs = (struct xmp_subinstrument *)hio_scratch(f, mod->smp * sizeof(*subs));
		if (subs == NULL || libxmp_init_instrument(m) < 0 ||
		    get_samples6(m, f, h, flags, subs) < 0)
			return -1;
		if (h->flags & UNI_INSTRUMENTS) {
			if (get_instruments6(m, f, h, subs) < 0)
				return -1;
		} else {
			for (i = 0; i < mod->ins; i++) {
				if (libxmp_alloc_subinstrument(mod, i, 1) < 0)
					return -1;
				mod->xxi[i].nsm = 1;
				mod->xxi[i].sub[0] = subs[i];
			}
		}
		/* Instrument volumes are in those of the samples already. */
		m->quirk |= QUIRK_INSVOL;
		for (i = 0; i < mod->ins; i++)
			mod->xxi[i].vol = 64;
		if (h->flags & UNI_NNA)
			m->quirk |= QUIRK_VIRTUAL;
		m->gvolbase = 0x80;
		mod->gvl = least(h->initvolume, 128);
	} else {
		if (libxmp_init_instrument(m) < 0 || get_instruments(m, f, h, flags) < 0)
			return -1;
	}
	s3m = get_patterns(m, f, h);
	if (s3m < 0)
		return -1;
	libxmp_pack_tracks(m, mod->pat);
	for (i = 0; i < mod->smp; i++) {
		if (libxmp_load_sample(m, f, flags[i], &mod->xxs[i], NULL) < 0)
			return -1;
	}
	for (i = 0; i < mod->ins; i++) {
		struct xmp_instrument *xxi = &mod->xxi[i];
		for (j = 0; j < 12; j++)
			xxi->map[j].ins = xxi->map[12].ins;
	}

	if (h->flags & UNI_XM_PERIODS && h->flags & UNI_LINEAR)
		m->period_type = PERIOD_LINEAR;
	if (s3m) {
		m->quirk |= (QUIRKS_ST3 | QUIRK_ARPMEM) & ~QUIRK_MARKER;
		m->read_event_type = READ_EVENT_ST3;
	} else if (h->flags & UNI_XM_PERIODS) {
		m->quirk |= QUIRKS_FT2 | QUIRK_FT2ENV;
		m->read_event_type = READ_EVENT_FT2;
	} else if (h->flags & UNI_NNA) {
		m->quirk |= QUIRKS_IT & ~QUIRK_MARKER;
		m->read_event_type = READ_EVENT_IT;
	}
	return 0;
}

const struct format_loader libxmp_loader_uni = { "MikMod UNI", uni_test, uni_load };
