// DS playback engine: queue, decoder, resampler and the SPU ring.
//
// Single-threaded. The main loop calls player_step() while the ring has
// space (each call does a bounded amount of work: one decoder read of at
// most 1024 frames or one resampler pull) and player_tick() once per pass.
#ifndef NTR_PLAYER_H__
#define NTR_PLAYER_H__

#include <stdbool.h>
#include <stdint.h>

#include "decoder.h"

// Directory entry; layout shared with the Rust queue builder (Entry).
typedef struct {
    char *name;
    bool dir;
} entry_t;

typedef enum { PL_IDLE, PL_BUFFERING, PL_PLAYING, PL_PAUSED, PL_ENDED } pl_state_t;

typedef struct {
    pl_state_t state;
    bool loaded;            // a track is audible/selected
    const char *path;       // full path of the audible track
    const track_info_t *info;
    uint32_t elapsed_ms, duration_ms;
    int index, count;       // queue index of the audible track, queue size
    int order;              // 1-based position in the play order
    uint32_t serial;        // changes when the audible track changes
} pl_now_t;

typedef struct {
    uint32_t underruns, decode_errors, open_failures;
    uint32_t work_ticks;    // cpuGetTiming ticks spent decoding/resampling
    uint32_t max_step_us;   // longest single player_step()
    uint32_t tracks;        // tracks opened
    // Split of work_ticks: decoder reads (incl. card I/O), filter, ring
    // writes, track opens/joins; longest single call of each in us.
    uint32_t ticks[4], max_us[4];
} pl_stats_t;

enum { PT_DECODE, PT_FILTER, PT_OUTPUT, PT_OPEN };

void player_init(void);

// Replaces the queue with the music entries of a list ("cwd" ends with '/';
// entry names may contain '/' for favourites) and plays entries[selected]
// from 'ms'. A file with several songs becomes as many entries, 'song' (1..,
// or 0) is the one to start with. Returns false if the list has no such music entry (queue
// unchanged), if memory is short even without the old queue (then nothing
// is loaded) or if no file of the new queue could be opened.
bool player_play(const char *cwd, const entry_t *entries, int count, int selected,
                 unsigned song, uint32_t ms, bool paused);

void player_toggle(void);
void player_pause(void);
void player_resume(void);
void player_next(void);
void player_prev(void);
void player_seek(uint32_t ms);
void player_set_shuffle(bool on);
void player_set_repeat(int mode);
// SOUND_RESAMPLE / SOUND_DIRECT; applied from the next track start or seek.
void player_set_sound(int mode);

// One bounded unit of decode work; false if there was nothing to do.
bool player_step(void);
// True if the ring wants data now (level below the target).
bool player_hungry(void);
// State machine; call once per main loop pass.
void player_tick(void);

void player_now(pl_now_t *now);
void player_stats(pl_stats_t *st);
// The queue in the order of playing. False behind its end.
bool player_queue_at(int at, char path[512]);
void player_play_at(int at);
uint32_t player_queue_serial(void);     // changes with the list or its order
// The audible track as queue folder + entry name (for the resume point).
bool player_queue_entry(const char **dir, const char **name);
// Lends the memory of the open song: the ring plays on for two seconds, then
// player_rest(false) opens the song again where it is heard.
void player_rest(bool on);
// Called once in a seek that takes longer than half a second.
extern void (*player_waiting)(void);
// The keys and the stylus at this moment (main.c): a new one ends a long seek.
uint32_t pads_now(void);
// Transient status (error, skipped track) since the last call, or NULL.
const char *player_take_message(void);

#endif // NTR_PLAYER_H__
