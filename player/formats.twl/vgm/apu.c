// Console sound units: NES with FDS, Game Boy, HuC6280, WonderSwan, Atari
// POKEY, 32X PWM. Written from hardware documentation.
#include <string.h>
#include "chips.h"

enum { FAST = (1 << STEP_TIME) + (1 << STEP_TIME) / 16 };

// --- NES APU and FDS ----------------------------------------------------------------

typedef struct {
    uint32_t unit, frame;           // Time of 16 clocks, of a quarter frame
    uint32_t next[6];               // Pulses, triangle, noise, samples, quarter frames
    uint8_t reg[0x20], at[2], tri, step, length[4], envelope[4], decay[4], start, linear, reload, sweep[2];
    uint16_t period[2], lfsr;
    uint16_t noise;                 // High level of the noise, of 256
    uint8_t dmc, dmc_bits, dmc_left, dmc_byte;      // Level, shift register
    uint16_t dmc_address, dmc_length;
    const rom_t *rom;
    int16_t pulse_level[31], tnd_level[203];
    voice_t v[3];
    // FDS
    uint8_t pal, fds, wave[64], fm[32], fds_reg[16], fds_gain[2], fds_env[2], fds_hold, fds_at, fm_at;
    int8_t fm_pos;
    uint32_t fds_next, fm_phase, fds_phase, env_next[2];
    int32_t fds_scale;
} nes_t;

static const uint8_t nes_lengths[32] = {
    10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14, 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30
};

static void nes_init(void *state, const setup_t *u)
{
    nes_t *s = state;
    s->unit = chip_time(u, 16);
    s->pal = u->type;               // 1: the slower clock of Europe
    s->frame = chip_time(u, s->pal ? 8313 : 7457);
    s->fds = u->special;
    s->rom = u->rom;
    s->lfsr = 1;
    s->noise = 256;
    s->tri = 15;                    // At rest at zero
    // The two mixing formulas of the hardware, a pulse at full volume is 1/8.
    for (int i = 1; i < 31; i++) s->pulse_level[i] = chip_level(u, 65536ull * 8 * 9588 * i / (812800 + 10000 * i));
    // The second one is loud: around zero it has room.
    uint32_t full = 65536ull * 8 * 16367 * 202 / 4452900, half = (uint64_t)full * u->gain >> 20;
    if (half > 32767) half = 32767;
    for (int i = 0; i < 203; i++)
    {
        int64_t v = (65536ull * 8 * 16367 * i / (2432900 + 10000 * i) * u->gain >> 19) - half;
        s->tnd_level[i] = v > 32767 ? 32767 : v;
    }
    s->v[1].level = s->tnd_level[0];
    // The wave at its full volume, against a pulse.
    s->fds_scale = chip_level(u, 65536 * 23 / 8);
    if (u->extra) s->fds_scale = (uint64_t)s->fds_scale * u->extra >> 16;
    s->reg[0x15] = 15;
}

static void nes_put(nes_t *s, mix_t *m, uint32_t t, bool pulses)
{
    static const uint8_t duty[4] = {0x02, 0x06, 0x1e, 0xf9};
    if (pulses)
    {
        unsigned sum = 0;
        for (int c = 0; c < 2; c++)
        {
            const uint8_t *r = s->reg + c * 4;
            unsigned p = s->period[c], shift = r[1] & 7;
            bool over = p < 8 || (!(r[1] & 8) && p + (p >> shift) > 0x7ff);
            if (s->length[c] && !over && duty[r[0] >> 6] >> s->at[c] & 1) sum += r[0] & 16 ? r[0] & 15 : s->decay[c];
        }
        chip_set(m, &s->v[0], t, s->pulse_level[sum]);
        return;
    }
    unsigned sum = s->dmc + 3 * (s->tri & 16 ? s->tri & 15 : 15 - (s->tri & 15));
    if (s->length[3]) sum += (s->reg[12] & 16 ? s->reg[12] & 15 : s->decay[3]) * (s->lfsr & 1 ? 256u - s->noise : s->noise) >> 7;
    chip_set(m, &s->v[1], t, s->tnd_level[sum]);
}

static void nes_quarter(nes_t *s)
{
    bool half = s->reg[0x17] & 128 ? s->step == 1 || s->step == 4 : s->step & 1;
    bool idle = s->reg[0x17] & 128 && s->step == 3;
    if (++s->step >= (s->reg[0x17] & 128 ? 5 : 4)) s->step = 0;
    if (idle) return;
    for (int c = 0; c < 4; c++)
    {
        if (c == 2) continue;
        unsigned r = s->reg[c * 4];
        if (s->start >> c & 1) s->start &= ~(1 << c), s->decay[c] = 15, s->envelope[c] = r & 15;
        else if (s->envelope[c]) s->envelope[c]--;
        else
        {
            s->envelope[c] = r & 15;
            if (s->decay[c]) s->decay[c]--;
            else if (r & 32) s->decay[c] = 15;
        }
    }
    if (s->reload) s->linear = s->reg[8] & 127;
    else if (s->linear) s->linear--;
    if (!(s->reg[8] & 128)) s->reload = 0;
    if (!half) return;
    for (int c = 0; c < 4; c++)
        if (s->length[c] && !(s->reg[c * 4] & (c == 2 ? 128 : 32))) s->length[c]--;
    for (int c = 0; c < 2; c++)
    {
        unsigned r = s->reg[c * 4 + 1], p = s->period[c], shift = r & 7;
        unsigned change = p >> shift;
        if (!(s->sweep[c] & 127) && r & 128 && shift && p >= 8)
        {
            if (r & 8) s->period[c] = p - change - (c ? 0 : 1);
            else if (p + change < 0x800) s->period[c] = p + change;
        }
        if (s->sweep[c] & 128 || !s->sweep[c]) s->sweep[c] = r >> 4 & 7;
        else s->sweep[c]--;
    }
}

static void nes_sample(nes_t *s)
{
    if (!s->dmc_bits)
    {
        s->dmc_bits = 8;
        if (!s->dmc_length && s->reg[16] & 64)
        {
            s->dmc_address = 0xc000 + s->reg[18] * 64;
            s->dmc_length = s->reg[19] * 16 + 1;
        }
        s->dmc_left = s->dmc_length > 0;
        if (s->dmc_length)
        {
            uint32_t left;
            const uint8_t *p = rom_at(s->rom, s->dmc_address, &left);
            s->dmc_byte = p ? *p : 0x55;
            s->dmc_address = (s->dmc_address + 1) | 0x8000;
            s->dmc_length--;
        }
    }
    if (s->dmc_left)
    {
        if (s->dmc_byte & 1) { if (s->dmc <= 125) s->dmc += 2; }
        else if (s->dmc >= 2) s->dmc -= 2;
    }
    s->dmc_byte >>= 1;
    s->dmc_bits--;
}

static void fds_run(nes_t *s, mix_t *m, uint32_t from, uint32_t to)
{
    // Envelopes: 8 clocks times the speeds.
    const uint8_t *r = s->fds_reg;
    if (!(r[3] & 64) && r[10])
        for (int e = 0; e < 2; e++)
        {
            unsigned control = r[e ? 4 : 0];
            if (control & 128) continue;
            uint32_t step = ((control & 63) + 1) * (uint32_t)r[10] * (s->unit / 2), t = from + s->env_next[e];
            for (; t < to; t += step)
                if (control & 64) s->fds_gain[e] += s->fds_gain[e] < 32;
                else s->fds_gain[e] -= s->fds_gain[e] > 0;
            s->env_next[e] = t - to;
        }
    unsigned pitch = r[2] | (r[3] & 15) << 8;
    if (r[3] & 128 || !pitch) return;
    if (!m)
    {
        // The bends are forgotten.
        s->fds_at = (s->fds_at + chip_pass(&s->fds_next, (uint64_t)(65536u * 16 / pitch) * s->unit >> 8, to - from)) & 63;
        return;
    }
    // One step of the wave takes 65536 / pitch clocks. The modulator bends it.
    uint32_t t = from + s->fds_next;
    unsigned vol = s->fds_gain[0] > 32 ? 32 : s->fds_gain[0];
    while (t < to)
    {
        int bent = pitch;
        unsigned speed = r[6] | (r[7] & 15) << 8;
        if (!(r[7] & 128) && speed)
        {
            int sweep = s->fm_pos * s->fds_gain[1], rest = sweep & 15;
            sweep >>= 4;
            if (rest && !(sweep & 128)) sweep += s->fm_pos < 0 ? -1 : 2;
            if (sweep >= 192) sweep -= 256;
            else if (sweep < -64) sweep += 256;
            sweep *= (int)pitch;
            rest = sweep & 63;
            sweep >>= 6;
            if (rest >= 32) sweep++;
            bent += sweep;
        }
        if (bent < 1) bent = 1;
        uint32_t clocks = 65536 / bent, step = (uint64_t)(65536u * 16 / bent) * s->unit >> 8;
        s->fds_at = (s->fds_at + 1) & 63;
        if (!s->fds_hold)
        {
            static const uint8_t master[4] = {120, 80, 60, 48};
            chip_set(m, &s->v[2], t, (int)(s->wave[s->fds_at] * vol * master[r[9] & 3] >> 6) * s->fds_scale / 3780);
        }
        if (!(r[7] & 128))
            for (s->fm_phase += clocks * speed; s->fm_phase >= 65536; s->fm_phase -= 65536)
            {
                static const int8_t bend[8] = {0, 1, 2, 4, 0, -4, -2, -1};
                unsigned k = s->fm[s->fm_at >> 1];
                s->fm_at = (s->fm_at + 1) & 63;
                s->fm_pos = k == 4 ? 0 : (int8_t)((uint8_t)(s->fm_pos + bend[k]) << 1) >> 1;
            }
        t += step ? step : 1;
    }
    s->fds_next = t - to;
}

static void nes_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    static const uint16_t noise[2][16] = {
        {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068},
        {4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778}};
    static const uint16_t rates[2][16] = {
        {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54},
        {398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50}};
    nes_t *s = state;
    uint32_t at[6], step[6];
    if (s->fds) fds_run(s, m, from, to);
    at[5] = from + s->next[5];
    step[5] = s->frame;
    step[3] = noise[s->pal][s->reg[14] & 15] * s->unit >> 4;
    s->noise = noise_stride(&step[3]);
    step[4] = rates[s->pal][s->reg[16] & 15] * s->unit >> 4;
    uint32_t begin = from;
    if (!m && s->dmc_length)
    {
        uint32_t past = s->next[4] + (to - from), bytes = past / (8 * step[4]);
        s->next[4] = past - bytes * 8 * step[4];
        if (bytes >= s->dmc_length)
        {
            uint32_t all = s->reg[19] * 16 + 1;
            bytes = (bytes - s->dmc_length) % all;
            s->dmc_length = s->reg[16] & 64 ? all : 0;
            if (!s->dmc_length) bytes = 0;
            s->dmc_address = 0xc000 + s->reg[18] * 64;
        }
        s->dmc_length -= bytes;
        s->dmc_address = (s->dmc_address + bytes) | 0x8000;
    }
    uint32_t rest = s->next[4];
    for (;;)
    {
        // The set of sounding channels only changes with a quarter frame.
        uint32_t end = at[5] < to ? at[5] : to;
        for (int c = 0; c < 2; c++)
        {
            step[c] = (s->period[c] + 1) * s->unit >> 3;
            at[c] = s->length[c] && s->period[c] >= 8 ? begin + s->next[c] : ~0u;
        }
        step[2] = ((s->reg[10] | (s->reg[11] & 7) << 8) + 1) * s->unit >> 4;
        at[2] = s->length[2] && s->linear && step[2] >= FAST / 32 ? begin + s->next[2] : ~0u;
        at[3] = m && s->length[3] ? begin + s->next[3] : ~0u;
        at[4] = m && (s->dmc_length || s->dmc_left || s->dmc_bits) ? begin + s->next[4] : ~0u;
        for (int c = 0; c < 3 && !m; c++)
        {
            if (at[c] == ~0u) continue;
            uint32_t n = chip_pass(&s->next[c], step[c], end - begin);
            if (c == 2) s->tri = (s->tri + n) & 31;
            else s->at[c] = (s->at[c] + n) & 7;
            at[c] = end + s->next[c];
        }
        for (;;)
        {
            int e = 0;
            for (int i = 1; i < 5; i++)
                if (at[i] < at[e]) e = i;
            uint32_t t = at[e];
            if (t >= end) break;
            at[e] += step[e];
            if (e < 2) s->at[e] = (s->at[e] + 1) & 7, nes_put(s, m, t, true);
            else
            {
                if (e == 2) s->tri = (s->tri + 1) & 31;
                else if (e == 3) s->lfsr = s->lfsr >> 1 | ((s->lfsr ^ s->lfsr >> (s->reg[14] & 128 ? 6 : 1)) & 1) << 14;
                else
                {
                    nes_sample(s);
                    if (!s->dmc_length && !s->dmc_bits && !(s->reg[16] & 64)) s->dmc_left = 0, at[4] = ~0u;
                }
                nes_put(s, m, t, false);
            }
        }
        for (int i = 0; i < 5; i++) s->next[i] = at[i] == ~0u ? 0 : at[i] - end;
        begin = end;
        if (at[5] >= to) break;
        nes_quarter(s);
        nes_put(s, m, end, true);
        nes_put(s, m, end, false);
        at[5] += step[5];
    }
    if (!m) s->next[4] = rest;
    s->next[5] = at[5] - to;
}

static void nes_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    nes_t *s = state;
    if (reg >= 0x40 && reg < 0x80) { s->wave[reg - 0x40] = data & 63; return; }
    if (reg >= 0x20)
    {
        // $4080 to $409E, and $4023 as 3F.
        reg -= 0x20;
        if (reg >= 16) return;
        s->fds_reg[reg] = data;
        if ((reg == 0 || reg == 4) && data & 128) s->fds_gain[reg >> 2] = data & 63;
        if (reg == 0 || reg == 4) s->env_next[reg >> 2] = 0;
        if (reg == 3 && data & 128) s->fds_at = 0, chip_set(m, &s->v[2], t, 0);
        if (reg == 5) s->fm_pos = (int8_t)(data << 1) >> 1;
        if (reg == 7 && data & 128) s->fm_phase = 0;
        if (reg == 8 && s->fds_reg[7] & 128)
        {
            memmove(s->fm, s->fm + 1, 31);
            s->fm[31] = data & 7;
        }
        if (reg == 9) s->fds_hold = data >> 7;
        return;
    }
    s->reg[reg] = data;
    unsigned c = reg >> 2;
    if (reg < 16 && (reg & 3) == 3 && s->reg[0x15] >> c & 1) s->length[c] = nes_lengths[data >> 3];
    switch (reg)
    {
    case 1: case 5: s->sweep[c] |= 128; break;
    case 2: case 6: s->period[c] = (s->period[c] & 0x700) | data; break;
    case 3: case 7:
        s->period[c] = (s->period[c] & 255) | (data & 7) << 8;
        s->at[c] = 0;
        s->start |= 1 << c;
        break;
    case 11: s->reload = 1; break;
    case 15: s->start |= 8; break;
    case 17:
        // A step has 16 bits. In two parts it always fits.
        s->dmc = (s->dmc + (data & 127)) >> 1;
        nes_put(s, m, t, false);
        s->dmc = data & 127;
        break;
    case 0x15:
        for (int i = 0; i < 4; i++) if (!(data >> i & 1)) s->length[i] = 0;
        if (!(data & 16)) s->dmc_length = 0;
        else if (!s->dmc_length)
        {
            s->dmc_address = 0xc000 + s->reg[18] * 64;
            s->dmc_length = s->reg[19] * 16 + 1;
        }
        break;
    case 0x17:
        s->step = 0;
        s->next[5] = s->frame;
        if (data & 128) s->step = 4, nes_quarter(s);
        break;
    }
    nes_put(s, m, t, true);
    nes_put(s, m, t, false);
}

unsigned nes_status(const void *state)
{
    const nes_t *s = state;
    unsigned on = s->dmc_length ? 16 : 0;
    for (int c = 0; c < 4; c++) if (s->length[c]) on |= 1 << c;
    return on;
}

unsigned nes_fds_read(const void *state, unsigned reg)
{
    const nes_t *s = state;
    if (reg < 0x80) return s->wave[reg & 63] | 0x40;
    return reg == 0x90 ? s->fds_gain[0] | 0x40 : reg == 0x92 ? s->fds_gain[1] | 0x40 : 0x40;
}

static unsigned nes_levels(const void *state, uint8_t *out)
{
    const nes_t *s = state;
    for (int c = 0; c < 4; c++)
    {
        unsigned r = s->reg[c * 4], v = c == 2 ? s->linear ? 15 : 0 : r & 16 ? r & 15 : s->decay[c];
        out[c] = s->length[c] && (c > 1 || s->period[c] > 7) ? decoder_level(v, 4) : 0;
    }
    out[4] = s->dmc_length ? 120 : 0;
    if (!s->fds) return 5;
    out[5] = s->fds_reg[3] & 128 ? 0 : decoder_level(s->fds_gain[0], 5);
    return 6;
}

const chip_ops_t nes_ops = {.size = sizeof(nes_t), .init = nes_init, .write = nes_write, .run = nes_run,
    .levels = nes_levels};

// --- Game Boy ---------------------------------------------------------------------------

typedef struct {
    uint32_t unit, frame, next[5];  // Time of 16 clocks, of a sequencer step
    uint16_t freq[3], shadow, lfsr, length[4];
    uint8_t reg[0x30], on, vol[4], timer[4], at[3], step, sweep_timer, sweep_on;
    uint8_t done;                   // Envelopes that have reached their end
    uint16_t noise;
    int32_t scale;
    pair_t v[4];
} dmg_t;

static void dmg_init(void *state, const setup_t *u)
{
    dmg_t *s = state;
    s->unit = chip_time(u, 16);
    s->frame = chip_time(u, 8192);
    s->scale = chip_level(u, 65536) * 8 / 15;       // 15 * 256 * 8 levels
    s->reg[0x14] = 0x77;
    s->reg[0x15] = 0xff;
    s->reg[0x16] = 0x80;
    s->noise = 256;
    s->lfsr = 0x7fff;
    for (int c = 0; c < 4; c++) pair_init(&s->v[c]);
}

static void dmg_put(dmg_t *s, mix_t *m, uint32_t t, int c)
{
    static const uint8_t duty[4] = {0x80, 0x81, 0xe1, 0x7e};
    int level = 0;                                  // 0..15 in 1/256
    if (s->on >> c & 1)
    {
        if (c < 2) level = duty[s->reg[c * 5 + 1] >> 6] >> s->at[c] & 1 ? s->vol[c] << 8 : 0;
        else if (c == 2)
        {
            unsigned v = s->reg[0x20 + (s->at[2] >> 1)], shift = s->reg[12] >> 5 & 3;
            v = s->at[2] & 1 ? v & 15 : v >> 4;
            level = shift ? v << 8 >> (shift - 1) : 0;
        }
        else level = s->vol[3] * (s->lfsr & 1 ? 256 - s->noise : s->noise);
    }
    unsigned pan = s->reg[0x15] >> c, master = s->reg[0x14];
    int l = pan & 16 ? level * ((master >> 4 & 7) + 1) : 0, r = pan & 1 ? level * ((master & 7) + 1) : 0;
    pair_set(m, &s->v[c], t, l * s->scale >> 14, r * s->scale >> 14);
}

static void dmg_sweep(dmg_t *s, bool apply)
{
    unsigned shift = s->reg[0] & 7, change = s->shadow >> shift;
    unsigned next = s->reg[0] & 8 ? s->shadow - change : s->shadow + change;
    if (next > 2047) s->on &= ~1;
    else if (apply && shift) s->shadow = s->freq[0] = next;
}

static void dmg_clock(dmg_t *s)
{
    s->step = (s->step + 1) & 7;
    if (!(s->step & 1))
        for (int c = 0; c < 4; c++)
            if (s->reg[c * 5 + 4] & 64 && s->length[c] && !--s->length[c]) s->on &= ~(1 << c);
    if ((s->step & 3) == 2 && s->sweep_on && s->sweep_timer && !--s->sweep_timer)
    {
        unsigned time = s->reg[0] >> 4 & 7;
        s->sweep_timer = time ? time : 8;
        if (time) dmg_sweep(s, true), dmg_sweep(s, false);
    }
    if (s->step != 7) return;
    for (int c = 0; c < 4; c++)
    {
        unsigned r = s->reg[c * 5 + 2];
        if (c == 2 || !s->timer[c] || --s->timer[c]) continue;
        s->timer[c] = r & 7 ? r & 7 : 8;
        if (!(r & 7)) continue;
        if (s->vol[c] == (r & 8 ? 15 : 0)) s->done |= 1 << c;
        else s->vol[c] += r & 8 ? 1 : -1;
    }
}

static void dmg_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    dmg_t *s = state;
    uint32_t tick = from + s->next[4], begin = from;
    for (;;)
    {
        uint32_t end = tick < to ? tick : to;
        for (int c = 0; c < (m ? 4 : 3); c++)
        {
            if (!(s->on >> c & 1) || (c == 2 ? !(s->reg[12] & 0x60) : !s->vol[c])) continue;
            uint32_t step, t = begin + s->next[c];
            unsigned stride = 1;
            if (c < 2) step = (2048 - s->freq[c]) * s->unit >> 2;
            else if (c == 2) step = (2048 - s->freq[2]) * s->unit >> 3, stride = wave_stride(&step, 32);
            else
            {
                unsigned r = s->reg[0x12], div = r & 7;
                step = (div ? div * s->unit : s->unit / 2) << (r >> 4);
                if (r >> 4 > 13) continue;
                s->noise = noise_stride(&step);
            }
            if (c < 2 && step < FAST / 8) continue;
            if (!m)
            {
                s->at[c] = (s->at[c] + chip_pass(&s->next[c], step, end - begin) * stride) & (c == 2 ? 31 : 7);
                continue;
            }
            for (; t < end; t += step)
            {
                if (c < 2) s->at[c] = (s->at[c] + 1) & 7;
                else if (c == 2) s->at[2] = (s->at[2] + stride) & 31;
                else
                {
                    unsigned in = (s->lfsr ^ s->lfsr >> 1) & 1;
                    s->lfsr = s->lfsr >> 1 | in << 14;
                    if (s->reg[0x12] & 8) s->lfsr = (s->lfsr & ~64) | in << 6;
                }
                dmg_put(s, m, t, c);
            }
            s->next[c] = t - end;
        }
        begin = end;
        if (tick >= to) break;
        dmg_clock(s);
        for (int c = 0; c < 4; c++) dmg_put(s, m, end, c);
        tick += s->frame;
    }
    s->next[4] = tick - to;
}

static void dmg_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    dmg_t *s = state;
    if (reg >= 0x30) return;
    unsigned old = s->reg[reg];
    s->reg[reg] = data;
    if (reg >= 0x20 || (reg >= 0x17)) return;
    if (reg == 0x16 && !(data & 128)) s->on = 0;
    unsigned c = reg / 5, r = reg % 5;
    if (reg < 20)
    {
        if (r == 1) s->length[c] = c == 2 ? 256 - data : 64 - (data & 63);
        if (c < 3 && r == 3) s->freq[c] = (s->freq[c] & 0x700) | data;
        if (c < 3 && r == 4) s->freq[c] = (s->freq[c] & 255) | (data & 7) << 8;
        if (c == 2 ? r == 0 && !(data & 128) : r == 2 && !(data & 0xf8)) s->on &= ~(1 << c);
        if (r == 2 && c != 2 && s->on >> c & 1)
        {
            // The volume of a note that sounds changes in an odd way, which some
            // programs use to set it.
            unsigned v = s->vol[c];
            if (!(old & 7) && !(s->done >> c & 1)) v++;
            else if (!(old & 8)) v += 2;
            if ((old ^ data) & 8) v = 16 - v;
            s->vol[c] = v & 15;
        }
        if (r == 4 && data & 128)
        {
            unsigned env = s->reg[c * 5 + 2];
            s->done &= ~(1 << c);
            if (c == 2 ? s->reg[10] & 128 : env & 0xf8) s->on |= 1 << c;
            if (!s->length[c]) s->length[c] = c == 2 ? 256 : 64;
            s->vol[c] = env >> 4;
            s->timer[c] = env & 7 ? env & 7 : 8;
            if (c == 3) s->lfsr = 0x7fff;
            if (c == 2) s->at[2] = 0;
            if (c == 0)
            {
                unsigned time = s->reg[0] >> 4 & 7;
                s->shadow = s->freq[0];
                s->sweep_timer = time ? time : 8;
                s->sweep_on = time || s->reg[0] & 7;
                if (s->reg[0] & 7) dmg_sweep(s, false);
            }
        }
        dmg_put(s, m, t, c);
        return;
    }
    for (int i = 0; i < 4; i++) dmg_put(s, m, t, i);
}

unsigned dmg_status(const void *state)
{
    const dmg_t *s = state;
    return (s->reg[0x16] & 128) | 0x70 | s->on;
}

static unsigned dmg_levels(const void *state, uint8_t *out)
{
    const dmg_t *s = state;
    for (int c = 0; c < 4; c++)
    {
        unsigned wave = s->reg[12] >> 5 & 3, v = c == 2 ? wave ? 30 >> wave : 0 : s->vol[c];
        out[c] = s->on >> c & 1 ? decoder_level(v, 4) : 0;
    }
    return 4;
}

const chip_ops_t dmg_ops = {.size = sizeof(dmg_t), .init = dmg_init, .write = dmg_write, .run = dmg_run,
    .levels = dmg_levels};

// --- HuC6280 --------------------------------------------------------------------------------

typedef struct {
    uint32_t done;                  // Time in this block it has reached
    uint32_t next, noise_next, step, lfsr;
    uint16_t period, high;
    uint8_t control, balance, noise, at, fill, dda, stride, wave[32];
    int16_t side[2];                // Levels of both sides
    pair_t v;
} huc_voice_t;

typedef struct {
    uint8_t select;                 // First: vgm.c looks at it
    uint8_t balance, lfo_speed, lfo;
    uint32_t unit;                  // Time of 16 clocks
    huc_voice_t ch[6];
    int16_t level[32];
} huc_t;

static inline bool huc_noisy(const huc_voice_t *h, int c) { return c >= 4 && h->noise & 128; }

static void huc_pitch(huc_t *s, int c)
{
    huc_voice_t *h = &s->ch[c];
    h->stride = 1;
    if (huc_noisy(h, c))
    {
        unsigned n = 31 - (h->noise & 31);
        h->step = n ? n * 4 * s->unit : 2 * s->unit;
        h->high = noise_stride(&h->step);
        return;
    }
    h->step = (h->period ? h->period : 4096) * s->unit >> 4;
    if (c || !(s->lfo & 3) || s->lfo & 128) h->stride = wave_stride(&h->step, 32);
}

static void huc_sides(huc_t *s, int c)
{
    huc_voice_t *h = &s->ch[c];
    for (int k = 0; k < 2; k++)
    {
        unsigned shift = k ? 0 : 4;
        unsigned att = 31 - (h->control & 31) + 2 * (30 - (h->balance >> shift & 15) - (s->balance >> shift & 15));
        h->side[k] = h->control & 128 && att < 31 ? s->level[att] : 0;
    }
}

static void huc_init(void *state, const setup_t *u)
{
    huc_t *s = state;
    s->unit = chip_time(u, 16);
    // Steps of 1.5 dB.
    uint32_t v = 65536;
    for (int i = 0; i < 31; i++, v = v * 55142ull >> 16) s->level[i] = chip_level(u, v);
    s->balance = 0xff;
    for (int c = 0; c < 6; c++)
    {
        s->ch[c].lfsr = 1, s->ch[c].balance = 0xff, s->ch[c].high = 256;
        pair_init(&s->ch[c].v);
        huc_pitch(s, c);
    }
}

static inline void huc_put(mix_t *m, uint32_t t, huc_voice_t *h, bool noise)
{
    int wave = 0;                                   // -16..15 in 1/16
    if (h->control & 64) wave = (h->dda - 16) * 16;
    else if (noise) wave = (h->lfsr & 1 ? h->high : 256 - h->high) * 2 - 256;
    else if (h->stride == 1) wave = (h->wave[h->at] - 16) * 16;
    else
    {
        for (unsigned i = 0; i < h->stride; i++) wave += h->wave[(h->at + i) & 31] - 16;
        wave = wave * 16 >> (31 - __builtin_clz(h->stride));
    }
    int l = wave * h->side[0] >> 9;
    if (h->side[0] == h->side[1] && !(h->v.v[1].level | h->v.v[2].level)) chip_set(m, &h->v.v[0], t, l);
    else pair_set(m, &h->v, t, l, wave * h->side[1] >> 9);
}

// One voice up to a time. Each only waits for its own registers.
static void huc_voice(huc_t *s, mix_t *m, int c, uint32_t to)
{
    huc_voice_t *h = &s->ch[c];
    uint32_t from = h->done, step = h->step;
    if (to <= from) return;
    h->done = to;
    if ((h->control & 0xc0) != 128 || !step || (c == 1 && s->lfo & 3)) return;
    bool noise = huc_noisy(h, c), bent = !c && s->lfo & 3 && !(s->lfo & 128);
    if (!m || (!(h->side[0] | h->side[1]) && !bent))
    {
        if (!noise) h->at = (h->at + chip_pass(&h->next, step, to - from) * h->stride) & 31;
        return;
    }
    uint32_t t = from + h->next;
    for (; t < to; t += step)
    {
        if (noise)
        {
            uint32_t r = h->lfsr;
            h->lfsr = r >> 1 | ((r ^ r >> 1 ^ r >> 11 ^ r >> 12 ^ r >> 17) & 1) << 17;
        }
        else h->at = (h->at + h->stride) & 31;
        if (bent)
        {
            // Channel 2 plays its wave into the pitch of channel 1.
            uint32_t slow = (s->ch[1].period ? s->ch[1].period : 4096) * (s->lfo_speed ? s->lfo_speed : 256u);
            uint32_t pass = slow * s->unit >> 4;
            s->ch[1].next += step;
            while (pass && s->ch[1].next >= pass) s->ch[1].next -= pass, s->ch[1].at = (s->ch[1].at + 1) & 31;
            int p = (int)(h->period ? h->period : 4096) + (s->ch[1].wave[s->ch[1].at] - 16) * (1 << (((s->lfo & 3) - 1) * 2));
            step = (p < 1 ? 1 : p) * s->unit >> 4;
            if (step < 1 << (STEP_TIME - 3)) step = 1 << (STEP_TIME - 3);
        }
        huc_put(m, t, h, noise);
    }
    h->next = t - to;
}

static void huc_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    huc_t *s = state;
    (void)from;
    for (int c = 0; c < 6; c++) huc_voice(s, m, c, to), s->ch[c].done = 0;
}

static void huc_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    huc_t *s = state;
    int c = s->select;
    switch (reg & 15)
    {
    case 0: s->select = data & 7; return;
    case 1:
        if (s->balance == data) return;
        s->balance = data;
        for (int i = 0; i < 6; i++)
        {
            if (m) huc_voice(s, m, i, t);
            huc_sides(s, i);
            if (s->ch[i].control & 128) huc_put(m, t, &s->ch[i], huc_noisy(&s->ch[i], i));
        }
        return;
    case 8: case 9:
        huc_voice(s, m, 0, t);
        huc_voice(s, m, 1, t);
        if (reg & 1) s->lfo = data, huc_pitch(s, 0);
        else s->lfo_speed = data;
        return;
    }
    if (c >= 6) return;
    huc_voice_t *h = &s->ch[c];
    if (c == 1 && s->lfo & 3) huc_voice(s, m, 0, t);
    switch (reg & 15)
    {
    case 2: case 3:
        data = reg & 1 ? (h->period & 0xff) | (data & 15) << 8 : (h->period & 0xf00) | data;
        if (h->period == data) return;
        huc_voice(s, m, c, t);
        h->period = data;
        huc_pitch(s, c);
        return;
    case 4:
        if (h->control == data) return;
        // Without sound the volume is of no interest.
        if (m || (h->control ^ data) & 0xc0) huc_voice(s, m, c, t);
        if (h->control & 64 && !(data & 64)) h->fill = 0;
        if ((data & 128) && !(h->control & 128)) h->at = 0;
        h->control = data;
        huc_sides(s, c);
        break;
    case 5:
        if (h->balance == data) return;
        if (m) huc_voice(s, m, c, t);
        h->balance = data;
        huc_sides(s, c);
        break;
    case 6:
        data &= 31;
        if (h->control & 64) { h->dda = data; break; }
        if (m) huc_voice(s, m, c, t);
        h->wave[h->fill] = data;
        if (!(h->control & 128)) h->fill = (h->fill + 1) & 31;
        return;
    case 7:
        if (h->noise == data) return;
        huc_voice(s, m, c, t);
        h->noise = data;
        huc_pitch(s, c);
        break;
    default: return;
    }
    huc_put(m, t, h, huc_noisy(h, c));
}

static unsigned huc_levels(const void *state, uint8_t *out)
{
    const huc_t *s = state;
    for (int c = 0; c < 6; c++)
    {
        unsigned l = s->ch[c].balance >> 4, r = s->ch[c].balance & 15, att = 31 - (s->ch[c].control & 31) + 2 * (15 - (l > r ? l : r));
        out[c] = s->ch[c].control & 128 && att < 31 ? decoder_level(s->level[att], 13) : 0;
    }
    return 6;
}

const chip_ops_t huc6280_ops = {.size = sizeof(huc_t), .init = huc_init, .write = huc_write, .run = huc_run,
    .levels = huc_levels, .lazy = 1};

// --- WonderSwan ---------------------------------------------------------------------------------

typedef struct {
    uint32_t unit, next[4], sweep_unit, sweep_next;
    uint8_t reg[32], at[4], sweep;
    uint16_t lfsr, high;
    int32_t scale;
    pair_t v[4];
    uint8_t ram[0x4000];
} wswan_t;

static void wswan_init(void *state, const setup_t *u)
{
    wswan_t *s = state;
    s->unit = chip_time(u, 16);
    s->sweep_unit = chip_time(u, 8192);
    s->scale = chip_level(u, 65536) * 256 / 225;
    s->high = 256;
    for (int c = 0; c < 4; c++) pair_init(&s->v[c]);
}

static void wswan_put(wswan_t *s, mix_t *m, uint32_t t, int c, unsigned stride)
{
    unsigned control = s->reg[0x10], vol = s->reg[8 + c];
    int l = 0, r = 0;
    if (c == 1 && control & 32)
    {
        // Samples in the volume register, 0, 1/2 or 1 for each side.
        static const uint8_t gain[4] = {0, 2, 1, 1};
        unsigned g = s->reg[0x14];
        l = vol * gain[(g >> 2 & 1) | (g >> 2 & 2)] * 8;
        r = vol * gain[(g & 1) | (g & 2)] * 8;
        if (g & 4) l = vol * 16; else if (g & 8) l = vol * 8;
        if (g & 1) r = vol * 16; else if (g & 2) r = vol * 8;
    }
    else if (control >> c & 1)
    {
        unsigned sum = 0;
        if (c == 3 && control & 128) sum = 15 * (s->lfsr & 1 ? s->high : 256u - s->high) >> 4;
        else
        {
            const uint8_t *wave = s->ram + ((s->reg[15] << 6 | c << 4) & 0x3fff);
            for (unsigned i = 0; i < stride; i++)
            {
                unsigned at = (s->at[c] + i) & 31;
                sum += wave[at >> 1] >> (at & 1 ? 4 : 0) & 15;
            }
            sum = sum * 16 >> (31 - __builtin_clz(stride));
        }
        l = sum * (vol >> 4), r = sum * (vol & 15);
    }
    pair_set(m, &s->v[c], t, l * s->scale >> 12, r * s->scale >> 12);
}

static void wswan_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    wswan_t *s = state;
    unsigned control = s->reg[0x10];
    if (control & 64 && s->reg[12])
    {
        uint32_t step = ((s->reg[13] & 31) + 1) * s->sweep_unit, t = from + s->sweep_next;
        for (; t < to; t += step)
        {
            unsigned f = ((s->reg[4] | s->reg[5] << 8) + (int8_t)s->reg[12]) & 0x7ff;
            s->reg[4] = f, s->reg[5] = f >> 8;
        }
        s->sweep_next = t - to;
    }
    for (int c = 0; c < 4; c++)
    {
        if (!(control >> c & 1) || !s->reg[8 + c] || (c == 1 && control & 32)) continue;
        unsigned f = (s->reg[c * 2] | s->reg[c * 2 + 1] << 8) & 0x7ff;
        uint32_t step = (2048 - f) * s->unit >> 4, t = from + s->next[c];
        unsigned stride = 1;
        bool noise = c == 3 && control & 128;
        if (noise) s->high = noise_stride(&step);
        else stride = wave_stride(&step, 32);
        if (!m)
        {
            if (!noise) s->at[c] = (s->at[c] + chip_pass(&s->next[c], step, to - from) * stride) & 31;
            continue;
        }
        for (; t < to; t += step)
        {
            if (noise)
            {
                static const uint8_t taps[8] = {14, 10, 13, 4, 8, 6, 9, 11};
                unsigned r = s->lfsr;
                s->lfsr = (r << 1 | (~(r >> 7 ^ r >> taps[s->reg[14] & 7]) & 1)) & 0x7fff;
            }
            else s->at[c] = (s->at[c] + stride) & 31;
            wswan_put(s, m, t, c, stride);
        }
        s->next[c] = t - to;
    }
}

static void wswan_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    wswan_t *s = state;
    if (port) { s->ram[reg & 0x3fff] = data; return; }
    if (reg >= 0x80) reg -= 0x80;
    if (reg >= 32) return;
    s->reg[reg] = data;
    if (reg == 14 && data & 8) s->lfsr = 0;
    if (reg == 0x10 || reg == 0x14) for (int c = 0; c < 4; c++) wswan_put(s, m, t, c, 1);
    else if (reg >= 8 && reg < 12) wswan_put(s, m, t, reg - 8, 1);
}

static unsigned wswan_levels(const void *state, uint8_t *out)
{
    const wswan_t *s = state;
    for (int c = 0; c < 4; c++)
    {
        unsigned v = s->reg[8 + c], l = v >> 4, r = v & 15;
        out[c] = c == 1 && s->reg[0x10] & 32 ? decoder_level(v > 128 ? v - 128 : 128 - v, 7) :
            s->reg[0x10] >> c & 1 ? decoder_level(l > r ? l : r, 4) : 0;
    }
    return 4;
}

const chip_ops_t wswan_ops = {.size = sizeof(wswan_t), .init = wswan_init, .write = wswan_write, .run = wswan_run,
    .levels = wswan_levels};

// --- POKEY ------------------------------------------------------------------------------------------

typedef struct {
    uint32_t unit, next[4], lfsr, clock[4], cut[2];
    uint8_t reg[16], bit[4], held[2];       // held: what the high-pass filters take away
    int16_t level[16];
    voice_t v[4];
} pokey_t;

static void pokey_init(void *state, const setup_t *u)
{
    pokey_t *s = state;
    s->unit = chip_time(u, 16);
    s->lfsr = 0x1ffff;
    s->reg[15] = 3;
    for (int i = 0; i < 16; i++) s->level[i] = chip_level(u, 65536 * i / 15);
    for (int c = 0; c < 4; c++) s->v[c].pan = u->extra;
}

static void pokey_put(pokey_t *s, mix_t *m, uint32_t t, int c)
{
    unsigned control = s->reg[c * 2 + 1], bit = c < 2 ? s->bit[c] ^ s->held[c] : s->bit[c];
    chip_set(m, &s->v[c], t, control & 16 || bit ? s->level[control & 15] : 0);
}

// Clocks of a channel's divider.
static unsigned pokey_period(const pokey_t *s, int c)
{
    unsigned all = s->reg[8], low = s->reg[c * 2], fast = c == 0 ? all & 64 : c == 2 ? all & 32 : 0;
    if (c == 1 ? all & 16 : c == 3 ? all & 8 : 0)
    {
        low = low << 8 | s->reg[c * 2 - 2];
        if (all & (c == 1 ? 64 : 32)) return low + 7;
    }
    else if (fast) return low + 4;
    return (low + 1) * (all & 1 ? 114 : 28);
}

static void pokey_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    // The short shift registers by position.
    static const uint32_t poly4 = 0x1b07 | 1 << 14, poly5 = 0x167c6ea1;
    pokey_t *s = state;
    if (!(s->reg[15] & 3)) return;
    unsigned all = s->reg[8];
    for (int c = 0; c < 4; c++)
    {
        unsigned control = s->reg[c * 2 + 1], period = pokey_period(s, c);
        if (!(control & 15) || control & 16) continue;
        uint32_t step = (uint64_t)period * s->unit >> 4, t = from + s->next[c];
        bool tone = (control & 0xa0) == 0xa0;
        if (tone && step < FAST) continue;
        if (!tone) while (step < 1 << (STEP_TIME - 2)) step *= 2, period *= 2;
        if (!m)
        {
            uint32_t n = chip_pass(&s->next[c], step, to - from);
            s->clock[c] += n * period;
            if (tone) s->bit[c] ^= n & 1;
            continue;
        }
        // Channels 3 and 4 clock the filters of 1 and 2.
        uint32_t pass = 0, u = to;
        if (c < 2 && all & 4 >> c)
        {
            pass = (uint64_t)pokey_period(s, c + 2) * s->unit >> 4;
            while (pass < 1 << (STEP_TIME - 2)) pass *= 2;
            u = from + s->cut[c];
        }
        for (; t < to; t += step)
        {
            for (; u <= t; u += pass) if (s->held[c] != s->bit[c]) s->held[c] = s->bit[c], pokey_put(s, m, u, c);
            s->clock[c] += period;
            if (!(control & 128) && !(poly5 >> s->clock[c] % 31 & 1)) continue;
            if (control & 32) s->bit[c] ^= 1;
            else if (control & 64) s->bit[c] = poly4 >> s->clock[c] % 15 & 1;
            else
            {
                for (int i = 0; i < 3; i++)
                {
                    unsigned in = (s->lfsr ^ s->lfsr >> 5) & 1;
                    s->lfsr = s->lfsr >> 1 | in << (all & 128 ? 8 : 16);
                }
                s->bit[c] = s->lfsr & 1;
            }
            pokey_put(s, m, t, c);
        }
        s->next[c] = t - to;
        if (!pass) continue;
        for (; u < to; u += pass) if (s->held[c] != s->bit[c]) s->held[c] = s->bit[c], pokey_put(s, m, u, c);
        s->cut[c] = u - to;
    }
}

static void pokey_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    pokey_t *s = state;
    if (reg > 15) return;
    s->reg[reg] = data;
    if (reg == 8)
    {
        if (data & 128) s->lfsr &= 511, s->lfsr |= 1;
        for (int c = 0; c < 2; c++) if (!(data & 4 >> c)) s->held[c] = 0, s->cut[c] = 0;
    }
    if (reg == 9) memset(s->next, 0, sizeof(s->next)), memset(s->cut, 0, sizeof(s->cut));
    if (reg < 8 && reg & 1) pokey_put(s, m, t, reg >> 1);
}

static unsigned pokey_levels(const void *state, uint8_t *out)
{
    const pokey_t *s = state;
    for (int c = 0; c < 4; c++) out[c] = decoder_level(s->reg[c * 2 + 1] & 15, 4);
    return 4;
}

const chip_ops_t pokey_ops = {.size = sizeof(pokey_t), .init = pokey_init, .write = pokey_write, .run = pokey_run,
    .levels = pokey_levels};

// --- PWM of the 32X ----------------------------------------------------------------------------------

typedef struct { int32_t full; uint16_t cycle, value[2]; pair_t v; } pwm_t;

static void pwm_init(void *state, const setup_t *u)
{
    pwm_t *s = state;
    s->full = chip_scale(u);
    pair_init(&s->v);
}

static void pwm_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    pwm_t *s = state;
    data &= 0xfff;
    if (reg == 1) s->cycle = data;
    if (reg != 2 && reg != 3 && reg != 4) return;
    if (reg != 3) s->value[0] = data;
    if (reg != 2) s->value[1] = data;
    int cycle = s->cycle ? s->cycle : 1024, side[2];
    for (int k = 0; k < 2; k++)
    {
        // Zero stands for no sound, not for the lowest level.
        int v = s->value[k] ? (int)s->value[k] - cycle / 2 : 0;
        if (v > cycle / 2) v = cycle / 2;
        side[k] = chip_clip(v * 2 * s->full / cycle);
    }
    pair_set(m, &s->v, t, side[0], side[1]);
}

static void pwm_run(void *state, mix_t *m, uint32_t from, uint32_t to) { (void)state, (void)m, (void)from, (void)to; }

static unsigned pwm_levels(const void *state, uint8_t *out)
{
    const pwm_t *s = state;
    int cycle = s->cycle ? s->cycle : 1024;
    for (int k = 0; k < 2; k++)
    {
        int v = s->value[k] ? (int)s->value[k] * 2 - cycle : 0;
        out[k] = decoder_level(((v < 0 ? -v : v) << 12) / cycle, 12);
    }
    return 2;
}

const chip_ops_t pwm_ops = {.size = sizeof(pwm_t), .init = pwm_init, .write = pwm_write, .run = pwm_run,
    .levels = pwm_levels};
