// Playback engine: queue, decoding/resampling into the audio FIFO, gapless
// track changes, seek, and mapping of the audible position back to tracks.
#ifndef PLAYER_H__
#define PLAYER_H__

#include <stdbool.h>
#include <stdint.h>

#include "decoder.h"
#include "browser.h"
#include "playlist.h"

typedef enum { PS_STOPPED, PS_PLAYING, PS_PAUSED } play_state_t;
typedef enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE, REPEAT_COUNT } repeat_t;

typedef struct {
    bool valid;
    int index;              // Queue index of the audible track
    int count;              // Queue length
    const char *path;
    track_info_t info;
    uint64_t source_frame;   // Absolute audible sample for MP3 resume
    uint32_t pos_ms;
    uint32_t source_ms;     // Absolute file time for lyrics in CUE playback
    uint32_t loop_a, loop_b;
    uint32_t first_cd, end_cd;
    int loop_phase;
    bool approximate;
    uint32_t len_ms;        // 0 if unknown
    play_state_t state;
    const char *error;      // Last error, or NULL
    // Signal chain facts for display
    int src_L, src_M, src_taps;
} now_playing_t;

void player_init(void);
// A movie temporarily owns the audio FIFO. Freeze the audible music segment
// even if the decoder has already preloaded the next song.
bool player_borrow_output(void);
void player_return_output(void);
// Queue construction failure leaves the current stream untouched.
bool player_open_folder(const browser_t *b, int selected, uint32_t resume_ms, bool paused);
// Takes ownership on success. Failure leaves the current stream intact.
bool player_open_queue(music_queue_t *candidate, int start, uint32_t resume_ms, bool paused, bool ordered);
// Optional MP3 frame hint. Old or modified media falls back to the saved time.
void player_capture(const now_playing_t *np, mp3_point_t *point);
int player_index_status(void);
bool player_index_begin(void);
int player_index_step(void);
void player_index_cancel(void);
bool player_resume_folder(const browser_t *b, int selected, uint32_t ms, const mp3_point_t *point);
bool player_resume_queue(music_queue_t *q, int start, uint32_t ms, const mp3_point_t *point);
// True on immediate success or while trying missing entries over future ticks.
bool player_load_list(const char *path);
bool player_loading(void);
bool player_take_load_failure(void);
void player_cancel_load(void);
bool player_add_song(const song_t *song, bool next);
bool player_remove(int pos);
bool player_move(int from, int to);
bool player_queue_song(int pos, song_t *song, char path[512]);
uint32_t player_interval(void);
uint32_t player_queue_revision(void);
bool player_custom_queue(void);
// Borrow until the next queue edit. The decoder pump never edits the queue.
const music_queue_t *player_queue_snapshot(void);
int player_mark_loop(void);
void player_clear_loop(void);
uint32_t player_queue_bytes(void);
// Does one unit of decode/resample work. Returns false when idle.
bool player_pump(void);
// Must be called regularly (end-of-stream detection).
void player_tick(void);

void player_toggle_pause(void);
void player_next(void);
void player_prev(void);
void player_seek_ms(uint32_t ms);
void player_seek_relative(int seconds);

void player_set_repeat(repeat_t r);
// Shuffle: plays the queue in a random order starting with the current track.
void player_set_shuffle(bool on);
bool player_get_shuffle(void);
// The queue in play order: length, filename of the k-th, position of the
// audible track (-1 if none), and play from position k.
int player_queue_len(void);
const char *player_queue_name(int pos);
int player_queue_pos(void);
void player_play_queue(int pos);
repeat_t player_get_repeat(void);
// Q15 headroom and optional tag-based gain, applied without reopening the track.
void player_set_headroom(int32_t q15);
void player_set_replaygain(unsigned mode);
unsigned player_get_replaygain(void);
int32_t player_get_headroom(void);
// Equalizer gains (EQ_BANDS values in dB, engine/eq.h) and whether it is
// on. Takes effect while playing, without a restart.
void player_set_eq(const int8_t *gain_db, bool on);
// Sound mode after the EQ (TONE_*, engine/tone.h).
void player_set_tone(unsigned mode);
// True while the output goes through the EQ.
bool player_eq_running(void);
// Keeps the output FIFO short (0.26 s instead of 1.38 s) so that EQ
// changes are heard quickly. For while the EQ page is open.
void player_set_low_latency(bool on);
bool player_audio_low(void);
bool player_background_ready(void);
bool player_playing(void);
// Called once in a seek that takes longer than half a second.
extern void (*player_waiting)(void);
// Switches the audio output backend and resumes at the current position.
bool player_set_backend(int backend);
#ifdef MUSIC_USB
// Reopens the audible track at its position, optionally restarting the SPU.
bool player_reopen(bool restart_output);
#endif
uint32_t player_clip_count(void);
// cpuGetTiming() ticks spent decoding / resampling since the previous call.
void player_take_times(uint32_t *dec_ticks, uint32_t *src_ticks);

void player_now(now_playing_t *np);
// Channels of the audible song of a synthesizer, as in decoder_ops_t.levels.
// 0 for recorded music, and while nothing plays.
unsigned player_channels(uint8_t level[DECODER_LEVELS]);

#endif // PLAYER_H__
