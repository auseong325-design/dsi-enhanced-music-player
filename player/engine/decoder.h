// Common decoder interface: file -> interleaved Q31 PCM at the source rate.
#ifndef DECODER_H__
#define DECODER_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "mp3_point.h"

int mp3_packet_size(const uint8_t *header, unsigned rate, unsigned channels);

#define TAG_LEN 96
#define RG_OFF 0u
#define RG_TRACK 1u
#define RG_ALBUM 2u

typedef struct {
    uint32_t flags;
    int32_t track_db100, album_db100; // hundredths of a dB
    uint32_t track_peak, album_peak;  // millionths of full scale, zero if unknown
} replaygain_t;

typedef struct {
    char title[TAG_LEN], artist[TAG_LEN], album[TAG_LEN], genre[TAG_LEN];
    uint16_t track, disc;
    replaygain_t rg;
} music_tags_t;
_Static_assert(sizeof(music_tags_t) == 408 && offsetof(music_tags_t, rg) == 388, "Rust Tags");

enum { ART_PLAIN, ART_OGG, ART_OGG_BASE64 };

typedef struct {
    char codec[8];          // "FLAC" / "MP3"
    int rate;
    int channels;           // 1 or 2
    int bits;               // Source bit depth (16 for MP3)
    int kbps;               // Average bitrate (approximate for VBR)
    bool vbr;
    bool gapless;           // Encoder delay/padding known and trimmed
    uint64_t total_frames;  // 0 if unknown
    music_tags_t tags;
    // Embedded cover art (ID3 APIC / FLAC PICTURE): file offset and size of
    // the image data, 0 if none. Front covers are preferred.
    uint32_t art_offset, art_size;
    uint32_t art_page;      // ART_OGG*: the page that contains art_offset
    uint8_t art_coding;     // The offset points at a FLAC picture block then
    uint16_t songs;         // Songs in a container (formats.h F_SONGS), else 0
} track_info_t;

typedef struct decoder decoder_t;
enum { DECODER_LEVELS = 64 };

typedef struct {
    bool (*open)(decoder_t *d, track_info_t *info);
    // Returns frames decoded, 0 at end of stream, < 0 on a fatal error.
    int (*read)(decoder_t *d, int32_t *out, int max_frames);
    // Seeks to a frame index; returns the frame actually reached.
    uint64_t (*seek)(decoder_t *d, uint64_t frame);
    void (*close)(decoder_t *d);
    // Sources of 16 bits or less: interleaved s16 frames (no Q31 widening).
    // NULL if unsupported. A decoder with read16 alone leaves read NULL.
    int (*read16)(decoder_t *d, int16_t *out, int max_frames);
    // Metadata only, with a small file buffer. NULL: open, then close.
    bool (*probe)(decoder_t *d, track_info_t *info);
    // Synthesizers: what each channel plays now, for the screen. 127 is full
    // scale, one step 0.38 dB. Returns the number of channels in use. Optional.
    unsigned (*levels)(const decoder_t *d, uint8_t level[DECODER_LEVELS]);
} decoder_ops_t;

// v / 2^bits as such a level. 16 steps per octave, straight in between.
static inline uint8_t decoder_level(uint32_t v, int bits)
{
    if (!v) return 0;
    int e = 31 - __builtin_clz(v);
    int n = 127 + 16 * (e - bits) + (int)(((uint64_t)v << 4 >> e) & 15);
    return n < 0 ? 0 : n > 127 ? 127 : n;
}

struct decoder {
    const decoder_ops_t *ops;
    int fd;
    uint8_t *iobuf;         // 32-byte aligned
    uint32_t capacity;      // whole sectors, smaller for metadata-only reads
    bool io_failed;
    bool reposition;        // The FAT lookup table may have moved the descriptor
    bool lookup_tried;
    uint8_t primed;         // Channel count for one validated start frame
    int32_t first[2];
    bool exact_seek;        // CUE and loop boundaries must use known MP3 frame positions
    bool approximate;       // Distant unindexed MP3 seek used a TOC estimate
    long io_base;           // File offset of iobuf[0] (sector aligned)
    long io_len;            // Valid bytes in iobuf
    long io_pos;            // Read position
    long file_size;
    void *priv;             // close() is only called when this is set
    char error[64];
    const char *path;       // Valid during open and probe: files next to this one
    uint16_t song;          // Requested song of a container, 1.. or 0
    uint8_t channels;
    bool probing;
    struct halve *halve;    // Rates above 96 kHz are halved before the resampler
};

#ifdef MUSIC_USB
// Restrict this session to a single immutable, preloaded track, held in parts
// of DECODER_PART bytes. The caller retains the path and the parts meanwhile.
enum { DECODER_PART = 128 * 1024 };
void decoder_cache_only(const char *path, uint8_t *const *parts, long size);
#endif

// Opens by extension (formats.h). Containers with several formats inside look
// at the contents. Returns NULL on failure with a message in err.
decoder_t *decoder_open(const char *path, track_info_t *info, char *err, size_t errlen);
// Decode and retain the first frame before committing a candidate queue.
bool decoder_prime(decoder_t *d, int channels);
extern uint32_t decoder_lookup_ok, decoder_lookup_miss;
int decoder_read(decoder_t *d, int32_t *out, int max_frames);
// s16 output; only for info.bits <= 16 and when decoder_has_read16().
int decoder_read16(decoder_t *d, int16_t *out, int max_frames);
bool decoder_has_read16(const decoder_t *d);
uint64_t decoder_seek(decoder_t *d, uint64_t frame);
void decoder_close(decoder_t *d);
// A message of decoder_open for the screen: as it is, or in Korean. Valid until the next call.
const char *decoder_reason(const char *text, bool english);

// 0: automatic, 1..4: fixed 16, 32, 64, 128 KiB. Size increases apply on open.
void decoder_set_block(unsigned mode);
unsigned decoder_get_block(void);
unsigned decoder_block_kib(void);
void decoder_observe_io(uint32_t usec);
uint32_t decoder_margin(void);   // Additional output frames for slow reads

// True if the path has a supported extension.
bool decoder_supported(const char *path);

// Helpers shared by the decoders.
// Safe ReplayGain multiplier in Q15. Album mode falls back to track gain.
int32_t replaygain_q15(const replaygain_t *tag, unsigned mode);
bool decoder_probe(const char *path, track_info_t *info);
void decoder_parse_tag(track_info_t *info, const char *key, const uint8_t *data, uint32_t size);
bool mp3_probe(decoder_t *d, track_info_t *info);
// No storage access while capturing an audible position. Restoring checks
// the matching file and frame before moving a newly opened decoder.
bool mp3_capture(const decoder_t *d, uint64_t sample, mp3_point_t *point);
bool mp3_restore(decoder_t *d, const mp3_point_t *point);
// Optional, incremental header walk for one open MP3. No writes to the card.
enum { SEEK_SCAN_UNAVAILABLE = -3, SEEK_SCAN_FAILED = -2, SEEK_SCAN_IDLE = -1, SEEK_SCAN_DONE = 100 };
int mp3_index_status(const decoder_t *d);
bool mp3_index_begin(decoder_t *d);
int mp3_index_step(decoder_t *d);
void mp3_index_cancel(decoder_t *d);
long mp3_tags(decoder_t *d, track_info_t *info, long *audio_end);
long id3v2_tags(decoder_t *d, track_info_t *info, long base);
void id3v1_tags(decoder_t *d, track_info_t *info, long *audio_end);
void flac_tags(decoder_t *d, track_info_t *info);

// File access for the decoders (stdio-like). The file is only ever read in
// whole 512-byte sectors at sector-aligned offsets into one 32-byte-aligned
// buffer, so the storage driver never writes into unaligned memory or
// partial cache lines.
size_t dio_read(decoder_t *d, void *dst, size_t n);
int dio_seek(decoder_t *d, long offset, int whence);
long dio_tell(decoder_t *d);
// n bytes at the read position, which advances. Points into the file buffer
// when they are contiguous there, else copies them into scratch.
const uint8_t *dio_view(decoder_t *d, size_t n, void *scratch);
// The whole file, or its contents if it is gzip. Freed by the caller. A few
// zero bytes follow the data. NULL with d->error set above max.
uint8_t *dio_load(decoder_t *d, uint32_t max, uint32_t *size);
// Songs in a container named in formats.h (1 for anything else).
unsigned decoder_songs(const char *path);
// Long loops in open and seek call this at least every 20 ms of work. False:
// the user moved on, stop and return what was reached.
extern bool (*decoder_poll)(void);
static inline bool decoder_continue(void) { return !decoder_poll || decoder_poll(); }
// Separate scratch for a background read. Preserve playback cache and cursor.
long dio_scan(decoder_t *d, long base, uint8_t *block, uint32_t bytes);

// Frames the decoders dropped because the data was corrupt (FLAC CRC
// mismatch, MP3 decode error). Any non-zero value is audible as a skip.
extern volatile uint32_t decoder_bad_frames;
// read() failures.
extern volatile uint32_t decoder_io_errors;

// Second-stage half-band filter for 176.4 and 192 kHz sources (halve.c).
typedef struct halve halve_t;
bool halve_open(decoder_t *d, track_info_t *info);
int halve_read(decoder_t *d, int32_t *out, int frames, int (*source)(decoder_t *, int32_t *, int));
uint64_t halve_seek(decoder_t *d, uint64_t frame);

extern const decoder_ops_t flac_ops;
extern const decoder_ops_t mp3_ops;

#endif // DECODER_H__
