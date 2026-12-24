// What the container side and the codecs share.
#ifndef WMA_H__
#define WMA_H__

#include "asf.h"

typedef struct wma wma_t;

typedef struct {
    // Reads the codec data of w->asf.s and sets frame_len, bits and latency.
    // Only that with d->probing set. False with d->error.
    bool (*open)(wma_t *w);
    void (*close)(wma_t *w);
    // Forgets what came before. The next block starts anywhere in the stream.
    void (*jump)(wma_t *w, bool start);
    // Takes the next block. lost: some before it are missing. NULL: the end.
    void (*block)(wma_t *w, const uint8_t *data, bool lost);
    // The next frame of the blocks so far. Returns its samples in out[], 0 if
    // it needs another block. Without render only its place in the stream
    // counts, out[] stays undefined.
    int (*frame)(wma_t *w, bool render);
    // Frames that end in a block, going by its header. NULL if it does not
    // tell. Then the time of an object is that of its first new frame.
    int (*count)(const wma_t *w, const uint8_t *data);
    // Decoding can start with this block. NULL if it can anywhere.
    bool (*restart)(const wma_t *w, const uint8_t *data);
    // Looks at the first blocks. False with d->error. May be NULL.
    bool (*check)(wma_t *w);
} wma_codec_t;

struct wma {
    asf_t asf;
    const wma_codec_t *codec;
    void *state;                // Of the codec
    uint32_t frame_len, latency;    // Samples. latency: skipped at the start
    uint8_t channels, bits;       // Of out[]
    int8_t lead;                // Set by block(): frames before the first one it gives
    bool reservoir;             // Frames cross the blocks
    bool chained;               // A block can only be read after the one before it
    bool whole;                 // out[] holds integers of this many bits, not blocks of mdct.h
    bool settling;              // Behind a jump, errors do not count yet
    bool scan;                  // Only the lengths of the frames count
    bool fresh;                 // Set by block() with restart: the next frame is its first new one
    const int32_t *out[2];

    // Position, in samples of the track
    int64_t at;                 // Of out[]
    uint32_t have;              // Samples in out[]
    int64_t next;               // Of the next frame of the codec
    uint64_t pos, total;
    int64_t trouble;            // Place of the last damaged frame behind a jump
    bool tail;                  // The codec has everything

    // Time stamps to frames. T is the time of an object in frames. With a
    // reservoir, floor(T - offset) frames end before its first block. Without
    // one the objects are counted.
    enum { UNTIMED, LOOSE, TIMED } timing;
    int64_t offset;             // 1/65536 frames
    uint8_t first_object;
    uint32_t first_packet;
    uint32_t object_blocks;
};

extern const wma_codec_t wma_std, wma_pro, wma_lossless;

static inline bool wma_fail(wma_t *w, const char *text)
{
    snprintf(w->asf.d->error, sizeof(w->asf.d->error), "%s", text);
    return false;
}
// Shares of up to 8 channels in left and right, together at most 1 in Q30. mask
// says which speakers they are.
void wma_speakers(int32_t mix[2][8], int channels, uint32_t mask);
// A damaged frame was muted.
static inline void wma_bad(wma_t *w)
{
    if (w->settling) w->trouble = w->next;
    else decoder_bad_frames++;
}

#endif
