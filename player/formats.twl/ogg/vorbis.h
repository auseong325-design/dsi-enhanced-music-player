// Vorbis I packets to Q31 samples.
#ifndef VORBIS_H__
#define VORBIS_H__

#include <stdbool.h>
#include <stdint.h>

typedef struct vorbis vorbis_t;

enum { VORBIS_PAD = 12 };       // Zero bytes needed after a packet, which starts at a word boundary

// id: the 30-byte identification header. setup: the third header, padded. NULL
// with a message on failure.
vorbis_t *vorbis_open(const uint8_t *id, const uint8_t *setup, uint32_t bytes, const char **error);
void vorbis_close(vorbis_t *v);
unsigned vorbis_channels(const vorbis_t *v);        // Output channels, 1 or 2
unsigned vorbis_max_frames(const vorbis_t *v);      // Largest result of vorbis_decode
// Block length of a packet from its first byte, 0 if it is not audio.
unsigned vorbis_block(const vorbis_t *v, uint8_t first);
// Frames that decoding a packet would give, and moving past it: the next one starts
// with a wrong overlap.
unsigned vorbis_frames(const vorbis_t *v, uint8_t first);
void vorbis_skip(vorbis_t *v, uint8_t first);
void vorbis_restart(vorbis_t *v);                   // Forget the overlap
// Interleaved output. Returns the frames, 0 for the first packet after a
// restart, or -1 for a packet that is not audio.
int vorbis_decode(vorbis_t *v, const uint8_t *packet, uint32_t bytes, int32_t *out);

#endif
