// GBS: music of the Game Boy. The memory map and the timing follow Gbs_Emu of
// Game_Music_Emu 0.6.6, Copyright (C) 2003-2006 Shay Green, LGPL 2.1 or later
// (LICENSE).
#include <new>
#include <string.h>
#include "Gb_Cpu.h"
#include "machine.h"

enum { PAGE = Gb_Cpu::page_size, HEADER = 112, CLOCK = 4194304, LINE = 114, LINES = 154 };

typedef struct {
    uint32_t size;                          // Of the program, which starts at load
    uint16_t load, init, play, stack;
    uint8_t modulo, mode;
} head_t;
static_assert(sizeof(head_t) <= sizeof(((machine_t *)0)->head), "head");

struct edges_t { uint8_t none[PAGE + 8], first[PAGE + 8], last[PAGE + 8]; };

struct gbs_t : Gb_Cpu {
    machine_t *m;
    const head_t *h;
    uint32_t begin, late, total;            // Time of this run() in the block, over its end, before it
    int32_t next_play, period;
    bool idle;

    uint32_t now() const { return begin + time(); }
    void call(unsigned addr);
    void timer();
    void bank(unsigned n);
    int io_read(gb_addr_t addr) override;
    void io_write(gb_addr_t addr, int data) override;
};

static uint8_t *page(machine_t *m, uint32_t n)
{
    const head_t *h = (const head_t *)m->head;
    edges_t *e = (edges_t *)m->extra;
    uint32_t at = n * PAGE;
    if (at + PAGE <= h->load || at >= h->load + h->size) return e->none;
    if (at < h->load) return e->first;
    if (at + PAGE > h->load + h->size) return e->last;
    return (uint8_t *)m->file + HEADER + at - h->load;
}

void gbs_t::bank(unsigned n)
{
    uint32_t banks = (h->load + h->size + 0x3fff) >> 14;
    n &= banks > 32 ? 255 : 31;
    if (!n) n = 1;
    if (n >= banks) return;
    map_code(0x4000, PAGE, page(m, n * 2));
    map_code(0x6000, PAGE, page(m, n * 2 + 1));
}

void gbs_t::timer()
{
    static const uint8_t rates[4] = {8, 2, 4, 6};
    // The faster clock of the Game Boy Color also drives the timer.
    if (h->mode & 4) period = (256 - ram[0x5f06]) << rates[ram[0x5f07] & 3];
    else period = LINE * LINES << (h->mode >> 7);
}

void gbs_t::call(unsigned addr)
{
    r.pc = addr;
    for (int k = 8; k >= 0; k -= 8)
    {
        r.sp--;
        if (r.sp >= ram_addr) ram[r.sp - ram_addr] = idle_addr >> k;
    }
    idle = false;
}

int gbs_t::io_read(gb_addr_t addr)
{
    if (addr == 0xff26) return dmg_status(machine_chip_at(m, 0, now()));
    uint32_t t = total + now();
    if (addr == 0xff04) return t >> 6 & 255;
    if (addr == 0xff44) return t / (LINE << (h->mode >> 7)) % LINES;
    return ram[addr - ram_addr];
}

void gbs_t::io_write(gb_addr_t addr, int data)
{
    if (addr >= 0xff10 && addr < 0xff40)
    {
        // Bits that read as ones.
        static const uint8_t ones[0x17] = {
            0x80, 0x3f, 0x00, 0xff, 0xbf, 0xff, 0x3f, 0x00, 0xff, 0xbf, 0x7f, 0xff,
            0x9f, 0xff, 0xbf, 0xff, 0xff, 0x00, 0x00, 0xbf, 0x00, 0x00, 0x70};
        unsigned reg = addr - 0xff10;
        ram[addr - ram_addr] = reg < 0x17 ? data | ones[reg] : reg < 0x20 ? 0xff : data;
        machine_write(m, 0, now(), 0, reg, data);
        return;
    }
    if (addr >= 0x2000 && addr < 0x4000) { bank(data); return; }
    if (addr < 0xff00) return;
    if (addr == 0xff00) return;             // No key is down
    if (addr == 0xff06 || addr == 0xff07) { ram[addr - ram_addr] = data; timer(); return; }
    ram[addr - ram_addr] = 0xff;
}

static const char *gbs_open(machine_t *m, track_info_t *info)
{
    head_t *h = (head_t *)m->head;
    if (!machine_has(m, 0, HEADER)) return "Invalid GBS header";
    const uint8_t *p = m->file;
    m->songs = p[4] ? p[4] : 1;
    if (m->song < 0) m->song = p[5] && p[5] <= m->songs ? p[5] - 1 : 0;
    h->load = le16(p + 6);
    h->init = le16(p + 8);
    h->play = le16(p + 10);
    h->stack = le16(p + 12);
    h->modulo = p[14];
    h->mode = p[15];
    h->size = m->whole - HEADER;
    if (!h->size || h->load >= 0x8000 || h->init >= 0x8000 || h->play >= 0x8000) return "Invalid GBS header";
    machine_tag(m, info, "ALBUM", 16, 32);
    machine_tag(m, info, "ARTIST", 48, 32);
    if (m->songs == 1) machine_tag(m, info, "TITLE", 16, 32);
    m->clock = CLOCK / 4 << (h->mode >> 7);
    m->state_size = sizeof(gbs_t);
    m->extra_size = sizeof(edges_t);
    machine_chip(m, &dmg_ops, CLOCK, 0, 65536 * 5 / 4);
    return NULL;
}

static void gbs_start(machine_t *m)
{
    const head_t *h = (const head_t *)m->head;
    edges_t *e = (edges_t *)m->extra;
    memset(e, 0xff, sizeof(*e));
    const uint8_t *data = m->file + HEADER;
    uint32_t gap = h->load % PAGE, room = sizeof(e->first) - gap, tail = (h->load + h->size) % PAGE;
    memcpy(e->first + gap, data, h->size < room ? h->size : room);
    if (tail && h->size >= tail) memcpy(e->last, data + h->size - tail, tail);

    gbs_t *s = new (m->state) gbs_t;
    s->m = m;
    s->h = h;
    s->reset(e->none);
    s->rst_base = h->load;
    s->map_code(Gb_Cpu::ram_addr, 0x10000 - Gb_Cpu::ram_addr, s->ram);
    s->map_code(0, PAGE, page(m, 0));
    s->map_code(PAGE, PAGE, page(m, 1));
    s->bank(1);
    memset(s->ram + 0x4000, 0xff, 0x1f00);
    static const uint8_t sound[0x30] = {
        0x80, 0xbf, 0x00, 0x00, 0xbf, 0x00, 0x3f, 0x00, 0x00, 0xbf, 0x7f, 0xff, 0x9f, 0x00, 0xbf,
        0x00, 0xff, 0x00, 0x00, 0xbf, 0x77, 0xf3, 0xf1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0xac, 0xdd, 0xda, 0x48, 0x36, 0x02, 0xcf, 0x16, 0x2c, 0x04, 0xe5, 0x2c, 0xac, 0xdd, 0xda, 0x48};
    for (unsigned i = 0; i < sizeof(sound); i++) s->io_write(0xff10 + i, sound[i]);
    s->ram[0x5f06] = h->modulo;
    s->ram[0x5f07] = h->mode;
    s->timer();
    s->next_play = s->period;
    s->r.a = m->song;
    s->r.sp = h->stack;
    s->call(h->init);
}

static void gbs_run(machine_t *m, uint32_t clocks)
{
    gbs_t *s = (gbs_t *)m->state;
    const head_t *h = s->h;
    int32_t stop = clocks, at = s->late;
    while (at < stop)
    {
        if (s->idle)
        {
            if (s->next_play >= stop) { at = stop; break; }
            if (at < s->next_play) at = s->next_play;
            s->next_play += s->period;
            s->call(h->play);
        }
        s->begin = at;
        s->set_remain(0);
        bool stopped = s->run(stop - at);
        at = s->now();
        if (!stopped) break;
        if (s->r.pc == Gb_Cpu::idle_addr) s->idle = true;
        else
        {
            // HALT waits for the next interrupt, others are not instructions.
            if (*s->get_code(s->r.pc) == 0x76 && at < s->next_play) at = s->next_play < stop ? s->next_play : stop;
            s->r.pc = (s->r.pc + 1) & 0xffff;
            at += 2;
        }
    }
    s->late = at - stop;
    s->total += stop;
    s->next_play -= stop;
    if (s->next_play < 0) s->next_play = 0;
}

const machine_ops_t gbs_machine = {"GBS", gbs_open, gbs_start, gbs_run, NULL, NULL};
