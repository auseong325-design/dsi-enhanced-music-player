/* Packed pattern data. libxmp keeps 8 bytes per cell, which is 800 KiB for a
 * 32 channel module of 50 patterns. Loaders still write such tracks, but only
 * for a few patterns at a time. A packed track stores the rows with an event,
 * and of these only the bytes that the track uses. */
#include "common.h"

struct track_chunk {
	struct track_chunk *next;
};

struct packed_track {
	int rows;		/* negative, tells it from a struct xmp_track */
	uint8 fields;		/* one bit per byte of struct xmp_event */
	uint8 stride;		/* bytes per event */
	uint16 groups;
	struct {
		uint32 mask;	/* rows with an event */
		uint32 first;	/* index of the first one */
	} group[];
};

static int bits(uint32 x)
{
	x -= x >> 1 & 0x55555555;
	x = (x & 0x33333333) + (x >> 2 & 0x33333333);
	x = (x + (x >> 4)) & 0x0f0f0f0f;
	return (x * 0x01010101) >> 24;
}

int libxmp_track_rows(const struct xmp_track *t)
{
	return t->rows < 0 ? -t->rows : t->rows;
}

/* Copies the event of a row. Returns 0 and a cleared event if there is none. */
int libxmp_track_event(const struct xmp_track *t, int row, struct xmp_event *e)
{
	const struct packed_track *k = (const struct packed_track *)t;
	const uint8 *from;
	uint8 *to = (uint8 *)e;
	uint32 mask, bit;
	int fields;

	memset(e, 0, sizeof(*e));
	if (t->rows >= 0) {
		if (row >= t->rows)
			return 0;
		*e = t->event[row];
		return 1;
	}
	if (row >= -t->rows)
		return 0;
	mask = k->group[row >> 5].mask;
	bit = 1u << (row & 31);
	if (~mask & bit)
		return 0;
	from = (const uint8 *)&k->group[k->groups] +
		(k->group[row >> 5].first + bits(mask & (bit - 1))) * k->stride;
	for (fields = k->fields; fields; fields >>= 1, to++) {
		if (fields & 1)
			*to = *from++;
	}
	return 1;
}

static int is_empty(const uint8 *e)
{
	int i;
	for (i = 0; i < 7; i++) {
		if (e[i])
			return 0;
	}
	return 1;
}

/* Returns the size, and writes the track unless k is NULL. */
static int pack(const struct xmp_track *t, struct packed_track *k)
{
	int rows = t->rows, groups = (rows + 31) >> 5;
	int fields = 0, count = 0, stride, i, j;
	uint8 *to;

	for (i = 0; i < rows; i++) {
		const uint8 *e = (const uint8 *)&t->event[i];
		if (is_empty(e))
			continue;
		count++;
		for (j = 0; j < 7; j++)
			fields |= !!e[j] << j;
	}
	stride = bits(fields);
	if (k) {
		k->rows = -rows;
		k->fields = fields;
		k->stride = stride;
		k->groups = groups;
		to = (uint8 *)&k->group[groups];
		for (count = i = 0; i < rows; i++) {
			const uint8 *e = (const uint8 *)&t->event[i];
			if ((i & 31) == 0) {
				k->group[i >> 5].mask = 0;
				k->group[i >> 5].first = count;
			}
			if (is_empty(e))
				continue;
			k->group[i >> 5].mask |= 1u << (i & 31);
			for (j = 0; j < 7; j++) {
				if (fields >> j & 1)
					*to++ = e[j];
			}
			count++;
		}
	}
	return (sizeof(*k) + groups * sizeof(k->group[0]) + count * stride + 3) & ~3;
}

/* Packs the tracks of all patterns before the given one. Without memory for
 * that they stay as they are. */
void libxmp_pack_tracks(struct module_data *m, int patterns)
{
	struct xmp_module *mod = &m->mod;
	struct track_chunk *chunk;
	uint8 *to;
	int from = m->packed, i, c, size = 0;

	if (mod->xxp == NULL || mod->xxt == NULL)
		return;
	if (patterns > mod->pat)
		patterns = mod->pat;
	for (i = from; i < patterns; i++) {
		if (mod->xxp[i] == NULL)
			return;
	}

	/* Packed tracks are found by their row count, so shared ones go once. */
	for (i = from; i < patterns; i++) {
		for (c = 0; c < mod->chn; c++) {
			int t = mod->xxp[i]->index[c];
			if (t >= 0 && t < mod->trk && mod->xxt[t] && mod->xxt[t]->rows > 0)
				size += pack(mod->xxt[t], NULL);
		}
	}
	m->packed = MAX(from, patterns);
	if (size == 0)
		return;
	chunk = (struct track_chunk *)malloc(sizeof(uint64) + size);
	if (chunk == NULL)
		return;
	to = (uint8 *)chunk + sizeof(uint64);
	for (i = from; i < patterns; i++) {
		for (c = 0; c < mod->chn; c++) {
			int t = mod->xxp[i]->index[c];
			if (t >= 0 && t < mod->trk && mod->xxt[t] && mod->xxt[t]->rows > 0) {
				struct packed_track *k = (struct packed_track *)to;
				to += pack(mod->xxt[t], k);
				free(mod->xxt[t]);
				mod->xxt[t] = (struct xmp_track *)k;
			}
		}
	}
	chunk->next = m->chunks;
	m->chunks = chunk;
}

void libxmp_free_tracks(struct module_data *m)
{
	struct xmp_module *mod = &m->mod;
	int i;

	if (mod->xxt != NULL) {
		for (i = 0; i < mod->trk; i++) {
			if (mod->xxt[i] != NULL && mod->xxt[i]->rows >= 0)
				free(mod->xxt[i]);
		}
		free(mod->xxt);
		mod->xxt = NULL;
	}
	while (m->chunks) {
		struct track_chunk *next = m->chunks->next;
		free(m->chunks);
		m->chunks = next;
	}
	m->packed = 0;
}
