// The instruments of a song in memory, and the built-in bank.
#include <stdlib.h>
#include <string.h>
#include "msynth.h"
#include "tags.h"

// --- Lists ---------------------------------------------------------------------

// Room for one more entry. Lists grow by 32.
static bool grow(void *list, unsigned count, size_t size)
{
    void **p = list;
    if (count & 31) return true;
    void *more = realloc(*p, (count + 32) * size);
    if (!more) return false;
    *p = more;
    return true;
}

preset_t *bank_preset(bank_t *b, unsigned bank, unsigned program)
{
    if (!grow(&b->preset, b->presets, sizeof(*b->preset))) return NULL;
    preset_t *p = b->preset + b->presets++;
    *p = (preset_t){ .bank = bank, .program = program, .first = b->regions };
    return p;
}

region_t *bank_region(bank_t *b)
{
    if (b->regions == 0xffff || !grow(&b->region, b->regions, sizeof(*b->region))) return NULL;
    region_t *r = b->region + b->regions++;
    memset(r, 0, sizeof(*r));
    r->key_high = r->vel_high = 127;
    r->key = r->velocity = 0xff;
    memcpy(r->p, midi_defaults, sizeof(r->p));
    return r;
}

modulator_t *bank_modulator(bank_t *b)
{
    if (b->mods == 0xffff || !grow(&b->mod, b->mods, sizeof(*b->mod))) return NULL;
    return b->mod + b->mods++;
}

sample_t *bank_sample(bank_t *b)
{
    if (b->samples == 0xffff || !grow(&b->sample, b->samples, sizeof(*b->sample))) return NULL;
    sample_t *s = b->sample + b->samples++;
    memset(s, 0, sizeof(*s));
    return s;
}

void bank_free(bank_t *b)
{
    for (unsigned i = 0; i < b->blocks; i++) free(b->block[i]);
    free(b->block);
    free(b->preset);
    free(b->region);
    free(b->mod);
    free(b->sample);
    memset(b, 0, sizeof(*b));
}

bool bank_fallback(unsigned step, unsigned *bank, unsigned *program)
{
    if (!step) return true;
    if (*bank == 128)
    {
        // Kits come in groups of eight, only some groups have variations.
        if (step == 1) { *program &= ~7u; return true; }
        *program = 0;
        return step == 2;
    }
    *bank = 0;
    return step == 1;
}

const preset_t *bank_pick(const bank_t *b, unsigned bank, unsigned program)
{
    for (unsigned step = 0; bank_fallback(step, &bank, &program); step++)
        for (unsigned i = 0; i < b->presets; i++)
            if (b->preset[i].bank == bank && b->preset[i].program == program) return b->preset + i;
    return NULL;
}

bool want_change(want_t *want, unsigned *wants, unsigned i, unsigned bank, unsigned program)
{
    for (unsigned k = 0; k < i; k++)
    {
        if (want[k].bank != bank || want[k].program != program) continue;
        want[k].velocities |= want[i].velocities;
        for (int n = 0; n < 4; n++) want[k].keys[n] |= want[i].keys[n];
        want[i] = want[--*wants];
        return false;
    }
    want[i].bank = bank;
    want[i].program = program;
    return true;
}

// --- Sample data -----------------------------------------------------------------

enum { SETTLE = 12, UNROLL = 256 };

typedef struct { uint32_t start, loop, count, length; } shape_t;

// Where a loop ends up. The loop becomes a whole number of samples, and starts
// where the filters only see periodic input.
static void shape_of(const pcm_t *p, shape_t *s)
{
    if (!p->loop)
    {
        s->start = s->loop = 0;
        s->length = ((p->full ? p->full : p->end) >> p->halvings) + 1;
        s->count = s->length + GUARD;
        return;
    }
    uint32_t half = p->halvings ? 1u << (p->halvings - 1) : 0;
    uint32_t loop = (p->loop + half) >> p->halvings;
    s->loop = loop ? loop : 1;
    s->start = (uint32_t)((uint64_t)(p->end - p->loop) * s->loop / p->loop) + (p->full ? 0 : SETTLE);
    uint32_t times = p->full || s->loop >= UNROLL ? 1 : (UNROLL + s->loop - 1) / s->loop;
    s->length = s->start + s->loop * times;
    if (p->full) s->count = (uint32_t)((uint64_t)p->full * s->loop / p->loop) + GUARD;
    else s->count = s->length + GUARD;
}

uint32_t bank_size(const pcm_t *p)
{
    shape_t s;
    shape_of(p, &s);
    return (LEAD + s.count) * 2;
}

// The end is put to a time if that saves something worth it. What had a loop
// gets one there.
static bool shorten(pcm_t *p, uint32_t end)
{
    if (end < 256) end = 256;
    if (p->end < end + end / 8 + 1024) return false;
    p->end = end;
    if (p->loop > end / 5 * 2) p->loop = end / 5 * 2;
    p->full = 0;
    p->cut = true;
    return true;
}

void bank_fit(pcm_t *p, unsigned count, uint32_t bytes)
{
    // Lowest rate in Hz to halve, or the time in ms to keep. The mildest first.
    static const struct { uint16_t rate, time; } step[] = {
        {30000, 0}, {0, 5000}, {0, 3000}, {15000, 0}, {0, 1500}, {7500, 0}, {0, 700}, {0, 300}, {0, 100}, {0, 20}};
    uint64_t total = 0;
    for (unsigned i = 0; i < count; i++) total += p[i].size = bank_size(p + i);
    for (unsigned k = 0; total > bytes && k < sizeof(step) / sizeof(*step); k++)
    {
        // The largest first.
        for (uint32_t below = UINT32_MAX; total > bytes;)
        {
            uint32_t size = 0;
            for (unsigned i = 0; i < count; i++) if (p[i].size < below && p[i].size > size) size = p[i].size;
            if (size < 512) break;
            below = size;
            for (unsigned i = 0; i < count && total > bytes; i++)
            {
                if (p[i].size != size) continue;
                if (step[k].time) { if (!shorten(p + i, (uint64_t)p[i].rate * step[k].time / 1000)) continue; }
                else if (p[i].halvings == 3 || p[i].rate >> p[i].halvings < step[k].rate) continue;
                else p[i].halvings++;
                p[i].size = bank_size(p + i);
                total += (int64_t)p[i].size - size;
            }
        }
    }
}

// Works in pieces: samples in, and what a filter still needs of the last ones.
enum { PIECE = 512, HALVES = 11 };
typedef struct {
    struct { int16_t x[PIECE + 2 * HALVES + 2]; unsigned have; } stage[3];
    int16_t x[PIECE + 16];      // For the interpolator
    unsigned have;
    uint64_t at, step;          // Q32
} shrink_t;

static inline int16_t clip(int32_t v) { return v == (int16_t)v ? v : v >> 31 ^ 32767; }

// Takes n more samples at stage h, returns how many there are at half the rate.
// Before another halving a short filter will do: what it lets through above
// the band is out of the way of what stays.
static unsigned halve(shrink_t *k, int h, const int16_t *in, unsigned n, int16_t *out, bool last)
{
    int16_t *x = k->stage[h].x, *p = x + HALVES;
    unsigned have = k->stage[h].have, made = 0;
    memcpy(x + have, in, n * 2);
    have += n;
    const int c0 = midi_half[0], c1 = midi_half[1], c2 = midi_half[2], c3 = midi_half[3], c4 = midi_half[4], c5 = midi_half[5];
    if (!last)
    {
        int a = p[-5], b = p[-3], c = p[-1], d = p[1], e = p[3];
        for (; (unsigned)(p - x) + HALVES < have; p += 2)
        {
            int f = p[5], sum = (p[0] << 8) + (c + d) * 150 + (a + f) * 3 - (b + e) * 25;
            out[made++] = clip((sum + 256) >> 9);
            a = b; b = c; c = d; d = e; e = f;
        }
    }
    else for (; (unsigned)(p - x) + HALVES < have; p += 2)
    {
        int32_t sum = (p[0] << 15) + (1 << 15);
        sum += (p[-1] + p[1]) * c0;
        sum += (p[-3] + p[3]) * c1;
        sum += (p[-5] + p[5]) * c2;
        sum += (p[-7] + p[7]) * c3;
        sum += (p[-9] + p[9]) * c4;
        sum += (p[-11] + p[11]) * c5;
        out[made++] = clip(sum >> 16);
    }
    k->stage[h].have = have - 2 * made;
    memmove(x, x + 2 * made, k->stage[h].have * 2);
    return made;
}

// Changes the rate a little, so that the loop is a whole number of samples.
static unsigned adjust(shrink_t *k, const int16_t *in, unsigned n, int16_t *out, unsigned room)
{
    int16_t *x = k->x;
    if (k->step == 1ull << 32 && !k->have) { n = n < room ? n : room; memcpy(out, in, n * 2); return n; }
    memcpy(x + k->have, in, n * 2);
    k->have += n;
    unsigned made = 0;
    uint32_t base;
    for (; (base = k->at >> 32) + 7 < k->have && made < room; k->at += k->step)
    {
        const int16_t *p = x + base;
        uint32_t phase = k->at;
        if (!phase) { out[made++] = p[3]; continue; }
        unsigned g = (phase - (phase >> 4)) >> 25;
        const uint32_t *l = midi_tap8 + 2 * g, *r = midi_tap8 + 2 * (119 - g);
        int32_t v = p[0] * (int16_t)l[0] + p[1] * (int16_t)(l[0] >> 16) + p[2] * (int16_t)l[1] + p[3] * (int16_t)(l[1] >> 16) +
                    p[4] * (int16_t)(r[1] >> 16) + p[5] * (int16_t)r[1] + p[6] * (int16_t)(r[0] >> 16) + p[7] * (int16_t)r[0];
        out[made++] = clip((v + 2048) >> 12);
    }
    if (base > k->have) base = k->have;
    k->have -= base;
    memmove(x, x + base, k->have * 2);
    k->at -= (uint64_t)base << 32;
    return made;
}

// The new end of a sample: a loop runs over into what comes before it, the
// others fade out.
static void mend(int16_t *data, const shape_t *f)
{
    uint32_t loop = f->length - f->start, n = !f->loop ? f->length / 4 : loop < f->start ? loop : f->start;
    int16_t *x = data + f->length - n;
    const int16_t *y = x - loop;
    uint32_t step = n ? (1u << 31) / n : 0, at = step;
    for (uint32_t i = 0; i < n; i++, at += step)
    {
        int32_t part = at >> 16;
        x[i] = (x[i] * (32768 - part) + (f->loop ? y[i] * part : 0)) >> 15;
    }
    for (int i = 0; i < GUARD; i++) data[f->length + i] = f->loop ? data[f->start + i] : 0;
}

bool bank_load(bank_t *b, sample_t *s, const pcm_t *p, pcm_read_t *read, void *from)
{
    shape_t f;
    shape_of(p, &f);
    if (!p->end || !grow(&b->block, b->blocks, sizeof(*b->block))) return false;
    int16_t *data = malloc((LEAD + f.count) * 2);
    if (!data) return false;
    memset(data, 0, LEAD * 2);
    b->block[b->blocks++] = data;
    b->bytes += (LEAD + f.count) * 2;
    data += LEAD;
    struct { shrink_t k; int16_t in[PIECE]; } *w = NULL;
    if (p->halvings)
    {
        w = calloc(1, sizeof(*w));
        if (!w) return false;
        // Silence before the first sample, as much as the filters look back.
        for (int h = 0; h < 3; h++) w->k.stage[h].have = HALVES;
        w->k.step = f.loop ? ((uint64_t)p->loop << (32 - p->halvings)) / f.loop : 1ull << 32;
        if (w->k.step != 1ull << 32) w->k.have = 3;
    }
    uint32_t at = 0, out = 0, last = p->full ? p->full : p->cut && p->loop ? UINT32_MAX : p->end;
    bool ok = true;
    for (unsigned turn = 1; ok && out < f.count; turn++)
    {
        // Straight to its place if the rate stays.
        int16_t *in = w ? w->in : data + out;
        uint32_t n = PIECE, room = f.count - out;
        if (!w && n > room) n = room;
        if (at < last)
        {
            if (n > last - at) n = last - at;
            ok = read(from, at, in, n);
        }
        else if (p->loop && !p->full)
        {
            uint32_t into = (at - last) % p->loop;
            if (n > p->loop - into) n = p->loop - into;
            ok = read(from, last - p->loop + into, in, n);
        }
        else memset(in, 0, n * 2);
        at += n;
        if (!ok) break;
        if (w)
        {
            for (int h = 0; h < p->halvings; h++) n = halve(&w->k, h, in, n, in, h == p->halvings - 1);
            n = adjust(&w->k, in, n, data + out, room);
        }
        out += n;
        if (!(turn & 3) && !decoder_continue()) ok = false;
    }
    free(w);
    if (!ok) memset(data + out, 0, (f.count - out) * 2);
    if (p->cut) mend(data, &f);
    s->data = data;
    s->end = f.length;
    s->loop = f.loop ? f.length - f.start : 0;
    s->full = p->full ? f.count - GUARD : 0;
    s->rate = (int32_t)midi_log2(p->rate) - (int32_t)midi_log2(SYNTH_RATE);
    if (f.loop) s->rate -= (int32_t)midi_log2(p->loop) - (int32_t)midi_log2(f.loop);
    else s->rate -= p->halvings * 65536;
    return true;
}

// --- The built-in bank -------------------------------------------------------------

// tools/gen_bank.py describes the format.
extern const uint8_t midi_bank[], midi_bank_end[];
enum { CODED = 32 };            // Samples of an ADPCM block of 17 bytes

typedef struct {
    int16_t *data;
    uint32_t room;
} buffer_t;

static void unpack(const uint8_t *p, int16_t *out, uint32_t count)
{
    const uint8_t *weights = p;
    p += 32;
    int32_t one = 0, two = 0;
    for (uint32_t i = 0; i < count; i += CODED)
    {
        unsigned head = *p++, shift = head & 15;
        const uint8_t *w = weights + (head >> 4 & 7) * 4;
        int32_t a = (int16_t)le16(w), c = (int16_t)le16(w + 2);
        unsigned n = count - i < CODED ? count - i : CODED;
        for (unsigned k = 0; k < n; k++)
        {
            int32_t code = (int32_t)((uint32_t)p[k >> 1] << (k & 1 ? 24 : 28)) >> 28;
            int32_t v = (code << shift) + ((one * a + two * c + 1024) >> 11);
            if (v != (int16_t)v) v = v >> 31 ^ 32767;
            two = one;
            *out++ = one = v;
        }
        p += CODED / 2;
    }
}

static bool from_buffer(void *from, uint32_t at, int16_t *out, unsigned n)
{
    memcpy(out, ((buffer_t *)from)->data + at, n * 2);
    return true;
}

static const uint8_t *built_in(unsigned bank, unsigned program)
{
    const uint8_t *p = midi_bank + 16;
    for (unsigned n = le16(midi_bank + 4); n; n--, p += 8) if (p[0] == bank && p[1] == program) return p;
    return NULL;
}

bool bank_built_in(bank_t *b, want_t *want, unsigned wants)
{
    unsigned total = le16(midi_bank + 6), used = 0;
    uint16_t *index = malloc(total * sizeof(*index));   // Of a sample of the file in the bank
    if (!index) return false;
    memset(index, 0xff, total * sizeof(*index));
    bool ok = true;
    unsigned first = b->samples;
    for (unsigned i = 0; i < wants && ok;)
    {
        unsigned bank = want[i].bank, program = want[i].program;
        const uint8_t *p = NULL;
        for (unsigned step = 0; !p && bank_fallback(step, &bank, &program); step++) p = built_in(bank, program);
        if (!p) { i++; continue; }
        if (!want_change(want, &wants, i, bank, program)) { i = 0; continue; }
        i++;
    }
    for (unsigned i = 0; i < wants && ok; i++)
    {
        const uint8_t *p = built_in(want[i].bank, want[i].program);
        if (!p) continue;
        preset_t *preset = bank_preset(b, want[i].bank, want[i].program);
        if (!preset) { ok = false; break; }
        const uint8_t *q = midi_bank + (le32(p + 4) & 0xffffff);
        int gain = (int8_t)p[7];                // Half dB
        for (unsigned n = le16(p + 2); n; n--)
        {
            const uint8_t *values = q + 9;
            unsigned count = q[8];
            if (want_region(want + i, q[0], q[1], q[2], q[3]))
            {
                region_t *r = bank_region(b);
                if (!r) { ok = false; break; }
                preset->count++;
                r->key_low = q[0];
                r->key_high = q[1];
                r->vel_low = q[2];
                r->vel_high = q[3];
                r->mode = q[4];
                r->exclusive = q[5];
                r->p[P_VELCUTOFF] = 0;
                for (unsigned k = 0; k < count; k++) if (values[3*k] < PARAMS) r->p[values[3*k]] = (int16_t)le16(values + 3 * k + 1);
                r->p[P_ATTENUATION] -= gain * 25 / 2;
                unsigned s = le16(q + 6);
                if (index[s] == 0xffff)
                {
                    if (!bank_sample(b)) { ok = false; break; }
                    index[s] = b->samples - 1;
                    used++;
                }
                r->sample = index[s];
            }
            q = values + 3 * count;
        }
    }
    pcm_t *list = malloc((used + 1) * sizeof(*list));
    if (!list) ok = false;
    else
    {
        memset(list, 0, (used + 1) * sizeof(*list));
        const uint8_t *table = midi_bank + le32(midi_bank + 12);
        uint32_t largest = 0;
        for (unsigned s = 0; s < total; s++)
        {
            if (index[s] == 0xffff) continue;
            const uint8_t *p = table + 16 * s;
            pcm_t *l = list + index[s] - first;
            *l = (pcm_t){ .start = le32(p), .end = le32(p + 4), .loop = le32(p + 8), .rate = le32(p + 12) };
            if (l->end > largest) largest = l->end;
        }
        bank_fit(list, used, b->bytes < BUDGET ? BUDGET - b->bytes : 0);
        buffer_t buffer = { .data = malloc(largest * 2 + 2) };
        if (!buffer.data) ok = false;
        for (unsigned i = 0; i < used && buffer.data; i++)
        {
            unpack(midi_bank + list[i].start, buffer.data, list[i].end);
            bank_load(b, b->sample + first + i, list + i, from_buffer, &buffer);
            decoder_continue();
        }
        free(buffer.data);
        free(list);
    }
    free(index);
    return ok;
}
