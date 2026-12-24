/* The module loaders of this port and how a file finds its own.
 * Replaces libxmp's format.c. */
#include "common.h"
#include "format.h"

static const struct {
	const struct format_loader *loader;
	char codec[8];
	const char *ext;	/* extensions that try this loader first */
} formats[] = {
	/* The order matters: the later tests are weaker. */
	{ &libxmp_loader_xm, "XM", "xm" },
	{ &libxmp_loader_mod, "MOD", "mod nst wow" },
	{ &libxmp_loader_it, "IT", "it" },
	{ &libxmp_loader_s3m, "S3M", "s3m" },
	{ &libxmp_loader_flt, "MOD", "" },
	{ &libxmp_loader_st, "MOD", "" },
	{ &libxmp_loader_stm, "STM", "stm" },
	{ &libxmp_loader_stx, "STX", "stx" },
	{ &libxmp_loader_mtm, "MTM", "mtm" },
	{ &libxmp_loader_ice, "MOD", "" },
	{ &libxmp_loader_imf, "IMF", "imf" },
	{ &libxmp_loader_ptm, "PTM", "ptm" },
	{ &libxmp_loader_mdl, "MDL", "mdl" },
	{ &libxmp_loader_ult, "ULT", "ult" },
	{ &libxmp_loader_liq, "LIQ", "liq" },
	{ &libxmp_loader_no, "LIQ", "" },
	{ &libxmp_loader_masi, "PSM", "psm" },
	{ &libxmp_loader_masi16, "PSM", "" },
	{ &libxmp_loader_amf, "AMF", "amf" },
	{ &libxmp_loader_asylum, "AMF", "asy" },
	{ &libxmp_loader_gdm, "GDM", "gdm" },
	{ &libxmp_loader_mmd1, "MED", "mmd med" },
	{ &libxmp_loader_mmd3, "MED", "" },
	{ &libxmp_loader_med2, "MED", "" },
	{ &libxmp_loader_med3, "MED", "" },
	{ &libxmp_loader_med4, "MED", "" },
	{ &libxmp_loader_rtm, "RTM", "rtm" },
	{ &libxmp_loader_chip, "MOD", "" },
	{ &libxmp_loader_dbm, "DBM", "dbm" },
	{ &libxmp_loader_emod, "MOD", "" },
	{ &libxmp_loader_okt, "OKT", "okt" },
	{ &libxmp_loader_sfx, "SFX", "sfx" },
	{ &libxmp_loader_far, "FAR", "far" },
	{ &libxmp_loader_umx, "UMX", "umx" },
	{ &libxmp_loader_uni, "UNI", "uni" },
	{ &libxmp_loader_dsm, "DSM", "dsm" },
	{ &libxmp_loader_mt2, "MT2", "mt2" },
	{ &libxmp_loader_669, "669", "669" },
};

static int has_word(const char *list, const char *word)
{
	size_t n = strlen(word);

	while (*list) {
		if (!strncmp(list, word, n) && (list[n] == ' ' || list[n] == '\0'))
			return 1;
		while (*list && *list++ != ' ') ;
	}
	return 0;
}

static int matches(int i, HIO_HANDLE *h, char *title)
{
	if (hio_seek(h, 0, SEEK_SET) < 0)
		return 0;
	hio_error(h);
	if (title)
		title[0] = '\0';
	i = formats[i].loader->test(h, title, 0);
	hio_free_scratch(h);
	return i == 0;
}

/* The loader for a file, or NULL. ext: lower case extension, tried first.
 * title: XMP_NAME_SIZE bytes or NULL. */
const struct format_loader *libxmp_find_format(HIO_HANDLE *h, const char *ext, char *title, const char **codec)
{
	int first = -1, i;

	for (i = 0; ext[0] && i < ARRAY_SIZE(formats); i++) {
		if (has_word(formats[i].ext, ext)) {
			first = i;
			break;
		}
	}
	if (first < 0 || !matches(first, h, title)) {
		for (i = 0; i < (int)ARRAY_SIZE(formats); i++) {
			if (i != first && matches(i, h, title))
				break;
		}
		if (i == (int)ARRAY_SIZE(formats))
			return NULL;
		first = i;
	}
	*codec = formats[first].codec;
	return formats[first].loader;
}
