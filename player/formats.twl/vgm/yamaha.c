// The FM chips as units of the player, with the ADPCM-B voice that three of
// them have, and the DAC of the YM2612.
#include <string.h>
#include "chips.h"
#include "fm.h"

// One voice of 4-bit samples at any pitch.
typedef struct {
    const rom_t *rom;
    uint8_t reg[18], on, behind, high, repeats;     // high: the memory is addressed in 256 bytes
    uint32_t at, pos, loops;                        // In nibbles from the start, 16 fraction bits
    int32_t value, last, step;
} deltat_t;

typedef struct {
    uint8_t kind, side;
    int8_t deltat;                                  // Shift of the ADPCM voice, -1 without one
    uint8_t mute;
    deltat_t b;
    uint32_t fm[];
} unit_t;

static unsigned deltat_shift(const deltat_t *b)
{
    return b->high ? 8 : b->reg[1] & 3 ? 5 : 2;
}

static uint32_t deltat_start(const deltat_t *b)
{
    return (uint32_t)(b->reg[2] | b->reg[3] << 8) << deltat_shift(b);
}

static uint32_t deltat_length(const deltat_t *b)    // In nibbles
{
    uint32_t end = ((uint32_t)(b->reg[4] | b->reg[5] << 8) + 1) << deltat_shift(b), start = deltat_start(b);
    return end > start ? (end - start) * 2 : 2;
}

static void deltat_reset(deltat_t *b)
{
    b->at = 0;
    b->value = b->last = 0;
    b->step = 127;
}

static void deltat_write(deltat_t *b, unsigned reg, unsigned data)
{
    if (reg >= sizeof(b->reg)) return;
    b->reg[reg] = data;
    if (reg == 0)
    {
        if (data & 1) b->on = 0;
        if ((data & 0xa0) == 0xa0) deltat_reset(b), b->pos = 0, b->on = 1, b->behind = 0;
        else if (!(data & 128)) b->on = 0;
        if ((data & 0x60) == 0x60) b->at = 0;
    }
    else if (reg == 8 && (b->reg[0] & 0xe0) == 0x60 && b->rom->ram)
        b->rom->ram[(deltat_start(b) + b->at++) & b->rom->mask] = data;
}

static bool deltat_nibble(deltat_t *b, const uint8_t **p, uint32_t *left, uint32_t start, uint32_t length)
{
    static const uint8_t scale[8] = {57, 57, 57, 57, 77, 102, 128, 153};
    if (b->at + 1 >= length)
    {
        if (!(b->reg[0] & 16)) { b->on = 0; return false; }
        deltat_reset(b);
        *left = 0;
    }
    if (!(b->at & 1) || !*left)
    {
        if (*left > 1 && *p) --*left, ++*p;
        else *p = rom_at(b->rom, start + (b->at >> 1), left);
    }
    unsigned n = *p ? **p : 0;
    n = b->at++ & 1 ? n & 15 : n >> 4;
    int diff = (2 * (n & 7) + 1) * b->step >> 3;
    int v = n & 8 ? b->value - diff : b->value + diff;
    b->last = b->value;
    b->value = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    b->step = b->step * scale[n & 7] >> 6;
    b->step = b->step < 127 ? 127 : b->step > 24576 ? 24576 : b->step;
    return true;
}

static unsigned deltat_render(deltat_t *b, int32_t *const *bus, int n, bool mono, int shift)
{
    if (!b->on) return 0;
    uint32_t start = deltat_start(b), length = deltat_length(b), left = 0;
    unsigned step = b->reg[9] | b->reg[10] << 8, level = b->reg[11];
    if (FM_THIN) step += step >> 1;
    const uint8_t *p = NULL;
    if (b->behind)
    {
        // The value depends on everything since the start.
        uint32_t past = b->at;
        deltat_reset(b);
        while (b->at < past && deltat_nibble(b, &p, &left, start, length)) {}
        b->behind = 0;
        left = 0;
        if (!b->on) return 0;
    }
    unsigned pan = mono ? 0 : pan_code(b->reg[1] & 128, b->reg[1] & 64);
    for (int i = 0; i < n; i++)
    {
        b->pos += step;
        for (; b->pos >> 16; b->pos -= 1 << 16)
            if (!deltat_nibble(b, &p, &left, start, length)) return pan < 3 && level ? 1 << pan : 0;
        int v = b->last + ((b->value - b->last) * (int)(b->pos >> 4) >> 12);
        if (pan < 3) bus[pan][i] += v * (int)level >> shift;
    }
    return pan < 3 && level ? 1 << pan : 0;
}

static void deltat_skip(deltat_t *b, uint32_t n)
{
    if (!b->on) return;
    uint64_t way = (uint64_t)(b->reg[9] | b->reg[10] << 8) * fm_samples(n) + b->pos;
    uint32_t length = deltat_length(b);
    b->pos = way & 0xffff;
    way = b->at + (way >> 16);
    b->behind = 1;
    if (way >= length - 1)
    {
        if (!(b->reg[0] & 16)) { b->on = 0; return; }
        way %= length - 1;
    }
    b->at = way;
}

static uint32_t fm_native(const setup_t *u)
{
    static const uint16_t clocks[] = {
        [FM_OPN] = 72, [FM_OPNA] = 144, [FM_OPN2] = 144, [FM_OPM] = 64, [FM_OPL] = 72, [FM_OPL2] = 72,
        [FM_OPL3] = 288, [FM_OPLL] = 72, [FM_VRC7] = 72
    };
    uint32_t rate = fm_frames(u->clock / clocks[u->type]);
    // Below that the stream would ask for odd numbers of frames. No real clock is as slow.
    return FM_THIN && rate <= 10000 ? 10001 : rate;
}

static uint32_t fm_tables(const setup_t *u)
{
    return fm_waves_size(u->type);
}

static void unit_init(void *state, const setup_t *u)
{
    unit_t *s = state;
    fm_waves_init(u->tables, u->type);
    fm_t *f = fm_init(s->fm, u->type, u->tables);
    s->kind = u->type;
    s->side = u->extra & 3;
    // flags: 1 with ADPCM-B, 2 as YM2610 without the channels 1 and 4.
    s->deltat = !(u->flags & 1) ? -1 : u->type == FM_OPL ? 10 : 8;
    s->b.rom = u->rom;
    s->b.high = u->type == FM_OPNA && u->flags & 6;
    if (u->flags & 2) s->mute = 9;
    else if (u->type == FM_OPNA && !(u->flags & 4)) s->mute = 0x38;
    fm_mute(f, s->mute);
}

static void unit_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    unit_t *s = state;
    fm_t *f = (fm_t *)s->fm;
    if (s->deltat >= 0)
    {
        if (s->kind == FM_OPL)
        {
            if (reg >= 7 && reg <= 18) { deltat_write(&s->b, reg - 7, data); return; }
        }
        else if (s->b.high)
        {
            if (!port && reg >= 16 && reg < 0x1c) { deltat_write(&s->b, reg - 16, reg == 16 ? data | 32 : data); return; }
            if (!port && reg < 0x20) return;
        }
        else if (port && reg < 0x11) { deltat_write(&s->b, reg, data); return; }
    }
    if (s->kind == FM_OPN2 && !port && reg == 0x2b) { fm_mute(f, data & 128 ? 32 : 0); return; }
    // The YM2608 starts with three channels, as the YM2203.
    if (s->kind == FM_OPNA && !s->b.high && !port && reg == 0x29) { fm_mute(f, data & 128 ? 0 : 0x38); return; }
    fm_write(f, port << 8 | reg, data);
}

static unsigned unit_render(void *state, int32_t *const *bus, int n)
{
    unit_t *s = state;
    unsigned used = fm_render((fm_t *)s->fm, bus + s->side, bus[3], n) << s->side;
    if (s->deltat >= 0) used |= deltat_render(&s->b, bus, n, s->kind == FM_OPL, s->deltat);
    return used;
}

static void unit_skip(void *state, uint32_t n)
{
    unit_t *s = state;
    fm_skip((fm_t *)s->fm, n);
    if (s->deltat >= 0) deltat_skip(&s->b, n);
}

static unsigned unit_levels(const void *state, uint8_t *out)
{
    const unit_t *s = state;
    unsigned n = fm_levels((const fm_t *)s->fm, out);
    if (s->deltat >= 0) out[n++] = s->b.on ? decoder_level(s->b.reg[11], 8) : 0;
    return n;
}

unsigned y8950_status(const void *state)
{
    const unit_t *s = state;
    // Always ready for data; at the end, or playing.
    return 8 | (s->b.on ? 1 : 16);
}

const chip_ops_t fm_ops = {.size = sizeof(unit_t), .init = unit_init, .write = unit_write, .render = unit_render,
    .skip = unit_skip, .native = fm_native, .tables = fm_tables,
    .levels = unit_levels, .stereo = 1};
const chip_ops_t fm_mono_ops = {.size = sizeof(unit_t), .init = unit_init, .write = unit_write, .render = unit_render,
    .skip = unit_skip, .native = fm_native, .tables = fm_tables,
    .levels = unit_levels};

// The DAC jumps with each write, so it is a source of steps.
typedef struct { voice_t v; uint8_t on; int8_t data; int32_t scale; } dac_t;

static void dac_init(void *state, const setup_t *u)
{
    ((dac_t *)state)->scale = chip_level(u, 65536);
}

void dac_sample(void *state, mix_t *m, uint32_t t, unsigned data)
{
    dac_t *s = state;
    s->data = data - 128;
    chip_set(m, &s->v, t, s->on ? s->data * s->scale >> 7 : 0);
}

static void dac_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    dac_t *s = state;
    if (port) { chip_pan(m, &s->v, t, pan_code(data & 128, data & 64)); return; }
    if (reg == 0x2a) s->data = data - 128;
    else s->on = data >> 7;
    chip_set(m, &s->v, t, s->on ? s->data * s->scale >> 7 : 0);
}

static void dac_run(void *state, mix_t *m, uint32_t from, uint32_t to) { (void)state, (void)m, (void)from, (void)to; }

static unsigned dac_levels(const void *state, uint8_t *out)
{
    const dac_t *s = state;
    out[0] = s->on ? decoder_level(s->data < 0 ? -s->data : s->data, 7) : 0;
    return 1;
}

const chip_ops_t dac_ops = {.size = sizeof(dac_t), .init = dac_init, .write = dac_write, .run = dac_run,
    .levels = dac_levels};
