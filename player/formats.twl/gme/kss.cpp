// KSS: music of the MSX, the Sega Master System and the Game Gear. The memory
// map and the timing follow Kss_Emu of Game_Music_Emu 0.6.6, Copyright (C)
// 2006 Shay Green, LGPL 2.1 or later (LICENSE).
#include <new>
#include <string.h>
#include "Kss_Cpu.h"
#include "machine.h"
#include "fm.h"

enum {
    PAGE = Kss_Cpu::page_size, PAD = Kss_Cpu::cpu_padding, CLOCK = 3579545, IDLE = Kss_Cpu::idle_addr,
    FM = 1, SEGA = 2, RAM = 4, AUDIO = 8, STEREO = 4, SEGA_RAM = 8, EUROPE = 64, NO_SCC = 128,    // Device flags
    VOICES = 0x8000,                        // Sample memory of the MSX-AUDIO
    // Most bytes of banks the song may write to. More than that stays as it is in the file.
#ifdef MUSIC_NTR
    OWN = 128 << 10,
#else
    OWN = 256 << 10,
#endif
};

typedef struct {
    uint32_t data;                          // Start of the banks in the file
    uint16_t load, size, init, play;
    uint32_t start;                         // Of the data that is always there
    uint32_t own;                           // Bytes of the banks if they are memory, or 0
    uint8_t first, banks, small, flags;     // small: banks of 8 KB
    int8_t psg, scc, fm, audio;             // Numbers of the chips, or -1
} head_t;
static_assert(sizeof(head_t) <= sizeof(((machine_t *)0)->head), "head");

struct edges_t { uint8_t none[PAGE + PAD], last[PAGE + PAD], waste[PAGE + 1], voices[]; };

struct kss_t : Kss_Cpu {
    machine_t *m;
    const head_t *h;
    int32_t next_play;
    int32_t timer[2];                       // MSX-AUDIO: clocks until the timers are over
    uint8_t timer_on, timer_mask, timer_from[2];
    uint8_t ay_at, fm_at, audio_at, at_bank, ay_reg[16];
    uint8_t ram[0x10000 + PAD];
    uint8_t banks[];                        // The banks of the file, if the song may write there

    void write(int chip, cpu_time_t t, unsigned port, unsigned reg, unsigned data) { machine_write(m, chip, t, port, reg, data); }
    void bank(bool second, unsigned n);
    void audio_out(cpu_time_t t, unsigned data);
    unsigned audio_in(cpu_time_t t);
    void cpu_out(cpu_time_t t, unsigned addr, int data) override;
    int cpu_in(cpu_time_t t, unsigned addr) override;
    void cpu_write(cpu_time_t t, unsigned addr, int data) override;
};

void kss_t::bank(bool second, unsigned n)
{
    unsigned pages = h->small ? 1 : 2, at = second && h->small ? 0xa000 : 0x8000;
    n -= h->first;
    edges_t *e = (edges_t *)m->extra;
    for (unsigned i = 0; i < pages; i++, at += PAGE)
    {
        if (n >= h->banks) { map_mem(at, PAGE, ram + at, ram + at); continue; }
        if (h->own) { map_mem(at, PAGE, banks + (n * pages + i) * PAGE, banks + (n * pages + i) * PAGE); continue; }
        uint32_t from = h->data + (n * pages + i) * PAGE;
        map_mem(at, PAGE, e->waste, from + PAGE <= m->size ? m->file + from : from < m->size ? e->last : e->none);
    }
}

void kss_t::cpu_write(cpu_time_t t, unsigned addr, int data)
{
    if (addr == 0x9000) { bank(false, data); return; }
    if (addr == 0xb000) { bank(true, data); return; }
    if (h->scc < 0) return;
    unsigned reg = addr & 0xff;
    // The SCC, and its successor with a wave for the fifth channel.
    static const struct { uint8_t from, port; } parts[2][4] = {{{0, 0}, {0x80, 1}, {0x8a, 2}, {0x8f, 3}}, {{0, 4}, {0xa0, 1}, {0xaa, 2}, {0xaf, 3}}};
    int kind = addr >> 8 == 0x98 ? 0 : addr >> 8 == 0xb8 ? 1 : -1;
    if (kind < 0) return;
    if (!kind && reg >= 0x90 && reg < 0xa0) reg -= 0x10;
    if (reg > parts[kind][3].from) return;
    int i = 3;
    while (reg < parts[kind][i].from) i--;
    write(h->scc, t, parts[kind][i].port, reg - parts[kind][i].from, data);
}

void kss_t::audio_out(cpu_time_t t, unsigned data)
{
    if (h->audio < 0) return;
    if (audio_at == 2 || audio_at == 3) timer_from[audio_at - 2] = data;
    else if (audio_at == 4 && data & 128)
    {
        // Clears the flags of timers that are over.
        for (int i = 0; i < 2; i++) if (timer_on >> i & 1 && t >= timer[i]) timer_on &= ~(1 << i);
    }
    else if (audio_at == 4)
    {
        timer_mask = data;
        for (int i = 0; i < 2; i++)
        {
            if (!(data >> i & 1)) timer_on &= ~(1 << i);
            else if (!(timer_on >> i & 1)) timer_on |= 1 << i, timer[i] = t + (256 - timer_from[i]) * (i ? 1152 : 288);
        }
    }
    else write(h->audio, t, 0, audio_at, data);
}

unsigned kss_t::audio_in(cpu_time_t t)
{
    if (h->audio < 0) return 0xff;
    unsigned v = y8950_status(machine_chip_at(m, h->audio, t));
    for (int i = 0; i < 2; i++) if (timer_on >> i & 1 && t >= timer[i]) v |= 64 >> i;
    v &= ~(timer_mask & 0x78);
    return v & 0x78 ? v | 128 : v;
}

void kss_t::cpu_out(cpu_time_t t, unsigned addr, int data)
{
    switch (addr & 0xff)
    {
    case 0xa0: ay_at = data & 15; break;
    case 0xa1:
        ay_reg[ay_at] = data;
        if (!(h->flags & SEGA)) write(h->psg, t, 0, ay_at, data);
        break;
    case 0x7e: case 0x7f: if (h->flags & SEGA) write(h->psg, t, 0, 0, data); break;
    case 0x06: if ((h->flags & (SEGA | STEREO)) == (SEGA | STEREO)) write(h->psg, t, 0, 1, data); break;
    case 0x7c: case 0xf0: fm_at = data; break;
    case 0x7d: case 0xf1: if (h->fm >= 0) write(h->fm, t, 0, fm_at, data); break;
    case 0xc0: audio_at = data; break;
    case 0xc1: audio_out(t, data); break;
    case 0xfe: at_bank = data; bank(false, data); break;
    }
}

int kss_t::cpu_in(cpu_time_t t, unsigned addr)
{
    switch (addr & 0xff)
    {
    case 0xa2: return ay_reg[ay_at];
    case 0xc0: return audio_in(t);
    case 0xfe: return at_bank;
    }
    return 0;
}

static const char *kss_open(machine_t *m, track_info_t *info)
{
    head_t *h = (head_t *)m->head;
    memset(h, 0, sizeof(*h));
    if (!machine_has(m, 0, 32)) return "Invalid KSS header";
    const uint8_t *p = m->file;
    bool more = p[3] == 'X' && p[14] >= 16;
    h->start = 16 + (p[3] == 'X' ? p[14] : 0);
    h->load = le16(p + 4);
    h->size = le16(p + 6);
    h->init = le16(p + 8);
    h->play = le16(p + 10);
    h->first = p[12];
    h->small = p[13] >> 7;
    h->flags = p[3] == 'X' ? p[15] : p[15] & 15;
    if (h->start >= m->whole) return "Invalid KSS header";
    if (h->size > m->whole - h->start) h->size = m->whole - h->start;
    if (h->size > 0x10000 - h->load) h->size = 0x10000 - h->load;
    h->data = h->start + h->size;
    uint32_t size = h->small ? 0x2000 : 0x4000, most = (m->whole - h->data + size - 1) / size;
    h->banks = p[13] & 127;
    if (h->banks > most) h->banks = most;
    int first = 0;
    m->songs = 256;
    if (more && le16(p + 26) < 256)
    {
        m->songs = le16(p + 26) + 1;
        first = le16(p + 24);
        if (first >= m->songs) first = 0;
    }
    if (m->song < 0) m->song = first;

    m->clock = CLOCK;
    bool writes = h->flags & (h->flags & SEGA ? SEGA_RAM : RAM);
    if (writes && h->banks * size <= OWN) h->own = h->banks * size;
    m->state_size = sizeof(kss_t) + (h->own ? h->own + PAD : 0);
    m->extra_size = sizeof(edges_t);
    h->scc = h->fm = h->audio = -1;
    if (h->flags & SEGA)
    {
        h->psg = machine_chip(m, &sn76489_ops, CLOCK, 16, h->flags & FM ? 65536 : 65536 * 5 / 4);
        m->part[h->psg].setup.extra = 9;
        if (h->flags & FM) h->fm = machine_chip(m, &fm_mono_ops, CLOCK, FM_OPLL, 65536);
        return NULL;
    }
    h->psg = machine_chip(m, &ay8910_ops, CLOCK / 2, 0, 65536 * 5 / 4);
    if (!(h->flags & (NO_SCC | RAM))) h->scc = machine_chip(m, &scc_ops, CLOCK / 2, 0, 65536 * 6 / 5);
    if (h->flags & FM) h->fm = machine_chip(m, &fm_mono_ops, CLOCK, FM_OPLL, 65536 * 5 / 8);
    if (h->flags & AUDIO)
    {
        h->audio = machine_chip(m, &fm_mono_ops, CLOCK, FM_OPL, 65536 * 5 / 8);
        m->part[h->audio].setup.flags = 1;
        m->extra_size += VOICES;
    }
    return NULL;
}

static void kss_start(machine_t *m)
{
    const head_t *h = (const head_t *)m->head;
    edges_t *e = (edges_t *)m->extra;
    memset(e, 0xff, sizeof(*e));
    uint32_t tail = (m->size - h->data) % PAGE;
    memcpy(e->last, m->file + m->size - tail, tail);
    if (h->audio >= 0)
    {
        m->rack.units[h->audio].rom.ram = e->voices;
        m->rack.units[h->audio].rom.mask = VOICES - 1;
    }

    kss_t *s = new (m->state) kss_t;
    s->m = m;
    s->h = h;
    s->reset(e->waste, e->none);
    s->trap = h->flags & RAM ? 0 : 0xc000;
    s->wraps = false;
    memset(s->ram, 0xc9, 0x4000);
    memset(s->ram + 0x4000, 0, 0xc000);
    memset(s->ram + 0x10000, 0xff, PAD);
    // The parts of the BIOS that write and read the PSG, and their vectors.
    static const uint8_t bios[13] = {0xd3, 0xa0, 0xf5, 0x7b, 0xd3, 0xa1, 0xf1, 0xc9, 0xd3, 0xa0, 0xdb, 0xa2, 0xc9};
    static const uint8_t vectors[6] = {0xc3, 0x01, 0x00, 0xc3, 0x09, 0x00};
    memcpy(s->ram + 1, bios, sizeof(bios));
    memcpy(s->ram + 0x93, vectors, sizeof(vectors));
    memcpy(s->ram + h->load, m->file + h->start, h->size);
    if (h->own) memcpy(s->banks, m->file + h->data, h->own < m->size - h->data ? h->own : m->size - h->data);
    s->ram[IDLE] = 0xff;
    s->map_mem(0, 0x10000, s->ram, s->ram);
    s->r.sp = 0xf37c;   // Some songs put a jump at F37D, where MSX-DOS has one
    s->ram[--s->r.sp] = IDLE >> 8;
    s->ram[--s->r.sp] = IDLE & 255;
    s->r.b.a = m->song;
    s->r.pc = h->init;
    s->next_play = CLOCK / (h->flags & EUROPE ? 50 : 60);
}

static void kss_run(machine_t *m, uint32_t clocks)
{
    kss_t *s = (kss_t *)m->state;
    int32_t stop = clocks;
    while (s->time() < stop)
    {
        int32_t end = s->next_play < stop ? s->next_play : stop;
        s->run(end);
        s->ram[IDLE] = 0xff;
        bool idle = s->r.pc == IDLE;
        if (idle && s->time() < end) s->set_time(end);
        if (s->time() < s->next_play) continue;
        s->next_play += CLOCK / (s->h->flags & EUROPE ? 50 : 60);
        if (!idle) continue;
        s->ram[--s->r.sp] = IDLE >> 8;
        s->ram[--s->r.sp] = IDLE & 255;
        s->r.pc = s->h->play;
    }
    s->next_play -= stop;
    for (int i = 0; i < 2; i++) if (s->timer[i] > 0) s->timer[i] -= stop;
    s->adjust_time(-stop);
}

const machine_ops_t kss_machine = {"KSS", kss_open, kss_start, kss_run, NULL, NULL};
