// Sound chips that VGM files do not have: Konami VRC6 and Namco 163 for the
// NES, the ADPCM unit of the PC Engine CD, the beeper of the ZX Spectrum.
// Written from hardware documentation.
#include <string.h>
#include "machine.h"

// --- VRC6 --------------------------------------------------------------------------------

typedef struct {
    uint32_t unit, next[3];         // Time of 16 clocks
    uint8_t reg[12], high[2], at;   // at: additions of the saw, 0..6
    int32_t scale;                  // One level of the 6-bit DAC, 8 fraction bits
    voice_t v[3];
} vrc6_t;

static void vrc6_init(void *state, const setup_t *u)
{
    vrc6_t *s = state;
    s->unit = chip_time(u, 16);
    s->scale = chip_level(u, 65536) * 256 / 15;
}

static uint32_t vrc6_step(const vrc6_t *s, int c)
{
    unsigned period = s->reg[c * 4 + 1] | (s->reg[c * 4 + 2] & 15) << 8, control = s->reg[3];
    period >>= control & 4 ? 8 : control & 2 ? 4 : 0;
    return (period + 1) * s->unit >> 4;
}

static void vrc6_put(vrc6_t *s, mix_t *m, uint32_t t, int c)
{
    const uint8_t *r = s->reg + c * 4;
    int level = 0;
    if (r[2] & 128)
    {
        if (c == 2) level = ((r[0] & 63) * s->at & 255) >> 3;
        else if (r[0] & 128) level = r[0] & 15;
        else if (vrc6_step(s, c) < 1 << (STEP_TIME - 4)) level = (r[0] & 15) * ((r[0] >> 4 & 7) + 1) >> 4;
        else level = s->high[c] ? r[0] & 15 : 0;
    }
    chip_set(m, &s->v[c], t, level * s->scale >> 8);
}

static void vrc6_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    vrc6_t *s = state;
    if (s->reg[3] & 1) return;
    for (int c = 0; c < 3; c++)
    {
        const uint8_t *r = s->reg + c * 4;
        uint32_t step = vrc6_step(s, c), t = from + s->next[c];
        if (!(r[2] & 128)) continue;
        if (c == 2)
        {
            // Two clocks of the divider for each addition.
            step *= 2;
            if (!m) { s->at = (s->at + chip_pass(&s->next[2], step, to - from)) % 7; continue; }
            if (step < 1 << (STEP_TIME - 3)) continue;
            for (; t < to; t += step)
            {
                s->at = s->at == 6 ? 0 : s->at + 1;
                vrc6_put(s, m, t, 2);
            }
            s->next[2] = t - to;
            continue;
        }
        if (r[0] & 128 || step < 1 << (STEP_TIME - 4)) continue;
        // On for some of the 16 steps.
        uint32_t on = ((r[0] >> 4 & 7) + 1) * step, off = 16 * step - on;
        if (!m)
        {
            uint32_t pass = (to - from) % (16 * step);
            while (s->next[c] < pass) s->high[c] ^= 1, s->next[c] += s->high[c] ? on : off;
            s->next[c] -= pass;
            continue;
        }
        while (t < to)
        {
            s->high[c] ^= 1;
            vrc6_put(s, m, t, c);
            t += s->high[c] ? on : off;
        }
        s->next[c] = t - to;
    }
}

static void vrc6_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    vrc6_t *s = state;
    if (reg >= 12) return;
    int c = reg >> 2;
    uint32_t before = c < 2 ? vrc6_step(s, c) : 0;
    s->reg[reg] = data;
    if ((reg & 3) == 2 && !(data & 128))
    {
        if (c == 2) s->at = 0;
        else s->high[c] = 0, s->next[c] = 0;
    }
    // The part of a long pulse that is left follows its new pitch.
    uint32_t after = c < 2 ? vrc6_step(s, c) : 0;
    if (after != before && before) s->next[c] = (uint64_t)s->next[c] * after / before;
    vrc6_put(s, m, t, c);
}

static unsigned vrc6_levels(const void *state, uint8_t *out)
{
    const vrc6_t *s = state;
    for (int c = 0; c < 3; c++)
    {
        const uint8_t *r = s->reg + c * 4;
        unsigned v = c < 2 ? (r[0] & 15) * 2 : (r[0] & 63) * 6 >> 3;
        out[c] = r[2] & 128 && !(s->reg[3] & 1) ? decoder_level(v > 31 ? 31 : v, 5) : 0;
    }
    return 3;
}

const chip_ops_t vrc6_ops = {.size = sizeof(vrc6_t), .init = vrc6_init, .write = vrc6_write, .run = vrc6_run,
    .levels = vrc6_levels};

// --- Namco 163 ------------------------------------------------------------------------------

typedef struct {
    uint32_t unit;                  // Time of 16 clocks
    uint8_t ram[128], address, stale;       // stale: channels with new registers
    struct { uint32_t next, step, phase; uint8_t stride; voice_t v; } ch[8];
    int32_t scale;
} n163_t;

static void n163_init(void *state, const setup_t *u)
{
    n163_t *s = state;
    s->unit = chip_time(u, 16);
    s->scale = chip_level(u, 65536);
    s->stale = 255;
}

static int n163_first(const n163_t *s) { return 7 - (s->ram[0x7f] >> 4 & 7); }

static void n163_put(n163_t *s, mix_t *m, uint32_t t, int c)
{
    const uint8_t *r = s->ram + 64 + c * 8;
    int sum = 0, vol = r[7] & 15, first = n163_first(s);
    if (c >= first && vol)
    {
        unsigned at = r[6] + (s->ch[c].phase >> 16), stride = s->ch[c].stride;
        for (unsigned i = at; i < at + stride; i++) sum += s->ram[i >> 1 & 127] >> (i & 1 ? 4 : 0) & 15;
        sum = (sum * 2 >> (31 - __builtin_clz(stride))) - 16;
        // The channels take turns, so each one has a part of the full level.
        sum = sum * vol * (s->scale / (8 - first)) / 450;
    }
    chip_set(m, &s->ch[c].v, t, sum);
}

static void n163_pitch(n163_t *s, int c)
{
    const uint8_t *r = s->ram + 64 + c * 8;
    uint32_t speed = r[0] | r[2] << 8 | (r[4] & 3) << 16, length = 256 - (r[4] & 0xfc);
    uint64_t step = speed ? (65536ull * 15 * (8 - n163_first(s)) * s->unit >> 4) / speed : 0;
    unsigned stride = 1;
    while (step && step < 1 << (STEP_TIME - 1) && !(length % (stride * 2))) step *= 2, stride *= 2;
    if (step < 1 << (STEP_TIME - 2) || step >> 31) step = 0;
    uint32_t old = s->ch[c].step;
    if (step && old && step != old) s->ch[c].next = (uint64_t)s->ch[c].next * step / old;
    if (s->ch[c].next > step) s->ch[c].next = step;
    s->ch[c].step = step;
    s->ch[c].stride = stride;
    s->stale &= ~(1 << c);
}

static void n163_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    n163_t *s = state;
    for (int c = n163_first(s); c < 8; c++)
    {
        const uint8_t *r = s->ram + 64 + c * 8;
        if (s->stale >> c & 1) n163_pitch(s, c);
        uint32_t step = s->ch[c].step, t = from + s->ch[c].next;
        uint32_t length = (256 - (r[4] & 0xfc)) << 16, stride = s->ch[c].stride << 16;
        if (!step || !(r[7] & 15)) continue;
        if (!m)
        {
            s->ch[c].phase = (s->ch[c].phase + (uint64_t)chip_pass(&s->ch[c].next, step, to - from) * stride) % length;
            continue;
        }
        for (; t < to; t += step)
        {
            s->ch[c].phase += stride;
            if (s->ch[c].phase >= length) s->ch[c].phase %= length;
            n163_put(s, m, t, c);
        }
        s->ch[c].next = t - to;
    }
}

static void n163_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    n163_t *s = state;
    if (port) { s->address = data; return; }
    unsigned at = s->address & 127;
    if (s->address & 128) s->address = 128 | ((at + 1) & 127);
    if (s->ram[at] == data && (at < 64 || !(at & 1) || (at & 7) == 7)) return;
    s->ram[at] = data;
    if (at < 64) return;
    int c = (at - 64) >> 3;
    if (at == 0x7f)
    {
        s->stale = 255;
        for (int i = 0; i < 8; i++) n163_put(s, m, t, i);
        return;
    }
    if ((at & 7) == 7) { n163_put(s, m, t, c); return; }
    if ((at & 7) == 6) return;
    if (at & 1)
    {
        unsigned shift = (at & 7) >> 1 << 3;
        s->ch[c].phase = (s->ch[c].phase & ~(255u << shift)) | data << shift;
        return;
    }
    s->stale |= 1 << c;
}

unsigned n163_read(void *state)
{
    n163_t *s = state;
    unsigned at = s->address & 127, v = s->ram[at];
    if (at >= 64 && at & 1 && (at & 7) != 7) v = s->ch[(at - 64) >> 3].phase >> ((at & 7) >> 1 << 3) & 255;
    if (s->address & 128) s->address = 128 | ((at + 1) & 127);
    return v;
}

static unsigned n163_levels(const void *state, uint8_t *out)
{
    const n163_t *s = state;
    int first = n163_first(s), n = 8 - first;
    for (int c = 0; c < n; c++) out[c] = s->ch[first + c].step ? decoder_level(s->ram[64 + (first + c) * 8 + 7] & 15, 4) : 0;
    return n;
}

const chip_ops_t n163_ops = {.size = sizeof(n163_t), .init = n163_init, .write = n163_write, .run = n163_run,
    .levels = n163_levels};

// --- Beeper ------------------------------------------------------------------------------------

typedef struct { int16_t level; voice_t v; } beeper_t;

static void beeper_init(void *state, const setup_t *u) { ((beeper_t *)state)->level = chip_level(u, 65536); }

static void beeper_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    beeper_t *s = state;
    chip_set(m, &s->v, t, data ? s->level : 0);
}

static void beeper_run(void *state, mix_t *m, uint32_t from, uint32_t to) { (void)state, (void)m, (void)from, (void)to; }

const chip_ops_t beeper_ops = {.size = sizeof(beeper_t), .init = beeper_init, .write = beeper_write, .run = beeper_run};

// --- ADPCM of the PC Engine CD -------------------------------------------------------------------
// As far as Hes_Apu_Adpcm of Game_Music_Emu knows it: registers 8 to 15, 64 KB
// of memory.

typedef struct {
    const rom_t *rom;
    uint32_t step, next, unit, ms, past;    // unit: time of 1000 clocks, ms: of a millisecond
    uint16_t at, write, read, play;
    uint32_t length, left;
    int16_t fade, count;            // In ms, below 0 the volume rises
    uint8_t port[16], volume;
    bool playing, half;
    int32_t scale;
    oki_t a;
    voice_t v;
} msm_t;

static void msm_init(void *state, const setup_t *u)
{
    msm_t *s = state;
    s->rom = u->rom;
    s->unit = chip_time(u, 1000);
    s->ms = (u->rate << STEP_TIME) / 1000;
    s->volume = 255;
    s->scale = chip_level(u, 65536);
}

static void msm_put(msm_t *s, mix_t *m, uint32_t t)
{
    chip_set(m, &s->v, t, (s->a.value * s->volume >> 8) * s->scale >> 10);
}

static void msm_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    msm_t *s = state;
    if (s->count)
    {
        for (s->past += to - from; s->past >= s->ms && s->count; s->past -= s->ms)
        {
            s->count += s->count < 0 ? 1 : -1;
            s->volume = s->count < 0 || s->fade < 0 ? 255 - 255 * s->count / s->fade : 255 * s->count / s->fade;
        }
        if (!s->count) s->past = 0;
    }
    if (!s->playing || !s->step) return;
    uint32_t t = from + s->next;
    for (; t < to && s->playing; t += s->step)
    {
        oki_next(&s->a, s->rom->ram[s->play] >> (s->half ? 0 : 4) & 15);
        s->half = !s->half;
        if (!s->half) s->play++, s->playing = --s->left;
        msm_put(s, m, t);
    }
    s->next = t > to ? t - to : 0;
}

static void msm_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    msm_t *s = state;
    reg &= 15;
    s->port[reg] = data;
    switch (reg)
    {
    case 8: s->at = (s->at & 0xff00) | data; break;
    case 9: s->at = (s->at & 0xff) | data << 8; break;
    case 10: s->rom->ram[s->write++] = data, s->left++; break;
    case 13:
        if (data & 128) s->at = s->write = s->read = s->step = s->length = 0, s->volume = 255;
        if ((data & 3) == 3) s->write = s->at;
        if (data & 8) s->read = s->at ? s->at - 1 : 0;
        if (data & 16) s->length = s->at;
        s->playing = data & 64;
        if (!s->playing) break;
        s->play = s->read;
        s->left = s->length + 1;
        s->half = false;
        s->a.value = 0;
        break;
    case 14: s->step = (uint64_t)(7159091 * (16 - (data & 15)) / 32000) * s->unit / 1000; break;
    case 15:
        data &= 15;
        if (data == 0 || data == 8 || data == 12) s->fade = -100;
        else if (data == 10) s->fade = 5000;
        else if (data == 14) s->fade = 1500;
        else break;
        s->count = s->fade;
        break;
    }
}

unsigned msm5205_read(void *state, unsigned reg)
{
    msm_t *s = state;
    switch (reg & 15)
    {
    case 10: return s->rom->ram[s->read++];
    case 11: return s->port[11] & ~1;
    case 12: return (s->port[12] & ~9) | (s->playing ? 8 : 1);
    case 13: return s->port[13];
    }
    return 255;
}

static unsigned msm_levels(const void *state, uint8_t *out)
{
    const msm_t *s = state;
    out[0] = s->playing ? decoder_level(s->volume, 8) : 0;
    return 1;
}

const chip_ops_t msm5205_ops = {.size = sizeof(msm_t), .init = msm_init, .write = msm_write, .run = msm_run,
    .levels = msm_levels};
