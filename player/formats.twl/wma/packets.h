// Packets of WMA Pro and WMA Lossless: frames of any length that cross them.
#ifndef WMA_PACKETS_H__
#define WMA_PACKETS_H__

#include "bits.h"
#include "wma.h"

typedef struct {
    uint32_t *packet, *held;
    uint32_t room;              // Bits in held
    bits_t b;                   // Reads the frames in held
    bits_t rest;                // New frames of the packet, the last one may go on
    uint8_t length_bits;        // Of a length in the stream
    uint8_t sequence;
    bool live;                  // The stream up to here is known
    bool ready;                 // held has whole frames only
    bool cut;                   // Nothing goes on behind the frames in held
} packets_t;

// Words of memory for frames of up to frame bytes, and where they are.
uint32_t packets_words(const wma_t *w, uint32_t frame);
void packets_init(const wma_t *w, packets_t *p, uint32_t *memory, uint32_t frame);
void packets_jump(packets_t *p);
// Takes a packet. True if nothing before it counts any more.
bool packets_block(wma_t *w, packets_t *p, const uint8_t *data, bool lost);
// True if p->b is at a frame. False: another packet is needed.
bool packets_frame(packets_t *p);
// Drops everything up to a packet where decoding can start.
void packets_drop(packets_t *p);
// The last bit of a frame told that no other one begins in its packet. What is
// behind it in held is junk. For a frame that crosses packets it is always so.
static inline void packets_stop(packets_t *p) { p->b.pos = p->b.end; }
// Bits that belong to a frame of an earlier packet, and bits behind them.
uint32_t packets_old(const wma_t *w, const uint8_t *data, uint32_t *left);

#endif
