// The sound driver of the DS: sequences, banks and wave archives, played as
// the original does (16 channels, 192 updates a second), but mixed at
// SYNTH_RATE with proper interpolation. sdat.c is the decoder around it.
//
// Another player uses it like this: fill an nds_source_t, nds_archive_open(),
// nds_load(), nds_start() for a dry run of nds_update(), nds_load_waves(),
// nds_start(), then nds_update(), nds_mixer_update() and NDS_BLOCKS times
// nds_mix() for every update.
#ifndef NDS_H__
#define NDS_H__

#include "decoder.h"
#include "resampler.h"

// --- Data (archive.c, unpack.c) ----------------------------------------------

typedef struct nds_unpack nds_unpack_t;

// Bytes from the song, from a file next to it, or from memory. The rest reads
// them in rising order as far as possible, since packed data only runs forward.
typedef struct {
    decoder_t *d;
    FILE *file;
    const uint8_t *memory;
    uint32_t base, size;    // Where the data starts in there, and its length
    nds_unpack_t *unpack;   // The data is a zlib stream. size is a limit then
    uint32_t origin;        // Added to every offset
} nds_source_t;

uint32_t nds_read(nds_source_t *s, uint32_t at, void *dst, uint32_t n);     // Returns the bytes read
void nds_source_close(nds_source_t *s);
// The source without its unpacker.
uint32_t nds_read_raw(nds_source_t *s, uint32_t at, void *dst, uint32_t n);
bool nds_unpack_open(nds_source_t *s, uint32_t packed);
uint32_t nds_unpack_read(nds_source_t *s, uint32_t at, uint8_t *dst, uint32_t n);
// Allocates and reads, NULL on failure. A few zero bytes follow.
uint8_t *nds_read_all(nds_source_t *s, uint32_t at, uint32_t n);

typedef struct {
    uint8_t type;           // 0 PCM8, 1 PCM16, 2 IMA ADPCM
    bool loops;
    bool known;             // The ADPCM state at the loop start is stored
    uint8_t index, loop_index;
    int16_t value, loop_value;
    uint32_t start, end;    // Loop start and end in samples
    uint32_t step;          // Samples per output frame at the root key, Q23
    uint8_t data[] __attribute__((aligned(4)));
} nds_wave_t;

typedef struct {
    uint32_t at, size;      // Place of the SWAR in the source
    uint32_t count;
    uint8_t *used;          // Bits, set by a dry run
    nds_wave_t **wave;
} nds_waves_t;

typedef struct {
    uint8_t *file, *seq;    // The SSEQ and the commands in it
    uint32_t seq_size;
    uint8_t *bank;          // The SBNK. NULL: plain square waves
    uint32_t bank_size;
    nds_waves_t waves[4];
    uint32_t bytes;         // All data in memory
    uint16_t channels;      // Channels the song may use
    uint8_t volume, priority;
} nds_song_t;

enum { NDS_SEQ, NDS_BANK = 2, NDS_WAVES, NDS_PLAYER, NDS_STREAM = 7 };

typedef struct {
    nds_source_t *src;
    uint8_t *info;
    uint32_t info_size, symbols, symbols_size, fat, fat_size, size;
} nds_archive_t;

bool nds_archive_open(nds_archive_t *a, nds_source_t *src);
void nds_archive_close(nds_archive_t *a);
unsigned nds_archive_count(const nds_archive_t *a, unsigned group);
// The description of an entry, at least n bytes, or NULL if it is empty.
const uint8_t *nds_archive_entry(const nds_archive_t *a, unsigned group, unsigned i, unsigned n);
bool nds_archive_file(const nds_archive_t *a, unsigned id, uint32_t *at, uint32_t *size);
bool nds_archive_name(const nds_archive_t *a, unsigned group, unsigned i, char *name, size_t n);

// Sequence, bank and the places of the wave archives. Then nds_load_waves()
// after a dry run, with the most bytes to use. False with a message in why.
bool nds_load(nds_song_t *s, const nds_archive_t *a, unsigned sequence, const char **why);
bool nds_set_sequence(nds_song_t *s, uint8_t *file, uint32_t size);
bool nds_set_bank(nds_song_t *s, uint8_t *file, uint32_t size);
void nds_load_waves(nds_song_t *s, nds_source_t *src, uint32_t most);
void nds_unload(nds_song_t *s);

typedef struct { uint8_t type, root, attack, decay, sustain, release, pan; uint16_t wave, archive; } nds_region_t;
bool nds_region(const nds_song_t *s, unsigned program, unsigned key, nds_region_t *r);

// --- Driver (driver.c) -------------------------------------------------------

enum { NDS_VOICES = 16, NDS_TRACKS = 16, NDS_ONE = 1 << 23 };
enum { NDS_WAVE = 1, NDS_SQUARE, NDS_NOISE };
enum { NDS_ATTACK, NDS_DECAY, NDS_SUSTAIN, NDS_RELEASE };

typedef struct { uint8_t type, speed, depth, range; uint16_t delay; } nds_lfo_t;

typedef struct {
    bool active, notewait, tie, porta, finish, flag;
    bool changed;           // Volume, pitch or pan
    uint8_t volume, expression, priority, bend_range, porta_time, porta_key;
    uint8_t attack, decay, sustain, release;    // 0xff: as in the bank
    uint8_t depth, last;
    int8_t pan, bend, transpose;
    uint16_t program, held; // Channels that belong to the track
    int16_t sweep;
    nds_lfo_t lfo;
    uint32_t pos, wait, stack[3];
    uint8_t loops[3];
} nds_track_t;

typedef struct {
    bool active, first, auto_sweep, retune;
    bool begins;            // For the mixer: a new sound
    uint8_t kind, state, key, root, velocity, priority, duty;
    uint8_t attack, sustain, release, decay;
    int8_t track, base_pan;
    int16_t pan, user_level, user_pitch, user_pan;
    int16_t level;          // 0.1 dB, all together
    int32_t envelope, length, sweep;
    uint32_t sweep_at, sweep_length;
    nds_lfo_t lfo;
    uint16_t lfo_delay, lfo_phase;
    const nds_wave_t *wave;
    uint32_t base, step;    // Q23 source steps per frame, at the root key and now
    uint32_t at, fraction;  // Sample, eighth of a square, or bit of the noise
    bool wrapped;           // The loop has been taken
} nds_voice_t;

// Everything that changes while a song plays, without the mixer. Can be copied.
typedef struct {
    uint32_t tick;          // Updates done
    uint32_t random, clock;
    uint16_t tempo;
    uint8_t volume;
    int16_t vars[32];       // 16 of the sequence, 16 shared ones
    nds_track_t track[NDS_TRACKS];
    nds_voice_t voice[NDS_VOICES];
} nds_state_t;

// Counts how often every track went back to an earlier place in the same state.
typedef struct {
    struct { uint32_t from, hash; uint32_t count; } back[4];
    uint32_t next;
} nds_loops_t;

typedef struct {
    nds_state_t s;
    const nds_song_t *song;
    nds_loops_t *loops;     // One per track to look for loops, or NULL
    bool dry;               // No voices, notes only mark their waves
    bool waits;             // A dry run met a note without a length
    uint32_t work;          // Commands done
} nds_player_t;

void nds_start(nds_player_t *p, const nds_song_t *song);
void nds_update(nds_player_t *p);           // One update of the driver
void nds_skip(nds_player_t *p, int frames); // Moves the voices without sound
bool nds_playing(const nds_player_t *p);    // Any track left
bool nds_sounding(const nds_player_t *p);   // Any voice left
// Every track has ended or played its loop so many times.
bool nds_looped(const nds_player_t *p, unsigned times);
void nds_voice_move(nds_voice_t *v, int frames);

// --- Mixer (mixer.c) -----------------------------------------------------------

// Twice the frames of one update: 248 on the DSi, 170.5 on the DS.
#define NDS_SPAN (64 * 2728 * 2 / OUT_RATE_DEN)
#ifdef MUSIC_NTR
enum { NDS_BLOCK = 86, NDS_BLOCKS = 2 };
#else
enum { NDS_BLOCK = 124, NDS_BLOCKS = 2 };
#endif
static inline uint64_t nds_tick_frame(uint32_t tick) { return (uint64_t)tick * NDS_SPAN / 2; }

typedef struct {
    int32_t gain[4];        // Left, right (Q30), and their steps per frame
    int32_t target[2];
    int32_t last;           // Last sample before the gain
    bool stale;             // The voice moved without sound
    bool brief;             // Four taps do
    uint8_t ahead;          // Samples after the current one in history
    uint8_t index;          // ADPCM
    int16_t value;
    uint32_t next;          // Next sample to read
    int16_t history[16];
    int32_t tail[8], sum, amp;  // Square and noise: steps still to come, and the level
    uint32_t noise;
} nds_sound_t;

typedef struct {
    nds_sound_t sound[NDS_VOICES];
    int32_t click[2];       // Where a cut voice was, fading out
    int32_t volume;         // Q12, up to 2
    bool crowd;             // Many waves at once
    uint32_t rows[89][8] __attribute__((aligned(32)));  // ADPCM: step | next row << 16
} nds_mixer_t;

void nds_mixer_init(nds_mixer_t *m);
// After nds_update: the levels for the frames of this update.
void nds_mixer_update(nds_mixer_t *m, nds_player_t *p);
void nds_mixer_stale(nds_mixer_t *m);       // After skipping
void nds_mix(nds_mixer_t *m, nds_player_t *p, int16_t *out, int frames);    // Up to NDS_BLOCK

// Kernels. position and step are Q23, src is word aligned.
void nds_filter(const int16_t *src, int32_t *out, int n, uint32_t position, uint32_t step, const int16_t *kernel);
void nds_pan(const int32_t *in, int32_t *mix, int n, int32_t gain[4]);
// Both in one, with fixed gains: left | right << 16 in Q14. Return the last sample.
int32_t nds_voice8(const int16_t *src, int32_t *mix, int n, uint32_t position, uint32_t step, const int16_t *kernel, uint32_t gains);
int32_t nds_voice4(const int16_t *src, int32_t *mix, int n, uint32_t position, uint32_t step, const int16_t *kernel, uint32_t gains);
// n is a multiple of 8, src word aligned. state: value, index.
// Rounds samples of the mix to the output, in groups of four up to the first loud
// one. Returns how many.
int nds_round(const int32_t *mix, int16_t *out, int n);
void nds_adpcm(const uint8_t *src, int16_t *out, int n, const uint32_t (*rows)[8], int32_t state[2]);

extern const int16_t nds_kernel[4][128][8], nds_short[128][4], nds_level[128];
extern const uint32_t nds_fine[64], nds_coarse[12], nds_semitone[12], nds_cent[64];
extern const int8_t nds_sine[33];

#endif
