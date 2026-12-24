// Archives, banks and waves of the DS sound driver.
#include "nds.h"
#include <stdlib.h>
#include <string.h>
#include "tags.h"

enum { INFO_MOST = 1 << 20, FILE_MOST = 1 << 20, WAVES_MOST = 16384 };

// --- Bytes -----------------------------------------------------------------

uint32_t nds_read_raw(nds_source_t *s, uint32_t at, void *dst, uint32_t n)
{
    if (at >= s->size) return 0;
    if (n > s->size - at) n = s->size - at;
    at += s->base;
    if (s->memory) { memcpy(dst, s->memory + at, n); return n; }
    if (s->file) return fseek(s->file, at, SEEK_SET) ? 0 : fread(dst, 1, n, s->file);
    return dio_seek(s->d, at, SEEK_SET) ? 0 : dio_read(s->d, dst, n);
}

uint32_t nds_read(nds_source_t *s, uint32_t at, void *dst, uint32_t n)
{
    if (at > UINT32_MAX - s->origin - n) return 0;
    at += s->origin;
    if (s->unpack) return nds_unpack_read(s, at, dst, n);
    return nds_read_raw(s, at, dst, n);
}

void nds_source_close(nds_source_t *s)
{
    if (s->file) fclose(s->file);
    free(s->unpack);
    memset(s, 0, sizeof(*s));
}

uint8_t *nds_read_all(nds_source_t *s, uint32_t at, uint32_t n)
{
    uint8_t *p = malloc(n + 8);
    if (!p) return NULL;
    if (nds_read(s, at, p, n) != n) { free(p); return NULL; }
    memset(p + n, 0, 8);
    return p;
}

// --- SDAT ------------------------------------------------------------------

bool nds_archive_open(nds_archive_t *a, nds_source_t *src)
{
    uint8_t h[0x40];
    memset(a, 0, sizeof(*a));
    if (nds_read(src, 0, h, sizeof(h)) != sizeof(h) || memcmp(h, "SDAT", 4) || le16(h + 12) > 0x40) return false;
    a->src = src;
    a->size = le32(h + 8);
    a->symbols = le32(h + 0x10);
    a->symbols_size = le32(h + 0x14);
    uint32_t info = le32(h + 0x18);
    a->info_size = le32(h + 0x1c);
    a->fat = le32(h + 0x20);
    a->fat_size = le32(h + 0x24);
    if (a->info_size < 0x28 || a->info_size > INFO_MOST || a->fat_size < 12) return false;
    a->info = nds_read_all(src, info, a->info_size);
    if (a->info && !memcmp(a->info, "INFO", 4)) return true;
    nds_archive_close(a);
    return false;
}

void nds_archive_close(nds_archive_t *a)
{
    free(a->info);
    a->info = NULL;
}

// The list of a group: a count, then offsets. 0 if there is none.
static uint32_t group_at(const nds_archive_t *a, unsigned group, uint32_t *count)
{
    uint32_t at = le32(a->info + 8 + 4 * group);
    *count = 0;
    if (at < 0x28 || at > a->info_size - 4) return 0;
    uint32_t n = le32(a->info + at), room = (a->info_size - 4 - at) / 4;
    *count = n < room ? n : room;
    return at + 4;
}

unsigned nds_archive_count(const nds_archive_t *a, unsigned group)
{
    uint32_t count;
    group_at(a, group, &count);
    return count;
}

const uint8_t *nds_archive_entry(const nds_archive_t *a, unsigned group, unsigned i, unsigned n)
{
    uint32_t count, list = group_at(a, group, &count);
    if (i >= count) return NULL;
    uint32_t at = le32(a->info + list + 4 * i);
    return at < 0x28 || at > a->info_size - n ? NULL : a->info + at;
}

bool nds_archive_file(const nds_archive_t *a, unsigned id, uint32_t *at, uint32_t *size)
{
    uint8_t p[8];
    if (id >= (a->fat_size - 12) / 16 || nds_read(a->src, a->fat + 12 + 16 * id, p, 8) != 8) return false;
    *at = le32(p);
    *size = le32(p + 4);
    return *at >= 0x40 && *size && *at < 0x40000000 && *size < 0x40000000;
}

bool nds_archive_name(const nds_archive_t *a, unsigned group, unsigned i, char *name, size_t n)
{
    uint8_t p[4];
    uint32_t base = a->symbols, size = a->symbols_size;
    if (!base || size < 0x40 || nds_read(a->src, base + 8 + 4 * group, p, 4) != 4) return false;
    uint32_t list = le32(p);
    if (list < 0x28 || list > size - 4 || nds_read(a->src, base + list, p, 4) != 4) return false;
    if (i >= le32(p) || i >= (size - 4 - list) / 4 || nds_read(a->src, base + list + 4 + 4 * i, p, 4) != 4) return false;
    uint32_t at = le32(p);
    if (at < 0x28 || at >= size) return false;
    if (n > size - at + 1) n = size - at + 1;
    n = nds_read(a->src, base + at, name, n - 1);
    name[n] = 0;
    return name[0] != 0;
}

// --- Song ------------------------------------------------------------------

bool nds_set_sequence(nds_song_t *s, uint8_t *file, uint32_t size)
{
    s->file = file;
    s->bytes += size;
    if (size < 0x1d || memcmp(file, "SSEQ", 4)) return false;
    uint32_t at = le32(file + 0x18);
    if (at < 0x1c || at >= size) return false;
    s->seq = file + at;
    s->seq_size = size - at;
    return true;
}

bool nds_set_bank(nds_song_t *s, uint8_t *file, uint32_t size)
{
    s->bank = file;
    s->bank_size = size;
    s->bytes += size;
    return size >= 0x3c && !memcmp(file, "SBNK", 4);
}

static uint8_t *load(const nds_archive_t *a, unsigned id, uint32_t *size)
{
    uint32_t at;
    return nds_archive_file(a, id, &at, size) && *size <= FILE_MOST ? nds_read_all(a->src, at, *size) : NULL;
}

bool nds_load(nds_song_t *s, const nds_archive_t *a, unsigned sequence, const char **why)
{
    const uint8_t *e = nds_archive_entry(a, NDS_SEQ, sequence, 10);
    *why = "Song missing in archive";
    if (!e) return false;
    s->volume = e[6];
    s->priority = e[7];
    const uint8_t *player = nds_archive_entry(a, NDS_PLAYER, e[9], 4), *b = nds_archive_entry(a, NDS_BANK, le16(e + 4), 12);
    s->channels = player ? le16(player + 2) : 0;
    uint32_t size, at[2] = {0};
    unsigned id = le16(e);
    if (!b) { *why = "Bank missing in archive"; return false; }
    // In file order, for packed archives.
    nds_archive_file(a, id, &at[0], &size);
    nds_archive_file(a, le16(b), &at[1], &size);
    for (int k = 0; k < 2; k++)
    {
        bool bank = (at[1] < at[0]) ^ k;
        uint8_t *p = load(a, bank ? le16(b) : id, &size);
        *why = bank ? "Damaged bank" : "Damaged sequence";
        if (!p || !(bank ? nds_set_bank(s, p, size) : nds_set_sequence(s, p, size))) return false;
    }
    for (int i = 0; i < 4; i++)
    {
        const uint8_t *w = nds_archive_entry(a, NDS_WAVES, le16(b + 4 + 2 * i), 4);
        if (le16(b + 4 + 2 * i) == 0xffff || !w) continue;
        nds_waves_t *to = &s->waves[i];
        uint8_t h[0x3c];
        if (!nds_archive_file(a, le32(w) & 0xffffff, &to->at, &to->size) || to->size < sizeof(h)) continue;
        // The table follows from the size, so nothing is read before its turn.
        to->count = (to->size - sizeof(h)) / 4;
        if (to->count > WAVES_MOST) to->count = WAVES_MOST;
        to->used = calloc(1, to->count / 8 + 1);
        if (!to->used) { *why = "Out of memory"; return false; }
    }
    return true;
}

static nds_wave_t *load_wave(nds_source_t *src, uint32_t at, uint32_t room, uint32_t *left)
{
    uint8_t h[12];
    if (room < 16 || nds_read(src, at, h, 12) != 12 || h[0] > 2) return NULL;
    uint32_t start = le16(h + 6), words = le32(h + 8);
    if (words > (room - 12) / 4) words = (room - 12) / 4;
    if (start > (room - 12) / 4 - words) start = (room - 12) / 4 - words;
    words += start;
    unsigned timer = le16(h + 4), per = h[0] == 0 ? 4 : h[0] == 1 ? 2 : 8;
    if (!words || !timer || words * 4 + sizeof(nds_wave_t) > *left) return NULL;
    nds_wave_t *w = malloc(sizeof(nds_wave_t) + words * 4 + 4);
    if (!w) return NULL;
    memset(w, 0, sizeof(*w));
    uint8_t *data = w->data;
    if (nds_read(src, at + 12, data, words * 4) != words * 4) { free(w); return NULL; }
    if (h[0] == 2)
    {
        // The first word is the state, and counts in the loop start.
        w->value = (int16_t)le16(data);
        w->index = (data[2] & 127) > 88 ? 88 : data[2] & 127;
        memmove(data, data + 4, words * 4 - 4);
        words--;
        start -= start > 0;
    }
    memset(data + words * 4, 0, 4);
    w->type = h[0];
    w->start = start * per;
    w->end = words * per;
    w->loops = h[1] && w->end > w->start;
    w->step = (uint32_t)(OUT_RATE_DEN / 2 * (uint64_t)NDS_ONE / (timer < 16 ? 16 : timer));
    if (!w->end) { free(w); return NULL; }
    *left -= words * 4 + sizeof(nds_wave_t);
    return w;
}

void nds_load_waves(nds_song_t *s, nds_source_t *src, uint32_t most)
{
    uint32_t left = most > s->bytes ? most - s->bytes : 0, whole = left;
    unsigned done = 0;
    for (int turn = 0; turn < 4; turn++)
    {
        // The archives in file order.
        int k = -1;
        for (int i = 0; i < 4; i++)
            if (s->waves[i].count && !(done >> i & 1) && (k < 0 || s->waves[i].at < s->waves[k].at)) k = i;
        if (k < 0) break;
        done |= 1 << k;
        nds_waves_t *w = &s->waves[k];
        uint32_t last = 0;
        for (uint32_t i = 0; i < w->count; i++) if (w->used[i >> 3] >> (i & 7) & 1) last = i + 1;
        uint8_t h[4];
        if (last && nds_read(src, w->at + 0x38, h, 4) == 4 && le32(h) < last) last = le32(h);
        w->count = last;
        if (!last) continue;
        uint8_t *table = nds_read_all(src, w->at + 0x3c, 4 * last);
        w->wave = calloc(last, sizeof(*w->wave));
        if (!table || !w->wave) { free(table); w->count = 0; continue; }
        for (uint32_t i = 0; i < last && decoder_continue(); i++)
        {
            uint32_t at = le32(table + 4 * i);
            if (w->used[i >> 3] >> (i & 7) & 1 && at >= 0x3c && at < w->size)
                w->wave[i] = load_wave(src, w->at + at, w->size - at, &left);
        }
        free(table);
    }
    s->bytes += whole - left;
}

void nds_unload(nds_song_t *s)
{
    for (int i = 0; i < 4; i++)
    {
        nds_waves_t *w = &s->waves[i];
        for (uint32_t k = 0; w->wave && k < w->count; k++) free(w->wave[k]);
        free(w->wave);
        free(w->used);
    }
    free(s->file);
    free(s->bank);
    memset(s, 0, sizeof(*s));
}

static bool region_from(const uint8_t *p, unsigned type, nds_region_t *r)
{
    if (type < NDS_WAVE || type > NDS_NOISE) return false;
    *r = (nds_region_t){type, p[4], p[5], p[6], p[7], p[8], p[9], le16(p), le16(p + 2)};
    return type != NDS_WAVE || r->archive < 4;
}

bool nds_region(const nds_song_t *s, unsigned program, unsigned key, nds_region_t *r)
{
    const uint8_t *b = s->bank;
    if (!b)
    {
        // No bank at hand: a soft square wave for everything.
        *r = (nds_region_t){NDS_SQUARE, 60, 120, 100, 80, 110, 64, 3, 0};
        return true;
    }
    uint32_t size = s->bank_size;
    if (program >= le32(b + 0x38) || program >= (size - 0x3c) / 4) return false;
    uint32_t record = le32(b + 0x3c + 4 * program), type = record & 255, at = record >> 8;
    if (size < 16 || at < 0x3c || at > size - 12) return false;
    if (type < 16) return region_from(b + at, type, r);
    unsigned i = 0;
    if (type == 16)
    {
        if (key < b[at] || key > b[at + 1]) return false;
        i = key - b[at];
        at += 2;
    }
    else if (type == 17)
    {
        while (i < 8 && key > b[at + i]) i++;
        if (i == 8 || !b[at + i]) return false;
        at += 8;
    }
    else return false;
    at += 12 * i;
    return at <= size - 12 && region_from(b + at + 2, le16(b + at), r);
}
