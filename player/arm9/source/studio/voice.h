// The parts of the voice page: microphone and loudspeaker (voice_deck), and
// the files with their effects (voice_file).
#ifndef STUDIO_VOICE_H
#define STUDIO_VOICE_H
#include <stdbool.h>
#include <stdint.h>
#include "../../../studio.twl/adpcm.h"

enum { VOICE_OUT_Q8 = 12186903 };       // 33513982 / 704 Hz, in 1/256

// ---- Microphone, 47605 Hz mono
enum { MIC_GAIN_VOICE = 55 };           // 27.5 dB; quiet recordings are lifted when they play
bool mic_start(int gain);               // 0.5 dB steps, 0..119. false: no memory
int mic_read(int16_t *out, int max);    // max: 16 or more
bool mic_dead(void);                    // nothing comes, by either way
unsigned mic_lost(void);                // gaps since the start
void mic_stop(void);

// ---- Loudspeaker, 47605 Hz mono, beside the music's channels
bool speaker_open(void);
int speaker_room(void);
void speaker_write(int16_t *s, int n, int vol_db);      // changes s
uint32_t speaker_played(void);          // samples since the start
uint32_t speaker_written(void);
void speaker_stop(void);
void speaker_close(void);
// A short sound at a volume of its own (0..127). pcm stays where it is.
void speaker_clip(const int16_t *pcm, int samples, int volume);

// ---- A recording being written
typedef struct {
    int fd, fill, part;
    bool pcm, failed;
    uint32_t frames, written, synced;   // samples taken; bytes in the file, and those the header knows
    ima_t ima;
    int16_t block[IMA_FRAMES + 1];
    uint8_t *io;                        // 512 bytes for the header, then REC_IO
} rec_t;
enum { REC_IO = 16384 };
bool rec_open(rec_t *r, const char *path, bool pcm);
bool rec_put(rec_t *r, const int16_t *s, int n);
bool rec_blocks(rec_t *r, const uint8_t *p, int count);     // whole ADPCM blocks as they are
bool rec_sync(rec_t *r);                // everything so far survives a power cut
bool rec_close(rec_t *r);

// ---- A recording being read, anywhere in it
enum { TAPE_IO = 8192 };
typedef struct {
    int fd, have, made;
    uint32_t size, at, block_at;
    wav_t w;
    uint8_t *io;
    int16_t *block;
} wavin_t;
bool wavin_open(wavin_t *t, const char *path);
int wavin_read(wavin_t *t, uint32_t at, int16_t *out, int n);
const uint8_t *wavin_raw(wavin_t *t, uint32_t at, int n);     // bytes of the sound, n <= 512
void wavin_close(wavin_t *t);

// ---- Part of a tape with an effect, at any rate
typedef struct {
    wavin_t *tape;
    uint32_t from, to, start, done;
    int fx, gain;
    bool ended;
    robot_t robot;
    conv_t conv;
} reel_t;
// skip: begin so far from its start.
void reel_open(reel_t *r, wavin_t *t, uint32_t from, uint32_t to, uint32_t skip, int fx, int gain, uint32_t rate_q8);
int reel_pull(reel_t *r, int16_t *out, int max);    // 0 = the end

#endif
