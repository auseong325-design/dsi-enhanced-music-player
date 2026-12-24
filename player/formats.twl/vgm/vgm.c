// Player for VGM 1.72 and GYM: logs of register writes to sound chips.
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "rack.h"
#include "fm.h"
#include "synth.h"
#include "tags.h"

extern size_t music_inflate_work(void);
extern size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);

enum {
    CHIPS = 0x29, NONE = 0xff,
    MAX_STREAMS = 48, MAX_BLOCKS = 8192, SNAPS = 12,
    HEADER = 0x100, TICKS = 44100,
#ifdef MUSIC_NTR
    MAX_FILE = 1200 << 10, SNAP_BYTES = 64 << 10,
#else
    MAX_FILE = 3700 << 10, SNAP_BYTES = 384 << 10,
#endif
};

// Chips by their numbers in the extra header.
enum {
    SN76489, YM2413, YM2612, YM2151, SEGAPCM, RF5C68, YM2203, YM2608, YM2610, YM3812, YM3526, Y8950, YMF262,
    RF5C164 = 0x10, PWM, AY8910, DMG, NES, UPD7759 = 0x16, OKIM6258, OKIM6295, K051649, K054539, HUC6280, C140,
    K053260, POKEY, QSOUND, WSWAN = 0x21, SAA1099 = 0x23,
};

// What a chip is made of. level: 256 is a gain of 1 at a chip volume of 256,
// measured against libvgm.
typedef struct { uint8_t chip, type, divide; uint16_t level; const chip_ops_t *ops; } part_t;
static const part_t parts[] = {
    {SN76489, 0, 1, 256, &sn76489_ops},
    {YM2413, FM_OPLL, 1, 128, &fm_mono_ops},
    {YM2612, FM_OPN2, 1, 256, &fm_ops}, {YM2612, 0, 1, 256, &dac_ops},
    {YM2151, FM_OPM, 1, 256, &fm_ops},
    {SEGAPCM, 0, 1, 256, &segapcm_ops},
    {RF5C68, 0, 1, 256, &rf5c68_ops},
    {YM2203, FM_OPN, 1, 256, &fm_mono_ops}, {YM2203, 0x10, 2, 128, &ay8910_ops},
    {YM2608, FM_OPNA, 1, 256, &fm_ops}, {YM2608, 0x10, 4, 256, &ay8910_ops}, {YM2608, 0, 1, 512, &adpcma_ops},
    {YM2610, FM_OPNA, 1, 256, &fm_ops}, {YM2610, 0x10, 4, 256, &ay8910_ops}, {YM2610, 0, 1, 512, &adpcma_ops},
    {YM3812, FM_OPL2, 1, 64, &fm_mono_ops},
    {YM3526, FM_OPL, 1, 64, &fm_mono_ops},
    {Y8950, FM_OPL, 1, 64, &fm_mono_ops},
    {YMF262, FM_OPL3, 1, 64, &fm_ops},
    {RF5C164, 0, 1, 127, &rf5c68_ops},
    {PWM, 0, 1, 1022, &pwm_ops},
    {AY8910, 0, 1, 127, &ay8910_ops},
    {DMG, 0, 1, 119, &dmg_ops},
    {NES, 0, 1, 62, &nes_ops},
    {UPD7759, 0, 1, 1067, &upd7759_ops},
    {OKIM6258, 0, 1, 507, &okim6258_ops},
    {OKIM6295, 0, 1, 128, &okim6295_ops},
    {K051649, 0, 1, 191, &scc_ops},
    {K054539, 0, 1, 256, &k054539_ops},
    {HUC6280, 0, 1, 256, &huc6280_ops},
    {C140, 0, 1, 171, &c140_ops},
    {K053260, 0, 1, 1022, &k053260_ops},
    {POKEY, 0, 1, 347, &pokey_ops},
    {QSOUND, 0, 1, 217, &qsound_ops},
    {WSWAN, 0, 1, 225, &wswan_ops},
    {SAA1099, 0, 1, 160, &saa1099_ops},
};
enum { PARTS = sizeof(parts) / sizeof(parts[0]) };

// Header offset of the clock, usual volume, its weight in the mix in halves, and
// types of the data blocks.
static const struct { uint8_t clock, weight; uint16_t volume; uint8_t rom, rom2; } chips[CHIPS] = {
    [SN76489] = {0x0c, 2, 0x80}, [YM2413] = {0x10, 1, 0x200}, [YM2612] = {0x2c, 2, 0x100}, [YM2151] = {0x30, 2, 0x100},
    [SEGAPCM] = {0x38, 2, 0x180, 0x80}, [RF5C68] = {0x40, 2, 0xb0, 0xc0}, [YM2203] = {0x44, 2, 0x100},
    [YM2608] = {0x48, 2, 0x80, 0x81}, [YM2610] = {0x4c, 2, 0x80, 0x83, 0x82}, [YM3812] = {0x50, 4, 0x100},
    [YM3526] = {0x54, 4, 0x100}, [Y8950] = {0x58, 4, 0x100, 0x88}, [YMF262] = {0x5c, 4, 0x100},
    [RF5C164] = {0x6c, 4, 0x80, 0xc1}, [PWM] = {0x70, 2, 0xe0}, [AY8910] = {0x74, 4, 0x100}, [DMG] = {0x80, 8, 0xc0},
    [NES] = {0x84, 4, 0x100, 0xc2}, [UPD7759] = {0x8c, 2, 0x11e, 0x8a}, [OKIM6258] = {0x90, 4, 0x1c0},
    [OKIM6295] = {0x98, 4, 0x100, 0x8b}, [K051649] = {0x9c, 4, 0xa0}, [K054539] = {0xa0, 2, 0x100, 0x8c},
    [HUC6280] = {0xa4, 2, 0x100}, [C140] = {0xa8, 2, 0x100, 0x8d}, [K053260] = {0xac, 2, 0x100, 0x8e},
    [POKEY] = {0xb0, 2, 0x100}, [QSOUND] = {0xb4, 2, 0x100, 0x8f}, [WSWAN] = {0xc0, 2, 0x100}, [SAA1099] = {0xc8, 2, 0x100},
};

// A stream of the commands 90 to 95: writes from a data block at a fixed rate.
typedef struct {
    uint64_t next, period;      // Output frames, STEP_TIME fraction bits
    uint32_t start, count, left, at;
    uint8_t id, chip, port, reg, bank, step, base, wide, on, loop, back;
} dac_stream_t;

// All that changes while playing, apart from the sound output.
typedef struct {
    uint32_t at, tick;          // Read position, and time of the next command
    uint32_t pcm;               // Read position of the commands 80 to 8F and E0
    uint32_t spread, writes, written;   // GYM: DAC writes over one frame
    uint16_t blocks;            // Data blocks reached
    uint8_t ended, streams;
    uint16_t have[MAX_UNITS];   // Samples the stream chips are ahead, for a snapshot
    uint64_t due;               // Next write of any stream
    dac_stream_t stream[];
} play_t;

typedef struct {
    uint8_t *file;
    uint32_t size, start, end, loop;    // Commands from start to end. loop: 0 for none
    uint32_t ticks, loop_ticks;
    uint32_t step;              // Output frames per tick, 30 fraction bits
    bool gym;
    uint64_t frame, base;       // Next output frame of the chips, and that as a time
    synth_clock_t clock;
    int loops;
    int micro;                  // Frames of the short fade at a natural end

    block_t *blocks;
    int block_count, block_room;
    uint8_t *unpacked;          // Decompressed blocks, linked by their first word
    const block_t *near;        // Where the last sample came from
    const uint8_t *table;       // Decompression table block
    uint32_t table_size;

    uint8_t prescale[2][2];     // YM2203 and YM2608: the clock divider at the first key, or 0
    uint8_t used[CHIPS];        // Bit 0: written to, bit 1: second chip, bit 2: YM2608 memory, 3: its drums
    uint8_t stream_ids[MAX_STREAMS], stream_count;
    uint8_t streamed[CHIPS];    // Chips of the streams. 1: only the DAC of the YM2612, 2: any
    uint8_t first[CHIPS][2];    // Unit, or NONE
    rack_t rack;

    play_t *play;               // Start of the pool of all states
    uint32_t pool, state_bytes;
    uint8_t *ram[MAX_UNITS];    // Sample memory the song writes to
    uint32_t ram_size[MAX_UNITS];
    int rams;
    int16_t *drums;
    // States to seek from, every snap_step frames. The first one is the start.
    uint8_t *snaps;
    uint32_t snap_step, snap_mask;
    int snap_count;

    int16_t hold[MIX_FRAMES][2];        // A rendered block and what is left of it
    int held, taken;
} vgm_t;

const uint8_t *rom_at(const rom_t *r, uint32_t address, uint32_t *left)
{
    if (r->pages)
    {
        *left = 2048 - (address & 2047);
        return r->pages[address >> 11 & 31] + (address & 2047);
    }
    if (r->ram)
    {
        address &= r->mask;
        *left = r->mask + 1 - address;
        return r->ram + address;
    }
    if (r->mask) address &= r->mask;
    uint32_t next = 1 << 24;
    for (int i = *r->count - 1; i >= 0; i--)
    {
        const block_t *b = r->blocks + i;
        if (b->type != r->type || b->second != r->second) continue;
        uint32_t in = address - b->start;
        if (in < b->size)
        {
            *left = b->size - in < next ? b->size - in : next;
            return b->data + in;
        }
        // A block that starts further on ends this one.
        if (b->start - address < next) next = b->start - address;
    }
    *left = next;
    return NULL;
}

// --- Commands ---------------------------------------------------------------------------------------

static inline void write_unit(vgm_t *v, int i, uint32_t t, bool sound, unsigned port, unsigned reg, unsigned data)
{
    rack_write(&v->rack, i, t, sound, port, reg, data);
}

static void put_now(vgm_t *v, uint32_t t, bool sound, unsigned chip, unsigned second, unsigned port, unsigned reg, unsigned data)
{
    unsigned i = chip < CHIPS ? v->first[chip][second & 1] : NONE;
    if (i == NONE) return;
    switch (chip)
    {
    case YM2612:
        if (!port && (reg == 0x2a || reg == 0x2b)) write_unit(v, i + 1, t, sound, 0, reg, data);
        if (!port && reg == 0x2a) return;
        if (port && reg == 0xb6) write_unit(v, i + 1, t, sound, 1, reg, data);
        break;
    case YM2203:
        if (reg < 0x10) i++;
        break;
    case YM2608:
        if (!port && reg < 0x10) i++;
        else if (!port && reg < 0x20) i += 2, reg &= 15;
        break;
    case YM2610:
        if (!port && reg < 0x10) i++;
        else if (port && reg < 0x30) i += 2;
        break;
    }
    write_unit(v, i, t, sound, port, reg, data);
}

static inline uint64_t frame_time(const vgm_t *v, uint32_t tick)
{
    return (uint64_t)tick * v->step >> (30 - STEP_TIME);
}

static uint32_t bank_size(const vgm_t *v, unsigned type)
{
    uint32_t size = 0;
    for (int i = 0; i < v->block_count; i++)
        if (v->blocks[i].type == type && v->blocks[i].start + v->blocks[i].size > size)
            size = v->blocks[i].start + v->blocks[i].size;
    return size;
}

static unsigned bank_byte(vgm_t *v, unsigned type, uint32_t at)
{
    // All sample banks are complete from the start, and none of their blocks
    // is over another.
    const block_t *b = v->near;
    if (b && b->type == type && at - b->start < b->size) return b->data[at - b->start];
    for (int i = 0; i < v->block_count; i++)
    {
        b = v->blocks + i;
        if (b->type != type || at - b->start >= b->size) continue;
        v->near = b;
        return b->data[at - b->start];
    }
    return 0;
}

static void streams_due(play_t *p)
{
    p->due = ~0ull;
    for (int i = 0; i < p->streams; i++)
        if (p->stream[i].on && p->stream[i].next < p->due) p->due = p->stream[i].next;
}

static void stream_start(dac_stream_t *s, uint64_t now, uint32_t count)
{
    s->count = s->left = count;
    s->at = s->back ? (count - 1) * s->step * (s->wide + 1) : 0;
    s->on = count && s->period;
    s->next = now;
}

static APART void stream_write(vgm_t *v, uint64_t base, bool sound)
{
    play_t *p = v->play;
    dac_stream_t *s = p->stream;
    while (!s->on || s->next != p->due) s++;
    uint32_t t = s->next > base ? s->next - base : 0;
    uint32_t at = s->start + s->at;
    unsigned chip = s->chip & 127, second = s->chip >> 7, data = bank_byte(v, s->bank, at);
    if (s->wide) data |= bank_byte(v, s->bank, at + 1) << 8;
    switch (chip)
    {
    case PWM: put_now(v, t, sound, chip, second, 0, s->reg & 15, data & 0xfff); break;
    case HUC6280:
        // The port selects the channel for this write alone.
        if (s->port < 6 && v->first[chip][second] != NONE)
        {
            unsigned old = *(uint8_t *)v->rack.units[v->first[chip][second]].state;
            put_now(v, t, sound, chip, second, 0, 0, s->port);
            put_now(v, t, sound, chip, second, 0, s->reg, data);
            put_now(v, t, sound, chip, second, 0, 0, old);
        }
        else put_now(v, t, sound, chip, second, 0, s->reg, data);
        break;
    case SN76489: put_now(v, t, sound, chip, second, 0, 0, data); break;
    default: put_now(v, t, sound, chip, second, s->port, s->reg, data); break;
    }
    unsigned unit = s->step * (s->wide + 1u);
    s->at = s->back ? s->at - unit : s->at + unit;
    if (!--s->left)
    {
        if (s->loop) s->left = s->count, s->at = s->back ? (s->count - 1) * unit : 0;
        else s->on = 0;
    }
    s->next += s->period;
    if (p->streams == 1) p->due = s->on ? s->next : ~0ull;
    else streams_due(p);
}

// The common streams, a DAC or ADPCM, in one go up to the time end. False:
// nothing was done.
static APART bool stream_batch(vgm_t *v, uint64_t base, uint64_t end, bool sound)
{
    play_t *p = v->play;
    dac_stream_t *s = p->stream;
    while (!s->on || s->next != p->due) s++;
    unsigned chip = s->chip & 127, i = chip < CHIPS ? v->first[chip][s->chip >> 7] : NONE;
    bool dac = chip == YM2612 && s->reg == 0x2a && !s->port;
    if (i == NONE || !(dac || (chip == OKIM6258 && s->reg == 1))) return false;
    if (s->back || s->left < 2 || s->period >> 31 || s->next < base) return false;
    for (int k = 0; k < p->streams; k++)
        if (p->stream + k != s && p->stream[k].on && p->stream[k].chip == s->chip) return false;
    uint32_t at = s->start + s->at;
    bank_byte(v, s->bank, at);
    const block_t *b = v->near;
    if (!b || b->type != s->bank || at - b->start >= b->size) return false;
    // The last byte of the stream is left for stream_write.
    uint32_t count = b->size - (at - b->start), t = s->next - base, stop = end - base, period = s->period, n = 0;
    if (s->step > 1) count = (count - 1) / s->step + 1;
    if (count > s->left - 1) count = s->left - 1;
    const uint8_t *data = b->data + (at - b->start);
    unit_t *u = v->rack.units + i + dac;
    mix_t *m = sound ? v->rack.mix : NULL;
    if (!dac) n = okim6258_feed(u->state, m, &u->at, data, s->step, count, t, period, stop);
    else if (sound)
        for (; n < count && t < stop; n++, t += period, data += s->step) dac_sample(u->state, m, t, *data);
    else
    {
        // Only the last one counts.
        n = (stop - t - 1) / period + 1;
        if (n > count) n = count;
        dac_sample(u->state, NULL, 0, data[(n - 1) * s->step]);
    }
    s->at += n * s->step;
    s->left -= n;
    s->next += (uint64_t)n * period;
    streams_due(p);
    return true;
}

// All writes of the streams before a time. They matter to no other chip, so
// it is enough to call this before anything else happens to theirs.
static void streams_run(vgm_t *v, uint64_t until, bool sound)
{
    while (v->play->due < until)
        if (!stream_batch(v, v->base, until, sound)) stream_write(v, v->base, sound);
}

static APART void stream_command(vgm_t *v, const uint8_t *c, bool sound)
{
    play_t *p = v->play;
    dac_stream_t *s = NULL;
    uint64_t now = frame_time(v, p->tick);
    streams_run(v, now, sound);
    if (c[0] == 0x94 && c[1] == 255)
    {
        for (int i = 0; i < p->streams; i++) p->stream[i].on = 0;
        p->due = ~0ull;
        return;
    }
    for (int i = 0; i < p->streams && !s; i++)
        if (p->stream[i].id == c[1]) s = &p->stream[i];
    if (!s) return;
    switch (c[0])
    {
    case 0x90:
        s->chip = c[2];
        s->port = c[3];
        s->reg = c[4];
        s->wide = (c[2] & 127) == PWM || (c[2] & 127) == QSOUND;
        if (!s->step) s->step = 1;
        s->on = 0;
        break;
    case 0x91:
        s->bank = c[2];
        s->step = c[3] ? c[3] : 1;
        s->base = c[4];
        break;
    case 0x92:
    {
        uint32_t rate = le32(c + 2);
        s->period = rate ? ((uint64_t)SYNTH_RATE << STEP_TIME) / rate : 0;
        if (rate && s->period < 1 << (STEP_TIME - 4)) s->period = 1 << (STEP_TIME - 4);
        if (!s->period) s->on = 0;
        break;
    }
    case 0x93:
    {
        uint32_t from = le32(c + 2), length = le32(c + 7), size = bank_size(v, s->bank), unit = s->step * (s->wide + 1u);
        if (from != ~0u) s->start = from + s->base * (s->wide + 1);
        s->loop = c[6] >> 7;
        s->back = c[6] >> 4 & 1;
        uint32_t count = s->count;
        switch (c[6] & 15)
        {
        case 1: count = length; break;
        case 2: count = s->period ? ((uint64_t)length * SYNTH_RATE << STEP_TIME) / s->period / 1000 : 0; break;
        case 3: count = s->start < size ? (size - s->start) / unit : 0; break;
        case 15: count = length / unit; break;
        }
        if (count > 1 << 24) count = 1 << 24;
        stream_start(s, now, count);
        break;
    }
    case 0x94: s->on = 0; break;
    case 0x95:
    {
        unsigned want = c[2] | c[3] << 8;
        const block_t *b = NULL;
        for (int i = 0; i < v->block_count; i++)
            if (v->blocks[i].type == s->bank && !want--) { b = v->blocks + i; break; }
        if (!b) break;
        s->start = b->start + s->base * (s->wide + 1);
        s->loop = c[4] & 1;
        s->back = c[4] >> 4 & 1;
        stream_start(s, now, b->size / (s->step * (s->wide + 1u)));
        break;
    }
    }
    streams_due(p);
}

static inline void put(vgm_t *v, uint32_t t, bool sound, unsigned chip, unsigned second, unsigned port, unsigned reg, unsigned data)
{
    unsigned streamed = chip < CHIPS ? v->streamed[chip] : 0;
    if (streamed > 1 || (streamed && (reg == 0xb6 || (reg >= 0x2a && reg <= 0x2b))))
    {
        unsigned i = v->first[chip][second & 1];
        if (chip == OKIM6258 && !sound && !reg && data & 1 && i != NONE) okim6258_stop(v->rack.units[i].state);
        streams_run(v, v->base + t, sound);
    }
    put_now(v, t, sound, chip, second, port, reg, data);
}

// Bytes after a command, or -1 for one that does not exist.
static const int8_t operands[256] = {
    [0x00 ... 0x2f] = -1, [0x30 ... 0x3f] = 1, [0x40 ... 0x4e] = 2, [0x4f ... 0x50] = 1, [0x51 ... 0x5f] = 2,
    [0x60] = -1, [0x61] = 2, [0x64] = 3, [0x65] = -1, [0x67] = 6, [0x68] = 11, [0x69 ... 0x6f] = -1,
    [0x90 ... 0x91] = 4, [0x92] = 5, [0x93] = 10, [0x94] = 1, [0x95] = 4, [0x96 ... 0x9f] = -1,
    [0xa0 ... 0xbf] = 2, [0xc0 ... 0xdf] = 3, [0xe0 ... 0xff] = 4,
};

static APART void ram_write(vgm_t *v, uint32_t t, bool sound, unsigned chip, unsigned second, uint32_t at, const uint8_t *data, uint32_t size)
{
    unsigned i = v->first[chip][second & 1];
    if (i == NONE || !v->rack.units[i].rom.ram) return;
    rom_t *r = &v->rack.units[i].rom;
    if (v->streamed[chip]) streams_run(v, v->base + t, sound);
    // What was heard so far comes from the old contents.
    rack_sync(&v->rack, v->rack.units + i, t, sound);
    for (uint32_t k = 0; k < size && k <= r->mask; k++) r->ram[(at + k) & r->mask] = data[k];
}

static APART void data_block(vgm_t *v, uint32_t t, bool sound, const uint8_t *c, uint32_t size)
{
    unsigned type = c[2], second = le32(c + 3) >> 31;
    const uint8_t *data = c + 7;
    if (type < 0xc0)
    {
        // The position alone tells whether it was seen before.
        while (v->play->blocks < v->block_count && v->blocks[v->play->blocks].type >= 0x80
            && v->blocks[v->play->blocks].data <= data + 8) v->play->blocks++;
        while (v->play->blocks < v->block_count && v->blocks[v->play->blocks].type < 0x80) v->play->blocks++;
        if (type == 0x81 && size > 8) ram_write(v, t, sound, YM2608, second, le32(data + 4), data + 8, size - 8);
        return;
    }
    static const uint8_t owner[3] = {RF5C68, RF5C164, NES};
    if (type < 0xc3 && size > 2) ram_write(v, t, sound, owner[type - 0xc0], second, le16(data), data + 2, size - 2);
}

// From a sample bank to the memory of a chip.
static APART void ram_copy(vgm_t *v, uint32_t t, bool sound, const uint8_t *c)
{
    uint32_t from = c[3] | c[4] << 8 | c[5] << 16, to = c[6] | c[7] << 8 | c[8] << 16;
    uint32_t size = c[9] | c[10] << 8 | c[11] << 16;
    unsigned chip = c[2] == 1 ? RF5C68 : c[2] == 2 ? RF5C164 : c[2] == 7 ? NES : NONE;
    if (chip == NONE) return;
    if (!size) size = 1 << 24;
    uint16_t all = v->block_count;
    rom_t rom = {.blocks = v->blocks, .count = &all, .type = c[2]};
    while (size)
    {
        uint32_t left;
        const uint8_t *data = rom_at(&rom, from, &left);
        if (!data) return;
        if (left > size) left = size;
        ram_write(v, t, sound, chip, 0, to, data, left);
        from += left, to += left, size -= left;
    }
}

static APART void command(vgm_t *v, uint32_t t, bool sound)
{
    // Chips of the commands 51 to 5F and B0 to BF.
    static const uint8_t fm[16] = {
        SN76489, YM2413, YM2612, YM2612, YM2151, YM2203, YM2608, YM2608, YM2610, YM2610, YM3812, YM3526, Y8950, NONE, YMF262, YMF262};
    static const uint8_t other[16] = {
        RF5C68, RF5C164, PWM, DMG, NES, NONE, UPD7759, OKIM6258, OKIM6295, HUC6280, K053260, POKEY, WSWAN, SAA1099, NONE, NONE};
    play_t *p = v->play;
    const uint8_t *c = v->file + p->at;
    unsigned op = p->at < v->end ? c[0] : 0x66;
    int more = operands[op];
    if (more < 0 || (uint32_t)more >= v->end - p->at) op = 0x66;
    p->at += more + 1;
    if (op > 0x50 && op < 0x60)
    {
        put(v, t, sound, fm[op & 15], 0, op == 0x53 || op == 0x57 || op == 0x59 || op == 0x5f, c[1], c[2]);
        return;
    }
    if (op > 0xa0 && op < 0xb0)
    {
        op &= 15;
        put(v, t, sound, fm[op], 1, op == 3 || op == 7 || op == 9 || op == 15, c[1], c[2]);
        return;
    }
    unsigned second = c[1] >> 7;
    switch (op)
    {
    case 0x30: put(v, t, sound, SN76489, 1, 1, 0, c[1]); break;
    case 0x31: put(v, t, sound, c[1] & 128 ? YM2203 : AY8910, c[1] >> 6, 1, 0, c[1] & 63); break;
    case 0x3f: put(v, t, sound, SN76489, 1, 0, 1, c[1]); break;
    case 0x4f: put(v, t, sound, SN76489, 0, 0, 1, c[1]); break;
    case 0x50: put(v, t, sound, SN76489, 0, 0, 0, c[1]); break;
    case 0x61: p->tick += le16(c + 1); break;
    case 0x62: p->tick += 735; break;
    case 0x63: p->tick += 882; break;
    case 0x66:
        if (v->loop && v->loop_ticks) p->at = v->loop;
        else p->ended = 1;
        break;
    case 0x67:
    {
        uint32_t size = le32(c + 3) & 0x7fffffff;
        if (size > v->end - p->at) size = v->end - p->at;
        data_block(v, t, sound, c, size);
        p->at += size;
        break;
    }
    case 0x68: ram_copy(v, t, sound, c); break;
    case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: stream_command(v, c, sound); break;
    case 0xa0: put(v, t, sound, AY8910, second, 0, c[1] & 127, c[2]); break;
    case 0xb2: put(v, t, sound, PWM, 0, 0, c[1] >> 4, (c[1] & 15) << 8 | c[2]); break;
    case 0xb0: case 0xb1: case 0xb3: case 0xb4: case 0xb6: case 0xb7: case 0xb8: case 0xb9: case 0xba: case 0xbb:
    case 0xbc: case 0xbd:
        put(v, t, sound, other[op & 15], second, 0, c[1] & 127, c[2]);
        break;
    case 0xc0: put(v, t, sound, SEGAPCM, c[2] >> 7, 0, c[1] | (c[2] & 127) << 8, c[3]); break;
    case 0xc1: put(v, t, sound, RF5C68, 0, 1, le16(c + 1), c[3]); break;
    case 0xc2: put(v, t, sound, RF5C164, 0, 1, le16(c + 1), c[3]); break;
    case 0xc4: put(v, t, sound, QSOUND, 0, 0, c[3], c[1] << 8 | c[2]); break;
    case 0xc6: put(v, t, sound, WSWAN, second, 1, (c[1] & 127) << 8 | c[2], c[3]); break;
    case 0xd2: put(v, t, sound, K051649, second, c[1] & 127, c[2], c[3]); break;
    case 0xd3: put(v, t, sound, K054539, second, 0, (c[1] & 127) << 8 | c[2], c[3]); break;
    case 0xd4: put(v, t, sound, C140, second, 0, (c[1] & 127) << 8 | c[2], c[3]); break;
    case 0xe0: p->pcm = le32(c + 1); break;
    }
}

// GYM has frames of 1/60 s without any time inside. The samples written to the
// DAC in one frame are spread evenly.
static APART void gym_command(vgm_t *v, uint32_t t, bool sound)
{
    play_t *p = v->play;
    const uint8_t *c = v->file + p->at;
    uint32_t left = v->end - p->at;
    unsigned op = left ? c[0] : 4, size = op == 0 ? 1 : op == 3 ? 2 : 3;
    if (op > 3 || size > left)
    {
        if (v->loop && v->loop_ticks) p->at = v->loop;
        else p->ended = 1;
        return;
    }
    if (!p->writes)
    {
        // A new frame: count its samples.
        p->writes = 1;
        for (uint32_t i = p->at; i < v->end && v->file[i] && v->file[i] <= 3; i += v->file[i] == 3 ? 2 : 3)
            if (v->file[i] == 1 && i + 2 < v->end && v->file[i + 1] == 0x2a) p->writes++;
        p->spread = p->written = 0;
    }
    p->at += size;
    if (op == 0)
    {
        p->tick += 735 - p->spread;
        p->writes = 0;
    }
    else if (op == 3) put(v, t, sound, SN76489, 0, 0, 0, c[1]);
    else
    {
        put(v, t, sound, YM2612, 0, op - 1, c[1], c[2]);
        if (op != 1 || c[1] != 0x2a) return;
        // The first count is one more than there are, so that it is never 0.
        uint32_t to = p->writes > 1 ? 735 * ++p->written / (p->writes - 1) : 0;
        p->tick += to - p->spread;
        p->spread = to;
    }
}

// Samples for the DAC of the YM2612 with their waits, up to 14000 per second:
// the commands 70 to 8F until another one, or the time end in output frames.
static APART void samples(vgm_t *v, uint64_t base, uint64_t end, bool sound)
{
    play_t *p = v->play;
    const uint8_t *c = v->file + p->at, *stop = v->file + v->end;
    unsigned unit = v->first[YM2612][0];
    void *dac = unit == NONE ? NULL : v->rack.units[unit + 1].state;
    uint32_t tick = p->tick, pcm = p->pcm;
    uint64_t t = frame_time(v, tick);
    int data = -1;
    for (; c < stop && t < end; c++, t = frame_time(v, tick))
    {
        unsigned op = *c;
        if (op >> 4 == 7) { tick += (op & 15) + 1; continue; }
        if (op >> 4 != 8) break;
        tick += op & 15;
        // Without sound only the last one counts.
        if (sound && dac) dac_sample(dac, v->rack.mix, t > base ? t - base : 0, bank_byte(v, 0, pcm));
        pcm++;
        data = 0;
    }
    if (data >= 0 && !sound && dac) dac_sample(dac, NULL, 0, bank_byte(v, 0, pcm - 1));
    p->at = c - v->file;
    p->tick = tick;
    p->pcm = pcm;
}

// n frames of all chips. With sound at most MIX_FRAMES, else SKIP.
static void run(vgm_t *v, int n, bool sound)
{
    play_t *p = v->play;
    uint64_t base = v->frame << STEP_TIME, end = base + ((uint32_t)n << STEP_TIME);
    v->base = base;
    while (!p->ended)
    {
        uint64_t t = frame_time(v, p->tick);
        if (t >= end) break;
        uint32_t at = t > base ? t - base : 0;
        if (v->gym) gym_command(v, at, sound);
        else if (p->at < v->end && v->file[p->at] >= 0x70 && v->file[p->at] < 0x90)
        {
            if (v->streamed[YM2612]) streams_run(v, t, sound);
            samples(v, base, v->streamed[YM2612] && p->due < end ? p->due + 1 : end, sound);
        }
        else command(v, at, sound);
    }
    streams_run(v, end, sound);
    rack_run(&v->rack, n, sound);
    v->frame += n;
}

// --- Opening ------------------------------------------------------------------------------------------

static bool add_block(vgm_t *v, unsigned type, unsigned second, uint32_t start, const uint8_t *data, uint32_t size)
{
    if (!size || v->block_count >= MAX_BLOCKS) return true;
    if (v->block_count == v->block_room)
    {
        int room = v->block_room ? v->block_room * 2 : 16;
        block_t *more = realloc(v->blocks, room * sizeof(block_t));
        if (!more) return false;
        v->blocks = more;
        v->block_room = room;
    }
    v->blocks[v->block_count++] = (block_t){start, size, data, type, second};
    return true;
}

// Types 40 to 7E: packed samples. Returns false without memory.
static bool unpack(vgm_t *v, unsigned type, const uint8_t *data, uint32_t size)
{
    if (size < 10) return true;
    uint32_t full = le32(data + 1);
    unsigned out_bits = data[5], in_bits = data[6], mode = data[7], add = le16(data + 8);
    unsigned wide = (out_bits + 7) / 8;
    if (data[0] > 1 || !out_bits || out_bits > 16 || !in_bits || in_bits > 16) return true;
    const uint8_t *table = NULL;
    uint32_t entries = 0;
    if (data[0] == 1 || mode == 2)
    {
        // 7F: compression, mode, both sizes, count, values.
        if (v->table_size < 6 || v->table[2] != out_bits || v->table[3] != in_bits) return true;
        table = v->table + 6;
        entries = le16(v->table + 4);
        if (entries > (v->table_size - 6) / wide) entries = (v->table_size - 6) / wide;
    }
    // No more than the bits hold.
    uint64_t most = (uint64_t)(size - 10) * 8 / in_bits * wide;
    if (full > most) full = most;
    full -= full % wide;
    if (!full || full > MAX_FILE) return true;
    uint8_t *memory = malloc(full + sizeof(uint8_t *) + 4);
    if (!memory) return false;
    memcpy(memory, &v->unpacked, sizeof(uint8_t *));
    v->unpacked = memory;
    uint8_t *out = memory + sizeof(uint8_t *);
    const uint8_t *in = data + 10;
    uint32_t bits = 0, have = 0, value = add, mask = (1u << out_bits) - 1;
    for (uint32_t at = 0; at < full; at += wide)
    {
        while (have < in_bits) bits = bits << 8 | *in++, have += 8;
        have -= in_bits;
        uint32_t code = bits >> have & ((1u << in_bits) - 1), entry = 0;
        if (table && code < entries) entry = wide == 2 ? le16(table + code * 2) : table[code];
        if (data[0] == 1) value = (value + entry) & mask;
        else if (mode == 0) value = code + add;
        else if (mode == 1) value = (code << (out_bits > in_bits ? out_bits - in_bits : 0)) + add;
        else value = entry;
        out[at] = value;
        if (wide == 2) out[at + 1] = value >> 8;
    }
    return add_block(v, type & 0x3f, 0, bank_size(v, type & 0x3f), out, full);
}

static void use(vgm_t *v, unsigned chip, unsigned second)
{
    if (chip < CHIPS) v->used[chip] |= second & 1 ? 2 : 1;
}

// The OPN chips divide their clock by 6, 3 or 2. No song changes it later on.
static void prescale(vgm_t *v, int chip, unsigned second, unsigned reg)
{
    uint8_t *p = &v->prescale[chip][second];
    if (reg == 0x28) *p |= 128;
    else if (reg >= 0x2d && reg <= 0x2f && !(*p & 128)) *p = reg - 0x2d;
}

// Walks through all commands once: length, blocks, and the chips in use.
static bool scan(vgm_t *v)
{
    static const uint8_t fm[16] = {
        SN76489, YM2413, YM2612, YM2612, YM2151, YM2203, YM2608, YM2608, YM2610, YM2610, YM3812, YM3526, Y8950, NONE, YMF262, YMF262};
    static const uint8_t other[16] = {
        RF5C68, RF5C164, PWM, DMG, NES, NONE, UPD7759, OKIM6258, OKIM6295, HUC6280, K053260, POKEY, WSWAN, SAA1099, NONE, NONE};
    uint32_t at = v->start, tick = 0, loop_tick = ~0u;
    while (at < v->end)
    {
        if (at == v->loop) loop_tick = tick;
        const uint8_t *c = v->file + at;
        unsigned op = c[0];
        int more = operands[op];
        if (more < 0 || (uint32_t)more >= v->end - at || op == 0x66) break;
        at += more + 1;
        if (tick >> 31) break;
        if (op >= 0x70 && op < 0x80) tick += (op & 15) + 1;
        else if (op >= 0x80 && op < 0x90) use(v, YM2612, 0), tick += op & 15;
        else if (op > 0x50 && op < 0x60)
        {
            use(v, fm[op & 15], 0);
            if (op == 0x55 || op == 0x56) prescale(v, op == 0x56, 0, c[1]);
            if (op == 0x56 && c[1] >= 0x10 && c[1] < 0x20) v->used[YM2608] |= 8;
            if (op == 0x57 && !c[1] && (c[2] & 0x60) == 0x60) v->used[YM2608] |= 4;
        }
        else if (op > 0xa0 && op < 0xb0)
        {
            use(v, fm[op & 15], 1);
            if (op == 0xa5 || op == 0xa6) prescale(v, op == 0xa6, 1, c[1]);
            if (op == 0xa6 && c[1] >= 0x10 && c[1] < 0x20) v->used[YM2608] |= 8;
            if (op == 0xa7 && !c[1] && (c[2] & 0x60) == 0x60) v->used[YM2608] |= 4;
        }
        else if (op >= 0xb0 && op < 0xc0) use(v, other[op & 15], op == 0xb2 ? 0 : c[1] >> 7);
        else switch (op)
        {
        case 0x30: use(v, SN76489, 1); break;
        case 0x50: use(v, SN76489, 0); break;
        case 0x61: tick += le16(c + 1); break;
        case 0x62: tick += 735; break;
        case 0x63: tick += 882; break;
        case 0x67:
        {
            uint32_t size = le32(c + 3) & 0x7fffffff;
            unsigned second = c[6] >> 7, type = c[2];
            const uint8_t *data = c + 7;
            if (size > v->end - at) size = v->end - at;
            at += size;
            bool ok = true;
            if (type < 0x40) ok = add_block(v, type, 0, bank_size(v, type), data, size);
            else if (type == 0x7f) v->table = data, v->table_size = size;
            else if (type < 0x80) ok = unpack(v, type, data, size);
            else if (type < 0xc0 && size > 8) ok = add_block(v, type, second, le32(data + 4), data + 8, size - 8);
            if (!ok) return false;
            break;
        }
        case 0x90:
        {
            use(v, c[2] & 127, c[2] >> 7);
            if ((c[2] & 127) < CHIPS) v->streamed[c[2] & 127] |= (c[2] & 127) == YM2612 && !c[3] && c[4] == 0x2a ? 1 : 2;
            int i = 0;
            while (i < v->stream_count && v->stream_ids[i] != c[1]) i++;
            if (i == v->stream_count && i < MAX_STREAMS) v->stream_ids[v->stream_count++] = c[1];
            break;
        }
        case 0xa0: use(v, AY8910, c[1] >> 7); break;
        case 0xc0: use(v, SEGAPCM, c[2] >> 7); break;
        case 0xc1: use(v, RF5C68, 0); break;
        case 0xc2: use(v, RF5C164, 0); break;
        case 0xc4: use(v, QSOUND, 0); break;
        case 0xc6: use(v, WSWAN, c[1] >> 7); break;
        case 0xd2: use(v, K051649, c[1] >> 7); break;
        case 0xd3: use(v, K054539, c[1] >> 7); break;
        case 0xd4: use(v, C140, c[1] >> 7); break;
        }
    }
    v->ticks = tick;
    v->loop_ticks = loop_tick < tick ? tick - loop_tick : 0;
    return true;
}

static bool gym_scan(vgm_t *v, uint32_t loop_frame)
{
    uint32_t at = v->start, frames = 0;
    v->loop = 0;
    while (at < v->end && v->file[at] <= 3)
    {
        if (loop_frame && frames == loop_frame && !v->loop) v->loop = at;
        unsigned op = v->file[at];
        if (!op) frames++;
        else use(v, op == 3 ? SN76489 : YM2612, 0);
        at += op == 0 ? 1 : op == 3 ? 2 : 3;
    }
    v->ticks = frames * 735;
    v->loop_ticks = v->loop ? (frames - loop_frame) * 735 : 0;
    return frames > 0;
}

// 2^(x/32) with 16 fraction bits.
static uint32_t power(int x)
{
    uint32_t v = 65536;
    for (int i = x & 31; i; i--) v = v * 66971ull >> 16;
    return x < 0 ? v >> -(x >> 5) : v << (x >> 5);
}

// Fields a header does not have are zero.
static uint32_t field(const vgm_t *v, uint32_t at, int bytes)
{
    uint32_t end = v->start;
    if (end > 0xc0 && at < 0xbc)
    {
        uint32_t extra = le32(v->file + 0xbc);
        if (extra && 0xbc + extra < end && extra < v->size) end = 0xbc + extra;
    }
    if (at + bytes > end || at + bytes > v->size) return 0;
    const uint8_t *p = v->file + at;
    return bytes == 4 ? le32(p) : bytes == 2 ? le16(p) : *p;
}

// A list of the extra header. which: 1 clocks, 2 volumes.
static const uint8_t *extra_list(const vgm_t *v, int which, int entry, int *count)
{
    *count = 0;
    uint32_t at = field(v, 0xbc, 4);
    if (!at || at > v->size || v->size - at < 0xbc + 12u) return NULL;
    at += 0xbc;
    if (le32(v->file + at) < 4u + which * 4) return NULL;
    uint32_t list = le32(v->file + at + which * 4);
    if (!list || list >= v->size - at) return NULL;
    at += which * 4 + list;
    if (at >= v->size) return NULL;
    int n = v->file[at];
    if ((v->size - at - 1) / entry < (uint32_t)n) n = (v->size - at - 1) / entry;
    *count = n;
    return v->file + at + 1;
}

static uint32_t chip_clock(const vgm_t *v, unsigned chip, unsigned second)
{
    if (v->gym) return chip == YM2612 ? 7670454 : 3579545;
    uint32_t clock = field(v, chips[chip].clock, 4);
    uint32_t version = le32(v->file + 8);
    if (version < 0x110 && !clock && (chip == YM2612 || chip == YM2151)) clock = field(v, 0x10, 4);
    if (second)
    {
        int n;
        const uint8_t *p = extra_list(v, 1, 5, &n);
        for (; n; n--, p += 5) if (p[0] == chip) return (clock & 0x80000000) | (le32(p + 1) & 0x3fffffff);
    }
    return clock & ~0x40000000;
}

// Volume of a chip as the format defines it, 256 is normal. part: 1 for the SSG.
static uint32_t chip_volume(const vgm_t *v, unsigned chip, unsigned second, unsigned part)
{
    uint32_t volume = chips[chip].volume;
    int n = 0;
    const uint8_t *p = v->gym ? NULL : extra_list(v, 2, 4, &n);
    for (; n; n--, p += 4)
        if (p[0] == (chip | part << 7) && (p[1] & 1) == second)
        {
            uint32_t to = le16(p + 2);
            volume = to & 0x8000 ? volume * (to & 0x7fff) >> 8 : to;
        }
    return volume * chips[chip].weight / 2;
}

static bool add_ram(vgm_t *v, rom_t *r, uint32_t bytes)
{
    r->ram = calloc(1, bytes);
    r->mask = bytes - 1;
    v->ram_size[v->rams] = bytes;
    v->ram[v->rams++] = r->ram;
    return r->ram;
}

static uint32_t rom_mask(const vgm_t *v, unsigned type)
{
    uint32_t size = 0;
    for (int i = 0; i < v->block_count; i++)
        if (v->blocks[i].type == type)
        {
            uint32_t whole = le32(v->blocks[i].data - 8), end = v->blocks[i].start + v->blocks[i].size;
            if (whole > size && whole <= 1 << 26) size = whole;
            if (end > size && end <= 1 << 26) size = end;
        }
    uint32_t mask = 1;
    while (mask < size) mask *= 2;
    return size ? mask - 1 : 0;
}

static void describe(const vgm_t *v, const part_t *part, unsigned second, setup_t *u)
{
    uint32_t clock = chip_clock(v, part->chip, second);
    *u = (setup_t){.rate = SYNTH_RATE, .type = part->type};
    u->special = clock >> 31;
    u->clock = (clock & 0x3fffffff) / part->divide;
    switch (part->chip)
    {
    case SN76489:
        u->type = field(v, 0x2a, 1);
        u->extra = field(v, 0x28, 2);
        u->flags = field(v, 0x2b, 1);
        if (v->gym) u->type = 16, u->extra = 9, u->flags = 0;
        break;
    case YM2413: if (u->special) u->type = FM_VRC7; break;
    case SEGAPCM: u->extra = field(v, 0x3c, 4); break;
    case YM2203: if (part->type == 0x10) u->flags = field(v, 0x7a, 1); break;
    case YM2608: u->flags = part->type == 0x10 ? field(v, 0x7b, 1) : part->ops == &fm_ops; break;
    case YM2610: u->flags = part->type == 0x10 ? 0 : 1 | (u->special ? 4 : 2); break;
    case YM3812: if (u->special) u->extra = second ? 2 : 1; break;
    case Y8950: u->flags = 1; break;
    case AY8910:
        u->type = field(v, 0x78, 1);
        u->flags = field(v, 0x79, 1);
        break;
    case OKIM6258: u->flags = field(v, 0x94, 1); break;
    case K054539: u->flags = field(v, 0x95, 1); break;
    case C140: u->flags = field(v, 0x96, 1); break;
    }
    if (part->chip == YM2203 || part->chip == YM2608)
    {
        unsigned p = v->prescale[part->chip == YM2608][second] & 3;
        u->clock *= part->type == 0x10 ? 1 << p : p + 1;
    }
}

static uint32_t state_size(const part_t *part, const setup_t *u)
{
    return aligned(part->ops->size + (part->ops->init == fm_ops.init ? fm_size(u->type) : 0));
}

// Two OPL2 with sides of their own need two channels.
static uint32_t stream_bytes(const part_t *part, setup_t *u, bool *stereo)
{
    *stereo = part->ops->stereo || (part->chip == YM3812 && u->extra);
    return part->ops->native ? aligned(stream_size(part->ops->native(u), SYNTH_RATE, *stereo)) : 0;
}

static bool sane(const part_t *part, const setup_t *u)
{
    if (u->clock < 1000 || u->clock > 100000000) return false;
    uint32_t rate = part->ops->native ? part->ops->native(u) : SYNTH_RATE;
    return rate >= 1000 && rate <= 400000;
}

static bool add_units(vgm_t *v)
{
    // The volumes that count add up to one or two chips at full level.
    uint32_t total = 0, scale = 256;
    for (int c = 0; c < CHIPS; c++)
        for (int k = 0; k < 2; k++)
            // The square waves of the OPN chips count as well.
            if (v->used[c] >> k & 1 && chip_clock(v, c, k)) total += chip_volume(v, c, k, 0) + (c >= YM2203 && c <= YM2610 ? 0x80 : 0);
    while (total && total <= 0x180 && scale < 2048) total *= 2, scale *= 2;
    while (total > 0x340) total /= 2, scale /= 2;
    // Four square waves alone have large peaks.
    if (scale > 768) scale = 768;
    int modifier = v->gym ? 0 : (int)field(v, 0x7c, 1);
    if (modifier > 0xc0) modifier -= modifier == 0xc1 ? 0x101 : 0x100;
    scale = (uint64_t)scale * power(modifier) >> 16;

    // Places for all states in one block, followed by the streams and tables.
    uint32_t states = aligned(sizeof(play_t) + v->stream_count * sizeof(dac_stream_t)), streams = 0;
    uint32_t state_at[MAX_UNITS], stream_at[MAX_UNITS], tables_at[MAX_UNITS];
    uint8_t part_of[MAX_UNITS], second_of[MAX_UNITS];
    int n = 0;
    setup_t u;
    bool stereo;
    for (int from = 0, to; from < PARTS; from = to)
    {
        for (to = from; to < PARTS && parts[to].chip == parts[from].chip;) to++;
        for (int second = 0; second < 2; second++)
        {
            bool good = v->used[parts[from].chip] >> second & 1 && n + to - from <= MAX_UNITS;
            for (int i = from; i < to && good; i++) describe(v, parts + i, second, &u), good = sane(parts + i, &u);
            if (!good) continue;
            v->first[parts[from].chip][second] = n;
            for (int i = from; i < to; i++, n++)
            {
                describe(v, parts + i, second, &u);
                part_of[n] = i;
                second_of[n] = second;
                state_at[n] = states;
                stream_at[n] = streams;
                states += state_size(parts + i, &u);
                streams += stream_bytes(parts + i, &u, &stereo);
                tables_at[n] = streams;
                if (second && v->first[parts[from].chip][0] != NONE) tables_at[n] = tables_at[v->first[parts[from].chip][0] + i - from];
                else if (parts[i].ops->tables) streams += aligned(parts[i].ops->tables(&u));
            }
        }
    }
    v->rack.count = n;
    v->pool = states;
    v->play = calloc(1, states + streams);
    if (!v->play) return false;

    for (int i = 0; i < n; i++)
    {
        const part_t *part = parts + part_of[i];
        unit_t *t = v->rack.units + i;
        unsigned type = part->ops == &adpcma_ops ? chips[part->chip].rom2 : chips[part->chip].rom;
        describe(v, part, second_of[i], &u);
        t->ops = part->ops;
        t->state = (char *)v->play + state_at[i];
        t->rom = (rom_t){.blocks = v->blocks, .count = &v->play->blocks, .type = type, .second = second_of[i]};
        t->rom.mask = type >= 0x80 && type < 0xc0 ? rom_mask(v, type) : 0;
        // The second memory of the YM2610 may be the first one again.
        if (type == 0x83 && !t->rom.mask) t->rom.type = 0x82, t->rom.mask = rom_mask(v, 0x82);
        if (part->ops == &rf5c68_ops || part->chip == NES)
        {
            if (!add_ram(v, &t->rom, 0x10000)) return false;
        }
        else if (part->chip == YM2608 && part->ops == &fm_ops && v->used[YM2608] & 4)
        {
            if (!add_ram(v, &t->rom, 0x40000)) return false;
        }
        else if (part->chip == YM2608 && part->ops == &adpcma_ops && v->used[YM2608] & 8)
        {
            if (!v->drums)
            {
                v->drums = malloc(DRUM_SAMPLES * sizeof(int16_t));
                if (!v->drums) return false;
                drums_make(v->drums);
            }
            t->rom.ram = (uint8_t *)v->drums;
        }
        u.rom = &t->rom;
        u.gain = (uint64_t)chip_volume(v, part->chip, second_of[i], part->type == 0x10) * part->level * scale >> 8;
        u.tables = (char *)v->play + states + tables_at[i];
        part->ops->init(t->state, &u);
        if (!stream_bytes(part, &u, &stereo))
        {
            v->rack.steps = true;
            continue;
        }
        stream_t *s = (stream_t *)((char *)v->play + states + stream_at[i]);
        rack_stream(&v->rack, t, s, part->ops->native(&u), SYNTH_RATE, stereo, u.gain);
    }
    return true;
}

static void restart(vgm_t *v)
{
    play_t *p = v->play;
    p->at = v->start;
    p->tick = 0;
    p->streams = v->stream_count;
    p->due = ~0ull;
    for (int i = 0; i < p->streams; i++) p->stream[i] = (dac_stream_t){.id = v->stream_ids[i], .step = 1};
}

static void tags(track_info_t *info, const uint8_t *text, uint32_t size)
{
    // Pairs in English and Japanese, only the author's keys matter here.
    static const char *const key[4] = {"TITLE", "ALBUM", NULL, "ARTIST"};
    uint32_t at = 0;
    for (int i = 0; i < 9; i++)
    {
        uint32_t end = at;
        while (end + 1 < size && (text[end] || text[end + 1])) end += 2;
        if (end > at && i < 8 && key[i >> 1]) format_tag(info, key[i >> 1], TEXT_UTF16, text + at, end - at);
        at = end + 2;
        if (at >= size) break;
    }
}

static void lengths(vgm_t *v, track_info_t *info, int loops)
{
    uint64_t body = v->ticks + (uint64_t)v->loop_ticks * (v->loop_ticks ? loops - 1 : 0);
    v->step = (((uint64_t)SYNTH_RATE << 30) + TICKS / 2) / TICKS;
    uint64_t frames = (body * SYNTH_RATE + TICKS - 1) / TICKS;
    synth_length(&v->clock, frames, v->loop_ticks ? SYNTH_FADE * SYNTH_RATE : 0);
    v->micro = v->loop_ticks ? 0 : SYNTH_RATE / 200;
    snprintf(info->codec, sizeof(info->codec), v->gym ? "GYM" : "VGM");
    info->rate = SYNTH_RATE;
    info->channels = 2;
    info->bits = 16;
    info->gapless = true;
    info->total_frames = v->clock.end;
}

static int loop_count(int base, unsigned modifier)
{
    int loops = SYNTH_LOOPS * (modifier ? modifier : 16) / 16 - base;
    return loops < 1 ? 1 : loops;
}

static bool gym_open(decoder_t *d, vgm_t *v, track_info_t *info)
{
    v->gym = true;
    v->end = v->size;
    uint32_t loop = 0;
    if (v->size >= 428 && !memcmp(v->file, "GYMX", 4))
    {
        static const struct { uint8_t at; const char *key; } text[3] = {{4, "TITLE"}, {36, "ALBUM"}, {68, "ARTIST"}};
        for (int i = 0; i < 3; i++)
            if (memcmp(v->file + text[i].at, "Unknown ", 8)) format_tag(info, text[i].key, TEXT_LEGACY, v->file + text[i].at, 32);
        loop = le32(v->file + 420);
        uint32_t full = le32(v->file + 424);
        v->start = 428;
        if (full)
        {
            uint8_t *out = full <= MAX_FILE ? malloc(full + 16) : NULL;
            void *work = out ? calloc(1, music_inflate_work()) : NULL;
            bool ok = work && music_inflate(work, v->file + 428, v->size - 428, out, full, true) == full;
            free(work);
            if (!ok)
            {
                snprintf(d->error, sizeof(d->error), full > MAX_FILE ? "File too large" : out ? "Damaged GYM data" : "Out of memory");
                free(out);
                return false;
            }
            free(v->file);
            v->file = out;
            v->start = 0;
            v->size = v->end = full;
        }
    }
    if (!gym_scan(v, loop))
    {
        snprintf(d->error, sizeof(d->error), "Invalid GYM data");
        return false;
    }
    lengths(v, info, SYNTH_LOOPS);
    return true;
}

// Fields in the first 256 bytes. Returns the place of the tags, or 0.
static uint32_t header(decoder_t *d, vgm_t *v)
{
    uint32_t version = le32(v->file + 8), data = version >= 0x150 ? le32(v->file + 0x34) : 0;
    v->start = data && data < v->size - 0x34 ? data + 0x34 : 0x40;
    if (v->start < 0x38 || v->start >= v->size) v->start = 0x40;
    v->end = v->size;
    uint32_t loop = le32(v->file + 0x1c), gd3 = le32(v->file + 0x14);
    v->loop = loop && loop < v->size - 0x1c && loop + 0x1c >= v->start && le32(v->file + 0x20) ? loop + 0x1c : 0;
    v->ticks = le32(v->file + 0x18);
    v->loop_ticks = v->loop ? le32(v->file + 0x20) : 0;
    if (v->loop_ticks > v->ticks) v->loop_ticks = v->ticks;
    v->loops = loop_count((int8_t)field(v, 0x7e, 1), field(v, 0x7f, 1));
    return gd3 && gd3 < v->size - 0x14 && v->size - 0x14 - gd3 >= 12 ? gd3 + 0x14 : 0;
}

static void keep(vgm_t *v)
{
    unsigned i = v->frame / v->snap_step;
    if (v->frame % v->snap_step || i >= (unsigned)v->snap_count || v->snap_mask >> i & 1) return;
    rack_keep(&v->rack, v->play->have);
    memcpy(v->snaps + i * v->pool, v->play, v->pool);
    v->snap_mask |= 1u << i;
}

static bool vgm_open(decoder_t *d, track_info_t *info)
{
    vgm_t *v = calloc(1, sizeof(*v));
    d->priv = v;
    if (!v) goto memory;
    memset(v->first, NONE, sizeof(v->first));
    v->file = dio_load(d, MAX_FILE, &v->size);
    if (!v->file) return false;
    size_t name = strlen(d->path);
    bool gym = name > 4 && (!memcmp(v->file, "GYMX", 4) || (v->size > 4 && memcmp(v->file, "Vgm ", 4) && v->file[0] <= 3));
    if (gym)
    {
        if (!gym_open(d, v, info)) return false;
    }
    else
    {
        if (v->size < 0x40 || memcmp(v->file, "Vgm ", 4))
        {
            snprintf(d->error, sizeof(d->error), "Invalid VGM header");
            return false;
        }
        uint32_t at = header(d, v);
        if (at && !memcmp(v->file + at, "Gd3 ", 4))
        {
            uint32_t size = le32(v->file + at + 8), left = v->size - at - 12;
            tags(info, v->file + at + 12, size < left ? size : left);
            // Usually the tags come last. Never read them as commands.
            if (at > v->start) v->end = at;
        }
        if (!d->probing || !v->ticks)
            if (!scan(v)) goto memory;
        lengths(v, info, v->loops);
    }
    if (!v->ticks)
    {
        snprintf(d->error, sizeof(d->error), "No music in this file");
        return false;
    }
    if (d->probing) return true;
    v->rack.mix = calloc(1, sizeof(mix_t));
    if (!v->rack.mix || !add_units(v)) goto memory;
    if (!v->rack.count)
    {
        snprintf(d->error, sizeof(d->error), "No supported sound chip");
        return false;
    }
    restart(v);
    // A song that also changes sample memory has only its start to go back to.
    v->snap_count = v->rams ? 1 : SNAP_BYTES / v->pool;
    if (v->snap_count < 1) v->snap_count = 1;
    if (v->snap_count > SNAPS) v->snap_count = SNAPS;
    v->snaps = malloc(v->snap_count * v->pool);
    if (!v->snaps && v->snap_count > 1) v->snap_count = 1, v->snaps = malloc(v->pool);
    if (!v->snaps) goto memory;
    v->snap_step = (v->clock.end / v->snap_count / SKIP + 1) * SKIP;
    keep(v);
    return true;
memory:
    snprintf(d->error, sizeof(d->error), "Out of memory");
    return false;
}

static void vgm_close(decoder_t *d)
{
    vgm_t *v = d->priv;
    if (!v) return;
    for (uint8_t *p = v->unpacked, *next; p; p = next)
    {
        memcpy(&next, p, sizeof(next));
        free(p);
    }
    for (int i = 0; i < v->rams; i++) free(v->ram[i]);
    free(v->drums);
    free(v->file);
    free(v->blocks);
    free(v->play);
    free(v->snaps);
    free(v->rack.mix);
    free(v);
    d->priv = NULL;
}

// Tags and length of a file that is not packed, with few reads.
static bool vgm_probe(decoder_t *d, track_info_t *info)
{
    enum { TAGS = 4096 };
    uint8_t head[256] = {0};
    long got = dio_read(d, head, sizeof(head));
    if (got >= 0x40 && !memcmp(head, "Vgm ", 4))
    {
        vgm_t *v = calloc(1, sizeof(*v));
        if (!v) return false;
        v->file = head;
        v->size = d->file_size;
        uint32_t at = header(d, v);
        bool good = v->ticks;
        if (good) lengths(v, info, v->loops);
        free(v);
        uint8_t *text = good && at && !dio_seek(d, at, SEEK_SET) ? malloc(TAGS) : NULL;
        got = text ? dio_read(d, text, TAGS) : 0;
        if (got >= 12 && !memcmp(text, "Gd3 ", 4)) tags(info, text + 12, le32(text + 8) < got - 12u ? le32(text + 8) : got - 12u);
        free(text);
        if (good) return true;
        memset(&info->tags, 0, sizeof(info->tags));
    }
    dio_seek(d, 0, SEEK_SET);
    bool was = d->probing;
    d->probing = true;
    bool good = vgm_open(d, info);
    vgm_close(d);
    d->probing = was;
    return good;
}

// --- Playing ---------------------------------------------------------------------------------------------

static void block(vgm_t *v)
{
    keep(v);
    run(v, MIX_FRAMES, true);
    rack_mix(&v->rack, v->hold, MIX_FRAMES);
    v->held = MIX_FRAMES;
    v->taken = 0;
}

static int vgm_read(decoder_t *d, int16_t *out, int max_frames)
{
    vgm_t *v = d->priv;
    int n = synth_want(&v->clock, max_frames), done = 0;
    while (done < n)
    {
        if (v->taken == v->held) block(v);
        int count = v->held - v->taken;
        if (count > n - done) count = n - done;
        memcpy(out + done * 2, v->hold[v->taken], count * 4);
        v->taken += count;
        done += count;
    }
    uint64_t pos = v->clock.pos;
    synth_advance(&v->clock, out, n, 2);
    // No click where a song stops in the middle of a sound.
    if (v->micro && pos + n + v->micro > v->clock.end)
        for (int i = 0; i < n; i++)
        {
            uint32_t left = v->clock.end - pos - i;
            if (left >= (uint32_t)v->micro) continue;
            int gain = left * 32768 / v->micro;
            out[i * 2] = out[i * 2] * gain >> 15;
            out[i * 2 + 1] = out[i * 2 + 1] * gain >> 15;
        }
    return n;
}

static uint64_t vgm_seek(decoder_t *d, uint64_t frame)
{
    vgm_t *v = d->priv;
    if (frame > v->clock.end) frame = v->clock.end;
    // Whole blocks, and a little sound before the target to settle.
    uint64_t target = frame / MIX_FRAMES * MIX_FRAMES, quiet = target > WARM ? target - WARM : 0;
    int best = quiet / v->snap_step;
    if (best >= v->snap_count) best = v->snap_count - 1;
    while (!(v->snap_mask >> best & 1)) best--;
    uint64_t snap = (uint64_t)best * v->snap_step;
    if (v->frame > quiet || v->frame < snap)
    {
        if (!best) for (int i = 0; i < v->rams; i++) memset(v->ram[i], 0, v->ram_size[i]);
        memcpy(v->play, v->snaps + best * v->pool, v->pool);
        v->frame = snap;
        rack_seek(&v->rack, snap, v->play->have);
    }
    while (v->frame < quiet)
    {
        keep(v);
        uint32_t n = SKIP - v->frame % SKIP;
        run(v, quiet - v->frame < n ? quiet - v->frame : n, false);
        // Stopped: from here on.
        if (!decoder_continue()) quiet = v->frame, frame = target = quiet + WARM;
    }
    rack_clear(&v->rack);
    while (v->frame < target)
    {
        block(v);
        if (quiet) rack_settle(&v->rack, v->hold, v->frame - quiet);
    }
    v->clock.pos = v->frame < v->clock.end ? v->frame : v->clock.end;
    v->held = v->taken = 0;
    if (frame > target)
    {
        block(v);
        v->taken = frame - target;
        v->clock.pos = frame;
    }
    return v->clock.pos;
}

static unsigned vgm_levels(const decoder_t *d, uint8_t level[DECODER_LEVELS])
{
    const vgm_t *v = d->priv;
    return v ? rack_levels(&v->rack, level) : 0;
}

const decoder_ops_t vgm_ops = {.open = vgm_open, .seek = vgm_seek, .close = vgm_close, .read16 = vgm_read,
    .probe = vgm_probe, .levels = vgm_levels};
