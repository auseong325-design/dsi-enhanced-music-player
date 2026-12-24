/* Loading and releasing a module, from libxmp's load.c, control.c and smix.c
 * (MIT, see LICENSE). */
#include "common.h"
#include "format.h"
#include "loaders/loader.h"
#include "extras.h"
#include "mixer.h"
#include "player.h"
#include "rng.h"
#include "decoder.h"

struct context_data *libxmp_create(int rate)
{
	struct context_data *ctx = (struct context_data *)calloc(1, sizeof(struct context_data));

	if (ctx == NULL)
		return NULL;
	ctx->state = XMP_STATE_UNLOADED;
	ctx->m.defpan = 100;
	ctx->m.sample_limit = INT_MAX;
	ctx->s.numvoc = SMIX_NUMVOC;
	ctx->s.freq = rate;
	libxmp_init_random(&ctx->rng);
	return ctx;
}

struct xmp_instrument *libxmp_get_instrument(struct context_data *ctx, int ins)
{
	return ins >= 0 && ins < ctx->m.mod.ins ? &ctx->m.mod.xxi[ins] : NULL;
}

struct xmp_sample *libxmp_get_sample(struct context_data *ctx, int smp)
{
	return smp >= 0 && smp < ctx->m.mod.smp ? &ctx->m.mod.xxs[smp] : NULL;
}

int libxmp_load(struct context_data *ctx, void *handle, const char *ext, const char **codec)
{
	HIO_HANDLE *h = (HIO_HANDLE *)handle;
	struct module_data *m = &ctx->m;
	struct xmp_module *mod = &m->mod;
	const struct format_loader *loader;
	int i, j;

	loader = libxmp_find_format(h, ext, NULL, codec);
	if (loader == NULL)
		return -XMP_ERROR_FORMAT;

	libxmp_load_prologue(ctx);
	m->size = hio_size(h);
	hio_seek(h, 0, SEEK_SET);
	hio_error(h);
	i = loader->loader(m, h, 0);
	hio_free_scratch(h);
	if (i < 0)
		goto err_load;

	/* Sanity check: number of channels, module length */
	if (mod->chn < 0 || mod->chn > XMP_MAX_CHANNELS || mod->len > XMP_MAX_MOD_LENGTH) {
		goto err_load;
	}

	/* Sanity check: channel pan */
	for (i = 0; i < mod->chn; i++) {
		if (mod->xxc[i].vol < 0 || mod->xxc[i].vol > 0xff) {
			goto err_load;
		}
		if (mod->xxc[i].pan < 0 || mod->xxc[i].pan > 0xff) {
			goto err_load;
		}
	}

	/* Sanity check: patterns */
	if (mod->xxp == NULL || mod->xxt == NULL) {
		goto err_load;
	}
	for (i = 0; i < mod->pat; i++) {
		if (mod->xxp[i] == NULL) {
			goto err_load;
		}
		for (j = 0; j < mod->chn; j++) {
			int t = mod->xxp[i]->index[j];
			if (t < 0 || t >= mod->trk || mod->xxt[t] == NULL) {
				goto err_load;
			}
		}
	}
	libxmp_pack_tracks(m, mod->pat);
	free(m->comment);
	m->comment = NULL;

	libxmp_load_epilogue(ctx);

	if (!decoder_continue())
		goto err_load;
	if (libxmp_prepare_scan(ctx) < 0 || libxmp_scan_sequences(ctx) < 0)
		goto err_load;

	ctx->state = XMP_STATE_LOADED;
	return 0;

    err_load:
	return -XMP_ERROR_LOAD;
}

void libxmp_release(struct context_data *ctx)
{
	struct module_data *m = &ctx->m;
	struct xmp_module *mod = &m->mod;
	int i;

	if (ctx->state > XMP_STATE_LOADED)
		libxmp_end_player(ctx);

	libxmp_release_module_extras(ctx);
	libxmp_free_tracks(m);

	if (mod->xxp != NULL) {
		for (i = 0; i < mod->pat; i++) {
			free(mod->xxp[i]);
		}
		free(mod->xxp);
	}

	if (mod->xxi != NULL) {
		for (i = 0; i < mod->ins; i++) {
			free(mod->xxi[i].sub);
			free(mod->xxi[i].extra);
		}
		free(mod->xxi);
	}

	if (mod->xxs != NULL) {
		for (i = 0; i < mod->smp; i++) {
			libxmp_free_sample(&mod->xxs[i]);
		}
		free(mod->xxs);
	}

	free(m->xtra);
	free(m->midi);
	libxmp_free_scan(ctx);
	free(m->comment);
	free(ctx);
}
