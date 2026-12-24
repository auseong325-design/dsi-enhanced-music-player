// HES: music of the PC Engine. The memory map, the timer and the interrupts
// follow Hes_Emu of Game_Music_Emu 0.6.6, Copyright (C) 2006 Shay Green, LGPL
// 2.1 or later (LICENSE).
#include <new>
#include <string.h>
#include "Hes_Cpu.h"
#include "machine.h"

enum {
    PAGE = Hes_Cpu::page_size, PAD = Hes_Cpu::cpu_padding, HEADER = 32, CLOCK = 7159091, FRAME = CLOCK / 60,
    TIMER = 4, VDP = 2,                     // Interrupts
};
enum { PSG, ADPCM };                        // Chips

typedef struct { uint32_t start; uint8_t pages; } head_t;      // Of the program in the memory

struct edges_t { uint8_t none[PAGE + PAD], first[PAGE + PAD], last[PAGE + PAD], voices[0x10000]; };

struct hes_t : Hes_Cpu {
    machine_t *m;
    struct { hes_time_t last; int32_t count, load; uint8_t enabled, fired; } timer;
    struct { hes_time_t next; uint8_t latch, control; } vdp;
    struct { hes_time_t timer, vdp; uint8_t off; } irq;
    uint8_t more[3 * PAGE + PAD];           // Memory of the SuperGrafx

    void pass(hes_time_t t);
    void changed();
    uint8_t const *map_bank(int bank, uint8_t **write) override;
    int io_read(hes_addr_t addr) override;
    void io_write(hes_addr_t addr, int data) override;
    int interrupt() override;
};

uint8_t const *hes_t::map_bank(int bank, uint8_t **write)
{
    const head_t *h = (const head_t *)m->head;
    edges_t *e = (edges_t *)m->extra;
    if (bank == 0xf8) return *write = ram;
    if (bank >= 0xf9 && bank <= 0xfb) return *write = more + (bank - 0xf9) * PAGE;
    if (bank >= 0x80) return e->none;
    uint32_t at = (bank & (h->pages - 1)) * PAGE, end = h->start + m->size - HEADER;
    if (at + PAGE <= h->start || at >= end) return e->none;
    if (at < h->start) return e->first;
    if (at + PAGE > end) return e->last;
    return m->file + HEADER + at - h->start;
}

// Lets time pass for the timer and the picture.
void hes_t::pass(hes_time_t t)
{
    while (vdp.next < t) vdp.next += FRAME;
    hes_time_t n = t - timer.last;
    if (n <= 0) return;
    if (timer.enabled)
    {
        timer.count -= n;
        if (timer.count <= 0) timer.count += timer.load;
    }
    timer.last = t;
}

void hes_t::changed()
{
    hes_time_t now = time(), next = future_hes_time;
    if (irq.timer > now) irq.timer = timer.enabled && !timer.fired ? now + timer.count : (hes_time_t)future_hes_time;
    if (irq.vdp > now) irq.vdp = vdp.control & 8 ? vdp.next : (hes_time_t)future_hes_time;
    if (!(irq.off & TIMER)) next = irq.timer;
    if (!(irq.off & VDP) && irq.vdp < next) next = irq.vdp;
    set_irq_time(next);
}

int hes_t::interrupt()
{
    hes_time_t now = time();
    if (r.status & irq_inhibit) return 0;
    if (irq.timer <= now && !(irq.off & TIMER))
    {
        timer.fired = true;
        irq.timer = future_hes_time;
        changed();
        return 10;
    }
    return irq.vdp <= now && !(irq.off & VDP) ? 8 : 0;
}

void hes_t::io_write(hes_addr_t addr, int data)
{
    if (addr - 0x800 < 10) { machine_write(m, PSG, time(), 0, addr & 15, data); return; }
    if (addr - 0x1800 < 0x400) { machine_write(m, ADPCM, time(), 0, addr & 15, data); return; }
    switch (addr)
    {
    case 0x0000: vdp.latch = data & 31; return;
    case 0x0002:
        if (vdp.latch != 5) return;
        pass(time());
        vdp.control = data;
        break;
    case 0x0c00:
        pass(time());
        timer.count = timer.load = ((data & 127) + 1) * 1024 + 1;
        break;
    case 0x0c01:
        data &= 1;
        if (timer.enabled == data) return;
        pass(time());
        timer.enabled = data;
        if (data) timer.count = timer.load;
        break;
    case 0x1402:
        pass(time());
        irq.off = data;
        break;
    case 0x1403:
        pass(time());
        if (timer.enabled) timer.count = timer.load;
        timer.fired = false;
        break;
    default: return;
    }
    changed();
}

int hes_t::io_read(hes_addr_t addr)
{
    hes_time_t now = time();
    switch (addr)
    {
    case 0x0000:
        if (irq.vdp > now) return 0;
        irq.vdp = future_hes_time;
        pass(now);
        changed();
        return 0x20;
    case 0x0002: case 0x0003: return 0;
    case 0x0c00: case 0x0c01: pass(now); return (unsigned)(timer.count - 1) / 1024;
    case 0x1402: return irq.off;
    case 0x1403: return (irq.timer <= now ? TIMER : 0) | (irq.vdp <= now ? VDP : 0);
    case 0x180a: case 0x180b: case 0x180c: case 0x180d: return msm5205_read(machine_chip_at(m, ADPCM, now), addr);
    }
    return 0xff;
}

// Three texts of 32 or 48 bytes, if they look like that.
static void texts(machine_t *m, track_info_t *info)
{
    static const char *const keys[3] = {"ALBUM", "ARTIST", "COMMENT"};
    uint32_t at = HEADER + 32;
    for (int i = 0; i < 3 && machine_has(m, at, 48); i++)
    {
        const uint8_t *p = m->file + at;
        uint32_t n = p[31] && !p[47] ? 48 : 32, used = 0;
        while (used < n && p[used] >= ' ' && p[used] != 255) used++;
        for (uint32_t k = used; k < n; k++) if (p[k]) return;
        if (i < 2) machine_tag(m, info, keys[i], at, used);
        at += n;
    }
}

static const char *hes_open(machine_t *m, track_info_t *info)
{
    if (!machine_has(m, 0, HEADER)) return "Invalid HES header";
    const uint8_t *p = m->file;
    head_t *h = (head_t *)m->head;
    h->start = le32(p + 24) & 0xfffff;
    // The memory repeats after the next power of two.
    uint32_t pages = (h->start + m->whole - HEADER + PAGE - 1) / PAGE;
    for (h->pages = 1; h->pages < pages && h->pages < 128;) h->pages *= 2;
    m->songs = 256;
    if (m->song < 0) m->song = p[5];
    texts(m, info);
    m->clock = CLOCK;
    m->state_size = sizeof(hes_t);
    m->extra_size = sizeof(edges_t);
    machine_chip(m, &huc6280_ops, CLOCK / 2, 0, 65536 * 2);
    machine_chip(m, &msm5205_ops, CLOCK, 0, 65536);
    return NULL;
}

static void hes_start(machine_t *m)
{
    const head_t *h = (const head_t *)m->head;
    edges_t *e = (edges_t *)m->extra;
    const uint8_t *program = m->file + HEADER;
    uint32_t size = m->size - HEADER, end = h->start + size, skew = h->start % PAGE;
    memset(e->none, 0xff, 3 * sizeof(e->none));
    if (skew) memcpy(e->first + skew, program, size < PAGE - skew ? size : PAGE - skew);
    uint32_t tail = end % PAGE;
    if (tail <= size) memcpy(e->last, program + size - tail, tail);
    m->rack.units[ADPCM].rom.ram = e->voices;

    hes_t *s = new (m->state) hes_t;
    s->m = m;
    s->reset();
    for (int i = 0; i < 8; i++) s->set_mmr(i, m->file[8 + i]);
    s->set_mmr(8, 0xff);
    s->irq.off = TIMER | VDP;
    s->irq.timer = s->irq.vdp = future_hes_time;
    s->timer.count = s->timer.load = 128 * 1024 + 1;
    s->ram[0x1ff] = (Hes_Cpu::idle_addr - 1) >> 8;
    s->ram[0x1fe] = (Hes_Cpu::idle_addr - 1) & 255;
    s->r.sp = 0xfd;
    s->r.pc = le16(m->file + 6);
    s->r.a = m->song;
}

static void hes_run(machine_t *m, uint32_t clocks)
{
    hes_t *s = (hes_t *)m->state;
    int32_t stop = clocks;
    s->run(stop);
    s->pass(stop);
    s->timer.last -= stop;
    s->vdp.next -= stop;
    s->end_frame(stop);
    hes_time_t *times[2] = {&s->irq.timer, &s->irq.vdp};
    for (hes_time_t *t : times) if (*t < future_hes_time) *t = *t > stop ? *t - stop : 0;
}

const machine_ops_t hes_machine = {"HES", hes_open, hes_start, hes_run, NULL, NULL};
