// SoundFont 2 files. Only what a song plays is read.
#include <stdlib.h>
#include <string.h>
#include "msynth.h"
#include "tags.h"

enum { PHDR, PBAG, PMOD, PGEN, INST, IBAG, IMOD, IGEN, SHDR, TABLES };
static const char table_name[TABLES][5] = {"phdr", "pbag", "pmod", "pgen", "inst", "ibag", "imod", "igen", "shdr"};
static const uint8_t table_size[TABLES] = {38, 4, 10, 4, 22, 4, 10, 4, 46};

enum {
    GENERATORS = 61, MODS = 48, WINDOW = 512,
#ifdef MUSIC_NTR
    WHOLE = 200 * 1024,         // Tables up to this size are read in one go
#else
    WHOLE = 1024 * 1024,
#endif
};

typedef struct {
    FILE *file;
    long size;
    uint32_t samples, sample_count;         // Offset of the sample data, 16-bit samples
    uint8_t *all;                           // The tables, or NULL: windows of them
    uint32_t all_at;                        // Their offset
    struct {
        uint32_t offset, count, first, held;
        uint8_t data[WINDOW];
    } table[TABLES];
} font_t;

typedef struct { uint16_t source, to; int16_t amount; uint16_t by, transform; } link_t;

typedef struct {
    int16_t value[GENERATORS];
    uint64_t set;
    uint8_t key_low, key_high, vel_low, vel_high;
    int target;                             // Instrument or sample, -1: global zone
    unsigned mods, first_mod;
} zone_t;

typedef struct {
    font_t font;
    zone_t preset_global, preset, global, local;
    link_t link[MODS], base[MODS];
    pcm_t *pcm;
    unsigned pcms;
} work_t;

static const uint8_t nothing[46];

static const uint8_t *entry(font_t *f, int table, uint32_t i)
{
    unsigned size = table_size[table], fit = WINDOW / size;
    if (i >= f->table[table].count) return nothing;
    if (f->all) return f->all + (f->table[table].offset - f->all_at) + i * size;
    if (i - f->table[table].first >= f->table[table].held)
    {
        uint32_t left = f->table[table].count - i;
        f->table[table].first = i;
        f->table[table].held = left < fit ? left : fit;
        memset(f->table[table].data, 0, WINDOW);
        if (fseek(f->file, f->table[table].offset + i * size, SEEK_SET) ||
            fread(f->table[table].data, size, f->table[table].held, f->file) != f->table[table].held)
            memset(f->table[table].data, 0, WINDOW);
    }
    return f->table[table].data + (i - f->table[table].first) * size;
}

static bool chunks(font_t *f)
{
    uint8_t h[12];
    if (fseek(f->file, 0, SEEK_END)) return false;
    f->size = ftell(f->file);
    if (f->size < 64 || fseek(f->file, 0, SEEK_SET) || fread(h, 12, 1, f->file) != 1) return false;
    if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "sfbk", 4)) return false;
    for (long at = 12; at + 12 <= f->size;)
    {
        if (fseek(f->file, at, SEEK_SET) || fread(h, 12, 1, f->file) != 1) break;
        uint32_t size = le32(h + 4);
        long end = size > (uint32_t)(f->size - at - 8) ? f->size : at + 8 + (long)size;
        if (!memcmp(h, "LIST", 4) && (!memcmp(h + 8, "sdta", 4) || !memcmp(h + 8, "pdta", 4)))
            for (long p = at + 12; p + 8 <= end;)
            {
                if (fseek(f->file, p, SEEK_SET) || fread(h, 8, 1, f->file) != 1) break;
                uint32_t n = le32(h + 4), room = end - p - 8;
                if (n > room) n = room;
                if (!memcmp(h, "smpl", 4)) { f->samples = p + 8; f->sample_count = n / 2; }
                for (int t = 0; t < TABLES; t++)
                    if (!memcmp(h, table_name[t], 4)) { f->table[t].offset = p + 8; f->table[t].count = n / table_size[t]; }
                p += 8 + (long)n + (n & 1);
            }
        at = end + (size & 1);
    }
    for (int t = 0; t < TABLES; t++) if (t != PMOD && t != IMOD && f->table[t].count < 2) return false;
    return f->sample_count > 0;
}

// Going back and forth in a large file is slow: the way to a place leads along
// the list of its clusters from the start.
static void read_tables(font_t *f)
{
    uint32_t from = UINT32_MAX, to = 0;
    for (int t = 0; t < TABLES; t++)
    {
        uint32_t at = f->table[t].offset, end = at + f->table[t].count * table_size[t];
        if (!f->table[t].count) continue;
        if (at < from) from = at;
        if (end > to) to = end;
    }
    if (to <= from || to - from > WHOLE || !(f->all = malloc(to - from))) return;
    f->all_at = from;
    if (!fseek(f->file, from, SEEK_SET) && fread(f->all, to - from, 1, f->file) == 1) return;
    free(f->all);
    f->all = NULL;
}

static void zone_clear(zone_t *z)
{
    memset(z, 0, sizeof(*z));
    z->key_high = z->vel_high = 127;
    z->target = -1;
}

// Adds a zone's generators to z.
static void zone_read(font_t *f, bool preset, uint32_t bag, zone_t *z)
{
    const uint8_t *p = entry(f, preset ? PBAG : IBAG, bag);
    uint32_t gen = le16(p), mod = le16(p + 2);
    p = entry(f, preset ? PBAG : IBAG, bag + 1);
    uint32_t gen_end = le16(p), mod_end = le16(p + 2);
    z->target = -1;
    for (unsigned n = 0; gen < gen_end && n < 128; gen++, n++)
    {
        p = entry(f, preset ? PGEN : IGEN, gen);
        unsigned id = le16(p);
        if (id == 43) { z->key_low = p[2]; z->key_high = p[3]; }
        else if (id == 44) { z->vel_low = p[2]; z->vel_high = p[3]; }
        else if (id == (preset ? 41 : 53)) { z->target = le16(p + 2); break; }
        else if (id < GENERATORS) { z->value[id] = (int16_t)le16(p + 2); z->set |= 1ull << id; }
    }
    z->first_mod = mod;
    z->mods = mod < mod_end ? mod_end - mod : 0;
    if (z->mods > MODS) z->mods = MODS;
}

// The modulators every voice has. Those that belong to a channel are done
// there and only stand here to be recognized.
static const link_t standard[] = {
    {0x0502, 48, 960, 0, 0}, {0x0102, 8, -2400, 0, 0}, {0x000d, 6, 50, 0, 0}, {0x0081, 6, 50, 0, 0},
    {0x0587, 48, 960, 0, 0}, {0x058b, 48, 960, 0, 0}, {0x028a, 17, 1000, 0, 0}, {0x00db, 16, 200, 0, 0},
    {0x00dd, 15, 200, 0, 0}, {0x020e, 52, 12700, 0x0010, 0},
};
enum { STANDARD = sizeof(standard) / sizeof(standard[0]) };

// Adds the modulators of a zone to a list. Equal ones replace the earlier.
static unsigned links(font_t *f, bool preset, const zone_t *z, link_t *list, unsigned count)
{
    for (unsigned i = 0; i < z->mods; i++)
    {
        const uint8_t *p = entry(f, preset ? PMOD : IMOD, z->first_mod + i);
        link_t m = { le16(p), le16(p + 2), (int16_t)le16(p + 4), le16(p + 6), le16(p + 8) };
        // Version 2.01 has a second source for the velocity to filter link.
        if (m.source == 0x0102 && m.to == 8 && m.by == 0x0d02) m.by = 0;
        // Pitch wheel to the pitch of version 2.04.
        if (m.source == 0x020e && m.to == 59) m.to = 52;
        unsigned k = 0;
        while (k < count && (list[k].source != m.source || list[k].to != m.to || list[k].by != m.by || list[k].transform != m.transform)) k++;
        if (k == MODS) continue;
        list[k] = m;
        if (k == count) count++;
    }
    return count;
}

static int parameter_of(unsigned generator)
{
    static const uint8_t to[GENERATORS] = {
        [5] = P_LPITCH + 1, [6] = P_BPITCH + 1, [7] = P_MPITCH + 1, [8] = P_CUTOFF + 1, [9] = P_Q + 1, [10] = P_LCUTOFF + 1,
        [11] = P_MCUTOFF + 1, [13] = P_LVOLUME + 1, [15] = P_CHORUS + 1, [16] = P_REVERB + 1, [17] = P_PAN + 1,
        [21] = P_LDELAY + 1, [22] = P_LRATE + 1, [23] = P_BDELAY + 1, [24] = P_BRATE + 1,
        [25] = P_MDELAY + 1, [26] = P_MATTACK + 1, [27] = P_MHOLD + 1, [28] = P_MDECAY + 1, [29] = P_MSUSTAIN + 1, [30] = P_MRELEASE + 1,
        [31] = P_MKEYHOLD + 1, [32] = P_MKEYDECAY + 1,
        [33] = P_VDELAY + 1, [34] = P_VATTACK + 1, [35] = P_VHOLD + 1, [36] = P_VDECAY + 1, [37] = P_VSUSTAIN + 1, [38] = P_VRELEASE + 1,
        [39] = P_VKEYHOLD + 1, [40] = P_VKEYDECAY + 1, [48] = P_ATTENUATION + 1, [52] = P_TUNE + 1, [56] = P_SCALE + 1,
    };
    return generator < GENERATORS ? to[generator] - 1 : -1;
}

static inline int limited(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

// Values a sum of generators may take.
static int in_range(int p, int v)
{
    switch (p)
    {
    case P_CUTOFF: return limited(v, 1500, 13500);
    case P_Q: return limited(v, 0, 960);
    case P_ATTENUATION: return limited(v, -1440, 1440);     // The players add the velocity first
    case P_VSUSTAIN: return limited(v, 0, 1440);
    case P_MSUSTAIN: case P_REVERB: case P_CHORUS: return limited(v, 0, 1000);
    case P_PAN: return limited(v, -500, 500);
    case P_LRATE: case P_BRATE: return limited(v, -16000, 4500);
    case P_LPITCH: case P_BPITCH: case P_MPITCH: case P_LCUTOFF: case P_MCUTOFF: return limited(v, -12000, 12000);
    case P_LVOLUME: return limited(v, -960, 960);
    case P_VKEYHOLD: case P_VKEYDECAY: case P_MKEYHOLD: case P_MKEYDECAY: return limited(v, -1200, 1200);
    case P_VDELAY: case P_VATTACK: case P_VHOLD: case P_VDECAY: case P_VRELEASE:
    case P_MDELAY: case P_MATTACK: case P_MHOLD: case P_MDECAY: case P_MRELEASE:
    case P_LDELAY: case P_BDELAY: return limited(v, -12000, 8000);
    default: return limited(v, -32768, 32767);
    }
}

static int find_sample(work_t *w, const pcm_t *p)
{
    for (unsigned i = 0; i < w->pcms; i++)
        if (w->pcm[i].start == p->start && w->pcm[i].end == p->end && w->pcm[i].loop == p->loop && w->pcm[i].full == p->full &&
            w->pcm[i].rate == p->rate) return i;
    if (!(w->pcms & 31))
    {
        void *more = realloc(w->pcm, (w->pcms + 32) * sizeof(*w->pcm));
        if (!more) return -1;
        w->pcm = more;
    }
    w->pcm[w->pcms] = *p;
    return w->pcms++;
}

// One region from the zones on the work table. False: out of memory.
static bool region(bank_t *b, work_t *w, preset_t *preset, unsigned first_sample, unsigned links_all)
{
    font_t *f = &w->font;
    const zone_t *z = &w->local, *q = &w->preset;
    uint8_t head[46];
    memcpy(head, entry(f, SHDR, z->target), sizeof(head));
    if (le16(head + 44) & 0x8010) return true;          // In ROM, or compressed
    int64_t start = (int64_t)le32(head + 20) + z->value[0] + z->value[4] * 32768;
    int64_t end = (int64_t)le32(head + 24) + z->value[1] + z->value[12] * 32768;
    int64_t loop = (int64_t)le32(head + 28) + z->value[2] + z->value[45] * 32768;
    int64_t loop_end = (int64_t)le32(head + 32) + z->value[3] + z->value[50] * 32768;
    if (start < 0) start = 0;
    if (end > f->sample_count) end = f->sample_count;
    if (end - start < 8) return true;
    pcm_t p = { .start = start, .end = end - start, .rate = le32(head + 36) };
    if (p.rate < 400 || p.rate > 192000) p.rate = 44100;
    unsigned mode = z->value[54] & 3;
    bool looped = (mode & 1) && loop >= start && loop_end > loop && loop_end <= end;
    if (looped)
    {
        if (mode == 3 && end - loop_end > 64) p.full = end - start;
        p.end = loop_end - start;
        p.loop = loop_end - loop;
    }
    int s = find_sample(w, &p);
    region_t *r = s < 0 ? NULL : bank_region(b);
    if (!r) return false;
    preset->count++;
    r->sample = first_sample + s;
    r->key_low = z->key_low > q->key_low ? z->key_low : q->key_low;
    r->key_high = z->key_high < q->key_high ? z->key_high : q->key_high;
    r->vel_low = z->vel_low > q->vel_low ? z->vel_low : q->vel_low;
    r->vel_high = z->vel_high < q->vel_high ? z->vel_high : q->vel_high;
    r->mode = !looped ? 0 : p.full ? LOOP | UNTIL_RELEASE : LOOP;
    r->exclusive = z->value[57];
    if (z->set >> 46 & 1 && z->value[46] >= 0) r->key = z->value[46] & 127;
    if (z->set >> 47 & 1 && z->value[47] >= 0) r->velocity = z->value[47] & 127;
    for (unsigned g = 0; g < GENERATORS; g++)
    {
        int to = parameter_of(g);
        if (to < 0) continue;
        int v = (z->set >> g & 1 ? z->value[g] : r->p[to]) + q->value[g];
        r->p[to] = in_range(to, v);
    }
    unsigned root = head[40];
    if (z->set >> 58 & 1 && z->value[58] >= 0) root = z->value[58];
    r->p[P_ROOT] = root < 128 ? root : 60;
    r->p[P_TUNE] = limited(r->p[P_TUNE] + (int8_t)head[41] + (z->value[51] + q->value[51]) * 100, -12700, 12700);

    r->p[P_VELOCITY] = r->p[P_VELCUTOFF] = r->p[P_TOUCH] = r->p[P_WHEEL] = 0;
    r->first_mod = b->mods;
    for (unsigned i = 0; i < links_all; i++)
    {
        const link_t *m = w->link + i;
        if (i < STANDARD)
        {
            static const uint8_t to[4] = {P_VELOCITY, P_VELCUTOFF, P_TOUCH, P_WHEEL};
            if (i < 4) r->p[to[i]] = m->amount;
            continue;
        }
        int to = parameter_of(m->to);
        if (to < 0 || !m->amount || r->mods == 32) continue;
        modulator_t *n = bank_modulator(b);
        if (!n) return false;
        *n = (modulator_t){ m->source, m->by, m->amount, to, m->transform == 2 };
        r = b->region + b->regions - 1;
        r->mods++;
    }
    return true;
}

static bool instrument(bank_t *b, work_t *w, const want_t *want, preset_t *preset, unsigned first_sample)
{
    font_t *f = &w->font;
    unsigned at = w->preset.target;
    uint32_t bag = le16(entry(f, INST, at) + 20), end = le16(entry(f, INST, at + 1) + 20);
    if (at + 1 >= f->table[INST].count) return true;
    zone_clear(&w->global);
    for (uint32_t i = bag; i < end; i++)
    {
        w->local = w->global;
        zone_read(f, false, i, &w->local);
        if (w->local.target < 0)
        {
            if (i == bag) w->global = w->local;
            continue;
        }
        const zone_t *z = &w->local, *q = &w->preset;
        unsigned key_low = z->key_low > q->key_low ? z->key_low : q->key_low, key_high = z->key_high < q->key_high ? z->key_high : q->key_high;
        unsigned vel_low = z->vel_low > q->vel_low ? z->vel_low : q->vel_low, vel_high = z->vel_high < q->vel_high ? z->vel_high : q->vel_high;
        if (key_low > key_high || vel_low > 127 || vel_high > 127 || !want_region(want, key_low, key_high, vel_low, vel_high)) continue;
        if ((unsigned)z->target + 1 >= f->table[SHDR].count) continue;

        memcpy(w->link, standard, sizeof(standard));
        unsigned n = links(f, false, &w->global, w->link, STANDARD);
        n = links(f, false, &w->local, w->link, n);
        // The preset's own list, then its sum with the instrument's.
        unsigned k = links(f, true, &w->preset_global, w->base, 0);
        k = links(f, true, &w->preset, w->base, k);
        for (unsigned j = 0; j < k; j++)
        {
            const link_t *m = w->base + j;
            unsigned t = 0;
            while (t < n && (w->link[t].source != m->source || w->link[t].to != m->to || w->link[t].by != m->by || w->link[t].transform != m->transform)) t++;
            if (t < n) w->link[t].amount = limited(w->link[t].amount + m->amount, -32768, 32767);
            else if (n < MODS) w->link[n++] = *m;
        }
        if (!region(b, w, preset, first_sample, n)) return false;
    }
    return true;
}

// Record of a preset, or -1.
static int find_preset(font_t *f, unsigned bank, unsigned program)
{
    for (uint32_t i = 0; i + 1 < f->table[PHDR].count; i++)
    {
        const uint8_t *p = entry(f, PHDR, i);
        if (le16(p + 20) == program && le16(p + 22) == bank) return i;
    }
    return -1;
}

static bool from_file(void *from, uint32_t at, int16_t *out, unsigned n)
{
    font_t *f = from;
    uint32_t *next = &f->table[SHDR].first;             // The table is done with
    if (at != *next && fseek(f->file, f->samples + (long)at * 2, SEEK_SET)) return false;
    *next = UINT32_MAX;
    if (fread(out, 2, n, f->file) != n) return false;
    *next = at + n;
    return true;
}

typedef struct { font_t *font; uint32_t start; } from_t;
static bool from_sample(void *from, uint32_t at, int16_t *out, unsigned n)
{
    from_t *s = from;
    return from_file(s->font, s->start + at, out, n);
}

bool bank_soundfont(bank_t *b, const char *path, want_t *want, unsigned *wants)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    work_t *w = malloc(sizeof(*w));
    if (!w) { fclose(file); return false; }
    memset(w, 0, sizeof(*w));
    font_t *f = &w->font;
    f->file = file;
    setvbuf(file, NULL, _IOFBF, 8192);
    bool ok = chunks(f), found = false;
    if (ok) read_tables(f);
    unsigned first = b->samples;
    for (unsigned i = 0; ok && i < *wants;)
    {
        unsigned bank = want[i].bank, program = want[i].program;
        int at = -1;
        for (unsigned step = 0; at < 0 && bank_fallback(step, &bank, &program); step++) at = find_preset(f, bank, program);
        if (at < 0) { i++; continue; }
        // Two entries may lead to the same preset.
        want_t now = want[i];
        for (unsigned k = i + 1; k < *wants;)
        {
            unsigned other = want[k].bank, number = want[k].program;
            int same = -1;
            for (unsigned step = 0; same < 0 && bank_fallback(step, &other, &number); step++) same = find_preset(f, other, number);
            if (same != at) { k++; continue; }
            now.velocities |= want[k].velocities;
            for (int n = 0; n < 4; n++) now.keys[n] |= want[k].keys[n];
            want[k] = want[--*wants];
        }
        want[i] = want[--*wants];
        preset_t *preset = bank_preset(b, bank, program);
        if (!preset) { ok = false; break; }
        found = true;
        uint32_t bag = le16(entry(f, PHDR, at) + 24), end = le16(entry(f, PHDR, at + 1) + 24);
        zone_clear(&w->preset_global);
        for (uint32_t z = bag; ok && z < end; z++)
        {
            w->preset = w->preset_global;
            zone_read(f, true, z, &w->preset);
            if (w->preset.target < 0) { if (z == bag) w->preset_global = w->preset; }
            else ok = instrument(b, w, &now, preset, first);
            if (!decoder_continue()) ok = false;
        }
    }
    for (unsigned i = 0; ok && i < w->pcms; i++) ok = bank_sample(b) != NULL;
    if (ok)
    {
        free(f->all);
        f->all = NULL;
        bank_fit(w->pcm, w->pcms, b->bytes < BUDGET ? BUDGET - b->bytes : 0);
        f->table[SHDR].first = UINT32_MAX;
        // In the order of the file: a step back is slow on a card.
        for (int64_t before = -1; decoder_continue();)
        {
            int64_t next = INT64_MAX;
            for (unsigned i = 0; i < w->pcms; i++)
            {
                int64_t at = (int64_t)w->pcm[i].start << 16 | i;
                if (at > before && at < next) next = at;
            }
            if (next == INT64_MAX) break;
            before = next;
            unsigned i = next & 0xffff;
            from_t from = { f, w->pcm[i].start };
            bank_load(b, b->sample + first + i, w->pcm + i, from_sample, &from);
        }
    }
    // Regions without a sample would point outside of the list.
    while (b->samples < first + w->pcms) if (!bank_sample(b)) { b->regions = 0; b->presets = 0; found = false; break; }
    fclose(file);
    free(f->all);
    free(w->pcm);
    free(w);
    return found;
}
