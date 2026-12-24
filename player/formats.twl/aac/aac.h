// MPEG-2/4 AAC packets (raw data blocks) to Q31 samples: LC, HE and HE v2.
#ifndef AAC_H__
#define AAC_H__

#include <stdbool.h>
#include <stdint.h>

typedef struct aac aac_t;

typedef struct {
    int object;                 // Audio object type of the core: 2 (LC), 1 (Main) is not supported
    int rate;                   // Core sampling rate
    int channels;               // Channel configuration, 0: in the stream
    bool frame960;
    bool sbr, ps;               // Announced by the container. A stream may bring them unannounced.
    const uint8_t *source;      // For aac_open: where the channels are described when there are 0
    uint32_t bytes, program;
} aac_config_t;

enum { AAC_PAD = 16, AAC_MAX_FRAMES = 2048, AAC_MAX_PACKET = 8 * 768 };

// Reads an AudioSpecificConfig, which must stay until aac_open. False if it is damaged.
// object is as stored there.
bool aac_config(const uint8_t *p, uint32_t bytes, aac_config_t *c);
// NULL with a message on failure.
aac_t *aac_open(const aac_config_t *c, const char **error);
void aac_close(aac_t *a);
// Forget the overlap. packet: number of the next one, which selects the noise that
// aac_decode fills in, so that a passage sounds the same however it was reached.
void aac_restart(aac_t *a, uint32_t packet);
// packet: at a word boundary, with room for AAC_PAD bytes behind it, changed in place.
// Interleaved output of aac_channels(). Returns the frames, or -1 with silence in out.
int aac_decode(aac_t *a, uint8_t *packet, uint32_t bytes, int32_t *out);
// Both are certain after the first packet.
unsigned aac_channels(const aac_t *a);          // Of the output, 1 or 2
unsigned aac_frames(const aac_t *a);            // Per packet
const char *aac_name(const aac_t *a);           // "AAC", "HE-AAC" or "HE-AAC2"

#endif
