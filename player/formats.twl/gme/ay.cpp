// AY: music of the ZX Spectrum and the Amstrad CPC. The driver, the ports and
// the timing follow Ay_Emu of Game_Music_Emu 0.6.6, Copyright (C) 2006 Shay
// Green, LGPL 2.1 or later (LICENSE).
#include <new>
#include <string.h>
#include "Kss_Cpu.h"
#include "machine.h"

enum { CLOCK = 3546900, PAD = Kss_Cpu::cpu_padding, HEADER = 20, FRAME = CLOCK / 50 };
enum { SPECTRUM, AMSTRAD, BEEPER };         // Chips

typedef struct { uint32_t song; } head_t;   // Place of the description

struct ay_file_t : Kss_Cpu {
    machine_t *m;
    int32_t next_play;
    uint8_t at, latch, spectrum, amstrad, beep, reg[16];
    uint8_t ram[0x10000 + PAD];

    void write(int chip, cpu_time_t t, unsigned data)
    {
        reg[at] = data;
        machine_write(m, chip, t, 0, at, data);
    }
    void cpu_out(cpu_time_t t, unsigned addr, int data) override;
    int cpu_in(cpu_time_t t, unsigned addr) override;
    void cpu_write(cpu_time_t, unsigned, int) override {}
};

// Where a pointer in the file leads, or 0. n: bytes that have to be there.
static uint32_t follow(machine_t *m, uint32_t at, uint32_t n)
{
    if (!at || !machine_has(m, at, 2)) return 0;
    int offset = (int16_t)be16(m->file + at);
    uint32_t to = at + offset;
    return offset && (offset > 0 || to < at) && machine_has(m, to, n) ? to : 0;
}

static const char *ay_open(machine_t *m, track_info_t *info)
{
    if (!machine_has(m, 0, HEADER)) return "Invalid AY header";
    const uint8_t *p = m->file;
    m->songs = p[16] + 1;
    if (m->song < 0) m->song = p[17] <= p[16] ? p[17] : 0;
    if (m->song >= m->songs) return "No such song";
    uint32_t songs = follow(m, 18, m->songs * 4);
    if (!songs) return "Damaged AY file";
    uint32_t name = follow(m, songs + m->song * 4, 1), data = follow(m, songs + m->song * 4 + 2, 14), author = follow(m, 12, 1);
    if (!data) return "Damaged AY file";
    ((head_t *)m->head)->song = data;
    // Texts end with a zero, or with the file.
    if (name) machine_tag(m, info, "TITLE", name, m->size - name);
    if (author) machine_tag(m, info, "ARTIST", author, m->size - author);
    unsigned length = be16(m->file + data + 4), fade = be16(m->file + data + 6);
    if (length) m->length = length * 20;
    if (length && fade) m->fade = fade * 20;
    m->clock = CLOCK;
    m->state_size = sizeof(ay_file_t);
    machine_chip(m, &ay8910_ops, CLOCK / 2, 0, 65536 * 8 / 5);
    machine_chip(m, &ay8910_ops, 1000000, 0, 65536 * 8 / 5);
    machine_chip(m, &beeper_ops, CLOCK, 0, 65536 * 13 / 16);
    return NULL;
}

void ay_file_t::cpu_out(cpu_time_t t, unsigned addr, int data)
{
    data &= 255;
    if ((addr & 0xff) == 0xfe && !amstrad)
    {
        if (beep == (data & 16)) return;
        beep = data & 16;
        spectrum = true;
        machine_write(m, BEEPER, t, 0, 0, beep);
        return;
    }
    if (!amstrad && ((addr & 0xfeff) == 0xfefd || (addr & 0xfeff) == 0xbefd))
    {
        spectrum = true;
        if (addr & 0x4000) at = data & 15;
        else write(SPECTRUM, t, data);
        return;
    }
    if (spectrum) return;
    if (addr >> 8 == 0xf4) amstrad = true, latch = data;
    else if (addr >> 8 == 0xf6)
    {
        if ((data & 0xc0) == 0xc0) amstrad = true, at = latch & 15;
        else if ((data & 0xc0) == 0x80) amstrad = true, write(AMSTRAD, t, latch);
    }
}

int ay_file_t::cpu_in(cpu_time_t, unsigned addr)
{
    return (addr & 0xffff) == 0xfffd && !amstrad ? reg[at] : 0xff;
}

static void ay_start(machine_t *m)
{
    ay_file_t *s = new (m->state) ay_file_t;
    uint8_t *ram = s->ram;
    s->m = m;
    s->trap = 0;
    s->wraps = true;
    memset(ram, 0xc9, 0x100);
    memset(ram + 0x100, 0xff, 0x3f00);
    memset(ram + 0x10000, 0xff, PAD);
    s->reset(ram, ram + 0x10000);
    s->map_mem(0, 0x10000, ram, ram);

    uint32_t song = ((head_t *)m->head)->song;
    const uint8_t *p = m->file + song;
    uint32_t points = follow(m, song + 10, 6), blocks = follow(m, song + 12, 8);
    unsigned init = 0, play = 0;
    s->r.b.a = s->r.b.b = s->r.b.d = s->r.b.h = p[8];
    s->r.b.flags = s->r.b.c = s->r.b.e = s->r.b.l = p[9];
    s->r.alt.w = s->r.w;
    s->r.ix = s->r.iy = s->r.w.hl;
    if (points && blocks)
    {
        s->r.sp = be16(m->file + points);
        init = be16(m->file + points + 2);
        play = be16(m->file + points + 4);
        if (!init) init = be16(m->file + blocks);
        for (; machine_has(m, blocks, 6) && be16(m->file + blocks); blocks += 6)
        {
            uint32_t to = be16(m->file + blocks), n = be16(m->file + blocks + 2), from = follow(m, blocks + 4, 0);
            if (!from) break;
            if (n > 0x10000 - to) n = 0x10000 - to;
            if (n > m->size - from) n = m->size - from;
            memcpy(ram + to, m->file + from, n);
        }
    }
    // DI, CALL init, then for ever: IM 2 and wait, or IM 1, wait and CALL play.
    static const uint8_t passive[10] = {0xf3, 0xcd, 0, 0, 0xed, 0x5e, 0xfb, 0x76, 0x18, 0xfa};
    static const uint8_t active[13] = {0xf3, 0xcd, 0, 0, 0xed, 0x56, 0xfb, 0x76, 0xcd, 0, 0, 0x18, 0xf7};
    if (play) memcpy(ram, active, sizeof(active)), ram[9] = play, ram[10] = play >> 8;
    else memcpy(ram, passive, sizeof(passive));
    ram[2] = init;
    ram[3] = init >> 8;
    ram[0x38] = 0xfb;                       // The interrupt: EI, then RET
    memcpy(ram + 0x10000, ram, 0x80);       // Some programs run past the end
    s->next_play = FRAME;
}

static void ay_run(machine_t *m, uint32_t clocks)
{
    ay_file_t *s = (ay_file_t *)m->state;
    int32_t stop = clocks;
    while (s->time() < stop)
    {
        s->run(s->next_play < stop ? s->next_play : stop);
        if (s->time() < s->next_play) continue;
        s->next_play += FRAME;
        if (!s->r.iff1) continue;
        if (s->ram[s->r.pc] == 0x76) s->r.pc++;
        s->r.iff1 = s->r.iff2 = 0;
        s->ram[--s->r.sp] = s->r.pc >> 8;
        s->ram[--s->r.sp] = s->r.pc;
        s->r.pc = 0x38;
        s->adjust_time(12);
        if (s->r.im == 2)
        {
            s->adjust_time(6);
            unsigned addr = s->r.i * 256 + 255;
            s->r.pc = s->ram[(addr + 1) & 0xffff] * 256 + s->ram[addr];
        }
    }
    s->next_play -= stop;
    s->adjust_time(-stop);
}

const machine_ops_t ay_machine = {"AY", ay_open, ay_start, ay_run, NULL, NULL};
