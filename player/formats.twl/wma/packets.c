// A packet begins with 4 bits of a counter, a bit that says if decoding can
// start here, a spare bit and the length of the rest of an earlier frame.
#include <string.h>
#include "packets.h"
#include "../common/tags.h"

static inline unsigned length_bits(const wma_t *w) { return 31 - __builtin_clz(w->asf.s.block) + 4; }
static inline uint32_t packet_words(const wma_t *w) { return w->asf.s.block / 4 + 1 + BITS_PAD; }
static inline uint32_t held_words(const wma_t *w, uint32_t frame) { return frame / 4 + packet_words(w) + BITS_PAD; }

uint32_t packets_words(const wma_t *w, uint32_t frame) { return packet_words(w) + held_words(w, frame); }

void packets_init(const wma_t *w, packets_t *p, uint32_t *memory, uint32_t frame)
{
    p->packet = memory;
    p->held = memory + packet_words(w);
    p->room = (held_words(w, frame) - BITS_PAD) * 32;
    p->length_bits = length_bits(w);
}

void packets_drop(packets_t *p)
{
    p->live = p->ready = false;
    p->rest.pos = p->rest.end = p->b.pos = p->b.end = 0;
}

void packets_jump(packets_t *p)
{
    packets_drop(p);
    p->cut = false;
}

uint32_t packets_old(const wma_t *w, const uint8_t *data, uint32_t *left)
{
    const unsigned bits = length_bits(w);
    uint64_t head = (uint64_t)be32(data) << 32 | be32(data + 4);
    *left = w->asf.s.block * 8 - 6 - bits;
    return head << 6 >> (64 - bits);
}

bool packets_block(wma_t *w, packets_t *p, const uint8_t *data, bool lost)
{
    w->fresh = false;
    if (!data)
    {
        p->ready = p->live;
        p->cut = true;
        return false;
    }
    memcpy(p->packet, data, w->asf.s.block);
    bits_swap(p->packet, w->asf.s.block);
    bits_t b = {p->packet, 0, w->asf.s.block * 8};
    unsigned sequence = bits_get(&b, 4);
    bits_skip(&b, 2);
    uint32_t old = bits_get(&b, p->length_bits), left = bits_left(&b);
    if (lost || ((p->sequence + 1) & 15) != sequence)
    {
        if (p->live) wma_bad(w);
        p->live = false;
    }
    p->sequence = sequence;
    if (old > left) old = left;
    if (p->live && p->b.end + old > p->room)
    {
        wma_bad(w);
        p->live = false;
    }
    bool begin = !p->live;
    if (!begin)
    {
        // The rest of the frame that began in the last packet.
        uint32_t end = p->b.end;
        bits_copy(p->held, end, &b, old);
        p->b.end = end + old;
        p->cut = !old;
    }
    else
    {
        packets_drop(p);
        if (w->asf.part || !w->codec->restart(w, data)) return true;
        bits_skip(&b, old);
        p->live = w->fresh = true;
        p->cut = false;
    }
    p->ready = old < left;
    p->rest = b;
    return begin;
}

// Only zeros up to the end: padding, unless a frame goes on in the next packet.
static bool blank(bits_t b)
{
    while (b.pos < b.end)
    {
        if (bits_show(&b) >> (b.end - b.pos < 32 ? 32 - (b.end - b.pos) : 0)) return false;
        b.pos += 32;
    }
    return true;
}

bool packets_frame(packets_t *p)
{
    if (p->ready && p->b.pos < p->b.end && !(p->cut && blank(p->b))) return true;
    if (p->ready || !p->b.end)
    {
        // Keep the new frames until the end of the last one is there.
        p->ready = false;
        uint32_t n = bits_left(&p->rest);
        p->b = (bits_t){p->held, 0, 0};
        bits_copy(p->held, 0, &p->rest, n);
        p->b.end = n;
        p->rest.end = p->rest.pos;
    }
    return false;
}
