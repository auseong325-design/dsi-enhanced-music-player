// Chips that play samples from memory: SegaPCM, RF5C68 and RF5C164, C140,
// K054539, K053260, OKIM6295, OKIM6258, uPD7759, QSound and the ADPCM-A part of
// the YM2610. Written from data sheets and hardware notes.
#include <string.h>
#include "chips.h"

static inline int clip(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

// Bytes of one voice, looked up again only when it leaves a block.
typedef struct { const uint8_t *p; uint32_t base, left; } view_t;

static inline int view_at(view_t *w, const rom_t *rom, uint32_t at, int silence)
{
    if (at - w->base >= w->left)
    {
        w->base = at;
        w->p = rom_at(rom, at, &w->left);
    }
    return w->p ? w->p[at - w->base] : silence;
}

// Steps from a position to an end at or after it, at most n.
static int steps_to(uint32_t way, uint32_t step, int n)
{
    return way > (uint64_t)step * n ? n : (way + step - 1) / step;
}

// n 8-bit samples from an address, with 16 fraction bits. A block of memory at
// a time.
static void fetch(int16_t *out, const rom_t *rom, uint32_t address, uint32_t frac, uint32_t step, unsigned flip, int n)
{
    while (n)
    {
        uint32_t left;
        const uint8_t *p = rom_at(rom, address, &left);
        if (left > 0x8000) left = 0x8000;
        int k = step ? steps_to((left << 16) - frac, step, n) : n;
        if (p) pcm_fetch(out, p, frac, step, flip, k);
        else memset(out, 0, k * sizeof(*out));
        frac += step * k;
        address += frac >> 16;
        frac &= 0xffff;
        out += k;
        n -= k;
    }
}

// --- SegaPCM --------------------------------------------------------------------

typedef struct {
    const rom_t *rom;
    uint8_t mask, shift, low[16], reg[256];
} sega_t;

static uint32_t sega_rate(const setup_t *u) { return u->clock / 128; }

static void sega_init(void *state, const setup_t *u)
{
    sega_t *s = state;
    s->rom = u->rom;
    s->shift = u->extra & 15;
    s->mask = 0x70 | (u->extra >> 16 & 0xfc);
    memset(s->reg, 0xff, sizeof(s->reg));
}

static void sega_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    ((sega_t *)state)->reg[reg & 255] = data;
}

static unsigned sega_render(void *state, int32_t *const *bus, int n)
{
    sega_t *s = state;
    unsigned used = 0;
    for (int c = 0; c < 16; c++)
    {
        uint8_t *r = s->reg + c * 8;
        if (r[0x86] & 1) continue;
        uint32_t at = (uint32_t)r[0x85] << 16 | r[0x84] << 8 | s->low[c], loop = (uint32_t)r[5] << 16 | r[4] << 8;
        uint32_t bank = (uint32_t)(r[0x86] & s->mask) << s->shift;
        unsigned end = (r[6] + 1) & 255, step = r[7];
        int l = r[2] & 127, right = r[3] & 127;
        int16_t v[SIDE_CHUNK];
        for (int i = 0, k; i < n; i += k)
        {
            if (at >> 16 == end)
            {
                if (r[0x86] & 2) { r[0x86] |= 1; break; }
                at = loop;
            }
            // The end is only seen on a page border. A loop to it stands still.
            bool stay = at >> 16 == end;
            uint32_t way = ((end << 16) - at) & 0xffffff, wrap = 0x1000000 - at;
            k = step && !stay ? steps_to(way < wrap ? way : wrap, step, n - i) : n - i;
            fetch(v, s->rom, bank + (at >> 8), (at & 255) << 8, stay ? 0 : step << 8, 128, k);
            pcm_mix(bus[1] + i, bus[2] + i, v, l << 8, right << 8, k);
            at = (at + (stay ? step : step * k)) & 0xffffff;
        }
        r[0x85] = at >> 16;
        r[0x84] = at >> 8;
        s->low[c] = r[0x86] & 1 ? 0 : at;
        used = 6;
    }
    return used;
}

static void sega_skip(void *state, uint32_t n)
{
    sega_t *s = state;
    for (int c = 0; c < 16; c++)
    {
        uint8_t *r = s->reg + c * 8;
        if (r[0x86] & 1 || !r[7]) continue;
        uint32_t at = (uint32_t)r[0x85] << 16 | r[0x84] << 8 | s->low[c], loop = (uint32_t)r[5] << 16 | r[4] << 8;
        uint32_t end = ((r[6] + 1u) & 255) << 16, step = r[7], left = n;
        for (;;)
        {
            // Samples until the end, which is only seen on a page border.
            uint32_t way = ((end - at) & 0xffffff) + step - 1, need = way / step;
            if (at >> 16 == end >> 16) need = 0;
            if (need >= left) { at = (at + left * step) & 0xffffff; break; }
            left -= need;
            if (r[0x86] & 2) { r[0x86] |= 1; break; }
            at = loop;
            if (at >> 16 == end >> 16) break;
        }
        r[0x85] = at >> 16;
        r[0x84] = at >> 8;
        s->low[c] = r[0x86] & 1 ? 0 : at;
    }
}

static unsigned sega_levels(const void *state, uint8_t *out)
{
    const sega_t *s = state;
    for (int c = 0; c < 16; c++)
    {
        const uint8_t *r = s->reg + c * 8;
        unsigned l = r[2] & 127, right = r[3] & 127;
        out[c] = r[0x86] & 1 ? 0 : decoder_level(l > right ? l : right, 7);
    }
    return 16;
}

const chip_ops_t segapcm_ops = {.size = sizeof(sega_t), .init = sega_init, .write = sega_write, .render = sega_render,
    .skip = sega_skip, .native = sega_rate, .stereo = 1, .sides = 1,
    .levels = sega_levels};

// --- RF5C68 and RF5C164 -------------------------------------------------------------

typedef struct {
    const rom_t *rom;
    uint8_t on, select, bank;           // on: bit clear plays
    struct { uint32_t at; uint16_t step, loop; uint8_t env, pan, start; } ch[8];
} rf5c_t;

static uint32_t rf5c_rate(const setup_t *u) { return u->clock / 384; }

static void rf5c_init(void *state, const setup_t *u)
{
    rf5c_t *s = state;
    s->rom = u->rom;
    s->on = 0xff;
}

static void rf5c_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    rf5c_t *s = state;
    int c = s->select;
    if (port)
    {
        // Memory, in the bank of register 7. The player owns it.
        s->rom->ram[(s->bank << 12 | (reg & 0xfff)) & 0xffff] = data;
        return;
    }
    switch (reg)
    {
    case 0: s->ch[c].env = data; break;
    case 1: s->ch[c].pan = data; break;
    case 2: s->ch[c].step = (s->ch[c].step & 0xff00) | data; break;
    case 3: s->ch[c].step = (s->ch[c].step & 255) | data << 8; break;
    case 4: s->ch[c].loop = (s->ch[c].loop & 0xff00) | data; break;
    case 5: s->ch[c].loop = (s->ch[c].loop & 255) | data << 8; break;
    case 6:
        s->ch[c].start = data;
        if (s->on >> c & 1) s->ch[c].at = data << 19;
        break;
    case 7:
        if (data & 64) s->select = data & 7;
        else s->bank = data & 15;
        break;
    case 8:
        for (int i = 0; i < 8; i++)
            if (data >> i & 1) s->ch[i].at = s->ch[i].start << 19;
        s->on = data;
        break;
    }
}

static unsigned rf5c_render(void *state, int32_t *const *bus, int n)
{
    rf5c_t *s = state;
    const uint8_t *ram = s->rom->ram;
    unsigned used = 0;
    for (int c = 0; c < 8; c++)
    {
        if (s->on >> c & 1) continue;
        uint32_t at = s->ch[c].at;
        int l = (s->ch[c].pan & 15) * s->ch[c].env, r = (s->ch[c].pan >> 4) * s->ch[c].env, step = s->ch[c].step;
        int16_t buffer[SIDE_CHUNK];
        int k = 0;
        for (; k < n; k++)
        {
            int v = ram[at >> 11 & 0xffff];
            if (v == 255)
            {
                at = (uint32_t)s->ch[c].loop << 11;
                v = ram[at >> 11 & 0xffff];
                if (v == 255) break;
            }
            at += step;
            buffer[k] = (v & 128 ? v & 127 : -v) * 256;
        }
        pcm_mix(bus[1], bus[2], buffer, l << 3, r << 3, k);
        s->ch[c].at = at & 0x7ffffff;
        used = 6;
    }
    return used;
}

static void rf5c_skip(void *state, uint32_t n)
{
    rf5c_t *s = state;
    const uint8_t *ram = s->rom->ram;
    for (int c = 0; c < 8; c++)
    {
        if (s->on >> c & 1 || !s->ch[c].step) continue;
        uint32_t at = s->ch[c].at, step = s->ch[c].step, left = n;
        while (left)
        {
            if (ram[at >> 11 & 0xffff] == 255)
            {
                at = (uint32_t)s->ch[c].loop << 11;
                if (ram[at >> 11 & 0xffff] == 255) break;
            }
            // The end mark can be missed when a step is over a byte: look at
            // each sample then, else at the bytes in between.
            uint32_t count = 1;
            if (step < 2048)
            {
                uint32_t from = (at >> 11) + 1, bytes = ((at & 2047) + step * left) >> 11, end = left * step + at;
                if (bytes > 0x10000 - from) bytes = 0x10000 - from, end = 0x10000 << 11;
                const uint8_t *mark = memchr(ram + from, 255, bytes);
                if (mark) end = (uint32_t)(mark - ram) << 11;
                count = steps_to(end - at, step, left);
            }
            at = (at + count * step) & 0x7ffffff;
            left -= count;
        }
        s->ch[c].at = at;
    }
}

static unsigned rf5c_levels(const void *state, uint8_t *out)
{
    const rf5c_t *s = state;
    for (int c = 0; c < 8; c++)
    {
        unsigned l = s->ch[c].pan & 15, r = s->ch[c].pan >> 4;
        out[c] = s->on >> c & 1 ? 0 : decoder_level((l > r ? l : r) * s->ch[c].env, 12);
    }
    return 8;
}

const chip_ops_t rf5c68_ops = {.size = sizeof(rf5c_t), .init = rf5c_init, .write = rf5c_write, .render = rf5c_render,
    .skip = rf5c_skip, .native = rf5c_rate, .stereo = 1, .sides = 1,
    .levels = rf5c_levels};

// --- C140 and the 219 -------------------------------------------------------------------

typedef struct {
    const rom_t *rom;
    uint8_t type, reg[0x200];
    struct { uint32_t at; int16_t last, now; uint8_t on; } ch[24];
} c140_t;

static uint32_t c140_rate(const setup_t *u) { return u->clock < 1000000 ? u->clock : u->clock / 576; }

static void c140_init(void *state, const setup_t *u)
{
    c140_t *s = state;
    s->rom = u->rom;
    s->type = u->flags;                 // 0 System 2, 1 System 21, 2 the 219
}

static void c140_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    c140_t *s = state;
    reg &= 0x1ff;
    // The bank registers of the 219 lie at 1F8 too.
    if (reg >= 0x1f8 && s->type == 2) reg -= 8;
    s->reg[reg] = data;
    if (reg >= 0x180 || (reg & 15) != 5) return;
    s->ch[reg >> 4].on = data >> 7;
    if (data & 128) s->ch[reg >> 4].at = 0, s->ch[reg >> 4].last = s->ch[reg >> 4].now = 0;
}

static uint32_t c140_address(const c140_t *s, int c, uint32_t at)
{
    static const uint8_t bank[4] = {0xf7, 0xf1, 0xf3, 0xf5};
    uint32_t page = s->reg[c * 16 + 4];
    if (s->type == 2) return (uint32_t)(s->reg[0x100 | bank[c >> 2 & 3]] & 3) << 17 | (at & 0x1ffff);
    at |= page << 16;
    return s->type ? (at & 0x300000) >> 1 | (at & 0x7ffff) : (at & 0x200000) >> 2 | (at & 0x7ffff);
}

static int c140_value(int v, unsigned type, unsigned mode)
{
    if (!(mode & 8)) return type == 2 && mode & 64 ? -v * 16 : v * 16;
    if (type != 2)
    {
        // Three bits of exponent, five of mantissa with a sign.
        int shift = v & 7, high = v >> 3, base = shift ? 8 << shift : 0;
        int size = base + ((high < 0 ? -high : high) << (shift ? shift - 1 : 0));
        return v < 0 ? -size : size;
    }
    // The 219 packs 16 bits into 8 as well.
    int size = (((v & 15) * 2 + 33) << (v >> 4 & 7) >> 1) - 16;
    return v < 0 ? -size : size;
}

static unsigned c140_render(void *state, int32_t *const *bus, int n)
{
    c140_t *s = state;
    unsigned used = 0;
    int voices = s->type == 2 ? 16 : 24;
    for (int c = 0; c < voices; c++)
    {
        const uint8_t *r = s->reg + c * 16;
        // Twice as many bytes for the 219: one bit less for the fraction.
        int bits = s->type == 2 ? 15 : 16;
        uint32_t step = (r[2] << 8 | r[3]) << (bits - 15);
        if (!s->ch[c].on || !step) continue;
        uint32_t start = r[6] << 8 | r[7], end = r[8] << 8 | r[9], loop = r[10] << 8 | r[11], at = s->ch[c].at;
        if (s->type == 2) start *= 2, end *= 2, loop *= 2;
        if (end <= start) { s->ch[c].on = 0; continue; }
        uint32_t size = end - start;
        int right = r[0], l = r[1], last = s->ch[c].last, now = s->ch[c].now;
        view_t w = {0};
        int16_t buffer[SIDE_CHUNK];
        int k = 0;
        for (; k < n; k++)
        {
            uint32_t old = at >> bits;
            at += step;
            uint32_t pos = at >> bits;
            if (pos != old)
            {
                if (pos >= size)
                {
                    if (!(r[5] & 16)) { s->ch[c].on = 0; break; }
                    pos = loop > start && loop < end ? loop - start : 0;
                    at = pos << bits | (at & ((1 << bits) - 1));
                }
                last = now;
                now = c140_value((int8_t)view_at(&w, s->rom, c140_address(s, c, start + pos) ^ (s->type == 2), 0), s->type, r[5]);
            }
            buffer[k] = last + ((now - last) * (int)(at << (32 - bits) >> 20) >> 12);
        }
        pcm_mix(bus[1], bus[2], buffer, l << 11, right << 11, k);
        s->ch[c].at = at;
        s->ch[c].last = last;
        s->ch[c].now = now;
        used = 6;
    }
    return used;
}

static void c140_skip(void *state, uint32_t n)
{
    c140_t *s = state;
    for (int c = 0; c < 24; c++)
    {
        const uint8_t *r = s->reg + c * 16;
        int bits = s->type == 2 ? 15 : 16;
        uint32_t step = (r[2] << 8 | r[3]) << (bits - 15);
        if (!s->ch[c].on || !step) continue;
        uint32_t start = r[6] << 8 | r[7], end = r[8] << 8 | r[9], loop = r[10] << 8 | r[11], at = s->ch[c].at;
        if (s->type == 2) start *= 2, end *= 2, loop *= 2;
        if (end <= start) { s->ch[c].on = 0; continue; }
        uint32_t size = (end - start) << bits, from = loop > start && loop < end ? (loop - start) << bits : 0;
        for (int left = n; left;)
        {
            int k = at < size ? steps_to(size - at, step, left) : 0;
            at += k * step;
            left -= k;
            if (at < size) continue;
            if (!(r[5] & 16)) { s->ch[c].on = 0; break; }
            at = from | (at & ((1 << bits) - 1));
        }
        s->ch[c].at = at;
    }
}

static unsigned c140_levels(const void *state, uint8_t *out)
{
    const c140_t *s = state;
    int voices = s->type == 2 ? 16 : 24;
    for (int c = 0; c < voices; c++)
    {
        const uint8_t *r = s->reg + c * 16;
        out[c] = s->ch[c].on ? decoder_level(r[0] > r[1] ? r[0] : r[1], 8) : 0;
    }
    return voices;
}

const chip_ops_t c140_ops = {.size = sizeof(c140_t), .init = c140_init, .write = c140_write, .render = c140_render,
    .skip = c140_skip, .native = c140_rate, .stereo = 1, .sides = 1,
    .levels = c140_levels};

// --- K054539 -------------------------------------------------------------------------------

enum { ECHO = 4096 };                   // Half of the delay memory. The rest is never reached

typedef struct {
    const rom_t *rom;
    uint8_t flags, on, control, reg[0x120];
    uint16_t at, loud, pan[15], level[256];
    struct { uint32_t pos, frac; int16_t now; } ch[8];
    int16_t echo[ECHO];
} k539_t;

static uint32_t k539_rate(const setup_t *u) { return u->clock < 1000000 ? u->clock : u->clock / 384; }

static void k539_init(void *state, const setup_t *u)
{
    k539_t *s = state;
    s->rom = u->rom;
    s->flags = u->flags;
    // 36 dB in 64 steps, and constant power for the two sides.
    uint32_t v = 65535u << 8;
    for (int i = 0; i < 256; i++, v = (uint64_t)v * 61425 >> 16) s->level[i] = v >> 10;
    static const uint16_t root[15] = {
        0, 4379, 6193, 7584, 8757, 9791, 10725, 11585, 12385, 13136, 13846, 14522, 15168, 15788, 16384};
    memcpy(s->pan, root, sizeof(root));
}

static void k539_key(k539_t *s, unsigned keys)
{
    for (int c = 0; c < 8; c++)
    {
        if (!(keys >> c & 1)) continue;
        const uint8_t *r = s->reg + c * 32;
        s->ch[c].pos = r[12] | r[13] << 8 | r[14] << 16;
        if ((s->reg[0x100 + c * 2] & 12) == 8) s->ch[c].pos *= 2;
        s->ch[c].frac = 0;
        s->ch[c].now = 0;
    }
    s->on |= keys;
}

static void k539_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    k539_t *s = state;
    if (reg < 0x100) s->reg[reg] = data;
    else if (reg >= 0x200 && reg < 0x210) s->reg[reg - 0x100] = data;
    else if (reg == 0x214) k539_key(s, data);
    else if (reg == 0x215) s->on &= ~data;
    else if (reg == 0x22f) s->control = data;
}

typedef struct {
    const rom_t *rom;
    uint32_t pos, frac, step, loop;
    int now, move;
    bool again;                         // Loops at the end
} k539_voice_t;

// Samples until the end mark. Below n if the voice ended.
__attribute__((always_inline)) static inline int k539_decode(k539_voice_t *v, int kind, int16_t *out, int n)
{
    static const int16_t dpcm[16] = {
        0, 256, 512, 1024, 2048, 4096, 8192, 16384, 0, -16384, -8192, -4096, -2048, -1024, -512, -256};
    uint32_t pos = v->pos, frac = v->frac, step = v->step;
    int now = v->now, move = v->move, i = 0;
    view_t w = {0};
    for (; i < n; i++)
    {
        for (frac += step; frac >= 65536; frac -= 65536)
        {
            pos += move;
            for (bool turned = false;; turned = true)
            {
                int b = view_at(&w, v->rom, kind == 0 ? pos : kind == 1 ? pos + 1 : pos >> 1, kind == 2 ? 0x88 : 128);
                bool end = b == (kind == 2 ? 0x88 : 128);
                if (kind == 1)
                {
                    int low = view_at(&w, v->rom, pos, 0);
                    end = end && !low;
                    b = (int8_t)b * 256 | low;
                }
                if (!end)
                {
                    now = kind == 0 ? (int8_t)b * 256 : kind == 1 ? b : clip(now + dpcm[pos & 1 ? b >> 4 : b & 15], -32768, 32767);
                    break;
                }
                if (turned || !v->again) goto out;
                pos = v->loop;
            }
        }
        out[i] = now;
    }
out:
    v->pos = pos;
    v->frac = frac & 0xffff;
    v->now = now;
    return i;
}

static __attribute__((noinline)) int k539_pcm8(k539_voice_t *v, int16_t *out, int n) { return k539_decode(v, 0, out, n); }
static __attribute__((noinline)) int k539_pcm16(k539_voice_t *v, int16_t *out, int n) { return k539_decode(v, 1, out, n); }
static __attribute__((noinline)) int k539_dpcm(k539_voice_t *v, int16_t *out, int n) { return k539_decode(v, 2, out, n); }

static unsigned k539_render(void *state, int32_t *const *bus, int n)
{
    k539_t *s = state;
    if (!(s->control & 1)) return 0;
    bool echo = !(s->flags & 2);
    unsigned used = 0;
    for (int c = 0; c < 8; c++)
    {
        if (!(s->on >> c & 1)) continue;
        const uint8_t *r = s->reg + c * 32, *mode = s->reg + 0x100 + c * 2;
        int kind = mode[0] >> 2 & 3;
        k539_voice_t v = {
            .rom = s->rom, .pos = s->ch[c].pos, .frac = s->ch[c].frac, .step = r[0] | r[1] << 8 | r[2] << 16,
            .loop = (r[8] | r[9] << 8 | r[10] << 16) << (kind == 2), .now = s->ch[c].now,
            .move = (mode[0] & 32 ? -1 : 1) * (kind == 1 ? 2 : 1), .again = mode[1] & 1
        };
        unsigned pan = r[5] >= 0x81 && r[5] <= 0x8f ? r[5] - 0x81 : r[5] >= 0x11 && r[5] <= 0x1f ? r[5] - 0x11 : 7;
        unsigned wet = r[3] + r[4] > 255 ? 255 : r[3] + r[4];
        int l = s->level[r[3]] * s->pan[pan] >> 16, right = s->level[r[3]] * s->pan[14 - pan] >> 16;
        int send = echo ? s->level[wet] >> 3 : 0;
        if (s->flags & 1) { int x = l; l = right; right = x; }
        unsigned to = s->at + ((r[6] | r[7] << 8) >> 3);
        int16_t buffer[SIDE_CHUNK];
        int count = (kind == 0 ? k539_pcm8 : kind == 1 ? k539_pcm16 : k539_dpcm)(&v, buffer, n);
        if (count < n) s->on &= ~(1 << c);
        pcm_mix(bus[1], bus[2], buffer, l << 2, right << 2, count);
        if (send && count)
        {
            for (int i = 0; i < count; i++)
            {
                int16_t *e = &s->echo[(to + i) & (ECHO - 1)];
                *e = clip(*e + (buffer[i] * send >> 14), -32768, 32767);
            }
            s->loud = ECHO;
        }
        s->ch[c].pos = v.pos;
        s->ch[c].frac = v.frac;
        s->ch[c].now = v.now;
        used = 6;
    }
    if (s->loud)
    {
        for (int i = 0; i < n; i++)
        {
            int16_t *e = &s->echo[(s->at + i) & (ECHO - 1)];
            bus[0][i] += *e;
            *e = 0;
        }
        s->loud = s->loud > n ? s->loud - n : 0;
        used |= 1;
    }
    s->at = (s->at + n) & (ECHO - 1);
    return used;
}

static void k539_skip(void *state, uint32_t n)
{
    k539_t *s = state;
    if (!(s->control & 1)) return;
    // Ends are only marked in the data, so walk through it.
    for (int c = 0; c < 8; c++)
    {
        if (!(s->on >> c & 1)) continue;
        const uint8_t *r = s->reg + c * 32, *mode = s->reg + 0x100 + c * 2;
        uint32_t step = r[0] | r[1] << 8 | r[2] << 16, loop = r[8] | r[9] << 8 | r[10] << 16, pos = s->ch[c].pos;
        uint64_t way = (uint64_t)step * n + s->ch[c].frac;
        int kind = mode[0] >> 2 & 3, move = mode[0] & 32 ? -1 : 1;
        s->ch[c].frac = way & 0xffff;
        uint32_t left = way >> 16;
        // Loops of one song are short: a very long skip needs no more passes.
        if (left > 1 << 20) left = 1 << 20;
        if (kind == 2) loop *= 2;
        if (kind == 1) move *= 2;
        view_t w = {0};
        for (bool turned = false; left; left--)
        {
            pos += move;
            int b = kind == 1 ? view_at(&w, s->rom, pos + 1, 128) : view_at(&w, s->rom, kind == 2 ? pos >> 1 : pos, kind == 2 ? 0x88 : 128);
            bool end = kind == 2 ? b == 0x88 : b == 128 && (kind == 0 || !view_at(&w, s->rom, pos, 0));
            if (!end) { turned = false; continue; }
            if (!(mode[1] & 1) || turned) { s->on &= ~(1 << c); break; }
            pos = loop;
            turned = true;
        }
        s->ch[c].pos = pos;
        s->ch[c].now = 0;
    }
    if (s->loud) memset(s->echo, 0, sizeof(s->echo)), s->loud = 0;
    s->at = (s->at + n) & (ECHO - 1);
}

static unsigned k539_levels(const void *state, uint8_t *out)
{
    const k539_t *s = state;
    for (int c = 0; c < 8; c++) out[c] = s->control & s->on >> c & 1 ? decoder_level(s->level[s->reg[c * 32 + 3]], 14) : 0;
    return 8;
}

const chip_ops_t k054539_ops = {.size = sizeof(k539_t), .init = k539_init, .write = k539_write, .render = k539_render,
    .skip = k539_skip, .native = k539_rate, .stereo = 1, .sides = 1,
    .levels = k539_levels};

// --- K053260 ----------------------------------------------------------------------------------

typedef struct {
    const rom_t *rom;
    uint32_t unit;                      // Time of 256 clocks
    int32_t scale;
    uint8_t reg[0x30], on;
    struct { uint32_t next, at; int8_t value; pair_t v; } ch[4];
} k260_t;

static void k260_init(void *state, const setup_t *u)
{
    k260_t *s = state;
    s->rom = u->rom;
    s->unit = chip_time(u, 256);
    s->scale = chip_scale(u);
    for (int c = 0; c < 4; c++) pair_init(&s->ch[c].v);
}

static void k260_put(k260_t *s, mix_t *m, uint32_t t, int c)
{
    static const uint8_t side[8] = {0, 255, 234, 210, 181, 148, 104, 0};    // Cosines
    unsigned pan = s->reg[0x2c + (c >> 1)] >> (c & 1 ? 3 : 0) & 7;
    int v = s->on >> c & 1 && s->reg[0x2f] & 2 ? s->ch[c].value * (s->reg[c * 8 + 15] & 127) * s->scale >> 14 : 0;
    pair_set(m, &s->ch[c].v, t, chip_clip(v * side[pan] >> 8), pan ? chip_clip(v * side[8 - pan] >> 8) : 0);
}

// Reads up to n samples without a sound.
static void k260_step(k260_t *s, int c, view_t *w)
{
    static const int8_t delta[16] = {0, 1, 2, 4, 8, 16, 32, 64, -128, -64, -32, -16, -8, -4, -2, -1};
    const uint8_t *r = s->reg + c * 8 + 8;
    bool packed = s->reg[0x2a] >> (c + 4) & 1, back = s->reg[0x28] >> (c + 4) & 1;
    uint32_t start = r[4] | r[5] << 8 | (r[6] & 31) << 16, length = r[2] | r[3] << 8;
    uint32_t at = packed ? s->ch[c].at >> 1 : s->ch[c].at;
    if (at >= length)
    {
        if (!(s->reg[0x2a] >> c & 1) || !length)
        {
            s->on &= ~(1 << c);
            s->ch[c].value = 0;
            return;
        }
        s->ch[c].at = at = 0;
        s->ch[c].value = 0;
    }
    int b = view_at(w, s->rom, (back ? start - at : start + at) & 0x1fffff, 0);
    if (packed) s->ch[c].value += delta[s->ch[c].at & 1 ? b >> 4 : b & 15];
    else s->ch[c].value = b;
    s->ch[c].at++;
}

static void k260_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    k260_t *s = state;
    for (int c = 0; c < 4; c++)
    {
        if (!(s->on >> c & 1)) continue;
        const uint8_t *r = s->reg + c * 8 + 8;
        uint32_t step = (uint64_t)(4096 - (r[0] | (r[1] & 15) << 8)) * s->unit >> 8, t = from + s->ch[c].next;
        if (!step) step = 1;
        view_t w = {0};
        for (; t < to && s->on >> c & 1; t += step)
        {
            k260_step(s, c, &w);
            if (m) k260_put(s, m, t, c);
        }
        s->ch[c].next = t > to ? t - to : 0;
    }
}

static void k260_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    k260_t *s = state;
    if (reg >= 0x30) return;
    unsigned old = s->reg[0x28];
    s->reg[reg] = data;
    if (reg == 0x28)
        for (int c = 0; c < 4; c++)
        {
            unsigned was = old >> c & 1, now = data >> c & 1;
            if (was == now) continue;
            s->on = now ? s->on | 1 << c : s->on & ~(1 << c);
            s->ch[c].at = s->ch[c].next = 0;
            s->ch[c].value = 0;
            k260_put(s, m, t, c);
        }
    else if (reg >= 0x2c || (reg >= 8 && (reg & 7) == 7))
        for (int c = 0; c < 4; c++) k260_put(s, m, t, c);
}

static unsigned k260_levels(const void *state, uint8_t *out)
{
    const k260_t *s = state;
    for (int c = 0; c < 4; c++) out[c] = s->on >> c & 1 ? decoder_level(s->reg[c * 8 + 15] & 127, 7) : 0;
    return 4;
}

const chip_ops_t k053260_ops = {.size = sizeof(k260_t), .init = k260_init, .write = k260_write, .run = k260_run,
    .levels = k260_levels};

// --- ADPCM of OKI, and ADPCM-A of the YM2610 ----------------------------------------------------

static const uint16_t steps[49] = {
    16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
    190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282,
    1411, 1552
};

static inline int oki_step(int value, int *index, unsigned n)
{
    static const int8_t move[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    int step = steps[*index], diff = step >> 3, at = *index + move[n & 7];
    if (n & 1) diff += step >> 2;
    if (n & 2) diff += step >> 1;
    if (n & 4) diff += step;
    *index = at < 0 ? 0 : at > 48 ? 48 : at;
    value = n & 8 ? value - diff : value + diff;
    return value > 2047 ? 2047 : value < -2048 ? -2048 : value;
}

int oki_next(oki_t *a, unsigned n)
{
    int index = a->index;
    a->value = oki_step(a->value, &index, n);
    a->index = index;
    return a->value;
}

typedef struct {
    const rom_t *rom;
    uint8_t on, behind, banked, bank[4];
    int8_t phrase;
    uint32_t base;
    struct { uint32_t start, at, count; oki_t a; uint8_t volume; } ch[4];   // In nibbles
} oki95_t;

static uint32_t oki95_rate(const setup_t *u) { return u->clock / (u->special ? 132 : 165); }

static void oki95_init(void *state, const setup_t *u)
{
    oki95_t *s = state;
    s->rom = u->rom;
    s->phrase = -1;
}

static uint32_t oki95_address(const oki95_t *s, uint32_t at)
{
    at &= 0x3ffff;
    if (!s->banked) return s->base + at;
    // NMK112: four windows, and the phrase table by quarters of the first KiB.
    unsigned page = at < 0x400 && s->banked & 128 ? at >> 8 : at >> 16;
    return (uint32_t)s->bank[page] << 16 | (at & 0xffff);
}

static uint32_t oki95_word(const oki95_t *s, uint32_t at)
{
    uint32_t v = 0, left;
    for (int i = 0; i < 3; i++)
    {
        const uint8_t *p = rom_at(s->rom, oki95_address(s, at + i), &left);
        v = v << 8 | (p ? *p : 0);
    }
    return v & 0x3ffff;
}

static void oki95_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    static const uint8_t volume[16] = {32, 22, 16, 11, 8, 6, 4, 3, 2};
    oki95_t *s = state;
    if (reg == 14) s->banked = data;
    else if (reg == 15) s->base = (data & 63) << 18;
    else if (reg >= 16 && reg < 20) s->bank[reg - 16] = data;
    if (reg) return;
    if (s->phrase < 0)
    {
        if (data & 128) s->phrase = data & 127;
        else s->on &= ~(data >> 3);
        return;
    }
    uint32_t start = oki95_word(s, s->phrase * 8), end = oki95_word(s, s->phrase * 8 + 3);
    for (int c = 0; c < 4; c++)
    {
        if (!(data >> (4 + c) & 1) || s->on >> c & 1 || start >= end) continue;
        s->on |= 1 << c;
        s->behind &= ~(1 << c);
        s->ch[c].start = start * 2;
        s->ch[c].at = 0;
        s->ch[c].count = (end - start + 1) * 2;
        s->ch[c].a = (oki_t){0, 0};
        s->ch[c].volume = volume[data & 15];
    }
    s->phrase = -1;
}

// Decodes n nibbles into a bus, or without one just to know the state after them.
static void oki95_voice(oki95_t *s, int c, int32_t *out, uint32_t n)
{
    view_t w = {0};
    oki_t a = s->ch[c].a;
    uint32_t at = s->ch[c].start + s->ch[c].at;
    int volume = s->ch[c].volume;
    for (uint32_t i = 0; i < n; i++, at++)
    {
        uint32_t where = oki95_address(s, at >> 1);
        // A view must not go on across a bank.
        if (!(where & 0xffff)) w.left = 0;
        int b = view_at(&w, s->rom, where, 0);
        int v = oki_next(&a, at & 1 ? b & 15 : b >> 4);
        if (out) out[i] += v * volume >> 1;
    }
    s->ch[c].a = a;
    s->ch[c].at += n;
}

static unsigned oki95_render(void *state, int32_t *const *bus, int n)
{
    oki95_t *s = state;
    unsigned used = 0;
    for (int c = 0; c < 4; c++)
    {
        if (!(s->on >> c & 1)) continue;
        if (s->behind >> c & 1)
        {
            uint32_t past = s->ch[c].at;
            s->ch[c].at = 0;
            s->ch[c].a = (oki_t){0, 0};
            oki95_voice(s, c, NULL, past);
            s->behind &= ~(1 << c);
        }
        uint32_t left = s->ch[c].count - s->ch[c].at;
        oki95_voice(s, c, bus[0], left < n ? left : n);
        if (left <= n) s->on &= ~(1 << c);
        used = 1;
    }
    return used;
}

static void oki95_skip(void *state, uint32_t n)
{
    oki95_t *s = state;
    for (int c = 0; c < 4; c++)
    {
        if (!(s->on >> c & 1)) continue;
        s->ch[c].at += n;
        s->behind |= 1 << c;
        if (s->ch[c].at >= s->ch[c].count) s->on &= ~(1 << c);
    }
}

static unsigned oki95_levels(const void *state, uint8_t *out)
{
    const oki95_t *s = state;
    for (int c = 0; c < 4; c++) out[c] = s->on >> c & 1 ? decoder_level(s->ch[c].volume, 5) : 0;
    return 4;
}

const chip_ops_t okim6295_ops = {.size = sizeof(oki95_t), .init = oki95_init, .write = oki95_write, .render = oki95_render,
    .skip = oki95_skip, .native = oki95_rate,
    .levels = oki95_levels};

// The X68000 feeds the OKIM6258 byte by byte.
typedef struct {
    uint32_t clock, rate, step, next, start;
    uint8_t playing, divider, fifo[8], head, have, bytes[4];
    uint8_t half;               // Shift of the next nibble
    int32_t scale;
    oki_t a;
    voice_t v;
} oki58_t;

static void oki58_speed(oki58_t *s)
{
    static const uint16_t divider[4] = {1024, 768, 512, 512};
    if (s->clock) s->step = ((uint64_t)divider[s->divider & 3] * s->rate << STEP_TIME) / s->clock;
}

static void oki58_init(void *state, const setup_t *u)
{
    oki58_t *s = state;
    s->start = s->clock = u->clock;
    s->rate = u->rate;
    s->divider = u->flags & 3;
    for (int i = 0; i < 4; i++) s->bytes[i] = u->clock >> (i * 8);
    s->scale = chip_level(u, 65536);
    oki58_speed(s);
}

static inline void oki58_pass(oki58_t *s, mix_t *m, uint32_t from, uint32_t to)
{
    if (!s->playing) return;
    uint32_t t = from + s->next;
    for (; t < to; t += s->step)
    {
        if (s->have)
        {
            oki_next(&s->a, s->fifo[s->head] >> s->half);
            s->half ^= 4;
            if (!s->half) s->head = (s->head + 1) & 7, s->have--;
        }
        else if (s->a.value) s->a.value -= s->a.value / 64 + (s->a.value > 0 ? 1 : -1);
        chip_set(m, &s->v, t, s->a.value * s->scale >> 11);
    }
    s->next = t - to;
}

static void oki58_run(void *state, mix_t *m, uint32_t from, uint32_t to) { oki58_pass(state, m, from, to); }

static inline void oki58_put(oki58_t *s, unsigned data)
{
    if (s->have < sizeof(s->fifo)) s->fifo[(s->head + s->have++) & 7] = data;
}

uint32_t okim6258_feed(void *state, mix_t *m, uint32_t *at, const uint8_t *data, unsigned step, uint32_t count, uint32_t t, uint32_t period, uint32_t end)
{
    oki58_t *s = state;
    uint32_t n = 0, from = *at;
    // A start resets everything.
    if (!s->playing)
    {
        uint32_t all = t < end ? (end - t - 1) / period + 1 : 0;
        return all < count ? all : count;
    }
    if (!m)
    {
        // The same without sound, all in registers.
        int value = s->a.value, index = s->a.index;
        unsigned head = s->head, have = s->have, half = s->half;
        uint32_t next = from + s->next, pace = s->step;
        for (; n < count && t < end; n++, t += period, data += step)
        {
            for (; next < t; next += pace)
            {
                if (have)
                {
                    value = oki_step(value, &index, s->fifo[head] >> half);
                    if (half) head = (head + 1) & 7, have--;
                    half ^= 4;
                }
                else if (value) value -= value / 64 + (value > 0 ? 1 : -1);
            }
            if (have < 8) s->fifo[(head + have++) & 7] = *data;
            from = t;
        }
        s->a.value = value, s->a.index = index;
        s->head = head, s->have = have, s->half = half;
        s->next = next - from;
        s->v.level = value * s->scale >> 11;
        *at = from;
        return n;
    }
    for (; n < count && t < end; n++, t += period, data += step)
    {
        if (t > from) oki58_pass(s, m, from, t), from = t;
        oki58_put(s, *data);
    }
    *at = from;
    return n;
}

void okim6258_stop(void *state) { ((oki58_t *)state)->playing = 0; }

static void oki58_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    oki58_t *s = state;
    switch (reg)
    {
    case 0:
        if (data & 1) s->playing = 0, s->have = 0, chip_set(m, &s->v, t, 0);
        else if (data & 2)
        {
            // A start while playing keeps the running decoder.
            if (!s->playing) s->a = (oki_t){0, 0}, s->have = s->half = 0, s->next = 0;
            s->playing = 1;
        }
        break;
    case 1:
        oki58_put(s, data);
        break;
    case 2: chip_pan(m, &s->v, t, pan_code(!(data & 2), !(data & 1))); break;
    case 8: case 9: case 10: case 11:
        s->bytes[reg - 8] = data;
        if (reg == 11) s->clock = s->bytes[0] | s->bytes[1] << 8 | s->bytes[2] << 16 | (uint32_t)s->bytes[3] << 24, oki58_speed(s);
        break;
    case 12: s->divider = data, oki58_speed(s); break;
    }
    // Damaged files must not ask for endless steps.
    if (s->step < 1 << (STEP_TIME - 3)) s->step = 1 << (STEP_TIME - 3);
}

static unsigned oki58_levels(const void *state, uint8_t *out)
{
    const oki58_t *s = state;
    int v = s->playing ? s->a.value : 0;
    out[0] = decoder_level(v < 0 ? -v : v, 11);
    return 1;
}

const chip_ops_t okim6258_ops = {.size = sizeof(oki58_t), .init = oki58_init, .write = oki58_write, .run = oki58_run,
    .levels = oki58_levels};

// Bass drum, snare, cymbal, hi-hat, tom, rim shot.
static const uint16_t drum_at[7] = {0, 2600, 5000, 17000, 18200, 20900, DRUM_SAMPLES};

// The drum memory of the YM2608 is not free, so these are made up: the same
// roles, lengths and levels.
void drums_make(int16_t *out)
{
    // Pitch in 1/65536 of a turn per sample at 18.5 kHz, its fall, the decay
    // shift in 1/64, and shares of tone and noise.
    static const struct { uint16_t from, to; uint8_t fall, decay, tone, noise, high; } drum[6] = {
        {600, 170, 7, 46, 250, 6, 0}, {900, 660, 8, 28, 105, 95, 0}, {21000, 21000, 8, 150, 30, 62, 2},
        {23000, 23000, 8, 26, 60, 150, 2}, {820, 560, 9, 52, 215, 14, 0}, {3300, 2300, 6, 9, 200, 50, 0}
    };
    uint32_t noise = 0x5eed;
    for (int d = 0; d < 6; d++)
    {
        int count = drum_at[d + 1] - drum_at[d], past = 0, older = 0;
        uint32_t phase = 0, pitch = drum[d].from << 8, level = 1 << 20;
        for (int i = 0; i < count; i++)
        {
            noise ^= noise << 13, noise ^= noise >> 17, noise ^= noise << 5;
            phase += pitch >> 8;
            pitch -= ((int32_t)(pitch - (drum[d].to << 8))) >> drum[d].fall;
            // A parabola each half turn is close enough to a sine here.
            int x = (int16_t)phase, tone = x - (x * (x < 0 ? -x : x) >> 15);
            int white = (int16_t)noise >> 1, hiss = white;
            if (drum[d].high) hiss = (white - past) / 2;
            if (drum[d].high > 1) hiss = (white - 2 * past + older) / 3, tone = (int16_t)phase < 0 ? -8192 : 8192;
            older = past, past = white;
            int v = ((tone * 4 >> 2) * drum[d].tone + hiss * drum[d].noise) >> 8;
            level -= level / (drum[d].decay * 16);
            // The last samples run out to zero.
            uint32_t end = count - i < 256 ? count - i : 256;
            *out++ = clip((int)((int64_t)v * 7 * level >> 21) * (int)end >> 8, -32768, 32767);
        }
    }
}

typedef struct {
    const rom_t *rom;
    uint8_t drums, on, behind, reg[0x30];
    struct { uint32_t start, at, count; int16_t value; int8_t index; } ch[6];
} adpcma_t;

static uint32_t adpcma_rate(const setup_t *u) { return u->clock / 432; }

static void adpcma_init(void *state, const setup_t *u)
{
    adpcma_t *s = state;
    s->rom = u->rom;
    s->drums = u->rom->ram != NULL;
}

static void adpcma_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    adpcma_t *s = state;
    if (reg >= 0x30) return;
    s->reg[reg] = data;
    if (reg) return;
    for (int c = 0; c < 6; c++)
    {
        if (!(data >> c & 1)) continue;
        s->on &= ~(1 << c);
        if (data & 128) continue;
        const uint8_t *r = s->reg + c;
        uint32_t start = (r[0x10] | r[0x18] << 8) << 8, end = ((r[0x20] | r[0x28] << 8) << 8) | 255;
        // Only 20 bits are compared: a sample never crosses a MiB.
        s->ch[c].start = start * 2;
        s->ch[c].count = (((end - start) & 0xfffff) + 1) * 2;
        s->ch[c].at = 0;
        s->ch[c].value = s->ch[c].index = 0;
        s->on |= 1 << c;
        s->behind &= ~(1 << c);
        if (s->drums) s->ch[c].start = drum_at[c], s->ch[c].count = drum_at[c + 1] - drum_at[c];
    }
}

static void adpcma_voice(adpcma_t *s, int c, int32_t *out, int mul, int shift, uint32_t n)
{
    static const int8_t move[8] = {-1, -1, -1, -1, 2, 5, 7, 9};
    view_t w = {0};
    int value = s->ch[c].value, index = s->ch[c].index;
    uint32_t at = s->ch[c].start + s->ch[c].at;
    if (s->drums)
    {
        const int16_t *wave = (const int16_t *)s->rom->ram + at;
        for (uint32_t i = 0; i < n && out; i++) out[i] += wave[i] * mul >> shift;
        s->ch[c].at += n;
        return;
    }
    for (uint32_t i = 0; i < n; i++, at++)
    {
        int b = view_at(&w, s->rom, at >> 1, 128);
        if (!(at & 1)) b >>= 4;
        int diff = (2 * (b & 7) + 1) * steps[index] >> 3;
        // 12 bits that wrap.
        value = (int32_t)((uint32_t)(value + (b & 8 ? -diff : diff)) << 20) >> 20;
        index = clip(index + move[b & 7], 0, 48);
        if (out) out[i] += (value * 16 * mul >> shift) & ~3;
    }
    s->ch[c].value = value;
    s->ch[c].index = index;
    s->ch[c].at += n;
}

static unsigned adpcma_render(void *state, int32_t *const *bus, int n)
{
    adpcma_t *s = state;
    unsigned used = 0;
    for (int c = 0; c < 6; c++)
    {
        if (!(s->on >> c & 1)) continue;
        if (s->behind >> c & 1)
        {
            uint32_t past = s->ch[c].at;
            s->ch[c].at = 0;
            s->ch[c].value = s->ch[c].index = 0;
            adpcma_voice(s, c, NULL, 0, 0, past);
            s->behind &= ~(1 << c);
        }
        unsigned level = ((s->reg[8 + c] & 31) ^ 31) + ((s->reg[1] & 63) ^ 63), pan = pan_code(s->reg[8 + c] & 128, s->reg[8 + c] & 64);
        uint32_t left = s->ch[c].count - s->ch[c].at;
        bool heard = level < 63 && pan < 3;
        adpcma_voice(s, c, heard ? bus[pan] : NULL, 15 - (level & 7), 5 + (level >> 3), left < n ? left : n);
        if (left <= n) s->on &= ~(1 << c);
        if (heard) used |= 1 << pan;
    }
    return used;
}

static void adpcma_skip(void *state, uint32_t n)
{
    adpcma_t *s = state;
    for (int c = 0; c < 6; c++)
    {
        if (!(s->on >> c & 1)) continue;
        s->ch[c].at += n;
        s->behind |= 1 << c;
        if (s->ch[c].at >= s->ch[c].count) s->on &= ~(1 << c);
    }
}

static unsigned adpcma_levels(const void *state, uint8_t *out)
{
    const adpcma_t *s = state;
    for (int c = 0; c < 6; c++)
    {
        // Steps of 0.75 dB
        int level = ((s->reg[8 + c] & 31) ^ 31) + ((s->reg[1] & 63) ^ 63);
        out[c] = s->on >> c & 1 && level < 63 ? 127 - 2 * level : 0;
    }
    return 6;
}

const chip_ops_t adpcma_ops = {.size = sizeof(adpcma_t), .init = adpcma_init, .write = adpcma_write, .render = adpcma_render,
    .skip = adpcma_skip, .native = adpcma_rate, .stereo = 1,
    .levels = adpcma_levels};

// --- uPD7759 --------------------------------------------------------------------------------------

typedef struct {
    const rom_t *rom;
    uint32_t unit, next, at, bank;      // Time of 256 clocks, address in the ROM
    uint8_t slave, state, sample, repeat, sound, reset, start, fifo[64], head, have;
    uint16_t period, nibbles;
    uint32_t loop;
    uint8_t loop_command, byte, half, index;
    int16_t value;
    int32_t scale;
    voice_t v;
} upd_t;

enum { UPD_IDLE, UPD_HEAD, UPD_COMMAND, UPD_PLAY };

static void upd_init(void *state, const setup_t *u)
{
    upd_t *s = state;
    s->rom = u->rom;
    s->slave = u->special;
    s->unit = chip_time(u, 256);
    s->scale = chip_scale(u);
    s->reset = s->start = 1;
}

// The next byte of the ROM or of the input queue, -1 without one.
static int upd_byte(upd_t *s)
{
    if (s->slave)
    {
        if (!s->have) return -1;
        int b = s->fifo[s->head];
        s->head = (s->head + 1) & 63;
        s->have--;
        return b;
    }
    uint32_t left;
    const uint8_t *p = rom_at(s->rom, s->bank + (s->at++ & 0x1ffff), &left);
    return p ? *p : 0;
}

// One step of the state machine. Returns the clocks to the next one.
static unsigned upd_step(upd_t *s, mix_t *m, uint32_t t)
{
    static const uint8_t size[16][8] = {
        {0, 0, 1, 2, 3, 5, 7, 10}, {0, 1, 2, 3, 4, 6, 8, 13}, {0, 1, 2, 4, 5, 7, 10, 15}, {0, 1, 3, 4, 6, 9, 13, 19},
        {0, 2, 3, 5, 8, 11, 15, 23}, {0, 2, 4, 7, 10, 14, 19, 29}, {0, 3, 5, 8, 12, 16, 22, 33}, {1, 4, 7, 10, 15, 20, 29, 43},
        {1, 4, 8, 13, 18, 25, 35, 53}, {1, 6, 10, 16, 22, 31, 43, 64}, {2, 7, 12, 19, 27, 37, 51, 76}, {2, 9, 16, 24, 34, 46, 64, 96},
        {3, 11, 19, 29, 41, 57, 79, 117}, {4, 13, 24, 36, 50, 69, 96, 143}, {4, 16, 29, 44, 62, 85, 118, 175}, {6, 20, 36, 54, 76, 104, 144, 214}
    };
    static const int8_t move[8] = {-1, -1, 0, 0, 1, 2, 2, 3};
    int b;
    switch (s->state)
    {
    case UPD_HEAD:                      // Five bytes before the first command
        if (upd_byte(s) < 0) return 64;
        if (++s->half == 5) s->state = UPD_COMMAND, s->half = 0;
        return 40;
    case UPD_COMMAND:
        if (s->repeat)
        {
            s->repeat--;
            s->at = s->loop;
            b = s->loop_command;
        }
        else if ((b = upd_byte(s)) < 0) return 64;
        if (b >= 0xc0)
        {
            // What follows plays several times. A slave has only one copy.
            s->repeat = s->slave ? 0 : (b & 7) + 1;
            s->loop = s->at;
            int next = s->repeat ? upd_byte(s) : -1;
            if (next < 0) return 36;
            s->loop = s->at;
            s->loop_command = next;
            s->repeat--;
            b = next >= 0xc0 ? 0 : next;
        }
        if (b < 0x40)
        {
            if (!b && s->sound) { s->state = UPD_IDLE; s->value = 0; chip_set(m, &s->v, t, 0); return 0; }
            s->value = s->index = 0;
            chip_set(m, &s->v, t, 0);
            return 1024 * ((b & 63) + 1);
        }
        s->sound = 1;
        s->period = ((b & 63) + 1) * 4;
        s->nibbles = 256;
        if (b >= 0x80) s->state = UPD_PLAY + 1;
        else s->state = UPD_PLAY;
        s->half = 0;
        return 36;
    case UPD_PLAY + 1:
        if ((b = upd_byte(s)) < 0) return 64;
        s->nibbles = b + 1;
        s->state = UPD_PLAY;
        return 28;
    case UPD_PLAY:
        if (!s->half)
        {
            if ((b = upd_byte(s)) < 0) return s->period;
            s->byte = b;
        }
        b = s->half ? s->byte & 15 : s->byte >> 4;
        s->half ^= 1;
        s->value = clip(s->value + (b & 8 ? -size[s->index][b & 7] : size[s->index][b & 7]), -256, 255);
        s->index = clip(s->index + move[b & 7], 0, 15);
        chip_set(m, &s->v, t, chip_clip(s->value * s->scale >> 8));
        if (!--s->nibbles) s->state = UPD_COMMAND, s->half = 0;
        return s->period;
    }
    return 0;
}

static void upd_run(void *state, mix_t *m, uint32_t from, uint32_t to)
{
    upd_t *s = state;
    uint32_t t = from + s->next;
    while (s->state != UPD_IDLE && t < to)
    {
        unsigned clocks = upd_step(s, m, t);
        t += (uint64_t)clocks * s->unit >> 8;
        // Never without time passing, for damaged headers.
        if (clocks) t++;
    }
    s->next = s->state != UPD_IDLE ? t - to : 0;
}

static void upd_start(upd_t *s)
{
    if (s->state != UPD_IDLE || !s->reset) return;
    s->state = UPD_HEAD;
    s->next = s->half = s->sound = s->repeat = s->index = 0;
    s->value = 0;
    if (s->slave) return;
    // The table holds word addresses, after a byte with the last sample.
    s->at = 0;
    if (s->sample > upd_byte(s)) { s->state = UPD_IDLE; return; }
    s->at = s->sample * 2 + 5;
    unsigned high = upd_byte(s);
    s->at = (high << 8 | upd_byte(s)) * 2 + 1;
    s->state = UPD_COMMAND;
}

static void upd_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    upd_t *s = state;
    switch (reg)
    {
    case 0:
        if (s->reset && !data) s->state = UPD_IDLE, s->have = 0, s->value = 0, chip_set(m, &s->v, t, 0);
        s->reset = data ? 1 : 0;
        break;
    case 1:
        if (data && !s->start) upd_start(s);
        s->start = data != 0;
        break;
    case 2:
        if (!s->slave) s->sample = data;
        else if (s->have < 64) s->fifo[(s->head + s->have++) & 63] = data;
        break;
    case 3: s->bank = data << 17; break;
    }
}

static unsigned upd_levels(const void *state, uint8_t *out)
{
    const upd_t *s = state;
    out[0] = s->state == UPD_IDLE ? 0 : decoder_level(s->value < 0 ? -s->value : s->value, 8);
    return 1;
}

const chip_ops_t upd7759_ops = {.size = sizeof(upd_t), .init = upd_init, .write = upd_write, .run = upd_run,
    .levels = upd_levels};

// --- QSound -------------------------------------------------------------------------------------------

typedef struct {
    const rom_t *rom;
    uint16_t side[33], echo_send[16], feedback, echo_size, echo_at;
    struct { uint16_t bank, at, step, frac, loop, end, volume, pan; } ch[16];
    struct { uint16_t bank, start, end, volume, pan; uint32_t at, count; oki_t a; } ad[3];
    int32_t held;
    int16_t echo[2048];
} qsound_t;

static uint32_t qsound_rate(const setup_t *u) { return u->clock < 5000000 ? u->clock / 166 : u->clock / 2 / 1248; }

static void qsound_init(void *state, const setup_t *u)
{
    // Square roots: constant power from side to side.
    static const uint16_t root[33] = {
        0, 2896, 4096, 5017, 5793, 6476, 7094, 7663, 8192, 8689, 9159, 9606, 10033, 10443, 10837, 11217, 11585, 11942,
        12288, 12625, 12953, 13273, 13585, 13890, 14189, 14482, 14768, 15050, 15326, 15597, 15864, 16126, 16384};
    qsound_t *s = state;
    s->rom = u->rom;
    s->echo_size = 1024;
    memcpy(s->side, root, sizeof(root));
    for (int c = 0; c < 16; c++) s->ch[c].pan = 16;
    for (int c = 0; c < 3; c++) s->ad[c].pan = 16;
}

static unsigned qsound_pan(unsigned data)
{
    int p = (int)(data & 0x1ff) - 0x110;
    return clip(p & 63, 0, 32);
}

static void qsound_write(void *state, mix_t *m, uint32_t t, unsigned port, unsigned reg, unsigned data)
{
    qsound_t *s = state;
    int c = reg >> 3;
    if (reg < 0x80)
    {
        switch (reg & 7)
        {
        case 0: s->ch[(c + 1) & 15].bank = data & 0x7f; break;
        case 1: s->ch[c].at = data; break;
        case 2: s->ch[c].step = data; break;
        case 3: s->ch[c].frac = data; break;
        case 4: s->ch[c].loop = data; break;
        case 5: s->ch[c].end = data; break;
        case 6: s->ch[c].volume = data; break;
        }
    }
    else if (reg < 0x90) s->ch[reg & 15].pan = qsound_pan(data);
    else if (reg < 0x93) s->ad[reg - 0x90].pan = qsound_pan(data);
    else if (reg == 0x93) s->feedback = data;
    else if (reg >= 0xba && reg < 0xca) s->echo_send[reg - 0xba] = data;
    else if (reg >= 0xca && reg < 0xd6)
    {
        int k = (reg - 0xca) >> 2;
        uint16_t *p[4] = {&s->ad[k].start, &s->ad[k].end, &s->ad[k].bank, &s->ad[k].volume};
        *p[(reg - 0xca) & 3] = data;
    }
    else if (reg >= 0xd6 && reg < 0xd9)
    {
        // Any value but zero starts an ADPCM voice.
        int k = reg - 0xd6;
        if (!data) return;
        s->ad[k].at = 0;
        s->ad[k].count = (uint16_t)(s->ad[k].end - s->ad[k].start) * 2;
        s->ad[k].a = (oki_t){0, 0};
    }
    else if (reg == 0xd9) s->echo_size = clip((int)data - 0x554 + 6, 1, 2047);
}

static unsigned qsound_render(void *state, int32_t *const *bus, int n)
{
    qsound_t *s = state;
    int32_t send[SIDE_CHUNK];
    int16_t buffer[SIDE_CHUNK];
    unsigned used = 0;
    bool echo = false;
    memset(send, 0, n * sizeof(send[0]));
    for (int c = 0; c < 16; c++)
    {
        int volume = (int16_t)s->ch[c].volume;
        uint32_t at = s->ch[c].at << 12 | s->ch[c].frac >> 4, step = s->ch[c].step, end = s->ch[c].end << 12;
        uint32_t loop = s->ch[c].loop << 12, bank = s->ch[c].bank << 16;
        if (!volume || (!step && !at)) continue;
        int right = volume * s->side[s->ch[c].pan] >> 14, l = volume * s->side[32 - s->ch[c].pan] >> 14;
        int wet = (int16_t)s->echo_send[c];
        for (int i = 0, k; i < n; i += k)
        {
            // Without a loop the last sample stays.
            bool stay = at >= end && !loop;
            k = !step || stay ? n - i : at >= end ? 1 : steps_to(end - at, step, n - i);
            fetch(buffer + i, s->rom, bank | (at >> 12 & 0xffff), (at & 0xfff) << 4, stay ? 0 : step << 4, 0, k);
            if (stay) at = end;
            else at += step * k;
            if (at >= end)
            {
                at -= loop;
                if (at >= end) at = end;
            }
        }
        pcm_mix(bus[1], bus[2], buffer, l << 2, right << 2, n);
        if (wet)
            for (int i = 0; i < n; i++) send[i] += ((buffer[i] >> 8) * volume >> 6) * wet >> 15;
        s->ch[c].at = at >> 12;
        s->ch[c].frac = at << 4;
        echo |= wet;
        used = 6;
    }
    // The ADPCM voices run at a third of the rate.
    for (int c = 0; c < 3; c++)
    {
        if (s->ad[c].at >= s->ad[c].count * 3) continue;
        int volume = (int16_t)s->ad[c].volume;
        int right = volume * s->side[s->ad[c].pan] >> 14, l = volume * s->side[32 - s->ad[c].pan] >> 14;
        view_t w = {0};
        for (int i = 0; i < n && s->ad[c].at < s->ad[c].count * 3; i++, s->ad[c].at++)
        {
            uint32_t k = s->ad[c].at / 3;
            if (s->ad[c].at == k * 3)
            {
                int b = view_at(&w, s->rom, (uint32_t)(s->ad[c].bank & 0x7f) << 16 | ((s->ad[c].start + (k >> 1)) & 0xffff), 0);
                oki_next(&s->ad[c].a, k & 1 ? b & 15 : b >> 4);
            }
            bus[1][i] += s->ad[c].a.value * l >> 10;
            bus[2][i] += s->ad[c].a.value * right >> 10;
        }
        used = 6;
    }
    if (!echo && !s->held) return used;
    int feedback = (int16_t)s->feedback;
    uint32_t loud = 0;
    for (int i = 0; i < n; i++)
    {
        int16_t *e = &s->echo[s->echo_at];
        int v = *e, now = clip(send[i] + (v * feedback >> 15), -32768, 32767);
        *e = now;
        loud |= now < 0 ? -now : now;
        if (++s->echo_at >= s->echo_size) s->echo_at = 0;
        bus[0][i] += v;
    }
    // Rests until the memory has run out.
    s->held = loud >> 3 || echo ? s->echo_size : s->held > n ? s->held - n : 0;
    if (!s->held) memset(s->echo, 0, sizeof(s->echo));
    return used | 1;
}

static void qsound_skip(void *state, uint32_t n)
{
    qsound_t *s = state;
    for (int c = 0; c < 16; c++)
    {
        uint32_t end = s->ch[c].end << 12, loop = s->ch[c].loop << 12;
        uint64_t at = (s->ch[c].at << 12 | s->ch[c].frac >> 4) + (uint64_t)s->ch[c].step * n;
        if (at >= end)
        {
            if (loop) at -= ((at - end) / loop + 1) * loop;
            if (at >= end) at = end;
        }
        s->ch[c].at = at >> 12;
        s->ch[c].frac = at << 4;
    }
    for (int c = 0; c < 3; c++) s->ad[c].at = s->ad[c].at + n < s->ad[c].count * 3 ? s->ad[c].at + n : s->ad[c].count * 3;
}

static unsigned qsound_levels(const void *state, uint8_t *out)
{
    const qsound_t *s = state;
    for (int c = 0; c < 19; c++)
    {
        int v = (int16_t)(c < 16 ? s->ch[c].volume : s->ad[c - 16].volume);
        bool on = c < 16 ? s->ch[c].step && (s->ch[c].loop || s->ch[c].at < s->ch[c].end) : s->ad[c - 16].at < s->ad[c - 16].count * 3;
        out[c] = on ? decoder_level(v < 0 ? -v : v, 14) : 0;
    }
    return 19;
}

const chip_ops_t qsound_ops = {.size = sizeof(qsound_t), .init = qsound_init, .write = qsound_write, .render = qsound_render,
    .skip = qsound_skip, .native = qsound_rate, .stereo = 1, .sides = 1,
    .levels = qsound_levels};
