// DS SPU stream output. See audio.h.
#include <nds.h>
#include <string.h>

#include "audio.h"
#include "ntr_ipc.h"

#define MASK (AUDIO_RING - 1)

enum { ST_STOPPED, ST_STARTING, ST_RUNNING, ST_STOPPING };

static int16_t ring_l[AUDIO_RING] __attribute__((aligned(32)));
static int16_t ring_r[AUDIO_RING] __attribute__((aligned(32)));

static uint64_t written;            // main loop only
static uint64_t origin;             // absolute sample at ring index 0
static volatile uint64_t frozen;    // played position while stopped
static volatile uint64_t clock_base;
static volatile int state = ST_STOPPED;
static volatile bool underrun_flag;
static volatile uint32_t acked;     // last ack word
static uint16_t seq;
static uint16_t timer = NTR_TIMER_MIXER;
static uint8_t volume = 96;
static audio_stats_t stats;

static uint16_t clk_last;
static uint64_t clk_ext;

static uint64_t clock_count(void)
{
    int old = enterCriticalSection();
    uint16_t now = TIMER3_DATA;
    clk_ext += (uint16_t)(now - clk_last);
    clk_last = now;
    uint64_t v = clk_ext;
    leaveCriticalSection(old);
    return v;
}

static void clock_start(void)
{
    TIMER2_CR = 0;
    TIMER3_CR = 0;
    TIMER3_DATA = 0;
    TIMER3_CR = TIMER_ENABLE | TIMER_CASCADE;
    TIMER2_DATA = (uint16_t)(65536u - 2u * timer);
    clk_last = 0;
    clk_ext = 0;
    TIMER2_CR = TIMER_ENABLE | TIMER_DIV_1;
}

static uint64_t clock_stop(void)
{
    uint64_t n = clock_count();
    TIMER2_CR = 0;
    TIMER3_CR = 0;
    return n;
}

// Interrupt context.
static void ack_handler(u32 value, void *userdata)
{
    (void)userdata;
    if ((value & NTR_ACK_MASK) != NTR_ACK)
        return;
    unsigned cmd = (value >> 8) & 0xFF;
    if (cmd == NTR_CMD_START && state == ST_STARTING)
    {
        clock_base = origin;
        clock_start();
        state = ST_RUNNING;
    }
    else if (cmd == NTR_CMD_STOP && state == ST_STOPPING)
    {
        uint64_t p = clock_base + clock_stop();
        frozen = p > written ? written : p;
        state = ST_STOPPED;
    }
    acked = value;
}

static bool send(uint16_t cmd, uint8_t fade)
{
    ntr_msg_t m = {
        .cmd = cmd, .seq = ++seq,
        .left = (uint32_t)ring_l, .right = (uint32_t)ring_r,
        .words = AUDIO_RING / 2, .timer = timer, .volume = volume, .fade = fade,
    };
    return fifoSendDatamsg(NTR_FIFO, sizeof(m), (u8 *)&m);
}

// Waits for the acknowledgement of the last command (about 20 ms at most
// including a fade). Interrupts stay enabled.
static bool wait_ack(uint16_t cmd)
{
    uint32_t want = NTR_ACK | (uint32_t)cmd << 8 | (seq & 0xFF);
    for (int i = 0; i < 2000; i++)
    {
        if (acked == want)
            return true;
        swiDelay(1000);   // ~30 us on the ARM9
    }
    stats.ack_timeouts++;
    return false;
}

void audio_init(void)
{
    memset(ring_l, 0, sizeof(ring_l));
    memset(ring_r, 0, sizeof(ring_r));
    DC_FlushRange(ring_l, sizeof(ring_l));
    DC_FlushRange(ring_r, sizeof(ring_r));
    fifoSetValue32Handler(NTR_FIFO, ack_handler, NULL);
    stats.min_level = UINT32_MAX;
}

void audio_set_timer(uint16_t t)
{
    if (state == ST_STOPPED && t >= 128 && t <= 2048)
        timer = t;
}

uint16_t audio_timer(void) { return timer; }

uint64_t audio_written(void) { return written; }

uint64_t audio_played(void)
{
    int s = state;
    if (s == ST_RUNNING || s == ST_STOPPING)
    {
        uint64_t p = clock_base + clock_count();
        // A late interrupt can let the clock pass the data briefly.
        return p > written ? written : p;
    }
    return frozen;
}

uint32_t audio_level(void)
{
    return (uint32_t)(written - audio_played());
}

uint32_t audio_space(void)
{
    uint32_t level = audio_level();
    uint32_t cap = AUDIO_RING - AUDIO_GUARD;
    return level >= cap ? 0 : cap - level;
}

bool audio_running(void)
{
    return state == ST_RUNNING || state == ST_STARTING;
}

// The interrupt reads the 64-bit position; never let it see half an update.
static void advance(uint32_t n)
{
    int old = enterCriticalSection();
    written += n;
    leaveCriticalSection(old);
}

static void flush_span(uint32_t index, uint32_t count)
{
    DC_FlushRange(&ring_l[index], count * 2);
    DC_FlushRange(&ring_r[index], count * 2);
}

void audio_write(const int16_t *frames, uint32_t count)
{
    while (count)
    {
        uint32_t index = (uint32_t)(written - origin) & MASK;
        uint32_t n = AUDIO_RING - index;
        if (n > count) n = count;
        int16_t *l = &ring_l[index], *r = &ring_r[index];
        for (uint32_t i = 0; i < n; i++)
        {
            l[i] = frames[0];
            r[i] = frames[1];
            frames += 2;
        }
        flush_span(index, n);
        advance(n);
        count -= n;
    }
}

void audio_write_silence(uint32_t count)
{
    while (count)
    {
        uint32_t index = (uint32_t)(written - origin) & MASK;
        uint32_t n = AUDIO_RING - index;
        if (n > count) n = count;
        memset(&ring_l[index], 0, n * 2);
        memset(&ring_r[index], 0, n * 2);
        flush_span(index, n);
        advance(n);
        count -= n;
    }
}

static void reverse(int16_t *a, uint32_t lo, uint32_t hi)
{
    while (lo + 1 < hi)
    {
        int16_t t = a[lo];
        a[lo++] = a[--hi];
        a[hi] = t;
    }
}

static void rotate_left(int16_t *a, uint32_t r)
{
    reverse(a, 0, r);
    reverse(a, r, AUDIO_RING);
    reverse(a, 0, AUDIO_RING);
}

bool audio_start(void)
{
    if (state != ST_STOPPED || written - frozen < AUDIO_UNDERRUN)
        return false;
    uint32_t r = (uint32_t)(frozen - origin) & MASK;
    if (r)
    {
        rotate_left(ring_l, r);
        rotate_left(ring_r, r);
        DC_FlushRange(ring_l, sizeof(ring_l));
        DC_FlushRange(ring_r, sizeof(ring_r));
    }
    origin = frozen;
    int old = enterCriticalSection();
    state = ST_STARTING;
    bool ok = send(NTR_CMD_START, 16);
    leaveCriticalSection(old);
    if (!ok || !wait_ack(NTR_CMD_START))
    {
        // The ARM7 may still start later. Treat it as running at the
        // ring start; a later stop re-synchronizes everything.
        if (state == ST_STARTING)
        {
            old = enterCriticalSection();
            clock_base = origin;
            clock_start();
            state = ST_RUNNING;
            leaveCriticalSection(old);
        }
    }
    stats.starts++;
    return true;
}

static void stop(uint8_t fade)
{
    int old = enterCriticalSection();
    bool mine = state == ST_RUNNING;
    if (mine)
    {
        state = ST_STOPPING;
        send(NTR_CMD_STOP, fade);
    }
    leaveCriticalSection(old);
    if (state == ST_STOPPING && !wait_ack(NTR_CMD_STOP))
    {
        old = enterCriticalSection();
        if (state == ST_STOPPING)
        {
            uint64_t p = clock_base + clock_stop();
            frozen = p > written ? written : p;
            state = ST_STOPPED;
        }
        leaveCriticalSection(old);
    }
    if (mine) stats.stops++;
}

void audio_stop(void)
{
    stop(32);
}

void audio_flush(void)
{
    stop(8);
    int old = enterCriticalSection();
    written = frozen;
    origin = frozen;
    leaveCriticalSection(old);
}

bool audio_take_underrun(void)
{
    bool u = underrun_flag;
    underrun_flag = false;
    return u;
}

void audio_set_volume(uint8_t v)
{
    if (v > 127) v = 127;
    volume = v;
    int old = enterCriticalSection();
    send(NTR_CMD_VOLUME, 0);
    leaveCriticalSection(old);
}

bool audio_peek(int16_t *lr, uint32_t frames)
{
    if (state != ST_RUNNING)
        return false;
    uint64_t p = audio_played();
    if (written - p < frames)
        return false;
    uint32_t index = (uint32_t)(p - origin) & MASK;
    for (uint32_t i = 0; i < frames; i++)
    {
        lr[2 * i] = ring_l[index];
        lr[2 * i + 1] = ring_r[index];
        index = (index + 1) & MASK;
    }
    return true;
}

void audio_get_stats(audio_stats_t *st)
{
    *st = stats;
}

void audio_vblank(void)
{
    if (state != ST_RUNNING)
        return;
    uint64_t p = clock_base + clock_count();
    uint64_t level = written > p ? written - p : 0;
    if (level < stats.min_level)
        stats.min_level = (uint32_t)level;
    if (level < AUDIO_UNDERRUN)
    {
        // Stop before the channels replay stale samples. The main loop
        // refills and restarts from the exact sample.
        state = ST_STOPPING;
        underrun_flag = true;
        stats.underruns++;
        send(NTR_CMD_STOP, 0);
    }
}
