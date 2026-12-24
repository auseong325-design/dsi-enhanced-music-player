/* Loader for DSM files of the Digital Sound Interface Kit, old and new (RIFF
 * chunks), and of Dynamic Studio. The layout and the meaning of the effects are
 * taken from OpenMPT's Load_dsm.cpp, and for the old kind from MilkyTracker's
 * LoaderDSM.cpp (both BSD-3-Clause, see LICENSE.openmpt and LICENSE.milky). */
#include "loader.h"

#define MAGIC_RIFF	MAGIC4('R','I','F','F')
#define MAGIC_DSMF	MAGIC4('D','S','M','F')
#define MAGIC_SONG	MAGIC4('S','O','N','G')
#define MAGIC_PATT	MAGIC4('P','A','T','T')
#define MAGIC_INST	MAGIC4('I','N','S','T')
#define MAGIC_DSm	MAGIC4('D','S','m',0x1a)
#define MAGIC_DSM1	MAGIC4('D','S','M',0x10)
#define MAGIC_DSI1	MAGIC4('D','S','I',0x10)

static int is_studio(HIO_HANDLE *f)
{
	uint8 h[64];

	hio_seek(f, 0, SEEK_SET);
	if (hio_read(h, 1, 64, f) != 64)
		return 0;
	return readmem32b(h) == MAGIC_DSm && h[4] == 0x20 && h[45] >= 1 && h[45] <= 16 &&
	       h[46] && h[47] && h[49] <= 100;
}

/* Returns the size of the song chunk, or 0. */
static int find_song(HIO_HANDLE *f)
{
	uint32 id = hio_read32b(f);

	if (id == MAGIC_RIFF) {
		hio_read32b(f);
		if (hio_read32b(f) != MAGIC_DSMF)
			return 0;
	} else if (id == MAGIC_DSMF) {
		hio_seek(f, 12, SEEK_CUR);
	} else {
		return 0;
	}
	if (hio_read32b(f) != MAGIC_SONG)
		return 0;
	id = hio_read32l(f);
	return id >= 64 && id < 4096 ? id : 0;
}

static int dsm_test(HIO_HANDLE *f, char *t, const int start)
{
	if (is_studio(f)) {
		hio_seek(f, 5, SEEK_SET);
		libxmp_read_title(f, t, 20);
		return 0;
	}
	hio_seek(f, 0, SEEK_SET);
	if (hio_read32b(f) != MAGIC_DSM1) {
		hio_seek(f, 0, SEEK_SET);
		if (!find_song(f))
			return -1;
	}
	libxmp_read_title(f, t, 28);
	return 0;
}

static void dsik_effect(struct xmp_event *e, int fxt, int fxp)
{
	if (fxt > 0x0f || (fxt == 0 && fxp == 0))
		return;
	e->fxt = fxt;
	e->fxp = fxp;
	if (fxt == FX_SETPAN) {
		if (fxp == 0xa4) {
			e->fxt = FX_SURROUND;
			e->fxp = 1;
		} else {
			e->fxp = fxp < 0x80 ? fxp * 2 : 0xff;
		}
	} else if (fxt == FX_VOLSET) {
		e->fxp = MIN(fxp, 64);
	}
}

/* The bytes of the old kind are scrambled where they tell what follows. */
static int dsik_pattern(struct module_data *m, HIO_HANDLE *f, int num, long end, int is_old)
{
	struct xmp_module *mod = &m->mod;
	int row = 0, count = 3;

	if (libxmp_alloc_pattern_tracks(mod, num, 64) < 0)
		return -1;
	while (row < 64 && hio_tell(f) < end) {
		struct xmp_event none, *e = &none;
		int flag = hio_read8(f), v;

		if (is_old)
			flag ^= count++ & 0xff;
		if (hio_error(f))
			return -1;
		if (flag == 0) {
			row++;
			continue;
		}
		if ((flag & 15) < mod->chn)
			e = &EVENT(num, flag & 15, row);
		if (flag & 0x80) {
			v = hio_read8(f);
			if (is_old)
				v += v ? 24 : 0;
			if (v > 0 && v <= 108)
				e->note = v + 12;
			count++;
		}
		if (flag & 0x40) {
			e->ins = hio_read8(f);
			count++;
		}
		if (flag & 0x20) {
			v = hio_read8(f);
			if (v <= 64 || !is_old)
				e->vol = MIN(v, 64) + 1;
			count++;
		}
		if (flag & 0x10) {
			v = hio_read8(f);
			dsik_effect(e, v, hio_read8(f));
			count += 2;
		}
	}
	return 0;
}

static int dsik_sample(struct module_data *m, HIO_HANDLE *f, int num)
{
	struct xmp_module *mod = &m->mod;
	struct xmp_sample *xxs = &mod->xxs[num];
	struct xmp_subinstrument *sub;
	uint8 h[64];
	int flags;

	if (hio_read(h, 1, 64, f) != 64 || libxmp_alloc_subinstrument(mod, num, 1) < 0)
		return -1;
	sub = &mod->xxi[num].sub[0];
	flags = readmem16l(h + 13);
	sub->vol = MIN(h[15], 64);
	sub->pan = XMP_INST_NO_DEFAULT_PAN;
	sub->sid = num;
	xxs->len = readmem32l(h + 16);
	xxs->lps = readmem32l(h + 20);
	xxs->lpe = readmem32l(h + 24);
	xxs->flg = (flags & 1 ? XMP_SAMPLE_LOOP : 0) | (flags & 4 ? XMP_SAMPLE_16BIT : 0);
	m->xtra[num].c5spd = MIN(readmem32l(h + 32), 200000);
	libxmp_instrument_name(mod, num, h + 36, 28);
	if (xxs->len < 0 || xxs->len > MAX_SAMPLE_SIZE)
		return -1;
	mod->xxi[num].nsm = xxs->len > 0;
	return libxmp_load_sample(m, f, flags & 0x40 ? SAMPLE_FLAG_DIFF :
				  flags & 2 ? 0 : SAMPLE_FLAG_UNS, xxs, NULL);
}

static int dsik_load(struct module_data *m, HIO_HANDLE *f)
{
	struct xmp_module *mod = &m->mod;
	int size, i, patterns, samples, pat = 0, smp = 0, volume;
	uint8 *h = (uint8 *)hio_scratch(f, 4096);
	long at;

	size = find_song(f);
	if (h == NULL || !size || hio_read(h, 1, size, f) != size)
		return -1;
	libxmp_copy_adjust(mod->name, h, 28);
	mod->rst = readmem16l(h + 34);
	mod->len = readmem16l(h + 36);
	samples = readmem16l(h + 38);
	patterns = readmem16l(h + 40);
	mod->chn = readmem16l(h + 42);
	mod->gvl = h[44];
	volume = h[45];
	mod->spd = h[46];
	mod->bpm = h[47];
	if (mod->len > 128 || mod->chn > 16 || patterns > 256 || samples > 255 || mod->rst > 128)
		return -1;
	mod->chn = MAX(mod->chn, 1);
	if (mod->rst >= mod->len)
		mod->rst = 0;
	if (mod->gvl == 0 || mod->gvl > 64)
		mod->gvl = 64;
	m->mvolbase = 48;
	m->mvol = volume == 0x80 ? MIN(256 / mod->chn, 128) : volume & 0x7f;
	m->mvol = MAX(m->mvol, 1);
	for (i = 0; i < mod->chn; i++)
		mod->xxc[i].pan = h[48 + i] <= 0x80 ? MIN(h[48 + i] * 2, 255) : 0x80;
	memcpy(mod->xxo, h + 64, mod->len);
	m->quirk |= QUIRK_MARKER;

	/* Files may have fewer chunks than announced. */
	mod->pat = patterns;
	mod->trk = patterns * mod->chn;
	mod->ins = mod->smp = samples;
	if (libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0)
		return -1;
	for (at = hio_tell(f); at + 8 <= hio_size(f); at += 8 + size) {
		uint32 id;

		hio_seek(f, at, SEEK_SET);
		id = hio_read32b(f);
		size = hio_read32l(f);
		if (size < 0 || size > hio_size(f))
			break;
		if (id == MAGIC_PATT && pat < patterns) {
			hio_read16l(f);
			if (dsik_pattern(m, f, pat++, at + 8 + size, 0) < 0)
				return -1;
			libxmp_pack_tracks(m, pat);
		} else if (id == MAGIC_INST && smp < samples) {
			if (dsik_sample(m, f, smp++) < 0)
				return -1;
		}
	}
	for (; pat < patterns; pat++) {
		if (libxmp_alloc_pattern_tracks(mod, pat, 64) < 0)
			return -1;
	}
	return 0;
}

static int old_load(struct module_data *m, HIO_HANDLE *f)
{
	struct xmp_module *mod = &m->mod;
	uint16 *place = (uint16 *)hio_scratch(f, 512 * sizeof(uint16));
	uint8 h[64];
	int i;

	if (place == NULL || hio_read(h, 1, 48, f) != 48)
		return -1;
	libxmp_copy_adjust(mod->name, h + 4, 28);
	mod->chn = h[37];
	mod->len = h[38];
	mod->ins = mod->smp = h[39];
	mod->pat = h[40];
	mod->spd = h[41];
	mod->bpm = h[42];
	mod->gvl = h[43] && h[43] <= 64 ? h[43] : 64;
	mod->trk = mod->pat * mod->chn;
	if (mod->chn < 1 || mod->chn > 16 || mod->len > 128)
		return -1;
	m->quirk |= QUIRK_MARKER;
	hio_read(mod->xxo, 1, 128, f);
	for (i = 0; i < mod->smp + mod->pat; i++)
		place[i] = hio_read16l(f);
	if (hio_error(f) || libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0)
		return -1;
	for (i = 0; i < mod->pat; i++) {
		int size;

		hio_seek(f, place[mod->smp + i] * 16, SEEK_SET);
		size = place[mod->smp + i] ? hio_read16l(f) : 0;
		if (dsik_pattern(m, f, i, hio_tell(f) + size - 2, 1) < 0)
			return -1;
		libxmp_pack_tracks(m, i + 1);
	}
	for (i = 0; i < mod->smp; i++) {
		struct xmp_sample *xxs = &mod->xxs[i];
		struct xmp_subinstrument *sub;

		hio_seek(f, place[i] * 16, SEEK_SET);
		if (libxmp_alloc_subinstrument(mod, i, 1) < 0)
			return -1;
		if (place[i] == 0 || hio_read(h, 1, 48, f) != 48 || readmem32b(h) != MAGIC_DSI1)
			continue;
		sub = &mod->xxi[i].sub[0];
		sub->sid = i;
		sub->pan = XMP_INST_NO_DEFAULT_PAN;
		sub->vol = MIN(h[46], 64);
		xxs->len = readmem16l(h + 38);
		xxs->lps = readmem16l(h + 40);
		xxs->lpe = readmem16l(h + 42);
		xxs->flg = xxs->lpe > xxs->lps ? XMP_SAMPLE_LOOP : 0;
		m->xtra[i].c5spd = readmem16l(h + 44);
		libxmp_instrument_name(mod, i, h + 4, 28);
		mod->xxi[i].nsm = xxs->len > 0;
		hio_seek(f, (h[35] << 16 | readmem16l(h + 36)) * 16, SEEK_SET);
		if (libxmp_load_sample(m, f, 0, xxs, NULL) < 0)
			return -1;
	}
	return 0;
}

static void studio_event(struct xmp_event *e, const uint8 *d)
{
	int fxt = d[2], fxp = d[3], x = fxp >> 4;

	if (d[1] > 0 && d[1] <= 84 * 2)
		e->note = (d[1] >> 1) + 36;
	e->ins = d[0];
	if (fxt == 0x08) {
		if (x == 0) {			/* pan */
			e->fxt = FX_SETPAN;
			e->fxp = fxp * 0x11;
		} else if (x == 1) {		/* up to the volume of the sample */
			e->fxt = FX_VOLSLIDE;
			e->fxp = fxp << 4;
		} else if (x == 2) {
			e->fxt = FX_EXTENDED;
			e->fxp = EX_F_VSLIDE_UP << 4 | (fxp & 15);
		} else if (x == 3 || x == 4) {	/* fine portamento */
			e->fxt = FX_EXTENDED;
			e->fxp = fxp - 0x20;
		}
	} else if (fxt == 0x13) {		/* direction of the sound, all around */
		int p = (fxp & 0x7f) * 2;
		if (fxp <= 0x40)
			p += 0x80;
		else if (fxp < 0x80)
			p = 0x180 - p;
		else if (fxp < 0xc0)
			p = 0x80 - p;
		else
			p -= 0x80;
		e->fxt = FX_SETPAN;
		e->fxp = p < 0 ? 0 : p > 255 ? 255 : p;
	} else if ((fxt & 0xf0) == 0x20) {
		e->fxt = FX_OFFSET;
		e->fxp = fxp;
		e->vol = (fxt & 15) * 4 + 5;
	} else if (fxt <= 0x0f || fxt == 0x11 || fxt == 0x12) {
		if ((fxt & 15) == 0 && fxp == 0)
			return;
		e->fxt = fxt & 15;
		e->fxp = fxp;
	}
}

static int studio_load(struct module_data *m, HIO_HANDLE *f)
{
	struct xmp_module *mod = &m->mod;
	uint8 h[64];
	int i, j, k;

	hio_seek(f, 0, SEEK_SET);
	if (hio_read(h, 1, 64, f) != 64)
		return -1;
	libxmp_copy_adjust(mod->name, h + 5, 20);
	mod->chn = h[45];
	mod->ins = mod->smp = h[46];
	mod->len = h[47];
	m->gvolbase = 100;
	mod->gvl = h[49];
	m->c4rate = C4_NTSC_RATE;
	for (i = 0; i < mod->chn; i++)
		mod->xxc[i].pan = (hio_read8(f) & 15) * 0x11;
	hio_read(mod->xxo, 1, mod->len, f);
	for (mod->pat = i = 0; i < mod->len; i++)
		mod->pat = MAX(mod->pat, mod->xxo[i] + 1);
	mod->trk = mod->pat * mod->chn;
	hio_seek(f, mod->trk * 8, SEEK_CUR);		/* names of the tracks */
	if (hio_error(f) || libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0)
		return -1;
	for (i = 0; i < mod->smp; i++) {
		struct xmp_sample *xxs = &mod->xxs[i];
		struct xmp_subinstrument *sub;

		if (hio_read(h, 1, 32, f) != 32 || libxmp_alloc_subinstrument(mod, i, 1) < 0)
			return -1;
		sub = &mod->xxi[i].sub[0];
		sub->vol = MIN(h[26], 64);
		sub->fin = (int8)(h[25] << 4);
		sub->pan = XMP_INST_NO_DEFAULT_PAN;
		sub->sid = i;
		xxs->len = readmem16l(h + 23);
		xxs->lps = readmem16l(h + 27);
		xxs->lpe = xxs->lps + readmem16l(h + 29);
		xxs->flg = (readmem16l(h + 29) > 2 ? XMP_SAMPLE_LOOP : 0) |
			   (h[22] == 16 ? XMP_SAMPLE_16BIT : 0);
		mod->xxi[i].nsm = xxs->len > 0;
		libxmp_instrument_name(mod, i, h, 22);
	}
	for (i = 0; i < mod->pat; i++) {
		if (libxmp_alloc_pattern_tracks(mod, i, 64) < 0)
			return -1;
		for (j = 0; j < 64; j++) {
			for (k = 0; k < mod->chn; k++) {
				if (hio_read(h, 1, 4, f) != 4)
					return -1;
				studio_event(&EVENT(i, k, j), h);
			}
		}
		libxmp_pack_tracks(m, i + 1);
	}
	for (i = 0; i < mod->smp; i++) {
		if (libxmp_load_sample(m, f, 0, &mod->xxs[i], NULL) < 0)
			return -1;
	}
	return 0;
}

static int dsm_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
	if (is_studio(f))
		return studio_load(m, f);
	hio_seek(f, 0, SEEK_SET);
	if (hio_read32b(f) == MAGIC_DSM1) {
		hio_seek(f, 0, SEEK_SET);
		return old_load(m, f);
	}
	hio_seek(f, 0, SEEK_SET);
	return dsik_load(m, f);
}

const struct format_loader libxmp_loader_dsm = { "DSIK / Dynamic Studio", dsm_test, dsm_load };
