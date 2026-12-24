#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <nds.h>

#include "audio_out.h"
#include "eq.h"
#include "tone.h"
#include "player.h"
#include "music_queue.h"
#include "formats.h"
#include "playlist.h"
#include "presses.h"
#include "profile.h"
#include "resampler.h"
#ifdef MUSIC_USB
#include "pc_desk.h"
#include "pico.h"
#endif

#define MAX_SEGMENTS    16
#define OUT_CHUNK       2048     // Output frames produced per pump step
#define PREBUFFER       24000    // ~0.5 s buffered before starting output
#define LOW_FIFO        12288    // FIFO cap while the EQ is being adjusted (0.26 s)
#define EQ_CHUNK        256      // Frames per resample -> EQ -> quantize step (cache)

typedef struct {
    int index;
    const src_table_t *clock;
    uint64_t origin;
    bool approximate;
    uint16_t carry;
    track_info_t info;
    uint64_t out_start;     // audio_frames_written() at the segment's first frame
    uint64_t src_offset;    // Source frame at that point (non-zero after a seek)
} segment_t;

static music_queue_t queue;
// Prefetch must never change the path of the track still being heard.
static char decoder_path[512], audible_path[512];
static int audible_index = -1;
static bool shuffle;
static bool custom_queue;
static uint32_t queue_revision;
static music_loop_t loop;
static uint64_t src_origin, src_limit, src_cursor;
static track_info_t raw_info;
static char active_path[512];

static bool current(segment_t **out, uint64_t *src_frame);

static play_state_t state = PS_STOPPED;
static bool borrowed;
static uint64_t frozen_clock;
static audio_pending_t *music_buffer;
static play_state_t before_movie;
static repeat_t repeat = REPEAT_OFF;
static int32_t headroom = 29205;    // -1.0 dB, see docs/QUALITY_THEORY.ko.md

static unsigned replay_mode;
static decoder_t *dec;
static int dec_index = -1;
static track_info_t dec_info;
static resampler_t rs;
static bool rs_ready;
static int fade_in, fade_out, fade_out_len;
static int32_t deferred_gain;
static int gain_delay;
static bool decoded_any;
static int empty_tracks;
static int scan_left, scan_from; // Automatic advance attempts per queue cycle
// A user-requested playlist or skip can span many missing files. Keep the
// old stream playing until one works. B or another selection cancels it.
static music_queue_t opening;
static int pending_index, pending_left, pending_direction;
static uint32_t pending_revision;
static bool pending_paused, load_failed;
static bool draining;               // No more input; waiting for output to end
static uint32_t clip_base;          // Clips from previous resampler instances

static segment_t segs[MAX_SEGMENTS];
static int seg_head, seg_count;

static const char *last_error;
static char error_buf[80];

static TWL_BSS int32_t inbuf[4096 * 2];        // Leaves the first 4 MiB to common code

// cpuGetTiming() ticks spent decoding and resampling (see player_take_times).
static uint32_t time_dec, time_src;
static int16_t outbuf[OUT_CHUNK * 2];

// Equalizer (engine/eq.h) between the resampler and the output stage. While
// it is not active the output takes the plain path (bit for bit unchanged).
static eq_t eq;
static bool eq_run;                 // Output currently goes through the EQ
static tone_t tone;
static int32_t eq_buf[EQ_CHUNK * 2];
static bool low_latency;            // FIFO kept short (the EQ page is open)

// ---------------------------------------------------------------------------

// Measure work done during this audible interval, including next-track prefetch.
static uint32_t interval_number;
uint32_t player_interval(void) { return interval_number; }

static void reset_interval(void)
{
    interval_number++;
    audio_reset_min();
#ifdef __NDS__
    prof_max_io = prof_max_decode = prof_max_ui = 0;
#endif
}

static void segments_clear(void)
{
    seg_head = 0;
    seg_count = 0;
}

static void segment_add(int index, const track_info_t *info, uint64_t src_offset)
{
    // player_pump stops prefetch before it could overwrite the audible track.
    decoded_any = false;
    segment_t *s = &segs[(seg_head + seg_count) % MAX_SEGMENTS];
    s->index = index;
    s->origin = src_origin;
    s->approximate = dec && dec->approximate;
    s->info = *info;
    s->clock = rs.table;
    s->out_start = audio_frames_written() + resampler_boundary(&rs, &s->carry);
    s->src_offset = src_offset;
    seg_count++;
}

// The segment that is audible now; drops older ones.
static segment_t *segment_current(uint64_t played)
{
    while (seg_count > 1)
    {
        segment_t *next = &segs[(seg_head + 1) % MAX_SEGMENTS];
        if (next->out_start > played)
            break;
        seg_head = (seg_head + 1) % MAX_SEGMENTS;
        seg_count--;
        if (loop.phase && loop.track != next->index) loop.phase = 0;
        reset_interval();
    }
    return seg_count ? &segs[seg_head] : NULL;
}

// ---------------------------------------------------------------------------

static void close_decoder(void)
{
    decoder_close(dec);
    dec = NULL;
}

typedef struct {
    track_info_t raw, info;
    uint64_t origin, limit, initial;
} source_t;

static source_t ready;

static bool clip_info(const music_queue_t *q, int i, source_t *s)
{
    s->info = s->raw;
    s->origin = s->limit = 0;
    if (!q->clips) return true;
    const music_clip_t *c = q->clips + i;
    if (!music_bounds(c->first, c->end, s->raw.rate, s->raw.total_frames, &s->origin, &s->info.total_frames))
        return false;
    if (c->end) s->limit = s->info.total_frames;
    if (c->title) strcpy(s->info.tags.title, q->text + c->title);
    if (c->artist) strcpy(s->info.tags.artist, q->text + c->artist);
    if (c->album) strcpy(s->info.tags.album, q->text + c->album);
    if (c->track) s->info.tags.track = c->track;
    return true;
}

static void use_ready(void)
{
    raw_info = ready.raw;
    dec_info = ready.info;
    src_origin = ready.origin;
    src_limit = ready.limit;
    src_cursor = 0;
    strcpy(active_path, decoder_path);
}

// Songs that are played into the void up to their target can take a while.
// Any new key or touch ends such a seek where it is, B ends a slow opening.
static struct { uint32_t held, start; bool seeking, brief, slow; } wait;
void (*player_waiting)(void);

static bool keep_going(void)
{
    uint32_t keys = presses_now() & ~KEY_LID, fresh = keys & ~wait.held;
    wait.held &= keys;
    if (wait.seeking)
    {
        wait.slow = wait.brief && !fresh && cpuGetTiming() - wait.start >= BUS_CLOCK / 2;
        return !fresh && !wait.slow;
    }
    return !(fresh & KEY_B) || cpuGetTiming() - wait.start < BUS_CLOCK / 2;
}

static void wait_begin(bool seeking)
{
    wait.held = presses_now();
    wait.start = cpuGetTiming();
    wait.seeking = wait.brief = seeking;
    wait.slow = false;
    decoder_poll = keep_going;
}

static uint64_t seek_song(decoder_t *d, uint64_t frame)
{
    wait_begin(true);
    uint64_t reached = decoder_seek(d, frame);
    if (wait.slow)
    {
        // Say so once, then go on from there. Out here the stack has room to draw.
        if (player_waiting) player_waiting();
        wait.brief = false;
        reached = decoder_seek(d, frame);
    }
    decoder_poll = NULL;
    return reached;
}

static decoder_t *prepare_at(const music_queue_t *q, int index, uint32_t ms, const mp3_point_t *hint)
{
    music_queue_path(q, index, decoder_path);
    wait_begin(false);
    decoder_t *next = decoder_open(decoder_path, &ready.raw, error_buf, sizeof(error_buf));
    decoder_poll = NULL;
    if (!next)
    {
        last_error = error_buf;
        return NULL;
    }
    if (!resampler_find(ready.raw.rate))
    {
        snprintf(error_buf, sizeof(error_buf), "Unsupported rate %d Hz", ready.raw.rate);
        last_error = error_buf;
        decoder_close(next);
        return NULL;
    }
    ready.initial = 0;
    if (!clip_info(q, index, &ready))
    {
        last_error = "Invalid CUE position";
        decoder_close(next);
        return NULL;
    }
    next->exact_seek = ready.origin || ready.limit;
    // Validate the actual starting position *before* releasing the old
    // queue or flushing its FIFO. A stale hint can never select another file.
    uint64_t f = music_seek_frame(ms, ready.info.rate);
    uint64_t len = ready.info.total_frames;
    if (len && f >= len) f = 0;
    bool matched = false;
    if (hint && hint->sample >= ready.origin && hint->sample < ready.raw.total_frames)
    {
        uint64_t relative = hint->sample - ready.origin;
        if ((!len || relative < len) && relative * 1000 / ready.info.rate == ms &&
            mp3_restore(next, hint))
        {
            matched = true;
            f = relative;
        }
    }
    if (!matched && (ready.origin || f))
    {
        uint64_t reached = seek_song(next, ready.origin + f);
        if (reached < ready.origin || (next->exact_seek && reached != ready.origin + f))
        {
            last_error = "Invalid seek position";
            decoder_close(next);
            return NULL;
        }
        f = reached - ready.origin;
    }
    ready.initial = f;
    if (next->io_failed || !decoder_prime(next, ready.info.channels))
    {
        last_error = "No playable frames";
        decoder_close(next);
        return NULL;
    }
    return next;
}

static decoder_t *prepare_decoder(const music_queue_t *q, int index)
{
    return prepare_at(q, index, 0, NULL);
}

static bool open_decoder(int index)
{
    close_decoder();
    dec = prepare_decoder(&queue, index);
    if (!dec) return false;
    use_ready();
    dec_index = index;
    return true;
}

// Adjacent INDEX 01 entries sharing a file do not restart the codec,
// discard its reservoir or reread a frame. Non-contiguous repeats seek.
static bool continue_source(int index)
{
    if (!dec || dec->io_failed) return false;
    music_queue_path(&queue, index, decoder_path);
    if (strcmp(active_path, decoder_path)) return false;
    ready.raw = raw_info;
    if (!clip_info(&queue, index, &ready)) return false;
    dec->exact_seek = true;
    if (src_origin + src_cursor != ready.origin || dec->approximate)
        if (decoder_seek(dec, ready.origin) != ready.origin || dec->io_failed) return false;
    use_ready();
    dec_index = index;
    return true;
}

// Up to max output frames into outbuf, through the EQ and the sound mode
// when they are active.
static int pull_out(int max)
{
    if (gain_delay && max > gain_delay) max = gain_delay;
    eq_run = eq_active(&eq);
    bool toned = tone_active(&tone);
    int n;
    if (!eq_run && !toned && !rs.gain_remaining && rs.headroom <= 32768)
        n = resampler_pull(&rs, outbuf, max);
    else
    {
        n = 0;
        while (n < max)
        {
            int m = resampler_pull_q29(&rs, eq_buf, max - n < EQ_CHUNK ? max - n : EQ_CHUNK);
            if (m <= 0)
                break;
            if (eq_run)
                eq_process(&eq, eq_buf, m, rs.channels);
            if (toned)
                tone_process(&tone, eq_buf, m, rs.channels);
            resampler_quantize(&rs, eq_buf, outbuf + 2 * n, m);
            n += m;
        }
    }
    if (gain_delay && !(gain_delay -= n))
        resampler_set_gain(&rs, deferred_gain);

    // Only incompatible formats restart the FIR. Fade the remaining samples
    // to zero and start the new signal gently, without inserting silence.
    if (fade_in || fade_out)
    {
        for (int i = 0; i < n && (fade_in || fade_out); i++)
        {
            int gain = 32768;
            if (fade_in) gain = (96 - fade_in--) * 32768 / 96;
            if (fade_out) gain = gain * --fade_out / fade_out_len;
            for (int c = 0; c < 2; c++)
                outbuf[2*i+c] = (int16_t)((int32_t)outbuf[2*i+c] * gain >> 15);
        }
    }
    return n;
}

// Writes whatever the resampler can produce into the FIFO.
static void drain_resampler(void)
{
    while (1)
    {
        uint32_t space = audio_fifo_space();
        int max = space < OUT_CHUNK ? (int)space : OUT_CHUNK;
        if (max <= 0)
            return;
        int m = pull_out(max);
        if (m <= 0)
            return;
        audio_fifo_write(outbuf, m);
    }
}

// Pushes the filter tail (the last taps/2 input frames) through.
static void flush_resampler_tail(void)
{
    if (!rs_ready)
        return;
    // taps/2, not a whole filter: one centre per actual input time.
    fade_out = fade_out_len = resampler_pending(&rs);
    int tail = rs.taps / 2;
    while (tail > 0)
    {
        int space = resampler_input_space(&rs);
        int n = tail < space ? tail : space;
        resampler_push_silence(&rs, n);
        tail -= n;
        drain_resampler();
    }
    clip_base += rs.clipped;
    rs_ready = false;
}

static int32_t effective_gain(void)
{
    int32_t rg = replaygain_q15(&dec_info.tags.rg, replay_mode);
    return (int32_t)(((int64_t)headroom * rg + 16384) >> 15);
}

static bool setup_resampler(void)
{
    if (rs_ready && rs.table->rate == dec_info.rate && rs.channels == dec_info.channels &&
        rs.s16 == (dec_info.bits <= 16))
    {
        deferred_gain = effective_gain();
        gain_delay = resampler_pending(&rs);
        if (!gain_delay) resampler_set_gain(&rs, deferred_gain);
        return true;   // Same format: keep the filter state (gapless join)
    }
    bool changing = rs_ready;
    flush_resampler_tail();
    fade_in = changing ? 96 : 0;
    fade_out = gain_delay = 0;
    if (changing)
    {
        eq_reset(&eq);
        tone_reset(&tone);
    }
    if (!resampler_init(&rs, dec_info.rate, dec_info.channels, dec_info.bits, effective_gain()))
        return false;
    rs_ready = true;
    return true;
}

static uint32_t shuffle_seed(void)
{
    return shuffle ? (uint32_t)rand() | 1u : 0;
}

static int next_index(int from, bool automatic)
{
    return music_next(queue.slots, queue.count, from, repeat, automatic);
}

// Try at most one new file per pump. The main loop controls its time
// budget even for a long list of unplugged or damaged tracks.
static bool advance_one(void)
{
    if (scan_left > 0)
    {
        int idx = next_index(scan_from, true);
        if (idx >= 0 && (continue_source(idx) || open_decoder(idx)) && setup_resampler())
        {
            scan_left = 0;
            segment_add(dec_index, &dec_info, 0);
            return true;
        }
        if (idx >= 0 && --scan_left > 0 && repeat != REPEAT_ONE)
        {
            scan_from = idx;
            return true;
        }
    }
    scan_left = 0;
    close_decoder();
    flush_resampler_tail();
    draining = true;
    audio_set_eos(true);
    return false;
}

// ---------------------------------------------------------------------------

void player_init(void)
{
    srand((unsigned)time(NULL));
    state = PS_STOPPED;
    eq_init(&eq);
    tone_init(&tone);
}

// Restarts output at queue[index], source frame 'seek_frame'.
static void start_stream(int index, uint64_t seek_frame, bool paused,
                         decoder_t *prepared)
{
    bool reuse = !prepared && dec != NULL && dec_index == index && !dec->io_failed;
    if (!reuse && !prepared)
    {
        prepared = prepare_decoder(&queue, index);
        if (!prepared) return;
        use_ready();
    }
    scan_left = 0;
    audio_flush();
    if (!reuse)
        close_decoder();
    // Drop the old filter state; its tail belongs to audio we just discarded.
    if (rs_ready)
    {
        clip_base += rs.clipped;
        rs_ready = false;
    }
    segments_clear();
    reset_interval();
    empty_tracks = 0;
    draining = false;
    last_error = NULL;
    audio_set_eos(false);
    // New stream from silence: the filter histories too.
    eq_reset(&eq);
    tone_reset(&tone);

    if (prepared)
    {
        dec = prepared;
        dec_index = index;
    }
    if (!setup_resampler())
    {
        close_decoder();
        state = PS_STOPPED;
        return;
    }
    if (dec_index != index)
        seek_frame = 0;
    if (loop.phase && loop.track != dec_index) loop.phase = 0;
    if (loop.phase == 2 && (seek_frame < loop.a || seek_frame >= loop.b)) loop.phase = 0;
    dec->exact_seek = src_origin || src_limit || loop.phase;
    if (reuse || (seek_frame && (!prepared || ready.initial != seek_frame)))
    {
        uint64_t actual = seek_song(dec, src_origin + seek_frame);
        if (actual < src_origin || dec->io_failed)
        {
            close_decoder();
            last_error = "Seek failed";
            state = PS_STOPPED;
            return;
        }
        seek_frame = actual - src_origin;
    }
    src_cursor = seek_frame;
    segment_add(dec_index, &dec_info, seek_frame);

    // Output stays stopped (FIFO -> DSP pushing is off since the flush)
    // until a little audio is buffered, so playback starts cleanly.
    state = paused ? PS_PAUSED : PS_PLAYING;
    for (int i = 0; i < 2000 && dec; i++)
    {
        if (audio_fifo_level() >= (low_latency ? LOW_FIFO + decoder_margin() : PREBUFFER + decoder_margin()))
            break;
        if (!player_pump())
            break;
    }
    if (!paused)
        audio_play();
}

static void start_at(int index, uint64_t frame, bool paused)
{
    start_stream(index, frame, paused, NULL);
}

static bool open_queue_at(music_queue_t *candidate, int start, uint32_t resume_ms,
                          bool paused, bool ordered, const mp3_point_t *point);

static bool open_folder_at(const browser_t *b, int selected, uint32_t resume_ms, bool paused,
                           const mp3_point_t *point)
{
    music_queue_t candidate = {0};
    int start = music_queue_replace(&candidate, b, selected, shuffle_seed());
    if (start < 0)
    {
        last_error = "Queue: memory or path limit";
        return false;
    }
    bool ok = open_queue_at(&candidate, start, resume_ms, paused, true, point);
    if (ok) custom_queue = false;
    free(candidate.slots);
    return ok;
}

static bool open_queue_at(music_queue_t *candidate, int start, uint32_t resume_ms,
                          bool paused, bool ordered, const mp3_point_t *point)
{
    if (!candidate || start < 0 || start >= candidate->count) return false;
    // Opening a bad file or invalid CUE must not flush the existing stream.
    decoder_t *prepared = prepare_at(candidate, start, resume_ms, point);
    if (!prepared) return false;
    if (!ordered) mq_order(candidate->slots, candidate->count, start, shuffle_seed());
    free(queue.slots);
    queue = *candidate;
    *candidate = (music_queue_t){0};
    queue_revision++;
    custom_queue = true;
    audible_index = -1;
    loop.phase = 0;
    use_ready();
    start_stream(start, ready.initial, paused, prepared);
    return state != PS_STOPPED;
}

static void feed_audio(void);

// The folder as a list, with the songs inside the selected file in its place
static bool open_songs(const browser_t *b, int selected, unsigned songs, uint32_t resume_ms, bool paused)
{
    static char path[512];
    song_list_t list = {0};
    music_queue_t candidate = {0};
    int start = 0;
    for (int i = 0; i < b->count && !list.failed; i++)
    {
        if (!(i & 63)) feed_audio();
        if (b->entries[i].dir || !format_find(b->entries[i].name)) continue;
        const char *file = browser_path(b, i);
        if (i == selected) start = list.count;
        for (unsigned k = 1; k <= (i == selected ? songs : 1); k++)
        {
            int n = snprintf(path, sizeof(path), i == selected ? "%s*%u" : "%s", file, k);
            if (n < (int)sizeof(path)) song_add(&list, &(song_t){.path = path});
        }
    }
    bool ok = song_finish(&list, &candidate) && open_queue_at(&candidate, start, resume_ms, paused, false, NULL);
    song_free(&list);
    free(candidate.slots);
    return ok;
}

bool player_open_folder(const browser_t *b, int selected, uint32_t resume_ms, bool paused)
{
    if (selected >= 0 && selected < b->count && !b->entries[selected].dir)
    {
        unsigned songs = decoder_songs(browser_path(b, selected));
        if (songs > 1 && open_songs(b, selected, songs, resume_ms, paused)) return true;
    }
    return open_folder_at(b, selected, resume_ms, paused, NULL);
}

bool player_open_queue(music_queue_t *q, int start, uint32_t ms, bool paused, bool ordered)
{
    return open_queue_at(q, start, ms, paused, ordered, NULL);
}

bool player_resume_folder(const browser_t *b, int selected, uint32_t ms, const mp3_point_t *point)
{
    return open_folder_at(b, selected, ms, true, point);
}

bool player_resume_queue(music_queue_t *q, int start, uint32_t ms, const mp3_point_t *point)
{
    return open_queue_at(q, start, ms, true, true, point);
}

void player_capture(const now_playing_t *np, mp3_point_t *point)
{
    *point = (mp3_point_t){0};
    if (np->valid && dec && dec_index == np->index && dec->approximate == np->approximate)
        mp3_capture(dec, np->source_frame, point);
}

int player_index_status(void)
{
    if (borrowed || !dec || state == PS_STOPPED) return SEEK_SCAN_UNAVAILABLE;
    segment_t *s = segment_current(audio_frames_played());
    return s && s->index == dec_index ? mp3_index_status(dec) : SEEK_SCAN_UNAVAILABLE;
}

bool player_index_begin(void)
{
    return player_index_status() == SEEK_SCAN_IDLE && mp3_index_begin(dec);
}

int player_index_step(void)
{
    int status = player_index_status();
    if (status < 0 || status == SEEK_SCAN_DONE || !player_background_ready()) return status;
    return mp3_index_step(dec);
}

void player_index_cancel(void)
{
    mp3_index_cancel(dec);
}

static void feed_audio(void)
{
    if (state == PS_PLAYING && audio_fifo_level() < 48000)
        for (int i = 0; i < 8 && player_pump(); i++) {}
}

bool player_loading(void) { return pending_left > 0; }

bool player_take_load_failure(void)
{
    bool failed = load_failed;
    load_failed = false;
    return failed;
}

void player_cancel_load(void)
{
    load_failed = false;
    free(opening.slots);
    opening = (music_queue_t){0};
    pending_left = 0;
}

static bool try_pending(void)
{
    if (pending_revision != queue_revision)
    {
        player_cancel_load();
        return false;
    }
    if (opening.count)
    {
        if (player_open_queue(&opening, pending_index++, 0, false, false))
        {
            pending_left = 0;
            return true;
        }
    }
    else
    {
        int idx = queue.slots[pending_index].order;
        decoder_t *prepared = prepare_decoder(&queue, idx);
        if (prepared)
        {
            pending_left = 0;
            use_ready();
            start_stream(idx, 0, pending_paused, prepared);
            return true;
        }
        pending_index = (pending_index + pending_direction + queue.count) % queue.count;
    }
    if (--pending_left == 0)
    {
        player_cancel_load();
        load_failed = true;
    }
    return false;
}

static void jump(int index, int direction, bool paused)
{
    player_cancel_load();
    if (dec && dec_index == index && !dec->io_failed)
    {
        start_at(index, 0, paused);
        return;
    }
    pending_index = queue.slots[index].pos;
    pending_left = direction ? queue.count : 1;
    pending_direction = direction;
    pending_revision = queue_revision;
    pending_paused = paused;
    try_pending();
}

bool player_load_list(const char *path)
{
    player_cancel_load();
    if (!playlist_load(path, &opening, feed_audio))
    {
        last_error = "Empty or invalid playlist";
        return false;
    }
    pending_index = 0;
    pending_left = opening.count;
    pending_revision = queue_revision;
    return try_pending() || player_loading();
}

uint32_t player_queue_revision(void) { return queue_revision; }
bool player_custom_queue(void) { return custom_queue || shuffle; }
const music_queue_t *player_queue_snapshot(void) { return &queue; }

uint32_t player_queue_bytes(void)
{
    return queue.bytes;
}

// If decoding has already advanced into a different segment, discard that
// future audio after a queue edit. Most edits need no decoder restart.
static void refresh_future(void)
{
    segment_t *s;
    uint64_t frame;
    if (state != PS_STOPPED && current(&s, &frame) && (seg_count > 1 || draining || scan_left))
        start_at(s->index, frame, state == PS_PAUSED);
}

void player_set_shuffle(bool on)
{
    if (on == shuffle)
        return;
    shuffle = on;
    if (queue.count == 0)
        return;
    segment_t *s;
    uint64_t f;
    mq_order(queue.slots, queue.count, current(&s, &f) ? s->index : 0, shuffle_seed());
    queue_revision++;
    refresh_future();
}

bool player_get_shuffle(void)
{
    return shuffle;
}

int player_queue_len(void)
{
    return queue.count;
}

const char *player_queue_name(int pos)
{
    if (pos < 0 || pos >= queue.count)
        return "";
    int i = queue.slots[pos].order;
    if (queue.clips && queue.clips[i].title) return queue.text + queue.clips[i].title;
    return format_label(queue.text + queue.slots[i].offset);
}

int player_queue_pos(void)
{
    segment_t *s;
    uint64_t f;
    return queue.count && current(&s, &f) ? queue.slots[s->index].pos : -1;
}

void player_play_queue(int pos)
{
    if (pos < 0 || pos >= queue.count)
        return;
    jump(queue.slots[pos].order, 0, false);
}

bool player_queue_song(int pos, song_t *song, char path[512])
{
    if (pos < 0 || pos >= queue.count) return false;
    song_at(&queue, queue.slots[pos].order, song, path);
    return true;
}

int player_mark_loop(void)
{
    segment_t *s;
    uint64_t f;
    if (!current(&s, &f) || state == PS_STOPPED) return -1;
    int phase = music_mark(&loop, s->index, f, s->info.rate, s->info.total_frames);
    if (phase == 2) start_at(s->index, loop.a, state == PS_PAUSED);
    if (phase == 0) refresh_future();
    return phase;
}

void player_clear_loop(void)
{
    if (!loop.phase) return;
    loop.phase = 0;
    refresh_future();
}

bool player_move(int from, int to)
{
    if (!music_move(queue.slots, queue.count, from, to)) return false;
    if (from == to) return true;
    if (!shuffle)
    {
        // Commit the user's order as the new unshuffled order. Map each
        // pending segment to its new index before shifting its descriptor.
        for (int i = 0; i < seg_count; i++)
        {
            segment_t *s = &segs[(seg_head + i) % MAX_SEGMENTS];
            s->index = queue.slots[s->index].pos;
        }
        if (dec) dec_index = queue.slots[dec_index].pos;
        if (loop.phase) loop.track = queue.slots[loop.track].pos;
        audible_index = -1;
        int start = from < to ? from : to;
        int count = abs(from - to);
        int source = start + (from < to);
        int dest = start + (from > to);
        music_slot_t slot = queue.slots[from];
        memmove(queue.slots + dest, queue.slots + source, count * sizeof(slot));
        queue.slots[to] = slot;
        if (queue.clips)
        {
            music_clip_t *clips = queue.clips;
            music_clip_t clip = clips[from];
            memmove(clips + dest, clips + source, count * sizeof(clip));
            clips[to] = clip;
        }
        for (int i = start; i <= start + count; i++) queue.slots[i].order = queue.slots[i].pos = i;
    }
    custom_queue = true;
    queue_revision++;
    refresh_future();
    return true;
}

static void clear_queue(void)
{
    audio_flush();
    close_decoder();
    audio_set_eos(false);
    segments_clear();
    if (rs_ready) clip_base += rs.clipped;
    rs_ready = draining = false;
    scan_left = 0;
    state = PS_STOPPED;
    last_error = NULL;
    dec_index = audible_index = -1;
    loop.phase = 0;
    free(queue.slots);
    queue = (music_queue_t){0};
    custom_queue = false;
    queue_revision++;
}

// Append/remove using a new compact allocation. The current stream and
// selection remain valid even when the card is full or an allocation fails.
static bool edit_queue(const song_t *addition, int remove, bool next)
{
    if (!addition && (remove < 0 || remove >= queue.count)) return false;
    if (!addition && queue.count == 1)
    {
        clear_queue();
        return true;
    }
    music_queue_t candidate = {0};
    int current_pos = player_queue_pos();
    int insert = next && current_pos >= 0 ? current_pos + 1 : queue.count;
    if (!playlist_edit(&queue, &candidate, addition, addition ? insert : remove, shuffle, feed_audio))
        return false;
    current_pos = player_queue_pos();
    if (current_pos < 0 || current_pos == remove)
    {
        int at = current_pos >= 0 && current_pos < candidate.count ? current_pos : 0;
        bool ok = player_open_queue(&candidate, candidate.slots[at].order, 0, state == PS_PAUSED, true);
        free(candidate.slots);
        return ok;
    }
    // Remap the current audible position into the new canonical order.
    segment_t *s;
    uint64_t f;
    if (!current(&s, &f)) { free(candidate.slots); return false; }
    int pos = current_pos - (remove >= 0 && remove < current_pos) + (addition && insert <= current_pos);
    int index = candidate.slots[pos].order;
    bool restart = (seg_count > 1 || draining || scan_left) && state != PS_STOPPED;
    decoder_t *prepared = restart ? prepare_decoder(&candidate, index) : NULL;
    if (restart && !prepared) { free(candidate.slots); return false; }
    free(queue.slots);
    queue = candidate;
    queue_revision++;
    custom_queue = true;
    audible_index = -1;
    if (loop.phase) loop.track = index;
    if (restart)
    {
        use_ready();
        start_stream(index, f, state == PS_PAUSED, prepared);
    }
    else
    {
        s->index = index;
        if (dec) dec_index = index;
    }
    return true;
}

bool player_add_song(const song_t *song, bool next) { return song && edit_queue(song, -1, next); }
bool player_remove(int pos) { return edit_queue(NULL, pos, false); }

// What the channels of a synthesizer played, by output position: the decoder is
// up to a second ahead of the sound.
enum { METERS = 32 };
static TWL_BSS struct { uint64_t at; uint8_t count, level[DECODER_LEVELS]; } meters[METERS];
static unsigned meter_next;

static void note_levels(void)
{
    if (!dec->ops->levels && !meters[(meter_next - 1) % METERS].count) return;
    uint64_t at = audio_frames_written();
    if (meter_next)
    {
        uint64_t last = meters[(meter_next - 1) % METERS].at;
        // The buffer was emptied: what was noted has not been heard.
        if (at < last) meter_next = 0;
        // Far enough apart that the table covers a full buffer
        else if (at - last < PCM_FIFO_FRAMES / (METERS - 2)) return;
    }
    unsigned i = meter_next++ % METERS;
    meters[i].at = at;
    meters[i].count = dec->ops->levels ? dec->ops->levels(dec, meters[i].level) : 0;
}

unsigned player_channels(uint8_t level[DECODER_LEVELS])
{
    if (borrowed || state != PS_PLAYING) return 0;
    uint64_t now = audio_frames_played();
    for (unsigned k = 1; k <= METERS && k <= meter_next; k++)
    {
        unsigned i = (meter_next - k) % METERS;
        if (meters[i].at > now) continue;
        memcpy(level, meters[i].level, meters[i].count);
        return meters[i].count;
    }
    return 0;
}

bool player_pump(void)
{
    if (borrowed || state == PS_STOPPED) return false;
    if (scan_left) return advance_one();
    if (dec == NULL) return false;
    if (seg_count == MAX_SEGMENTS)
    {
        segment_current(audio_frames_played());
        if (seg_count == MAX_SEGMENTS)
            return false;
    }
    if (audio_fifo_space() < OUT_CHUNK)
        return false;
    if (low_latency && audio_fifo_level() >= LOW_FIFO + decoder_margin())
        return false;

    uint32_t t0 = cpuGetTiming();
    PROF_START();
    int m = pull_out(OUT_CHUNK);
    PROF_MARK(PROF_SRC_PULL);
    if (m > 0)
        audio_fifo_write(outbuf, m);
    PROF_MARK(PROF_FIFO);
    uint32_t t1 = cpuGetTiming();
    time_src += t1 - t0;
    if (m > 0)
        return true;

    int space = resampler_input_space(&rs);
    if (space <= 0) return false;
    int want = music_limit(&loop, dec_index, src_cursor, src_limit, space < 4096 ? space : 4096);
    // 16-bit sources (all MP3, most FLAC) stay s16 from the decoder to the
    // filter: no widening to Q31 and packing back.
    bool s16 = rs.s16 && decoder_has_read16(dec);
    int n = !want ? 0 : s16 ? decoder_read16(dec, (int16_t *)inbuf, want) : decoder_read(dec, inbuf, want);
    PROF_MARK(PROF_DECODE);
    uint32_t t2 = cpuGetTiming();
    time_dec += t2 - t1;
    if (n > 0)
    {
        note_levels();
        src_cursor += n;
        decoded_any = true;
        empty_tracks = 0;
        if (s16)
            resampler_push16(&rs, (const int16_t *)inbuf, n);
        else
            resampler_push(&rs, inbuf, n);
        PROF_MARK(PROF_SRC_PUSH);
        time_src += cpuGetTiming() - t2;
        return true;
    }

    // End of this track: continue with the next one without a gap.
    if (n < 0)
    {
        snprintf(error_buf, sizeof(error_buf), "Decode error, skipped");
        last_error = error_buf;
    }
    int from = dec_index;
    if (n < 0) close_decoder();
    if (loop.phase == 2 && loop.track == from)
    {
        if (dec && decoded_any && src_cursor >= loop.b)
        {
            dec->exact_seek = true;
            if (decoder_seek(dec, src_origin + loop.a) == src_origin + loop.a && !dec->io_failed)
            {
                src_cursor = loop.a;
                segment_add(from, &dec_info, loop.a);
                return true;
            }
        }
        loop.phase = 0;
        last_error = "Loop seek failed";
    }
    // A readable header with no decodable frames must not spin under repeat.
    bool exhausted = !decoded_any && (++empty_tracks >= queue.count || repeat == REPEAT_ONE);
    scan_left = exhausted ? 0 : queue.count;
    scan_from = from;
    return advance_one();
}

void player_tick(void)
{
    if (borrowed) return;
    // Very short looping CUE tracks can fill the segment table without
    // reaching the low-water mark. Manual selection must still progress.
    if (pending_left && (state != PS_PLAYING || draining || seg_count == MAX_SEGMENTS || !player_audio_low()))
        try_pending();
    if (draining && state == PS_PLAYING &&
        audio_frames_played() >= audio_frames_written())
    {
        state = PS_STOPPED;
        draining = false;
    }
}

static bool current(segment_t **out, uint64_t *src_frame)
{
    uint64_t played = borrowed ? frozen_clock : audio_frames_played();
    segment_t *s = segment_current(played);
    if (s == NULL)
        return false;
    uint64_t out_frames = played > s->out_start ? played - s->out_start : 0;
    // The active resampler may already be processing a different format.
    uint64_t src = s->src_offset + music_elapsed(out_frames, s->clock->L, s->clock->M, s->carry);
    *out = s;
    *src_frame = src;
    return true;
}

bool player_borrow_output(void)
{
    if (borrowed) return false;
    player_index_cancel();
    frozen_clock = audio_frames_played();
    before_movie = state;
    uint64_t end = audio_frames_written();
    if (!audio_flush()) return false;
    music_buffer = state == PS_STOPPED ? NULL : audio_retain(end);
    borrowed = true;
    if (state == PS_PLAYING) state = PS_PAUSED;
    audio_set_eos(false);
    return true;
}

void player_return_output(void)
{
    if (!borrowed) return;
    uint64_t advance;
    bool ready = audio_flush() && audio_requeue(music_buffer, &advance);
    free(music_buffer);
    music_buffer = NULL;
    if (ready)
    {
        // player_pump() left the decoder, resampler, EQ and pending track
        // changes untouched. Shift every prefetched boundary past the movie.
        for (int i = 0; i < seg_count; ++i)
            segs[(seg_head + i) % MAX_SEGMENTS].out_start += advance;
        borrowed = false;
        state = before_movie;
        audio_set_eos(draining);
        reset_interval();
        if (state == PS_PLAYING) audio_play();
        return;
    }
    // Low memory, no queued music, or an experimental output backend.
    audio_set_eos(false);
    segment_t *s;
    uint64_t sample;
    bool restore = current(&s, &sample) && before_movie != PS_STOPPED;
    borrowed = false;
    if (restore)
    {
        state = PS_STOPPED;
        start_at(s->index, sample, before_movie != PS_PLAYING);
    }
}

void player_toggle_pause(void)
{
    if (state == PS_PLAYING)
    {
        audio_pause();
        state = PS_PAUSED;
    }
    else if (state == PS_PAUSED)
    {
        audio_play();
        state = PS_PLAYING;
    }
    else if (queue.count > 0)
    {
        segment_t *s;
        uint64_t f;
        int idx = current(&s, &f) ? s->index : 0;
        start_at(idx, 0, false);
    }
}

void player_next(void)
{
    segment_t *s;
    uint64_t f;
    if (queue.count == 0 || !current(&s, &f))
        return;
    int idx = next_index(s->index, false);
    if (idx >= 0) jump(idx, 1, state == PS_PAUSED);
}

void player_prev(void)
{
    segment_t *s;
    uint64_t f;
    if (queue.count == 0 || !current(&s, &f))
        return;
    int idx = s->index;
    // Past 3 seconds, "previous" restarts the current track.
    if (f < (uint64_t)s->info.rate * 3)
    {
        int pos = queue.slots[idx].pos;
        idx = pos > 0 ? queue.slots[pos - 1].order : (repeat == REPEAT_ALL ? queue.slots[queue.count - 1].order : queue.slots[0].order);
    }
    jump(idx, -1, state == PS_PAUSED);
}

void player_seek_ms(uint32_t ms)
{
    segment_t *s;
    uint64_t f;
    if (queue.count == 0 || !current(&s, &f))
        return;
    uint64_t target = music_seek_frame(ms, s->info.rate);
    if (s->info.total_frames && target >= s->info.total_frames)
        target = s->info.total_frames - 1;
    start_at(s->index, target, state == PS_PAUSED);
}

void player_seek_relative(int seconds)
{
    segment_t *s;
    uint64_t f;
    if (queue.count == 0 || !current(&s, &f))
        return;
    int64_t next = (int64_t)f + (int64_t)seconds * s->info.rate;
    uint64_t target = next > 0 ? (uint64_t)next : 0;
    if (s->info.total_frames && target >= s->info.total_frames)
        target = s->info.total_frames - 1;
    start_at(s->index, target, state == PS_PAUSED);
}

void player_set_repeat(repeat_t r)
{
    if (r == repeat || (unsigned)r >= REPEAT_COUNT) return;
    repeat = r;
    refresh_future();
}

repeat_t player_get_repeat(void)
{
    return repeat;
}

void player_set_headroom(int32_t q15)
{
    if (q15 <= 0 || q15 > 32768) return;
    headroom = q15;
    if (rs_ready)
    {
        if (gain_delay) deferred_gain = effective_gain();
        else resampler_set_gain(&rs, effective_gain());
    }
}

void player_set_replaygain(unsigned mode)
{
    replay_mode = mode <= RG_ALBUM ? mode : RG_OFF;
    if (rs_ready)
    {
        if (gain_delay) deferred_gain = effective_gain();
        else resampler_set_gain(&rs, effective_gain());
    }
}

unsigned player_get_replaygain(void)
{
    return replay_mode;
}

int32_t player_get_headroom(void)
{
    return headroom;
}

void player_set_eq(const int8_t *gain_db, bool on)
{
    static const int8_t flat[EQ_BANDS];
    // Off = every band to 0 dB: the filters settle out smoothly, then the
    // output goes back to the plain path.
    eq_set(&eq, on ? gain_db : flat);
}

void player_set_tone(unsigned mode)
{
    tone_set(&tone, mode);
}

bool player_eq_running(void)
{
    return eq_run || eq_active(&eq);
}

void player_set_low_latency(bool on)
{
    low_latency = on;
}

bool player_audio_low(void)
{
#ifdef MUSIC_USB
    if (pico_usb_speaker()) return !pico_usb_relaxed();      // the PC's sound has a much shorter queue
#endif
    // The EQ target itself is below the normal low-water mark.
    return !draining && audio_fifo_level() < (low_latency ? LOW_FIFO / 2 : 16384) + decoder_margin();
}

bool player_background_ready(void)
{
    return state != PS_PLAYING || (!draining && !low_latency && audio_fifo_level() >= PREBUFFER + decoder_margin());
}

bool player_playing(void)
{
    return state == PS_PLAYING;
}

bool player_set_backend(int backend)
{
    if (backend == audio_get_backend() || !audio_backend_available(backend))
        return false;
    segment_t *s;
    uint64_t f;
    bool resume = state != PS_STOPPED && current(&s, &f);
    int idx = resume ? s->index : 0;
    // The switch drops the buffers even when it fails (and falls back).
    bool ok = audio_set_backend(backend);
    if (resume)
        start_at(idx, f, state == PS_PAUSED);
    return ok;
}

#ifdef MUSIC_USB
// The storage behind the audible track changed (cartridge file <-> a copy
// in memory), or the SPU channels have to start again for the USB mirror.
// Open the track afresh where it was: never reuse the old handle.
bool player_reopen(bool restart_output)
{
    segment_t *s;
    uint64_t f;
    bool resume = state != PS_STOPPED && current(&s, &f);
    int idx = resume ? s->index : 0;
    bool paused = state == PS_PAUSED;
    bool ok = !restart_output || audio_restart();
    if (!resume)
        return ok;
    audio_flush();
    close_decoder();
    dec_index = -1;
    start_at(idx, f, paused);
    if (dec)
        return ok;
    segments_clear();
    state = PS_STOPPED;
    if (!last_error) last_error = "Cannot reopen track";
    return false;
}
#endif

void player_take_times(uint32_t *dec_ticks, uint32_t *src_ticks)
{
    *dec_ticks = time_dec;
    *src_ticks = time_src;
    time_dec = time_src = 0;
}

uint32_t player_clip_count(void)
{
    return clip_base + (rs_ready ? rs.clipped : 0);
}

void player_now(now_playing_t *np)
{
    memset(np, 0, sizeof(*np));
    np->state = state;
    np->error = last_error;
    np->count = queue.count;
    segment_t *s;
    uint64_t f;
    if (!current(&s, &f))
        return;
    np->valid = true;
    np->index = s->index;
    if (audible_index != s->index)
    {
        music_queue_path(&queue, s->index, audible_path);
        audible_index = s->index;
    }
    np->path = audible_path;
    np->info = s->info;
    np->approximate = s->approximate;
    if (np->info.total_frames && f > np->info.total_frames) f = np->info.total_frames;
    np->source_frame = s->origin + f;
    np->source_ms = (uint32_t)(np->source_frame * 1000 / s->info.rate);
    if (queue.clips)
    {
        np->first_cd = queue.clips[s->index].first;
        np->end_cd = queue.clips[s->index].end;
    }
    if (loop.phase && loop.track == s->index)
    {
        np->loop_phase = loop.phase;
        np->loop_a = (uint32_t)(loop.a * 1000 / s->info.rate);
        np->loop_b = (uint32_t)(loop.b * 1000 / s->info.rate);
    }
    np->pos_ms = (uint32_t)(f * 1000 / s->info.rate);
    np->len_ms = (uint32_t)(s->info.total_frames * 1000 / s->info.rate);
    if (np->len_ms && np->pos_ms > np->len_ms)
        np->pos_ms = np->len_ms;
    const src_table_t *t = s->clock;
    if (t)
    {
        np->src_L = t->L;
        np->src_M = t->M;
        np->src_taps = t->taps;
    }
}
