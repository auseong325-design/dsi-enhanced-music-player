// DS playback engine. See player.h.
//
// Data path: decoder (Q31 or s16 at the source rate) -> polyphase resampler
// to the 32728.5 Hz mixer rate -> SPU rings (audio.c). In "direct" mode the
// resampler is skipped and the SPU channels run at the nearest timer rate of
// the source (lower CPU, the SPU then decimates without filtering).
//
// Gapless: when a track ends the next one is opened and its samples follow
// in the same ring. A segment table maps ring positions back to tracks and
// source frames for the display and resume point.
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "audio.h"
#include "ntr_ipc.h"
#include "lang.h"
#include "player.h"
#include "resampler.h"
#include "settings.h"

#define CHUNK           1024        // output samples per step
#define PREFILL         8192        // start after 0.25 s is queued
#define REFILL          32768       // restart after an underrun with 1 s queued
#define HEADROOM        29205       // -1 dB before the filter (overshoot)
#define SEG_MAX         4
#define BEGIN_LIMIT     (3u * BUS_CLOCK)    // 3 s of failed opens before a start gives up
#define SPU_HZ          16756991u   // SPU timer clock (bus / 2)

typedef struct {
    uint32_t offset;
    uint16_t order, pos;
} slot_t;

typedef struct { uint32_t count, bytes, first; } plan_t;
_Static_assert(sizeof(slot_t) == 8, "Rust Slot");
_Static_assert(sizeof(plan_t) == 12, "Rust Plan");
_Static_assert(sizeof(entry_t) == 8 && sizeof(bool) == 1, "Rust Entry");

extern int32_t mq_build(const entry_t *, uint32_t, uint32_t, const char *, plan_t *, void *,
                        uint32_t, uint32_t);
extern void mq_order(slot_t *, uint32_t, uint32_t, uint32_t);
extern int music_next(const slot_t *, uint32_t, uint32_t, uint32_t, int);
extern uint64_t music_elapsed(uint64_t, uint32_t, uint32_t, uint32_t);
extern uint64_t music_seek_frame(uint32_t, uint32_t);

typedef struct {
    int index;
    uint64_t out_start;
    uint64_t src_offset;
    uint16_t L, M, carry;
    track_info_t info;
} segment_t;

// Queue (one allocation: slots, then the prefix and names).
static slot_t *slots;
static const char *qtext;
static int qcount;

// Decoder for the track being written into the ring.
static decoder_t *dec;
static track_info_t dec_info;
static int dec_index = -1;
static bool dec_eof;

// Next track, opened at the end of the current one.
static decoder_t *next_dec;
static track_info_t next_info;
static int next_index = -1;
static int scan_left, scan_from;

static resampler_t rs;
static bool rs_ready;
static bool direct;             // current output path
static int sound_mode;          // requested (SOUND_*)

static segment_t segs[SEG_MAX];
static int seg_head, seg_count;

static bool want_play, draining, switch_wait, refill_mode, loaded;
static uint16_t switch_timer;
static int repeat_mode;
static bool shuffle_on;
static uint32_t serial;
static int audible_index = -1;
static char audible_path[512];
static const char *message;
static uint32_t bad_seen;

static pl_stats_t stats;

static uint32_t span_t0;
static inline void span_begin(void) { span_t0 = cpuGetTiming(); }
static inline void span_end(int cat)
{
    uint32_t dt = cpuGetTiming() - span_t0;
    stats.ticks[cat] += dt;
    uint32_t us = (uint32_t)((uint64_t)dt * 1000000 / BUS_CLOCK);
    if (us > stats.max_us[cat]) stats.max_us[cat] = us;
}

static int16_t outbuf[2 * CHUNK] __attribute__((aligned(32)));
static int32_t inbuf[2 * CHUNK] __attribute__((aligned(32)));

static void queue_path(int index, char out[512])
{
    snprintf(out, 512, "%s%s", qtext, qtext + slots[index].offset);
}

void player_init(void)
{
    srand(cpuGetTiming() ^ 0x5EED);
}

// --- Segments -------------------------------------------------------------

static void segments_clear(void)
{
    seg_head = seg_count = 0;
}

static void segment_add(int index, const track_info_t *info, uint64_t src_offset)
{
    segment_t *s = &segs[(seg_head + seg_count) % SEG_MAX];
    s->index = index;
    s->info = *info;
    s->src_offset = src_offset;
    if (direct)
    {
        s->L = s->M = 1;
        s->carry = 0;
        s->out_start = audio_written();
    }
    else
    {
        s->L = rs.L;
        s->M = rs.M;
        s->out_start = audio_written() + resampler_boundary(&rs, &s->carry);
    }
    seg_count++;
}

static segment_t *segment_current(void)
{
    if (!seg_count)
        return NULL;
    uint64_t played = audio_played();
    while (seg_count > 1)
    {
        segment_t *next = &segs[(seg_head + 1) % SEG_MAX];
        if (next->out_start > played)
            break;
        seg_head = (seg_head + 1) % SEG_MAX;
        seg_count--;
    }
    segment_t *s = &segs[seg_head];
    if (s->index != audible_index)
    {
        audible_index = s->index;
        queue_path(s->index, audible_path);
        serial++;
    }
    return s;
}

static uint64_t segment_frame(const segment_t *s)
{
    uint64_t played = audio_played();
    uint64_t out = played > s->out_start ? played - s->out_start : 0;
    return s->src_offset + music_elapsed(out, s->L, s->M, s->carry);
}

// --- Decoders -------------------------------------------------------------

static decoder_t *open_track(int index, track_info_t *info)
{
    char path[512], err[64];
    queue_path(index, path);
    decoder_t *d = decoder_open(path, info, err, sizeof(err));
    if (d && (info->channels < 1 || info->channels > 2 || info->rate < 8000 ||
              info->rate > 192000 || !decoder_prime(d, info->channels)))
    {
        decoder_close(d);
        d = NULL;
    }
    if (!d)
    {
        stats.open_failures++;
        message = T(T_CANNOT_PLAY);
        return NULL;
    }
    // Tag title falls back to the file name in the UI.
    stats.tracks++;
    return d;
}

static void close_next(void)
{
    decoder_close(next_dec);
    next_dec = NULL;
    next_index = -1;
}

static void close_current(void)
{
    decoder_close(dec);
    dec = NULL;
    dec_index = -1;
    dec_eof = false;
}

static uint16_t direct_timer(int rate)
{
    uint32_t t = (SPU_HZ + (uint32_t)rate / 2) / (uint32_t)rate;
    return t < 128 ? 128 : t > 2048 ? 2048 : (uint16_t)t;
}

// Output path for a fresh start (ring flushed and stopped).
static void setup_output(void)
{
    direct = sound_mode == SOUND_DIRECT;
    rs_ready = false;
    if (!direct && resampler_init(&rs, dec_info.rate, dec_info.channels, dec_info.bits, HEADROOM))
    {
        rs_ready = true;
        audio_set_timer(NTR_TIMER_MIXER);
    }
    else
    {
        direct = true;
        audio_set_timer(direct_timer(dec_info.rate));
    }
}

static bool same_format(const track_info_t *a, const track_info_t *b)
{
    return a->rate == b->rate && a->channels == b->channels && (a->bits <= 16) == (b->bits <= 16);
}

// --- Start, seek ----------------------------------------------------------

static void reset_stream(void)
{
    audio_flush();
    audio_take_underrun();
    segments_clear();
    close_next();
    draining = switch_wait = refill_mode = false;
    scan_left = 0;
}

// Restarts output at queue[index], 'ms' into the track. Tries the following
// tracks (play order) when the file cannot be opened, for BEGIN_LIMIT at
// most: nothing else runs meanwhile, and a folder of unreadable files must
// not hold the console for minutes.
static bool begin(int index, uint32_t ms)
{
    reset_stream();
    uint32_t t0 = cpuGetTiming();
    for (int tries = qcount; tries > 0 && index >= 0; tries--)
    {
        // Reuse the open decoder only to seek within the same track.
        if (dec_index != index || !dec || ms == 0 || dec_eof)
        {
            close_current();
            dec = open_track(index, &dec_info);
        }
        if (dec)
        {
            dec_index = index;
            dec_eof = false;
            uint64_t frame = 0;
            if (ms)
            {
                frame = music_seek_frame(ms, dec_info.rate);
                if (dec_info.total_frames && frame >= dec_info.total_frames)
                    frame = dec_info.total_frames > 1 ? dec_info.total_frames - 1 : 0;
                frame = decoder_seek(dec, frame);
            }
            if (!dec->io_failed)
            {
                setup_output();
                segment_add(index, &dec_info, frame);
                loaded = true;
                segment_current();
                return true;
            }
            close_current();
        }
        index = music_next(slots, qcount, index, 1, 0);
        ms = 0;
        if (cpuGetTiming() - t0 > BEGIN_LIMIT)
            break;
    }
    loaded = false;
    want_play = false;
    return false;
}

static uint32_t seed(void)
{
    return shuffle_on ? ((uint32_t)rand() << 1 | 1u) ^ cpuGetTiming() : 0;
}

bool player_play(const char *cwd, const entry_t *entries, int count, int selected, uint32_t ms,
                 bool paused)
{
    if (selected>=0 && selected<count && !entries[selected].dir)
    {
        const char *ext=strrchr(entries[selected].name,'.');
        if (ext && !strcasecmp(ext,".dpg"))
        {
            entries+=selected;
            count=1;
            selected=0;
        }
    }
    plan_t plan;
    if (selected < 0 || selected >= count ||
        !mq_build(entries, count, selected, cwd, &plan, NULL, 0, 0))
        return false;
    slot_t *mem = calloc(1, plan.bytes);
    if (!mem && slots)
    {
        // No room for the old and the new queue together (two very large
        // folders): stop and drop the old one, then try again.
        reset_stream();
        close_current();
        free(slots);
        slots = NULL;
        qtext = NULL;
        qcount = 0;
        audible_index = -1;
        loaded = want_play = false;
        serial++;
        mem = calloc(1, plan.bytes);
    }
    if (!mem)
    {
        message = T(T_LOW_MEMORY);
        return false;
    }
    if (!mq_build(entries, count, selected, cwd, &plan, mem, plan.bytes, seed()))
    {
        free(mem);
        return false;
    }
    // Stop everything that refers to the old queue before freeing it.
    reset_stream();
    close_current();
    free(slots);
    slots = mem;
    qtext = (const char *)(mem + plan.count);
    qcount = (int)plan.count;
    audible_index = -1;
    want_play = !paused;
    if (!begin((int)plan.first, ms))
        return false;
    return true;
}

void player_seek(uint32_t ms)
{
    segment_t *s = segment_current();
    if (!loaded || !s)
        return;
    begin(s->index, ms);
}

// --- Transport ------------------------------------------------------------

void player_pause(void)
{
    if (!loaded)
        return;
    want_play = false;
    audio_stop();
}

void player_resume(void)
{
    if (!qcount)
        return;
    if (!loaded || draining)
    {
        // Finished queue: play the last audible track again.
        int index = audible_index >= 0 ? audible_index : 0;
        want_play = true;
        begin(index, 0);
        return;
    }
    want_play = true;
}

void player_toggle(void)
{
    if (want_play && loaded && !draining)
        player_pause();
    else
        player_resume();
}

static uint32_t now_ms(const segment_t *s)
{
    if (!s || !s->info.rate)
        return 0;
    return (uint32_t)(segment_frame(s) * 1000 / (uint32_t)s->info.rate);
}

void player_next(void)
{
    if (!qcount)
        return;
    segment_t *s = segment_current();
    int from = s ? s->index : 0;
    int index = music_next(slots, qcount, from, repeat_mode == 2 ? 1 : repeat_mode, 0);
    if (index < 0)
        return;
    if (!loaded) want_play = true;
    begin(index, 0);
}

void player_prev(void)
{
    if (!qcount)
        return;
    segment_t *s = segment_current();
    if (s && now_ms(s) > 3000)
    {
        begin(s->index, 0);
        return;
    }
    int from = s ? s->index : 0;
    int pos = slots[from].pos;
    int prev = pos > 0 ? pos - 1 : repeat_mode == 1 ? qcount - 1 : 0;
    begin(slots[prev].order, 0);
}

void player_set_shuffle(bool on)
{
    shuffle_on = on;
    if (qcount)
    {
        segment_t *s = segment_current();
        mq_order(slots, qcount, s ? s->index : 0, seed());
    }
}

void player_set_repeat(int mode)
{
    repeat_mode = mode < 0 || mode > 2 ? 0 : mode;
}

void player_set_sound(int mode)
{
    sound_mode = mode == SOUND_DIRECT ? SOUND_DIRECT : SOUND_RESAMPLE;
}

// --- Decode pump ----------------------------------------------------------

// Pushes the resampler's filter tail (taps/2 frames of silence) and pulls
// everything still pending. Needs ring space for the pending outputs.
static bool flush_tail(void)
{
    if (!rs_ready)
        return true;
    int pending = resampler_pending(&rs) + rs.taps;   // upper bound after the tail
    if (audio_space() < (uint32_t)pending + CHUNK)
        return false;
    int tail = rs.taps / 2;
    while (tail > 0)
    {
        int space = resampler_input_space(&rs);
        int n = tail < space ? tail : space;
        resampler_push_silence(&rs, n);
        tail -= n;
        int m;
        while ((m = resampler_pull(&rs, outbuf, CHUNK)) > 0)
            audio_write(outbuf, (uint32_t)m);
    }
    rs_ready = false;
    return true;
}

static void finish_queue(void)
{
    close_current();
    draining = true;
    // Let the last real sample play out before the dry-ring stop.
    audio_write_silence(AUDIO_UNDERRUN + 1024);
}

// The current decoder reached its end: open the next track (one attempt
// per call) and join it to the stream.
static bool advance(void)
{
    if (!next_dec)
    {
        if (scan_left <= 0)
        {
            scan_left = qcount;
            scan_from = dec_index;
        }
        int index = music_next(slots, qcount, scan_from, repeat_mode, 1);
        if (index < 0)
        {
            scan_left = 0;
            if (direct || flush_tail())
                finish_queue();
            return true;
        }
        next_dec = open_track(index, &next_info);
        if (!next_dec)
        {
            scan_from = index;
            if (--scan_left <= 0 || repeat_mode == 2)
            {
                scan_left = 0;
                if (direct || flush_tail())
                    finish_queue();
            }
            return true;
        }
        next_index = index;
        scan_left = 0;
    }

    if (direct)
    {
        uint16_t t = direct_timer(next_info.rate);
        if (t != audio_timer() || next_info.channels != dec_info.channels)
        {
            if (!switch_wait)
            {
                // Different SPU rate: play out what is queued, then restart.
                switch_wait = true;
                switch_timer = t;
                audio_write_silence(AUDIO_UNDERRUN + 1024);
            }
            return false;
        }
    }
    else if (!same_format(&dec_info, &next_info))
    {
        if (!flush_tail())
            return false;
        if (!resampler_init(&rs, next_info.rate, next_info.channels, next_info.bits, HEADROOM))
        {
            // Unsupported rate for the filter: finish the queue here.
            close_next();
            finish_queue();
            return true;
        }
        rs_ready = true;
    }
    close_current();
    dec = next_dec;
    dec_info = next_info;
    dec_index = next_index;
    next_dec = NULL;
    next_index = -1;
    segment_add(dec_index, &dec_info, 0);
    return true;
}

static void to_s16(const int32_t *in, int16_t *out, int n)
{
    for (int i = 0; i < n; i++)
    {
        int32_t v = in[i];
        int32_t r = v >= 0x7FFF8000 ? 0x7FFF : (v + 0x8000) >> 16;
        out[i] = (int16_t)r;
    }
}

static int read_direct(int want)
{
    int n;
    int16_t *s16 = (int16_t *)inbuf;
    if (dec_info.bits <= 16 && decoder_has_read16(dec))
        n = decoder_read16(dec, s16, want);
    else
    {
        n = decoder_read(dec, inbuf, want);
        if (n > 0)
            to_s16(inbuf, s16, n * dec_info.channels);
    }
    if (n <= 0)
        return n;
    if (dec_info.channels == 1)
    {
        for (int i = n - 1; i >= 0; i--)
            outbuf[2 * i] = outbuf[2 * i + 1] = s16[i];
        audio_write(outbuf, (uint32_t)n);
    }
    else
        audio_write(s16, (uint32_t)n);
    return n;
}

static bool step(void)
{
    if (draining || switch_wait)
        return false;
    uint32_t space = audio_space();
    if (space < CHUNK)
        return false;
    if (seg_count == SEG_MAX)
    {
        segment_current();
        if (seg_count == SEG_MAX)
            return false;
    }
    if (!direct && rs_ready)
    {
        span_begin();
        int m = resampler_pull(&rs, outbuf, CHUNK);
        span_end(PT_FILTER);
        if (m > 0)
        {
            span_begin();
            audio_write(outbuf, (uint32_t)m);
            span_end(PT_OUTPUT);
            return true;
        }
    }
    if (!dec)
        return false;
    if (dec_eof)
    {
        span_begin();
        bool did = advance();
        span_end(PT_OPEN);
        return did;
    }

    int n;
    if (direct)
    {
        span_begin();
        n = read_direct(CHUNK);
        span_end(PT_DECODE);
    }
    else
    {
        int want = resampler_input_space(&rs);
        if (want > CHUNK) want = CHUNK;
        if (want <= 0)
            return false;
        bool s16 = rs.s16 && decoder_has_read16(dec);
        span_begin();
        n = s16 ? decoder_read16(dec, (int16_t *)inbuf, want) : decoder_read(dec, inbuf, want);
        span_end(PT_DECODE);
        if (n > 0)
        {
            span_begin();
            if (s16)
                resampler_push16(&rs, (const int16_t *)inbuf, n);
            else
                resampler_push(&rs, inbuf, n);
            span_end(PT_FILTER);
        }
    }
    if (n > 0)
        return true;
    if (n < 0)
    {
        stats.decode_errors++;
        message = T(T_DECODE_ERROR);
    }
    dec_eof = true;
    return true;
}

bool player_step(void)
{
    uint32_t t0 = cpuGetTiming();
    bool did = step();
    uint32_t dt = cpuGetTiming() - t0;
    stats.work_ticks += dt;
    uint32_t us = (uint32_t)((uint64_t)dt * 1000000 / BUS_CLOCK);
    if (us > stats.max_step_us)
        stats.max_step_us = us;
    return did;
}

bool player_hungry(void)
{
    return loaded && !draining && !switch_wait && audio_space() >= CHUNK;
}

void player_tick(void)
{
    if (decoder_bad_frames != bad_seen)
    {
        bad_seen = decoder_bad_frames;
        message = T(T_DECODE_ERROR);
    }
    if (audio_take_underrun())
    {
        if (draining)
        {
            // End of the queue: keep the last track on display.
            draining = false;
            want_play = false;
            loaded = false;
            audio_flush();
        }
        else if (switch_wait)
        {
            switch_wait = false;
            audio_flush();
            audio_set_timer(switch_timer);
            close_current();
            dec = next_dec;
            dec_info = next_info;
            dec_index = next_index;
            next_dec = NULL;
            next_index = -1;
            segments_clear();
            segment_add(dec_index, &dec_info, 0);
        }
        else
        {
            stats.underruns++;
            refill_mode = true;
            message = T(T_BUFFERING_SLOW);
        }
    }
    if (want_play && loaded && !audio_running())
    {
        uint32_t need = refill_mode ? REFILL : PREFILL;
        uint32_t level = audio_level();
        // Short tracks (or the end) may never reach the threshold.
        bool complete = !dec || dec_eof || draining || switch_wait;
        if (level >= need || (complete && level >= AUDIO_UNDERRUN) || level + AUDIO_GUARD + CHUNK >= AUDIO_RING)
        {
            if (audio_start())
                refill_mode = false;
        }
    }
}

// --- Status ---------------------------------------------------------------

void player_now(pl_now_t *now)
{
    memset(now, 0, sizeof(*now));
    segment_t *s = segment_current();
    now->loaded = loaded && s;
    if (!qcount || !s)
    {
        now->state = qcount && audible_index >= 0 ? PL_ENDED : PL_IDLE;
        now->path = audible_index >= 0 ? audible_path : "";
        now->info = NULL;
        now->serial = serial;
        return;
    }
    now->path = audible_path;
    now->info = &s->info;
    now->index = s->index;
    now->count = qcount;
    now->order = slots[s->index].pos + 1;
    now->serial = serial;
    if (s->info.rate)
    {
        now->duration_ms = (uint32_t)(s->info.total_frames * 1000 / (uint32_t)s->info.rate);
        now->elapsed_ms = loaded ? now_ms(s) : now->duration_ms;
        if (now->duration_ms && now->elapsed_ms > now->duration_ms)
            now->elapsed_ms = now->duration_ms;
    }
    if (!loaded)
        now->state = PL_ENDED;
    else if (!want_play)
        now->state = PL_PAUSED;
    else
        now->state = audio_running() ? PL_PLAYING : PL_BUFFERING;
}

bool player_queue_entry(const char **dir, const char **name)
{
    if (!qcount || audible_index < 0)
        return false;
    *dir = qtext;
    *name = qtext + slots[audible_index].offset;
    return true;
}

void player_stats(pl_stats_t *st)
{
    *st = stats;
}

const char *player_take_message(void)
{
    const char *m = message;
    message = NULL;
    return m;
}
