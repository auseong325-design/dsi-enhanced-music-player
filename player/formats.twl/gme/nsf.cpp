// NSF and NSFe: music of the NES with all sound chips of its cartridges. The
// memory map and the timing follow Nsf_Emu of Game_Music_Emu 0.6.6,
// Copyright (C) 2003-2006 Shay Green, LGPL 2.1 or later (LICENSE).
#include <new>
#include <string.h>
#include "Nes_Cpu.h"
#include "machine.h"
#include "fm.h"

enum {
    BANK = 0x1000, PAGE = Nes_Cpu::page_size,
    IDLE = 0x5ff8,                          // No program is there: routines return to it
    VRC6 = 1, VRC7 = 2, FDS = 4, MMC5 = 8, N163 = 16, S5B = 32, EXTRAS = 6,
};

// machine_t.head
typedef struct {
    uint32_t data, size;                    // Of the program in the file
    uint16_t load, init, play;
    uint8_t bank[8], chips, pal, returns;   // returns: init runs twice, the second time for ever
    uint32_t period;                        // Of calls to play, in 1/12 clocks
    int8_t unit[EXTRAS];                    // Numbers of the chips, by the bits above
    int8_t apu;
    uint8_t opll;                           // The VRC7 is a YM2413
} head_t;
static_assert(sizeof(head_t) <= sizeof(((machine_t *)0)->head), "head");

// Constant memory: pages that are not whole in the file, and one of stops.
struct edges_t { uint8_t none[PAGE + 8], first[PAGE + 8], last[PAGE + 8]; };

struct nsf_t : Nes_Cpu {
    uint8_t sram[0x2000 + 8];
    machine_t *m;
    const head_t *h;
    const uint8_t *pages[32];               // For the samples of the APU
    registers_t saved;
    int32_t next_play, play_extra;
    uint8_t ready, twice, mul[2], n163_at, s5b_at, vrc7_at;
    uint8_t exram[0x400];
    uint8_t disk[];                         // 24 KB of the disk system

    void write(int chip, unsigned port, unsigned reg, unsigned data) { machine_write(m, chip, time(), port, reg, data); }
    const uint8_t *rom(unsigned page) const;
    void bank(unsigned at, unsigned data);
    int io_read(nes_addr_t addr) override;
    void io_write(nes_addr_t addr, int data) override;
};

static inline int unit(const head_t *h, unsigned chip) { return h->unit[__builtin_ctz(chip)]; }

// 2 KB of the program, counted from the start of the first bank.
const uint8_t *nsf_t::rom(unsigned page) const
{
    const edges_t *e = (const edges_t *)m->extra;
    uint32_t gap = h->load % BANK, at = page * PAGE;
    if (at >= gap + h->size || at + PAGE <= gap) return e->none;
    if (at < gap) return e->first;
    if (at - gap + PAGE > h->size) return e->last;
    return m->file + h->data + at - gap;
}

void nsf_t::bank(unsigned at, unsigned data)
{
    uint32_t banks = (h->load % BANK + h->size + BANK - 1) / BANK, mask = 1;
    while (mask < banks) mask *= 2;
    data &= mask - 1;
    // Samples up to now come from the old bank.
    machine_chip_at(m, h->apu, time());
    for (int i = 0; i < 2; i++)
    {
        const uint8_t *p = rom(data * 2 + i);
        if (h->chips & FDS && at < 14)
        {
            memcpy(at < 8 ? sram + (at - 6) * BANK + i * PAGE : disk + (at - 8) * BANK + i * PAGE, p, PAGE);
            continue;
        }
        pages[at * 2 + i] = p;
        map_code(at * BANK + i * PAGE, PAGE, p);
    }
}

int nsf_t::io_read(nes_addr_t addr)
{
    if (addr == 0x4015) return nes_status(machine_chip_at(m, h->apu, time()));
    if (h->chips & N163 && addr >= 0x4800 && addr < 0x5000) return n163_read(machine_chip_at(m, unit(h, N163), time()));
    if (h->chips & FDS && addr >= 0x4040 && addr < 0x4098) return nes_fds_read(machine_chip_at(m, h->apu, time()), addr - 0x4000);
    if (h->chips & MMC5)
    {
        if (addr >= 0x5c00 && addr < IDLE) return exram[addr & 0x3ff];
        if (addr == 0x5205 || addr == 0x5206) return mul[0] * mul[1] >> (addr == 0x5206 ? 8 : 0) & 255;
        if (addr == 0x5015) return nes_status(machine_chip_at(m, unit(h, MMC5), time()));
    }
    return addr >> 8;                       // What was last on the bus
}

void nsf_t::io_write(nes_addr_t addr, int data)
{
    if (addr >= 0x4000 && addr < 0x4018) { write(h->apu, 0, addr - 0x4000, data); return; }
    if (addr >= 0x5ff8 && addr < 0x6000) { bank(addr - 0x5ff0, data); return; }
    unsigned chips = h->chips;
    if (chips & FDS)
    {
        // Only for the other chips, see nsf_start().
        if (addr >= 0x8000 && addr < 0xe000) disk[addr - 0x8000] = data;
        if (addr >= 0x5ff6 && addr < 0x5ff8) { bank(addr - 0x5ff0, data); return; }
        if (addr >= 0x4040 && addr < 0x4090) { write(h->apu, 0, addr < 0x4080 ? addr - 0x4000 : addr - 0x4060, data); return; }
    }
    if (chips & N163)
    {
        if (addr >= 0xf800) { write(unit(h, N163), 1, 0, data); return; }
        if (addr >= 0x4800 && addr < 0x5000) { write(unit(h, N163), 0, 0, data); return; }
    }
    if (chips & S5B && addr >= 0xc000)
    {
        if (addr < 0xe000) s5b_at = data;
        else if (s5b_at < 16) write(unit(h, S5B), 0, s5b_at, data);
        return;
    }
    if (chips & VRC6 && addr >= 0x9000 && addr < 0xc000 && (addr & 0xfff) < 4)
    {
        write(unit(h, VRC6), 0, ((addr >> 12) - 9) * 4 + (addr & 3), data);
        return;
    }
    if (chips & VRC7)
    {
        if (addr == 0x9010) { vrc7_at = data; return; }
        if (addr >= 0x9028 && addr <= 0x9030) { write(unit(h, VRC7), 0, vrc7_at, data); return; }
    }
    if (chips & MMC5)
    {
        if (addr >= 0x5000 && addr < 0x5016)
        {
            unsigned reg = addr & 0x1f;
            // Two pulses without a sweep, and a level.
            if (reg < 8 && (reg & 3) != 1) write(unit(h, MMC5), 0, reg, data);
            else if (reg == 0x11 && data) write(unit(h, MMC5), 0, reg, data >> 1);
            else if (reg == 0x15) write(unit(h, MMC5), 0, reg, data & 3);
        }
        else if (addr == 0x5205 || addr == 0x5206) mul[addr - 0x5205] = data;
        else if (addr >= 0x5c00 && addr < IDLE) exram[addr & 0x3ff] = data;
    }
}

static void nsf_start(machine_t *m)
{
    const head_t *h = (const head_t *)m->head;
    edges_t *e = (edges_t *)m->extra;
    // Copies of the first and the last page, with a stop wherever nothing is.
    memset(e, Nes_Cpu::bad_opcode, sizeof(*e));
    uint32_t gap = h->load % PAGE, end = h->load % BANK + h->size;
    const uint8_t *data = m->file + h->data;
    memcpy(e->first + gap, data, h->size < sizeof(e->first) - gap ? h->size : sizeof(e->first) - gap);
    uint32_t tail = end % PAGE;
    if (tail && h->size >= tail) memcpy(e->last, data + h->size - tail, tail);

    nsf_t *s = new (m->state) nsf_t;
    s->m = m;
    s->h = h;
    s->reset(e->none);
    s->io_pages = 0x0ff0;
    s->ram_pages = 0xf00f;
    s->map_code(0x6000, 0x2000, s->sram);
    for (int i = 0; i < 32; i++) s->pages[i] = e->none;
    if (h->chips & FDS)
    {
        if (!(h->chips & (VRC6 | VRC7 | S5B))) s->ram_pages |= 0x0fff0000;
        s->map_code(0x8000, 0x6000, s->disk);
        for (int i = 0; i < 12; i++) s->pages[16 + i] = s->disk + i * PAGE;
        // The last two banks of the header also stand for $6000.
        for (int i = 6; i < 8; i++) s->bank(i, h->bank[i]);
    }
    for (int i = 0; i < 8; i++) s->bank(8 + i, h->bank[i]);
    m->rack.units[h->apu].rom.pages = s->pages;
    // Off first: the empty registers must not start any note.
    s->write(h->apu, 0, 0x15, 0);
    for (unsigned r = 0; r < 0x14; r++) s->write(h->apu, 0, r, 0);
    s->write(h->apu, 0, 0x15, 15);
    s->write(h->apu, 0, 0x17, 0);
    if (h->chips & FDS)
    {
        // As the BIOS leaves it.
        s->write(h->apu, 0, 0x23, 0x80);
        s->write(h->apu, 0, 0x2a, 0xe8);
    }

    s->ready = 4;
    s->next_play = h->period / 12;
    s->twice = h->returns;
    s->saved.pc = IDLE;
    s->low_mem[0x1ff] = (IDLE - 1) >> 8;
    s->low_mem[0x1fe] = (IDLE - 1) & 255;
    s->r.sp = 0xfd;
    s->r.pc = h->init;
    s->r.a = m->song;
    s->r.x = h->pal;
}

static void nsf_run(machine_t *m, uint32_t clocks)
{
    nsf_t *s = (nsf_t *)m->state;
    const head_t *h = s->h;
    int32_t stop = clocks;
    while (s->time() < stop)
    {
        int32_t end = s->next_play < stop ? s->next_play : stop;
        if (s->run(end))
        {
            if (s->r.pc != IDLE) s->r.pc++, s->adjust_time(16);     // Not an instruction
            else if (s->twice)
            {
                s->twice = 0;
                s->low_mem[0x100 + s->r.sp--] = (IDLE - 1) >> 8;
                s->low_mem[0x100 + s->r.sp--] = (IDLE - 1) & 255;
                s->r.a = m->song;
                s->r.x = h->pal;
                s->r.y = 1;
                s->r.pc = h->init;
            }
            else
            {
                s->ready = 1;
                if (s->saved.pc != IDLE) s->r = s->saved, s->saved.pc = IDLE;
                else s->set_time(end);
            }
        }
        if (s->time() < s->next_play) continue;
        int32_t period = (h->period + s->play_extra) / 12;
        s->play_extra += h->period - period * 12;
        s->next_play += period;
        if (!s->ready || --s->ready) continue;
        // An init that takes for ever goes on after each play.
        if (s->r.pc != IDLE) s->saved = s->r;
        s->r.pc = h->play;
        s->low_mem[0x100 + s->r.sp--] = (IDLE - 1) >> 8;
        s->low_mem[0x100 + s->r.sp--] = (IDLE - 1) & 255;
    }
    s->adjust_time(-stop);
    s->next_play -= stop;
}

// 65536 * 10 ^ (level / 2000)
static uint32_t gain_of(int level)
{
    if (level < -6000) return 0;
    if (level > 3000) level = 3000;
    uint32_t v = 65536;
    for (; level >= 602; level -= 602) v *= 2;
    for (; level < 0; level += 602) v /= 2;
    // The rest is less than 6 dB: 10 ^ (x / 2000) by its series.
    uint32_t x = level * 7545 / 100;                // ln(10) / 2000 * 65536
    uint64_t sum = 65536 + x + (uint64_t)x * x / 131072 + (uint64_t)x * x / 65536 * x / 393216;
    return v * sum >> 16;
}

enum { SQUARES, TND, MIXES = 8 };

typedef struct { int16_t level[MIXES]; } mix_levels_t;
// Levels against a pulse of the APU in 1/100 dB, by NSFe numbers: pulses,
// triangle and noise, VRC6, VRC7, FDS, MMC5, N163, 5B.
static const mix_levels_t usual = {{0, -20, 0, 1100, 700, 0, 1500, -130}};

static const char *prepare(machine_t *m, head_t *h, const mix_levels_t *mix)
{
    if (!h->load) h->load = 0x8000;
    if (!h->init) h->init = 0x8000;
    if (!h->play) h->play = 0x8000;
    if (h->load < (h->chips & FDS ? 0x6000 : 0x8000) || h->init < 0x6000 || h->play < 0x6000) return "Invalid NSF header";
    if (!h->size) return "No music in this file";
    bool banked = false;
    for (int i = 0; i < 8; i++) banked |= h->bank[i];
    if (!banked)
    {
        // Without banks the program lies where it says. The numbers of $6000
        // are those of $E000 and $F000.
        for (int i = 0; i < 8; i++) h->bank[i] = 0xff;
        int first = (h->load >> 12) - 8;
        uint32_t banks = (h->load % BANK + h->size + BANK - 1) / BANK;
        for (int i = 0; i < 8; i++)
        {
            int from = first < 0 && i >= 6 ? i - 8 : i;
            if (from >= first && (uint32_t)(from - first) < banks) h->bank[i] = from - first;
        }
    }
    m->clock = h->pal ? 1662607 : 1789773;
    m->state_size = sizeof(nsf_t) + (h->chips & FDS ? 0x6000 + 8 : 0);
    m->extra_size = sizeof(edges_t);
    // The louder the other chips are, the less room there is for these.
    static const uint8_t room[EXTRAS] = {205, 128, 180, 205, 128, 205};
    uint32_t gain = 65536;
    for (int i = 0; i < EXTRAS; i++) if (h->chips >> i & 1) gain = gain * room[i] >> 8;
    if (gain < 65536 / 5) gain = 65536 / 5;
    h->apu = machine_chip(m, &nes_ops, m->clock, h->pal, gain);
    m->part[h->apu].setup.special = h->chips & FDS;
    m->part[h->apu].setup.extra = gain_of(mix->level[4] - usual.level[4]) / 256 * 238;
    for (int i = 0; i < EXTRAS; i++)
    {
        static const struct { const chip_ops_t *ops; uint8_t type, divide, mix; uint32_t gain; } part[EXTRAS] = {
            {&vrc6_ops, 0, 1, 2, 78334}, {&fm_mono_ops, FM_VRC7, 1, 3, 152400}, {NULL, 0, 1, 4, 0},
            {&nes_ops, 0, 1, 5, 65536}, {&n163_ops, 0, 1, 6, 440400}, {&ay8910_ops, 16, 1, 7, 184000}};
        h->unit[i] = -1;
        if (!(h->chips >> i & 1) || !part[i].ops) continue;
        uint32_t g = (uint64_t)gain * gain_of(mix->level[part[i].mix] - usual.level[part[i].mix]) >> 16;
        g = (uint64_t)g * part[i].gain >> 16;
        unsigned type = i == 1 && h->opll ? (unsigned)FM_OPLL : part[i].type;
        // The FM chip has a crystal of its own.
        h->unit[i] = machine_chip(m, part[i].ops, i == 1 ? 3579545 : m->clock / part[i].divide, type, g);
        if (i == 5) m->part[h->unit[i]].setup.flags = 16;
    }
    return NULL;
}

static uint32_t period_of(unsigned speed, bool pal)
{
    // 262 lines, or 312, with a third of a clock for each dot.
    if (!speed || speed == (pal ? 0x4e20 : 0x411a)) return pal ? 33247 * 12 : 262 * 341 * 4 - 2;
    uint32_t period = (uint64_t)speed * (pal ? 1662607 : 1789773) * 12 / 1000000;
    return period < 1000 ? 1000 : period;
}

// --- Files ------------------------------------------------------------------------------------

static const uint8_t *texts(machine_t *m, uint32_t at, uint32_t n, int index, uint32_t *length)
{
    // The text with this number in a row of them.
    const uint8_t *p = m->file + at, *end = p + n;
    for (; p < end; p += *length + 1)
    {
        *length = strnlen((const char *)p, end - p);
        if (!index--) return p;
    }
    return NULL;
}

// The chunks of an NSFe file, which NSF 2 also has at its end.
static const char *chunks(machine_t *m, head_t *h, mix_levels_t *mix, uint32_t at, track_info_t *info, int first, bool own)
{
    uint32_t text[2][2] = {{0, 0}, {0, 0}}, time[2][2] = {{0, 0}, {0, 0}}, order[2] = {0, 0};
    unsigned speed[2] = {0, 0}, region = 0;
    bool pal_only = false;
    for (;;)
    {
        if (!machine_has(m, at, 8)) { if (own && !m->cut && h->data) break; return "Damaged NSFe file"; }
        uint32_t n = le32(m->file + at);
        const uint8_t *id = m->file + at + 4, *p = id + 4;
        at += 8;
        if (!memcmp(id, "NEND", 4)) break;
        if (own && !memcmp(id, "DATA", 4))
        {
            h->data = at;
            h->size = at <= m->whole ? m->whole - at : 0;
            if (h->size > n) h->size = n;
            if (n > m->whole || at + n < at) break;
            at += n;
            continue;
        }
        if (!machine_has(m, at, n)) { if (own && !h->data) return "Damaged NSFe file"; break; }
        if (own && !memcmp(id, "INFO", 4) && n >= 8)
        {
            h->load = le16(p);
            h->init = le16(p + 2);
            h->play = le16(p + 4);
            region = p[6] & 3;
            pal_only = region == 1;
            h->chips = p[7];
            m->songs = n > 8 ? p[8] : 1;
            first = n > 9 ? p[9] : 0;
        }
        else if (own && !memcmp(id, "BANK", 4)) memcpy(h->bank, p, n < 8 ? n : 8);
        else if (!memcmp(id, "RATE", 4)) for (uint32_t i = 0; i < 2 && i * 2 + 1 < n; i++) speed[i] = le16(p + i * 2);
        else if (!memcmp(id, "auth", 4))
        {
            static const char *const key[2] = {"ALBUM", "ARTIST"};
            uint32_t length;
            for (int i = 0; i < 2; i++)
            {
                const uint8_t *t = texts(m, at, n, i, &length);
                if (t) machine_tag(m, info, key[i], t - m->file, length);
            }
        }
        else if (!memcmp(id, "tlbl", 4)) text[0][0] = at, text[0][1] = n;
        else if (!memcmp(id, "taut", 4)) text[1][0] = at, text[1][1] = n;
        else if (!memcmp(id, "time", 4)) time[0][0] = at, time[0][1] = n / 4;
        else if (!memcmp(id, "fade", 4)) time[1][0] = at, time[1][1] = n / 4;
        else if (!memcmp(id, "plst", 4)) order[0] = at, order[1] = n;
        else if (!memcmp(id, "VRC7", 4) && n) h->opll = p[0] == 1;
        else if (!memcmp(id, "mixe", 4))
        {
            for (uint32_t i = 0; i + 3 <= n; i += 3)
                if (p[i] < MIXES) mix->level[p[i]] = (int16_t)le16(p + i + 1);
        }
        at += n;
    }
    if (own)
    {
        if (!h->data) return "Damaged NSFe file";
        h->pal = pal_only;
        h->period = period_of(speed[h->pal], h->pal);
        if (!m->songs) m->songs = 256;
    }
    // The playlist gives the songs their numbers.
    if (m->song < 0) m->song = order[1] ? 0 : first;
    if (order[1])
    {
        m->songs = order[1] < 1000 ? order[1] : 1000;
        if (m->song < m->songs) m->song = m->file[order[0] + m->song];
        else return "No such song";
    }
    else if (m->song >= m->songs) return "No such song";
    uint32_t length;
    const uint8_t *t = text[0][1] ? texts(m, text[0][0], text[0][1], m->song, &length) : NULL;
    if (t) machine_tag(m, info, "TITLE", t - m->file, length);
    t = text[1][1] ? texts(m, text[1][0], text[1][1], m->song, &length) : NULL;
    if (t && length) memset(info->tags.artist, 0, sizeof(info->tags.artist)), machine_tag(m, info, "ARTIST", t - m->file, length);
    if ((uint32_t)m->song < time[0][1]) m->length = (int32_t)le32(m->file + time[0][0] + m->song * 4);
    if ((uint32_t)m->song < time[1][1]) m->fade = (int32_t)le32(m->file + time[1][0] + m->song * 4);
    return NULL;
}

static const char *nsfe_open(machine_t *m, track_info_t *info)
{
    head_t *h = (head_t *)m->head;
    mix_levels_t mix = usual;
    memset(h, 0, sizeof(*h));
    const char *why = chunks(m, h, &mix, 4, info, 0, true);
    if (why) return why;
    why = prepare(m, h, &mix);
    if (m->songs <= m->song) m->songs = m->song + 1;
    return why;
}

static const char *nsf_open(machine_t *m, track_info_t *info)
{
    head_t *h = (head_t *)m->head;
    mix_levels_t mix = usual;
    memset(h, 0, sizeof(*h));
    if (!machine_has(m, 0, 128)) return "Invalid NSF header";
    const uint8_t *p = m->file;
    m->songs = p[6] ? p[6] : 1;
    int first = p[7] ? p[7] - 1 : 0;
    if (first >= m->songs) first = 0;
    h->data = 128;
    h->size = m->whole - 128;
    h->load = le16(p + 8);
    h->init = le16(p + 10);
    h->play = le16(p + 12);
    memcpy(h->bank, p + 0x70, 8);
    h->chips = p[0x7b];
    h->pal = (p[0x7a] & 3) == 1;
    h->period = period_of(le16(p + (h->pal ? 0x78 : 0x6e)), h->pal);
    if (p[5] >= 2)
    {
        h->returns = p[0x7c] >> 5 & 1;
        uint32_t size = p[0x7d] | p[0x7e] << 8 | p[0x7f] << 16;
        if (size && size < h->size)
        {
            h->size = size;
            const char *why = chunks(m, h, &mix, 128 + size, info, first, false);
            if (why && m->song >= m->songs) return why;
        }
    }
    if (m->song < 0) m->song = first;
    machine_tag(m, info, "ALBUM", 14, 32);
    machine_tag(m, info, "ARTIST", 46, 32);
    if (m->songs == 1) machine_tag(m, info, "TITLE", 14, 32);
    return prepare(m, h, &mix);
}

const machine_ops_t nsf_machine = {"NSF", nsf_open, nsf_start, nsf_run, NULL, NULL};
const machine_ops_t nsfe_machine = {"NSFE", nsfe_open, nsf_start, nsf_run, NULL, NULL};
