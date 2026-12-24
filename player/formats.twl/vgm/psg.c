// Square wave and noise generators: SN76489 family, AY-3-8910 family.
// Written from the data sheets.
#include <string.h>
#include "chips.h"

// Tones above the audible range leave their mean.
enum { FAST = (1 << STEP_TIME) + (1 << STEP_TIME) / 16 };

// --- SN76489 -----------------------------------------------------------------

typedef struct {
    uint32_t unit, next[4];         // Time of 16 clocks, time to the next edge
    uint32_t lfsr;                  // 15 to 17 bits
    uint16_t period[4], taps;
    uint8_t vol[2][4], latch[2], bit[4];
    uint8_t control, width, pan, ngp, flags;
    int16_t level[16];
    voice_t v[2][4];                // Second set: right side of the T6W28
} sn_t;

static void sn_init(void *state, const setup_t *u)
{
    static const uint16_t volume[16] = {
        65535, 52057, 41350, 32846, 26090, 20724, 16462, 13076, 10387, 8250, 6554, 5206, 4135, 3285, 2609, 0
    };
    sn_t *s = state;
    // The flags may switch the internal divider off.
    s->unit = chip_time(u, u->flags & 8 ? 2 : 16);
    s->taps = u->extra ? u->extra : 9;
    s->width = u->type && u->type <= 24 ? u->type : 16;
    s->flags = u->flags;
    s->ngp = u->special;
    s->lfsr = 1 << (s->width - 1);
    s->pan = 0xff;
    for (int i = 0; i < 16; i++) s->level[i] = chip_level(u, volume[i]);
    for (int i = 0; i < 4; i++) s->vol[0][i] = s->vol[1][i] = 15, s->period[i] = 1;
    s->period[3] = 0;
    if (s->ngp)
        for (int i = 0; i < 4; i++) s->v[0][i].pan = 1, s->v[1][i].pan = 2;
}

static uint32_t sn_half(const sn_t *s, int c)
{
    unsigned p = s->period[c];
    if (!p) p = s->flags & 1 ? 0x400 : 1;
    return p * s->unit;
}

static void sn_put(sn_t *s, mix_t *m, uint32_t t, int c)
{
    int side = s->ngp ? 2 : 1;
    for (int k = 0; k < side; k++)
    {
        int level = s->level[s->vol[k][c]];
        if (c < 3 && s->period[c] > 1 && sn_half(s, c) < FAST) level /= 2;
        else if (!s->bit[c] && !(c < 3 && s->period[c] <= 1 && !(s->flags & 1))) level = 0;
        chip_set(m, &s->v[k][c], t, level);
    }
}

static void sn_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    sn_t *s = state;
    for (int c = 0; c < (m ? 4 : 3); c++)
    {
        uint32_t half;
        if (c < 3) half = sn_half(s, c);
        else half = (s->control & 3) == 3 ? 2 * (s->ngp ? s->period[3] * s->unit : sn_half(s, 2)) : (32 << (s->control & 3)) * s->unit;
        if ((s->vol[0][c] == 15 && (!s->ngp || s->vol[1][c] == 15)) || half < (c < 3 ? FAST : 1u)) continue;
        if (!m)
        {
            s->bit[c] ^= chip_pass(&s->next[c], half, to - from) & 1;
            continue;
        }
        uint32_t t = from + s->next[c];
        while (t < to)
        {
            if (c < 3) s->bit[c] ^= 1;
            else
            {
                unsigned in = s->control & 4 ? __builtin_parity(s->lfsr & s->taps) : s->lfsr & 1;
                s->lfsr = s->lfsr >> 1 | in << (s->width - 1);
                s->bit[3] = s->lfsr & 1;
            }
            sn_put(s, m, t, c);
            t += half;
        }
        s->next[c] = t - to;
    }
}

static void sn_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    sn_t *s = state;
    if (reg)
    {
        // Game Gear: switches for both sides. Right is the low half.
        if (s->flags & 4 || s->ngp) return;
        s->pan = data;
        for (int c = 0; c < 4; c++) chip_pan(m, &s->v[0][c], t, pan_code(data >> (4 + c) & 1, data >> c & 1));
        return;
    }
    if (!s->ngp) port = 0;
    if (data & 128) s->latch[port] = data >> 4 & 7;
    unsigned c = s->latch[port] >> 1;
    if (s->latch[port] & 1) s->vol[port][c] = data & 15;
    else if (c == 3)
    {
        if (s->ngp && !port) return;
        s->control = data & 7;
        s->lfsr = 1 << (s->width - 1);
        s->bit[3] = 0;
    }
    else
    {
        // The right side of the T6W28 sets the noise, the left one the tones.
        if (port && c != 2) return;
        uint16_t *p = &s->period[port ? 3 : c];
        *p = data & 128 ? (*p & 0x3f0) | (data & 15) : (*p & 15) | (data & 63) << 4;
    }
    sn_put(s, m, t, c);
}

static unsigned sn_levels(const void *state, uint8_t *out)
{
    const sn_t *s = state;
    for (int c = 0; c < 4; c++)
        out[c] = decoder_level(s->level[s->ngp && s->vol[1][c] < s->vol[0][c] ? s->vol[1][c] : s->vol[0][c]], 13);
    return 4;
}

const chip_ops_t sn76489_ops = {.size = sizeof(sn_t), .init = sn_init, .write = sn_write, .run = sn_run,
    .levels = sn_levels};

// --- AY-3-8910, YM2149 and the SSG of the OPN family ---------------------------

typedef struct {
    uint32_t unit, next[5];         // Time of 8 clocks. Events: tones, noise, envelope
    uint32_t lfsr;
    uint8_t reg[16], bit[3], fine;
    int8_t at, step;                // Envelope position 0..31 and direction
    uint8_t hold;
    uint16_t noise;                 // High level of the noise, of 256
    int16_t level[32];
    voice_t v[3];
} ay_t;

static void ay_init(void *state, const setup_t *u)
{
    // The YM2149 in 32 steps, and measured levels of the AY-3-8910.
    static const uint16_t ym[32] = {
        0, 128, 312, 564, 712, 888, 1048, 1224, 1476, 1764, 2036, 2340, 2804, 3344, 3860, 4448,
        5336, 6380, 7412, 8584, 10304, 12325, 14305, 16541, 20001, 24025, 28093, 32621, 39853, 47906, 56530, 65531
    };
    static const uint16_t ay[16] = {
        0, 655, 947, 1380, 2012, 2985, 4227, 7036, 8296, 13434, 19150, 24434, 32278, 41636, 52794, 65535
    };
    ay_t *s = state;
    // Bit 4 of the flags: input clock halved. Types from 0x10 on are Yamaha's.
    s->unit = chip_time(u, u->type >= 0x10 && u->flags & 16 ? 16 : 8);
    s->fine = u->type >= 0x10;
    s->lfsr = 1;
    s->noise = 256;
    s->reg[7] = 0xff;
    s->hold = 1;
    for (int i = 0; i < 32; i++) s->level[i] = chip_level(u, s->fine ? ym[i] : ay[i >> 1]);
}

static inline unsigned ay_period(const ay_t *s, int r)
{
    unsigned p = s->reg[r] | (r < 6 ? s->reg[r + 1] & 15 : s->reg[r + 1]) << 8;
    return p ? p : 1;
}

static void ay_put(ay_t *s, mix_t *m, uint32_t t, int c)
{
    unsigned mixer = s->reg[7] >> c, vol = s->reg[8 + c];
    int level = s->level[vol & 16 ? s->at : (vol & 15) ? (vol & 15) * 2 + 1 : 0];
    bool fast = !(mixer & 1) && ay_period(s, c * 2) * s->unit < FAST;
    if (fast) level /= 2;
    if (!((s->bit[c] | mixer | fast) & 1)) level = 0;
    if (!(mixer & 8)) level = level * (s->lfsr & 1 ? s->noise : 256u - s->noise) >> 8;
    chip_set(m, &s->v[c], t, level);
}

static void ay_envelope(ay_t *s)
{
    if (s->hold) return;
    s->at += s->step;
    if (!(s->at & 32)) return;
    unsigned shape = s->reg[13];
    if (!(shape & 8)) s->at = 0, s->hold = 1;
    else if (shape & 1)
    {
        s->at = (shape >> 2 ^ shape >> 1) & 1 ? 31 : 0;
        s->hold = 1;
    }
    else
    {
        if (shape & 2) s->step = -s->step;
        s->at = s->step > 0 ? 0 : 31;
    }
}

static void ay_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    ay_t *s = state;
    uint32_t at[5], period[5];
    unsigned used = 0, mixer = s->reg[7];
    for (int c = 0; c < 3; c++)
        if (s->reg[8 + c] & 31)
        {
            if (!(mixer >> c & 1) && ay_period(s, c * 2) * s->unit >= FAST) used |= 1 << c;
            if (!(mixer >> c & 8)) used |= 8;
        }
    if (!s->hold) used |= 16;
    for (int c = 0; c < 3; c++) period[c] = ay_period(s, c * 2) * s->unit;
    if (!m)
    {
        for (int c = 0; c < 3; c++)
            if (used >> c & 1) s->bit[c] ^= chip_pass(&s->next[c], period[c], to - from) & 1;
        used &= 16;
        if (!used) return;
    }
    period[3] = (s->reg[6] & 31 ? s->reg[6] & 31 : 1) * 2 * s->unit;
    s->noise = noise_stride(&period[3]);
    period[4] = ay_period(s, 11) * s->unit;
    // Very fast envelopes jump.
    unsigned stride = 1;
    while (period[4] < 1 << (STEP_TIME - 2)) period[4] *= 2, stride *= 2;
    for (int i = 0; i < 5; i++) at[i] = used >> i & 1 ? from + s->next[i] : ~0u;
    for (;;)
    {
        int e = 0;
        for (int i = 1; i < 5; i++)
            if (at[i] < at[e]) e = i;
        uint32_t t = at[e];
        if (t >= to) break;
        at[e] += period[e];
        if (e < 3) s->bit[e] ^= 1, ay_put(s, m, t, e);
        else if (e == 3)
        {
            unsigned old = s->lfsr;
            s->lfsr = old >> 1 | ((old ^ old >> 3) & 1) << 16;
            if (!((old ^ s->lfsr) & 1)) continue;
            for (int c = 0; c < 3; c++)
                if (!(mixer >> c & 8) && s->reg[8 + c] & 31) ay_put(s, m, t, c);
        }
        else
        {
            for (unsigned i = 0; i < stride; i++) ay_envelope(s);
            for (int c = 0; c < 3; c++)
                if (s->reg[8 + c] & 16) ay_put(s, m, t, c);
            if (s->hold) at[4] = ~0u;
        }
    }
    for (int i = 0; i < 5; i++) if (used >> i & 1) s->next[i] = at[i] == ~0u ? 0 : at[i] - to;
}

static void ay_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    ay_t *s = state;
    if (port)
    {
        // Two switches for each channel.
        for (int c = 0; c < 3; c++) chip_pan(m, &s->v[c], t, pan_code(data >> (c * 2) & 1, data >> (c * 2 + 1) & 1));
        return;
    }
    if (reg > 13) return;
    s->reg[reg] = data;
    if (reg == 13)
    {
        s->step = data & 4 ? 1 : -1;
        s->at = data & 4 ? 0 : 31;
        s->hold = 0;
        s->next[4] = ay_period(s, 11) * s->unit;
    }
    if (reg < 6) ay_put(s, m, t, reg >> 1);
    else if (reg == 7 || reg == 13) for (int c = 0; c < 3; c++) ay_put(s, m, t, c);
    else if (reg >= 8 && reg < 11) ay_put(s, m, t, reg - 8);
}

static unsigned ay_levels(const void *state, uint8_t *out)
{
    const ay_t *s = state;
    for (int c = 0; c < 3; c++)
    {
        unsigned vol = s->reg[8 + c] & 31, off = s->reg[7] >> c & 9;
        out[c] = vol && off != 9 ? decoder_level(s->level[vol & 16 ? s->at & 31 : vol * 2 + 1], 13) : 0;
    }
    return 3;
}

const chip_ops_t ay8910_ops = {.size = sizeof(ay_t), .init = ay_init, .write = ay_write, .run = ay_run,
    .levels = ay_levels};

// --- K051649 and K052539 (SCC) ---------------------------------------------------

typedef struct {
    uint32_t unit, next[5];
    uint16_t period[5];
    uint8_t vol[5], keys, at[5];
    int8_t wave[5][32];
    int32_t scale;
    voice_t v[5];
} scc_t;

static void scc_init(void *state, const setup_t *u)
{
    scc_t *s = state;
    s->unit = chip_time(u, 16);                 // Kept in 1/16 for low clocks
    s->scale = chip_level(u, 65536) * 4096 / (256 * 15);
}

static void scc_put(scc_t *s, mix_t *m, uint32_t t, int c, unsigned stride)
{
    int sum = 0;
    for (unsigned i = 0; i < stride; i++) sum += s->wave[c][(s->at[c] + i) & 31];
    sum >>= 31 - __builtin_clz(stride);
    chip_set(m, &s->v[c], t, s->keys >> c & 1 ? sum * s->vol[c] * s->scale >> 12 : 0);
}

static void scc_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    scc_t *s = state;
    for (int c = 0; c < 5; c++)
    {
        if (!(s->keys >> c & 1) || !s->vol[c] || s->period[c] < 9) continue;
        uint32_t step = (uint64_t)(s->period[c] + 1) * s->unit >> 5, t = from + s->next[c];
        unsigned stride = wave_stride(&step, 32);
        if (!m)
        {
            s->at[c] = (s->at[c] + chip_pass(&s->next[c], step, to - from) * stride) & 31;
            continue;
        }
        for (; t < to; t += step)
        {
            s->at[c] = (s->at[c] + stride) & 31;
            scc_put(s, m, t, c, stride);
        }
        s->next[c] = t - to;
    }
}

static void scc_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    scc_t *s = state;
    switch (port)
    {
    case 0:                                     // Channel 5 plays the wave of 4
        if (reg >= 128) return;
        s->wave[reg >> 5][reg & 31] = data;
        if (reg >= 96) s->wave[4][reg & 31] = data;
        break;
    case 4:
        if (reg < 160) s->wave[reg >> 5][reg & 31] = data;
        break;
    case 1:
        if (reg >= 10) return;
        s->period[reg >> 1] = reg & 1 ? (s->period[reg >> 1] & 0xff) | (data & 15) << 8 : (s->period[reg >> 1] & 0xf00) | data;
        break;
    case 2:
        if (reg >= 5) return;
        s->vol[reg] = data & 15;
        scc_put(s, m, t, reg, 1);
        break;
    case 3:
        s->keys = data & 31;
        for (int c = 0; c < 5; c++) scc_put(s, m, t, c, 1);
        break;
    }
}

static unsigned scc_levels(const void *state, uint8_t *out)
{
    const scc_t *s = state;
    for (int c = 0; c < 5; c++) out[c] = s->keys >> c & 1 ? decoder_level(s->vol[c], 4) : 0;
    return 5;
}

const chip_ops_t scc_ops = {.size = sizeof(scc_t), .init = scc_init, .write = scc_write, .run = scc_run,
    .levels = scc_levels};

// --- SAA1099 -----------------------------------------------------------------------

typedef struct {
    uint32_t unit, next[6], noise_next[2], lfsr[2];
    uint8_t reg[32], latch, bit[6], env[2], env_at[2];
    int32_t scale;
    voice_t v[2][6];
} saa_t;

static void saa_init(void *state, const setup_t *u)
{
    saa_t *s = state;
    s->unit = chip_time(u, 256);
    s->lfsr[0] = s->lfsr[1] = 1;
    s->scale = chip_level(u, 65536) * 256 / 15;
    for (int c = 0; c < 6; c++) s->v[0][c].pan = 1, s->v[1][c].pan = 2;
}

static uint32_t saa_half(const saa_t *s, int c)
{
    unsigned octave = s->reg[0x10 + c / 2] >> (c & 1 ? 4 : 0) & 7;
    return (511 - s->reg[8 + c]) * s->unit >> octave;
}

static void saa_put(saa_t *s, mix_t *m, uint32_t t, int c)
{
    bool tone = s->reg[0x14] >> c & 1, noise = s->reg[0x15] >> c & 1, on = s->reg[0x1c] & 1;
    bool fast = saa_half(s, c) < FAST;
    // Tone and noise together give three levels.
    int level = (tone ? fast ? 1 : s->bit[c] * 2 : 0);
    if (noise) level = tone ? level * (s->lfsr[c / 3] & 1 ? 1 : 2) / 2 : (int)(s->lfsr[c / 3] & 1) * 2;
    int e = c / 3;
    bool shaped = c % 3 == 2 && s->reg[0x18 + e] & 128;
    for (int k = 0; k < 2; k++)
    {
        int vol = s->reg[c] >> (k * 4) & 15;
        if (shaped) vol = (vol & 14) * (k && s->reg[0x18 + e] & 1 ? 15 - s->env[e] : s->env[e]) >> 4;
        chip_set(m, &s->v[k][c], t, on ? level * vol * s->scale >> 9 : 0);
    }
}

static void saa_envelope(saa_t *s, int e)
{
    unsigned control = s->reg[0x18 + e], mode = control >> 1 & 7, at = s->env_at[e], v = 0;
    unsigned ramp = at & 15;
    switch (mode)
    {
    case 1: v = 15; break;
    case 2: v = at < 16 ? 15 - ramp : 0; break;
    case 3: v = 15 - ramp; break;
    case 4: v = at < 16 ? ramp : at < 32 ? 15 - ramp : 0; break;
    case 5: v = at & 16 ? 15 - ramp : ramp; break;
    case 6: v = at < 16 ? ramp : 0; break;
    case 7: v = ramp; break;
    }
    s->env[e] = control & 16 ? v & 14 : v;
    at += control & 16 ? 2 : 1;
    s->env_at[e] = at >= 64 ? 32 : at;
}

static void saa_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    saa_t *s = state;
    for (int part = 0; part < 2; part++)
    {
        uint32_t noise = (s->unit << (s->reg[0x16] >> (part * 4) & 3));
        bool own = (s->reg[0x16] >> (part * 4) & 3) != 3;
        for (int i = 0; i < 3; i++)
        {
            int c = part * 3 + i;
            uint32_t half = saa_half(s, c), t = from + s->next[c];
            bool drives = (i == 0 && !own) || (i == 1 && s->reg[0x18 + part] & 128 && !(s->reg[0x18 + part] & 32));
            bool heard = s->reg[0x14] >> c & 1 && s->reg[c];
            if (!drives && (!heard || half < FAST)) continue;
            if (!drives && !m)
            {
                s->bit[c] ^= chip_pass(&s->next[c], half, to - from) & 1;
                continue;
            }
            if (!half) half = 1;
            if (!heard && half < 1 << (STEP_TIME - 3)) half = 1 << (STEP_TIME - 3);
            for (; t < to; t += half)
            {
                s->bit[c] ^= 1;
                if (heard && half >= FAST) saa_put(s, m, t, c);
                if (!drives || !s->bit[c]) continue;
                if (i == 1)
                {
                    saa_envelope(s, part);
                    saa_put(s, m, t, part * 3 + 2);
                }
                else s->lfsr[part] = s->lfsr[part] << 1 | ((s->lfsr[part] >> 17 ^ s->lfsr[part] >> 10) & 1);
            }
            s->next[c] = t - to;
        }
        if (!m || !(s->reg[0x15] >> (part * 3) & 7) || !own) continue;
        uint32_t t = from + s->noise_next[part];
        for (; t < to; t += noise)
        {
            s->lfsr[part] = s->lfsr[part] << 1 | ((s->lfsr[part] >> 17 ^ s->lfsr[part] >> 10) & 1);
            for (int i = 0; i < 3; i++)
                if (s->reg[0x15] >> (part * 3 + i) & 1) saa_put(s, m, t, part * 3 + i);
        }
        s->noise_next[part] = t - to;
    }
}

static void saa_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    saa_t *s = state;
    reg &= 31;
    if (reg == 0x1c && data & 2) memset(s->bit, 0, sizeof(s->bit)), memset(s->next, 0, sizeof(s->next));
    s->reg[reg] = data;
    if (reg == 0x18 || reg == 0x19) s->env_at[reg & 1] = 0, saa_envelope(s, reg & 1);
    for (int c = 0; c < 6; c++) saa_put(s, m, t, c);
}

static unsigned saa_levels(const void *state, uint8_t *out)
{
    const saa_t *s = state;
    for (int c = 0; c < 6; c++)
    {
        unsigned l = s->reg[c] & 15, r = s->reg[c] >> 4, on = (s->reg[0x14] | s->reg[0x15]) >> c & s->reg[0x1c] & 1;
        out[c] = on ? decoder_level(l > r ? l : r, 4) : 0;
    }
    return 6;
}

const chip_ops_t saa1099_ops = {.size = sizeof(saa_t), .init = saa_init, .write = saa_write, .run = saa_run,
    .levels = saa_levels};
