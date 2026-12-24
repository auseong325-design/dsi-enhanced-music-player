// Where the packets of an MP4 or CAF file are, and what its headers say.
#ifndef M4A_TRACK_H__
#define M4A_TRACK_H__

#include "tags.h"

typedef enum { AAC = 1, ALAC, OPUS } coding_t;

// Consecutive packets in the file
typedef struct {
    uint32_t first, count;          // Packet numbers
    uint32_t data;                  // The first one in the file
    uint32_t sizes;                 // Their lengths in the file, unless all have fixed bytes
    uint32_t fixed;
    uint8_t stride, width;          // From one length to the next, and bytes of it. 0: CAF, variable
} run_t;

typedef struct { uint8_t *data; uint32_t room, at, have; } window_t;    // Whole sectors of the file

typedef struct {
    coding_t coding;
    uint8_t setup[160];             // The decoder's configuration, as in the file
    uint32_t setup_bytes, channels, rate;
    uint32_t packets;
    uint32_t scale;                 // Time units per second
    uint64_t time;                  // Of all packets, 0 if unknown
    bool edited, exact;             // exact: in samples of the core decoder or of the output
    uint64_t start, length;         // What to play. length 0: up to the end
    uint32_t length_scale;
    uint32_t padding;               // exact only
    uint32_t audio;                 // Bytes in all, 0 if unknown

    // Tables of an unfragmented file
    uint32_t runs, chunks, sizes;   // Positions
    uint32_t run_count, chunk_count, fixed;
    uint8_t offset_bytes, size_bytes;
    uint32_t run, run_chunk, run_packet, run_each;      // Cursor
    // Runs of a fragmented or CAF file
    run_t *part;
    uint32_t parts, room;

    run_t now;
    uint32_t next, at, size_at;     // Packet behind the last one, its place, and that of its length
    window_t w[3];
    uint8_t *memory;
} track_t;

bool track_open(decoder_t *d, track_info_t *info, track_t *t);     // Reads the headers and tags
void track_close(track_t *t);
uint32_t track_average(decoder_t *d, track_t *t);                   // Bytes of a packet, estimated
// Place and length of a packet. Quick for the ones behind the last one.
bool track_find(decoder_t *d, track_t *t, uint32_t packet, uint32_t *at, uint32_t *bytes);

#endif
