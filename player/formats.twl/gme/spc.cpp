// SPC: the memory of the Super Nintendo's sound unit while a song plays. The
// length follows Spc_Emu of Game_Music_Emu 0.6.6, Copyright (C) 2004-2006 Shay
// Green, LGPL 2.1 or later (LICENSE).
#include <new>
#include <stdio.h>
#include <string.h>
#include "Spc_Cpu.h"
#include "machine.h"

enum { MIN_SIZE = 0x10180, MORE = 0x10200 };

// Text or binary number. Text: digits up to anything else.
static uint32_t number(const uint8_t *p, int n, bool *text)
{
    uint32_t v = 0;
    int i = 0;
    for (; i < n && p[i] >= '0' && p[i] <= '9'; i++) v = v * 10 + p[i] - '0';
    *text = i;
    return v;
}

// Extended tags behind the file, with names that do not fit into the header.
static void extended(machine_t *m, track_info_t *info)
{
    static const char *const keys[4] = {NULL, "TITLE", "ALBUM", "ARTIST"};
    if (m->whole < MORE + 8 || !machine_has(m, MORE, 8) || memcmp(m->file + MORE, "xid6", 4)) return;
    // Lengths in 1/64000 s.
    uint32_t intro = 0, loop = 0, end = 0, fade = 0, loops = 1;
    for (uint32_t at = MORE + 8; machine_has(m, at, 4);)
    {
        const uint8_t *p = m->file + at;
        unsigned id = p[0], n = p[1] ? le16(p + 2) : 0;
        at += 4;
        if (!machine_has(m, at, n)) break;
        uint32_t value = p[1] == 4 && n >= 4 ? le32(p + 4) : le16(p + 2);
        char text[8];
        if (id >= 1 && id <= 3) machine_tag(m, info, keys[id], at, n);
        else if (id == 0x12 && p[3]) format_tag(info, "TRACKNUMBER", TEXT_LEGACY, text, snprintf(text, sizeof(text), "%d", p[3]));
        else if (id == 0x14 && value) format_tag(info, "DATE", TEXT_LEGACY, text, snprintf(text, sizeof(text), "%d", (int)(value & 0xffff)));
        else if (id == 0x30) intro = value;
        else if (id == 0x31) loop = value;
        else if (id == 0x32) end = value;
        else if (id == 0x33) fade = value;
        else if (id == 0x35) loops = value & 255;
        at += n;
        // Some writers forget the padding.
        for (unsigned pad = -n & 3; pad && at < m->size && !m->file[at]; pad--) at++;
    }
    uint64_t all = ((uint64_t)intro + (uint64_t)loop * loops + end) / 64;
    if (!all || all > 0x1fff000) return;
    m->length = all;
    m->fade = fade / 64;
}

static const char *spc_open(machine_t *m, track_info_t *info)
{
    if (!machine_has(m, 0, 0x100)) return "Damaged SPC file";
    if (m->whole < MIN_SIZE) return "Damaged SPC file";
    const uint8_t *h = m->file;
    m->songs = 1;
    m->rate = Spc_Cpu::sample_rate;
    m->state_size = sizeof(Spc_Cpu);
    // Tags may be missing, or there are only extended ones.
    extended(m, info);
    if (h[0x23] == 27) return NULL;
    machine_tag(m, info, "TITLE", 0x2e, 32);
    machine_tag(m, info, "ALBUM", 0x4e, 32);
    // Text and binary headers differ here.
    bool moved = h[0xb0] < ' ' || (h[0xb0] >= '0' && h[0xb0] <= '9'), text;
    machine_tag(m, info, "ARTIST", 0xb0 + moved, 32 - moved);
    if (m->length > 0) return NULL;
    uint32_t length = number(h + 0xa9, 3, &text), fade = 0;
    bool one = text && (h[0xaa] < '0' || h[0xaa] > '9');
    if (one && (h[0xb0] || !h[0xb1])) length = 0;
    if (length) fade = number(h + 0xac, 5, &text);
    else length = le16(h + 0xa9), fade = le32(h + 0xac) & 0xffffff;
    if (!length || length >= 0x1fff) return NULL;
    m->length = length * 1000;
    if (fade <= 60000) m->fade = fade;
    return NULL;
}

static void spc_start(machine_t *m)
{
    (new (m->state) Spc_Cpu)->load(m->file);
}

static void spc_render(machine_t *m, int16_t (*out)[2], int n)
{
    ((Spc_Cpu *)m->state)->render(out, n);
}

static unsigned spc_levels(const void *state, uint8_t level[DECODER_LEVELS])
{
    for (int v = 0; v < 8; v++) level[v] = decoder_level(((const Spc_Cpu *)state)->level(v), 18);
    return 8;
}

const machine_ops_t spc_machine = {"SPC", spc_open, spc_start, NULL, spc_render, spc_levels};
