// ASF container: header, tags and the blocks of one audio stream.
#ifndef WMA_ASF_H__
#define WMA_ASF_H__

#include "tags.h"

enum { WMA_V1 = 0x160, WMA_V2 = 0x161, WMA_PRO = 0x162, WMA_LOSSLESS = 0x163, WMA_VOICE = 0x0a, WMA_VOICE9 = 0x0b };
enum { ASF_EXTRA = 64 };

typedef struct {
    uint8_t number;             // 1 to 127, 0 without a stream
    uint8_t channels, bits;
    uint16_t tag;
    uint32_t rate, bytes;       // Average bytes per second
    uint32_t block;             // Block align: the unit the codec takes
    uint8_t extra[ASF_EXTRA];
    uint8_t extra_size;
    uint8_t span;               // Interleaved chunks, off below 2
    uint16_t spread, chunk;
} asf_stream_t;

typedef struct {
    decoder_t *d;
    asf_stream_t s;             // Ours
    asf_stream_t all[4];        // The ones we can play
    uint8_t streams;
    uint32_t data, packet_size, packets;
    uint64_t play;              // 100 ns, 0 if unknown
    uint32_t preroll;           // ms
    uint32_t index, index_count, index_ms;  // Simple Index entries
    bool poll;                  // Ask decoder_continue() on the way
    bool stopped;

    // Position in the packet
    uint32_t packet;            // The next one
    uint32_t at, end;           // Next payload, end of the payloads
    uint8_t left, flags, sizes;
    bool multiple;
    // A piece of an object of our stream
    uint32_t piece, piece_left, offset, size, stamp;
    uint8_t number;
    uint32_t packed;            // Bytes left in a payload of several objects
    uint8_t step;
    // The object being put together
    uint8_t *buffer;
    const uint8_t *ready;       // Blocks to hand out
    uint32_t room, unit, fill, taken;
    uint32_t length, expect;    // Size of the object, offset of the next piece
    bool gap, any;

    // Of the block returned last
    uint32_t time;              // ms, of its object, with the preroll
    uint32_t from;              // Packet in which the object starts
    uint8_t object;             // Counts up in the stream
    uint32_t part;              // Block in the object
    bool lost;                  // Something is missing before it
} asf_t;

// Reads the header, picks a stream and sets the tags. False with d->error.
bool asf_open(asf_t *a, decoder_t *d, track_info_t *info);
// Memory for asf_block().
bool asf_start(asf_t *a);
void asf_close(asf_t *a);
// Goes on at a packet, with the first object that starts there.
void asf_jump(asf_t *a, uint32_t packet);
// The next s.block bytes of the stream. NULL at the end.
const uint8_t *asf_block(asf_t *a);
// Time of the first object that starts in a packet from this one to before
// limit, and its packet. False if there is none.
bool asf_time(asf_t *a, uint32_t packet, uint32_t limit, uint32_t *time, uint32_t *found);

#endif
