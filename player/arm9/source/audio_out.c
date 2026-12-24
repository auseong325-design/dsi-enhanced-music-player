#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nds.h>

#include "audio_ipc.h"
#include "audio_out.h"
#include "spu_ipc.h"
#ifdef MUSIC_USB
#include "pico.h"
#endif
#include "teak_tlf_bin.h"

#ifndef AUDIO_DSP_BACKEND
#define AUDIO_DSP_BACKEND 0     // See audio_init()
#endif

#define ISR_HZ          200
#define ISR_TIMER       2

// ARM9 PCM FIFO: one u32 per frame (L in the low half, R in the high half),
// which is exactly the DSP ring's word order. The DSP copies from here with
// DMA; 1 KB alignment keeps every 256-frame chunk inside one AHBM page. The
// SPU backend copies from here into its channel rings in the timer IRQ.
static uint32_t pcm_fifo[ARM_FIFO_FRAMES] ALIGN(1024);
static volatile uint32_t fifo_wr;   // Frame counters (low 16 bits = FIFO index)
static volatile uint32_t fifo_rd;   // Frames taken by the active backend
static volatile uint64_t total_written;
static volatile uint64_t total_pushed;  // Frames the backend has taken

static volatile int backend = -1;   // AUDIO_BACKEND_*, -1 = none running
static bool dsp_ok;                 // DSP loaded and verified at startup
static bool dsp_powered;            // Teak running (only while it is the backend)
static char dsp_error[160];

static volatile uint16_t gain_value = GAIN_UNITY;
static volatile bool eos_value;
static volatile uint32_t fifo_min = UINT32_MAX;
static volatile uint32_t window_min = UINT32_MAX;

// Peaks accumulated across ticks until the UI reads them.
static volatile uint16_t acc_peak_l, acc_peak_r;

static volatile uint32_t isr_ticks;
// The same count for the ARM7, which reads main RAM: its own cache line,
// written past the cache.
static uint32_t beat_line[8] __attribute__((aligned(32)));
static volatile uint32_t *beat = beat_line;
static volatile uint32_t isr_time;  // cpuGetTiming() ticks spent in the IRQ

// Frames behind the read index that the writer must not reuse yet: the DSP
// may still be playing them from its ring (up to RING_FRAMES), the output
// check compares them with what the DSP played, and the SPU backend gives
// back up to SPU_LEAD frames when it pauses.
#define GUARD_FRAMES (RING_FRAMES + 2 * DMA_CHUNK_FRAMES)

// ===========================================================================
// DSP backend: the Teak copies frames by DMA into its ring and feeds BTDMP.

static volatile uint16_t last_ard;
static volatile uint16_t published_awr;
static volatile bool publish_enabled;

// Commands from the main loop, forwarded by the IRQ.
static volatile uint16_t cmd_seq;
static volatile uint16_t cmd_code;
static volatile bool cmd_pending;
static volatile bool gain_dirty = true;
static volatile bool eos_dirty = true;

// Latest DSP status (copied by the IRQ).
static volatile uint16_t st_state, st_ack, st_underruns, st_heartbeat;
static volatile uint16_t st_version, st_loops, st_hwstat, st_level;
static volatile uint16_t st_hw_empty, acc_dma_max;
static volatile uint16_t peak_clear;

static uint16_t last_out_seq;
static volatile uint32_t chk_count, chk_bad;
static volatile uint16_t st_idx_err, acc_loop_max, st_stalls;
static volatile uint16_t dma_chunk = 64;
static volatile uint16_t dma_mode = 0;
static volatile bool dma_chunk_dirty = true;

static void write_word(uint16_t offset, uint16_t value)
{
    dspFifoWriteData(&value, IPC_CTRL_ADDR + offset, 1);
}

// Reads 16 control words with a fixed-length transfer. libnds's
// dspFifoReadData() uses the free-running mode, which keeps prefetching past
// the requested words; leftovers could then shift the next read. Any stale
// words are drained first.
static void read_block16(uint16_t addr, uint16_t *dst)
{
    while (REG_DSP_PSTS & DSP_PSTS_RD_FIFO_READY)
        (void)REG_DSP_PDATA;
    dspFifoRecv(DSP_PCFG_MEMSEL_DATA, addr, false, dst, false, 16, DSP_PCFG_RLEN_16);
}

// Verifies the DSP's sum of the last 256-frame window it played against our
// FIFO copy (end-to-end check of DMA + ring + consumption).
static void verify_output_window(const uint16_t *hi, uint16_t ard)
{
    uint16_t seq1 = hi[CTRL_OUT_SEQ1 - 16];
    uint16_t seq2 = hi[CTRL_OUT_SEQ2 - 16];
    if (seq1 != seq2 || (seq1 & 1) || seq1 == last_out_seq)
        return;
    last_out_seq = seq1;

    uint16_t start = hi[CTRL_OUT_START - 16];
    // Still protected by the guard (not yet reused by the writer)?
    if ((uint16_t)(ard - start) > GUARD_FRAMES - DMA_CHUNK_FRAMES)
        return;

    uint16_t sum = 0;
    for (uint16_t i = 0; i < DMA_CHUNK_FRAMES; i++)
    {
        uint32_t v = pcm_fifo[(uint16_t)(start + i)];
        sum += (uint16_t)v + (uint16_t)(v >> 16);
    }
    chk_count++;
    if (sum != hi[CTRL_OUT_SUM - 16])
        chk_bad++;
}

static void dsp_isr(void)
{
    uint32_t t0 = cpuGetTiming();
    isr_ticks++;

    uint16_t st[CTRL_STATUS_WORDS];
    read_block16(IPC_CTRL_ADDR, st);
    uint16_t hi[16];
    read_block16(IPC_CTRL_ADDR + 16, hi);
    st_version = st[CTRL_VERSION];
    st_loops = st[CTRL_LOOPS];
    st_hwstat = st[CTRL_HWSTAT];
    st_state = st[CTRL_STATE];
    st_ack = st[CTRL_ACK];
    st_underruns = st[CTRL_UNDERRUNS];
    st_heartbeat = st[CTRL_HEARTBEAT];
    st_level = st[CTRL_LEVEL];
    st_hw_empty = st[CTRL_HW_EMPTY];
    if (st[CTRL_DMA_MAX] > acc_dma_max)
        acc_dma_max = st[CTRL_DMA_MAX];
    st_idx_err = st[CTRL_IDX_ERR];
    if (st[CTRL_LOOP_MAX] > acc_loop_max)
        acc_loop_max = st[CTRL_LOOP_MAX];
    if (st[CTRL_PEAK_L] > acc_peak_l)
        acc_peak_l = st[CTRL_PEAK_L];
    if (st[CTRL_PEAK_R] > acc_peak_r)
        acc_peak_r = st[CTRL_PEAK_R];
    write_word(CTRL_PEAK_CLEAR, ++peak_clear);

    // Frames the DSP copied since the last tick.
    uint16_t ard = st[CTRL_ARD];
    verify_output_window(hi, ard);
    st_stalls = hi[CTRL_STALLS - 16];
    uint16_t delta = ard - last_ard;
    last_ard = ard;
    fifo_rd += delta;
    total_pushed += delta;

    if (gain_dirty)
    {
        gain_dirty = false;
        write_word(CTRL_GAIN, gain_value);
    }
    if (eos_dirty)
    {
        eos_dirty = false;
        write_word(CTRL_EOS, eos_value);
    }
    if (dma_chunk_dirty)
    {
        dma_chunk_dirty = false;
        write_word(CTRL_DMA_CHUNK, dma_chunk);
        write_word(CTRL_DMA_MODE, dma_mode);
    }
    if (publish_enabled && (uint16_t)fifo_wr != published_awr)
    {
        published_awr = (uint16_t)fifo_wr;
        write_word(CTRL_AWR, published_awr);
    }
    if (cmd_pending)
    {
        cmd_pending = false;
        write_word(CTRL_CMD, cmd_code);
        write_word(CTRL_CMD_SEQ, cmd_seq);
    }

    isr_time += cpuGetTiming() - t0;
}

static bool dsp_verify_output(char *err, int errlen);

static void i2s_run(bool on);

static bool dsp_load(char *err, int errlen)
{
    // L/R alignment: the DSP primes its BTDMP transmitter with an even number
    // of words (see teak main()) while the I2S clock is stopped; I2S restarts
    // with the left slot, so the DSP's first (left) word lands there. With a
    // free-running clock the first word hit a random slot and the channels
    // came out swapped about half the time.
    i2s_run(false);
    int result = dspExecuteDefaultTLF(teak_tlf_bin);
    if (result != DSP_EXEC_OK)
    {
        i2s_run(true);
        snprintf(err, errlen, "DSP load failed (%d).", result);
        return false;
    }

    // Handshake: the DSP reports its magic and the shared addresses.
    uint16_t rep[3];
    for (int i = 0; i < 3; i++)
    {
        int timeout = 120;  // frames
        while (!dspReceiveDataReady(i))
        {
            swiWaitForVBlank();
            if (--timeout == 0)
            {
                snprintf(err, errlen, "DSP did not start\n(no reply on REP%d).", i);
                dspPowerOff();
                i2s_run(true);
                return false;
            }
        }
        rep[i] = dspReceiveData(i);
    }
    if (rep[0] != IPC_MAGIC || rep[1] != IPC_CTRL_ADDR || rep[2] != IPC_RING_ADDR)
    {
        snprintf(err, errlen, "DSP handshake mismatch:\n%04X %04X %04X", rep[0], rep[1], rep[2]);
        dspPowerOff();
        i2s_run(true);
        return false;
    }
    // The DSP loop is running and keeps the primed FIFO full: start I2S.
    i2s_run(true);

    // Tell the DSP where to pull from; it starts copying once SRC_HI is set.
    // A freshly started DSP reads from FIFO index 0, so nothing is published
    // (AWR stays 0) until dsp_resume() moves it to the real position.
    last_ard = published_awr = 0;
    publish_enabled = false;
    dsp_powered = true;
    write_word(CTRL_AWR, 0);
    write_word(CTRL_SRC_LO, (uint32_t)(uintptr_t)pcm_fifo & 0xFFFF);
    write_word(CTRL_SRC_HI, (uint32_t)(uintptr_t)pcm_fifo >> 16);

    // DSP-only output (NITRO mixer 0/8), 47.61 kHz I2S.
    soundExtSetRatio(0);

    backend = AUDIO_BACKEND_DSP;
    timerStart(ISR_TIMER, ClockDivider_256, TIMER_FREQ_256(ISR_HZ), dsp_isr);

    if (dsp_verify_output(err, errlen))
        return true;
    timerStop(ISR_TIMER);
    backend = -1;
    soundExtSetRatio(8);
    dspPowerOff();
    dsp_powered = false;
    return false;
}

// Measures how many frames per second the DSP gets into the I2S FIFO: the
// real output rate (~47605) when it drains, ~0 when it doesn't.
static uint32_t measure_rate(uint16_t *loops_delta, uint16_t *hwstat)
{
    for (int i = 0; i < 6; i++)
        swiWaitForVBlank();
    uint16_t h0 = st_heartbeat, l0 = st_loops;
    for (int i = 0; i < 30; i++)
        swiWaitForVBlank();
    uint16_t h1 = st_heartbeat, l1 = st_loops;
    *loops_delta = l1 - l0;
    *hwstat = st_hwstat;
    return (uint32_t)(uint16_t)(h1 - h0) * 2;   // 30 frames = 0.5 s
}

static bool rate_ok(uint32_t rate, uint32_t expect)
{
    return rate > expect * 95 / 100 && rate < expect * 105 / 100;
}

static bool dsp_verify_output(char *err, int errlen)
{
    uint16_t ld[3], hw[3];
    uint32_t r[3];

    // 1. As configured.
    r[0] = measure_rate(&ld[0], &hw[0]);
    if (rate_ok(r[0], 47605))
        return true;

    // 2. Informative: does the 32 kHz I2S mode run?
    soundExtSetFrequency(32);
    r[1] = measure_rate(&ld[1], &hw[1]);

    // 3. Full sound power cycle, then 47 kHz again. If this works, go on.
    soundDisable();
    for (int i = 0; i < 6; i++)
        swiWaitForVBlank();
    soundEnable();
    soundExtSetFrequency(47);
    soundExtSetRatio(0);
    r[2] = measure_rate(&ld[2], &hw[2]);
    if (rate_ok(r[2], 47605))
        return true;

    snprintf(err, errlen,
             "DSP -> I2S not flowing\n"
             "47k %lu %04X %04X\n"
             "32k %lu %04X %04X\n"
             "rst %lu %04X %04X\n"
             "ticks %lu ver %u",
             (unsigned long)r[0], ld[0], hw[0], (unsigned long)r[1], ld[1], hw[1],
             (unsigned long)r[2], ld[2], hw[2], (unsigned long)isr_ticks, st_version);
    return false;
}

static void dsp_send_cmd(uint16_t code)
{
    int old = enterCriticalSection();
    cmd_code = code;
    cmd_seq++;
    cmd_pending = true;
    leaveCriticalSection(old);
}

static bool dsp_flush(void)
{
    // Stop publishing so the DSP's "drop up to AWR" matches what we drop.
    publish_enabled = false;
    dsp_send_cmd(DSP_CMD_FLUSH);
    uint16_t seq = cmd_seq;

    bool ok = false;
    for (int i = 0; i < 30; i++)  // up to 0.5 s
    {
        swiWaitForVBlank();
        if (st_ack == seq && !cmd_pending)
        {
            ok = true;
            break;
        }
    }

    int old = enterCriticalSection();
    // The DSP set ARD = the last published AWR, and the IRQ has already
    // folded that jump into fifo_rd/total_pushed. Frames written after that
    // publish were never visible to the DSP: rewind the writer over them.
    uint32_t unpublished = fifo_wr - fifo_rd;
    fifo_wr = fifo_rd;
    total_written -= unpublished;
    st_level = 0;
    published_awr = (uint16_t)fifo_wr;
    publish_enabled = true;
    leaveCriticalSection(old);
    return ok;
}

// Called with everything flushed (fifo_rd == fifo_wr).
// Powers the DSP off: when the SPU plays, the idle Teak would otherwise keep
// spinning its polling loop at 134 MHz for nothing.
static void dsp_suspend(void)
{
    timerStop(ISR_TIMER);
    backend = -1;
    if (dsp_powered)
    {
        dspPowerOff();
        dsp_powered = false;
    }
}

// Moves the DSP's copy position to our current FIFO position (it was idle
// while another backend consumed the FIFO), then restarts the IRQ.
static bool dsp_resume(void)
{
    uint16_t pos = (uint16_t)fifo_wr;
    write_word(CTRL_AWR, pos);
    uint16_t seq = ++cmd_seq;
    write_word(CTRL_CMD, DSP_CMD_FLUSH);
    write_word(CTRL_CMD_SEQ, seq);

    uint16_t st[CTRL_STATUS_WORDS];
    bool ok = false;
    for (int i = 0; i < 30 && !ok; i++)
    {
        swiWaitForVBlank();
        read_block16(IPC_CTRL_ADDR, st);
        ok = st[CTRL_ACK] == seq && st[CTRL_ARD] == pos;
    }
    if (!ok)
        return false;

    st_ack = seq;
    st_level = 0;
    last_ard = published_awr = pos;
    publish_enabled = true;
    gain_dirty = eos_dirty = dma_chunk_dirty = true;
    soundExtSetRatio(0);
    backend = AUDIO_BACKEND_DSP;
    timerStart(ISR_TIMER, ClockDivider_256, TIMER_FREQ_256(ISR_HZ), dsp_isr);
    return true;
}

// Loads and verifies the DSP if it is off, then syncs it to the FIFO.
static bool dsp_start(void)
{
    if (!dsp_powered)
    {
        if (!dsp_load(dsp_error, sizeof(dsp_error)))
            return false;
        timerStop(ISR_TIMER);
        backend = -1;
    }
    return dsp_resume();
}

// ===========================================================================
// SPU backend: the ARM7 plays two looping PCM16 rings (left, right) on SPU
// channels 0/1 at exactly one sample per I2S frame (timer 352). The SPU has
// no readable play position, so the position is counted with the same
// 33.51 MHz clock: the free-running bus cycle counter (timers 0 + 1,
// cpuStartTiming(0) in main()) gives it, 704 cycles a sample, so a late or
// missed IRQ never loses track of it; timer 2 at /64 overflows every
// SPU_PERIOD samples (11 ticks per sample) and raises the fill IRQ. (Timer 3
// is DSWifi's on the ARM9.)

#define SPU_RING        ((int)SPU_RING_SAMPLES)  // Samples per channel ring (172 ms)
#define SPU_LEAD        4096    // Samples kept written ahead of the play head
#define SPU_MARGIN      512     // Never touch the ring this close to the head
#define SPU_PERIOD      238     // Samples per fill IRQ (200.02 Hz)
#define SPU_TICKS       11      // Timer ticks (33.51 MHz / 64) per sample
#define SPU_RELOAD      (65536 - SPU_PERIOD * SPU_TICKS)
#define SPU_CYCLES      (SPU_TICKS * 64)    // Bus cycles per sample

static int16_t spu_left[SPU_RING] ALIGN(32);
static int16_t spu_right[SPU_RING] ALIGN(32);

static uint32_t spu_samples;        // Samples played since start
static uint32_t spu_clk_last;       // Bus cycle counter at the last spu_pos()
static uint32_t spu_clk_rem;        // Cycles not yet a whole sample
static uint32_t spu_wr;             // Sample index written up to
static uint32_t spu_audible_end;    // Sample index after the last real frame
static bool spu_playing;
static bool spu_starved;
static uint32_t spu_fade;           // Gain ramp progress, 0..FADE_FRAMES
static uint32_t spu_gain_from, spu_gain_target, spu_gain_now;
static bool spu_faded_out;
static uint32_t spu_zeros;          // Consecutive cleared ring samples, capped at SPU_RING
// Audio never starts farther away than the protected lead-in unless a
// previous fade is still playing. Only this small window can contain gaps
// between real frames. Several short pause/play cycles can overlap here.
_Static_assert((SPU_MARGIN & (SPU_MARGIN - 1))==0 && SPU_MARGIN%32==0, "SPU gap window");
static uint32_t gap_bits[SPU_MARGIN/32], gap_stamp, gap_count;
static volatile uint16_t spu_underruns, spu_late;
static uint32_t rng = 0x12345678;

// Timers 0 + 1 as one 32-bit count (it wraps every 128 s; read far more
// often than that, the differences stay right).
static uint32_t bus_cycles(void)
{
    uint16_t hi = TIMER_DATA(1);
    uint16_t lo = TIMER_DATA(0);
    uint16_t hi2 = TIMER_DATA(1);
    if (hi2 != hi)
    {
        lo = TIMER_DATA(0);
        hi = hi2;
    }
    return (uint32_t)hi << 16 | lo;
}

// Current play position (sample index). Call with IRQs disabled.
static uint32_t spu_pos(void)
{
    uint32_t now = bus_cycles();
    spu_clk_rem += now - spu_clk_last;
    spu_clk_last = now;
    uint32_t n = spu_clk_rem / SPU_CYCLES;
    spu_samples += n;
    spu_clk_rem -= n * SPU_CYCLES;
    return spu_samples;
}

static uint32_t xorshift(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// s * g / 32768 with rounding and TPDF dither (g < unity).
static int16_t scale(int32_t s, uint32_t g)
{
    if (!g) return 0;
    uint32_t r = xorshift();
    int32_t tpdf = (int32_t)(r & 0x7FFF) - (int32_t)((r >> 16) & 0x7FFF);
    int32_t v = (s * (int32_t)g + tpdf + 16384) >> 15;
    if (v > 32767)
        v = 32767;
    else if (v < -32768)
        v = -32768;
    return (int16_t)v;
}

static uint16_t abs16(int16_t s)
{
    return s < 0 ? (uint16_t)(-(int32_t)s) : (uint16_t)s;
}

static void spu_restart_ramp(void)
{
    spu_gain_from=spu_gain_now=0;
    spu_gain_target=gain_value;
    spu_fade=0;
}

// Copies n frames from the FIFO into ring slot ri (no wrap on either side).
static void spu_copy(uint32_t ri, uint32_t fi, uint32_t n)
{
    const uint32_t *src = &pcm_fifo[fi];
    int16_t *l = &spu_left[ri];
    int16_t *r = &spu_right[ri];
    uint16_t pl = acc_peak_l, pr = acc_peak_r;
    uint32_t g = gain_value;

    uint32_t i = 0;
    if (spu_gain_target!=g)
    {
        spu_gain_from=spu_gain_now;
        spu_gain_target=g;
        spu_fade=0;
    }
    // A new volume target may arrive while the previous ramp is in flight.
    // Start at the gain actually used, including across FIFO/ring wraps.
    for (; i<n && spu_fade<FADE_FRAMES; i++)
    {
        uint32_t e=(spu_gain_from*(FADE_FRAMES-spu_fade)+g*spu_fade)/FADE_FRAMES;
        spu_gain_now=++spu_fade==FADE_FRAMES ? g : e;
        uint32_t v=src[i];
        l[i]=scale((int16_t)v,e);
        r[i]=scale((int16_t)(v>>16),e);
        if (abs16(l[i])>pl) pl=abs16(l[i]);
        if (abs16(r[i])>pr) pr=abs16(r[i]);
    }
    if (!g)
    {
        // Muting must not turn TPDF dither into audible low-level noise.
        memset(l+i,0,(n-i)*sizeof(*l));
        memset(r+i,0,(n-i)*sizeof(*r));
        i=n;
    }
    else if (g!=GAIN_UNITY)
        for (;i<n;i++)
        {
            uint32_t v=src[i];
            l[i]=scale((int16_t)v,g);
            r[i]=scale((int16_t)(v>>16),g);
            if (abs16(l[i])>pl) pl=abs16(l[i]);
            if (abs16(r[i])>pr) pr=abs16(r[i]);
        }
    // Unity: an exact copy.
    for (; i < n; i++)
    {
        uint32_t v = src[i];
        int16_t a = (int16_t)v, b = (int16_t)(v >> 16);
        l[i] = a;
        r[i] = b;
        if (abs16(a) > pl) pl = abs16(a);
        if (abs16(b) > pr) pr = abs16(b);
    }
    acc_peak_l = pl;
    acc_peak_r = pr;
}

static void spu_flush_cache(uint32_t from, uint32_t to)
{
    while (from != to)
    {
        uint32_t ri = from & (SPU_RING - 1);
        uint32_t n = to - from;
        if (n > SPU_RING - ri)
            n = SPU_RING - ri;
        DC_FlushRange(&spu_left[ri], n * 2);
        DC_FlushRange(&spu_right[ri], n * 2);
        from += n;
    }
}

// Writes the ring up to SPU_LEAD samples ahead of 'pos': FIFO frames while
// playing, silence otherwise. Call with IRQs disabled.
static inline uint32_t spu_queued(uint32_t pos)
{
    uint32_t ahead = spu_audible_end - pos;
    return ahead <= SPU_LEAD && ahead <= spu_wr - pos ? ahead : 0;
}

static void expire_gaps(uint32_t pos)
{
    if (gap_count && pos-gap_stamp>=SPU_MARGIN)
    {
        memset(gap_bits,0,sizeof(gap_bits));
        gap_count=0;
    }
    while (gap_count && gap_stamp!=pos)
    {
        unsigned k=gap_stamp++ & (SPU_MARGIN-1);
        uint32_t bit=1u<<(k&31);
        if (gap_bits[k>>5]&bit) { gap_bits[k>>5]&=~bit; gap_count--; }
    }
    gap_stamp=pos;
}

static void note_gap(uint32_t pos)
{
    // Only called when the next input follows unconsumed silence. New
    // material starts at the previous tail or the safe write margin.
    uint32_t length=spu_wr-spu_audible_end;
    if (!length || length>SPU_MARGIN) return;
    expire_gaps(pos);
    for (uint32_t i=0;i<length;i++)
    {
        unsigned k=(spu_audible_end+i)&(SPU_MARGIN-1);
        gap_bits[k>>5]|=1u<<(k&31);
    }
    gap_count+=length;
}

static void fade_tail(uint32_t first, uint32_t n)
{
    if (!n) return;
    uint32_t step=(GAIN_UNITY<<8)/n;
    for (uint32_t i=0;i<n;i++)
    {
        unsigned ri=(first+i)&(SPU_RING-1);
        uint32_t g=((n-1-i)*step)>>8;
        spu_left[ri]=scale(spu_left[ri],g);
        spu_right[ri]=scale(spu_right[ri],g);
    }
}

static void spu_fill(uint32_t pos)
{
    if (gap_count) expire_gaps(pos);
    // Keep an expired endpoint close even if the device is left paused for
    // days. A stale signed delta becomes positive again after 2^31 frames.
    if (!spu_queued(pos)) spu_audible_end = pos;
    // The IRQ came so late that the head reached unwritten (stale) samples.
    if ((int32_t)(pos + SPU_MARGIN - spu_wr) > 0)
    {
        spu_late++;
        spu_wr = pos + SPU_MARGIN;
        if (spu_zeros<SPU_RING) spu_zeros=0;
        if (spu_playing) spu_restart_ramp();
    }

    // After one silent revolution neither channel contains any audio.
    // Advance the virtual writer without dirtying and flushing 186 KiB/s
    // of identical zeroes while paused. Keep the clock and IRQ alive.
    if (!spu_playing && spu_zeros==SPU_RING)
    {
        spu_wr=pos+SPU_LEAD;
        return;
    }
    if (spu_playing && spu_starved && fifo_wr!=fifo_rd)
    {
        // A short SD pause need not produce a gap. Reclaim only queued
        // silence, never real frames or the area near the hardware head.
        uint32_t from=spu_queued(pos)>SPU_MARGIN ? spu_audible_end : pos+SPU_MARGIN;
        if (spu_faded_out || from!=spu_audible_end) spu_restart_ramp();
        spu_wr=from;
        spu_faded_out=false;
    }
    uint32_t start = spu_wr;
    uint32_t target = pos + SPU_LEAD;
#ifdef MUSIC_USB
    // The PC stream has no SD stalls. Four refill periods plus the
    // original safety margin keep audio responsive to mute / unplug.
    if (pico_usb_speaker()) target = pos + SPU_MARGIN + 4*SPU_PERIOD;
#endif
    while ((int32_t)(target - spu_wr) > 0)
    {
        uint32_t ri = spu_wr & (SPU_RING - 1);
        uint32_t n = target - spu_wr;
        if (n > SPU_RING - ri)
            n = SPU_RING - ri;

        uint32_t avail = spu_playing ? fifo_wr - fifo_rd : 0;
        if (avail)
        {
            __atomic_signal_fence(__ATOMIC_ACQUIRE);
            uint32_t fi = fifo_rd & (ARM_FIFO_FRAMES - 1);
            if (n > avail)
                n = avail;
            if (n > ARM_FIFO_FRAMES - fi)
                n = ARM_FIFO_FRAMES - fi;
            if (spu_wr!=spu_audible_end) note_gap(pos);
            spu_zeros=0;
            spu_copy(ri, fi, n);
            fifo_rd += n;
            total_pushed += n;
            spu_audible_end = spu_wr + n;
            spu_starved = false;
        }
        else
        {
            if (spu_playing)
            {
                // Keep the valid tail intact until a gap is imminent.
                // Normal end-of-stream uses the resampler's own tail.
                if (!spu_starved && !eos_value)
                    spu_underruns++;
                spu_starved = true;
                uint32_t ahead=spu_queued(pos);
                if (!eos_value && !spu_faded_out && ahead<=SPU_MARGIN+FADE_FRAMES+3*SPU_PERIOD)
                {
                    if (ahead>SPU_MARGIN)
                    {
                        uint32_t fade=ahead-SPU_MARGIN;
                        if (fade>FADE_FRAMES) fade=FADE_FRAMES;
                        fade_tail(spu_audible_end-fade,fade);
                        spu_flush_cache(spu_audible_end-fade,spu_audible_end);
                    }
                    spu_faded_out=true;
                }
            }
            memset(&spu_left[ri], 0, n * 2);
            memset(&spu_right[ri], 0, n * 2);
            spu_zeros=spu_zeros+n<SPU_RING ? spu_zeros+n : SPU_RING;
        }
        spu_wr += n;
    }
    // Include actual starvation, exclude pause and intentional end-of-stream drain.
    if (spu_playing && !eos_value)
    {
        uint32_t remaining = fifo_wr - fifo_rd;
        if (remaining < fifo_min)
            fifo_min = remaining;
        if (remaining < window_min)
            window_min = remaining;
    }
    spu_flush_cache(start, spu_wr);
}

static void spu_isr(void)
{
    uint32_t t0 = cpuGetTiming();
    *beat = ++isr_ticks;
#ifdef MUSIC_USB
    if (pico_usb_speaker()) pico_usb_assist();
#endif
    spu_fill(spu_pos());
    isr_time += cpuGetTiming() - t0;
}

// Stops output SPU_MARGIN samples from now with a FADE_FRAMES fade-out,
// gives the frames queued after that back to the FIFO and, if 'drop', drops
// the FIFO too.
static void spu_cut(bool drop)
{
    int old = enterCriticalSection();
    uint32_t pos = spu_pos();
    uint32_t cut = pos + SPU_MARGIN;
    if (spu_queued(pos) > SPU_MARGIN)
    {
        uint32_t queued = spu_audible_end - cut;
        uint32_t fade = queued < FADE_FRAMES ? queued : FADE_FRAMES;
        fade_tail(cut,fade);
        spu_zeros=0;
        for (uint32_t s = cut + fade; s != spu_wr; s++)
        {
            uint32_t ri = s & (SPU_RING - 1);
            spu_left[ri] = 0;
            spu_right[ri] = 0;
        }
        spu_flush_cache(cut, spu_wr);

        uint32_t back = queued - fade;
        fifo_rd -= back;
        total_pushed -= back;
        spu_audible_end = cut + fade;
    }
    spu_playing = false;
    spu_starved = false;
    if (drop)
    {
        uint32_t n = fifo_wr - fifo_rd;
        fifo_wr = fifo_rd;
        total_written -= n;
    }
    leaveCriticalSection(old);
}

static void spu_play(void)
{
    int old = enterCriticalSection();
    if (!spu_playing)
    {
        // Start SPU_MARGIN samples from now (after any fade-out still
        // queued) instead of behind the silence already written.
        uint32_t pos = spu_pos();
        uint32_t from = pos + SPU_MARGIN;
        if (spu_queued(pos) > SPU_MARGIN)
            from = spu_audible_end;
        if ((int32_t)(spu_wr - from) > 0)
            spu_wr = from;
        spu_zeros=0;
        spu_playing = true;
        spu_starved = spu_faded_out = false;
        spu_restart_ramp();
        spu_fill(pos);
    }
    leaveCriticalSection(old);
}

static bool spu_command(const spu_msg_t *m)
{
    while (fifoCheckValue32(SPU_FIFO_CHANNEL))
        (void)fifoGetValue32(SPU_FIFO_CHANNEL);
    if (!fifoSendDatamsg(SPU_FIFO_CHANNEL, sizeof(*m), (u8 *)m))
        return false;
    for (int i = 0; i < 1000000; i++)
    {
        if (fifoCheckValue32(SPU_FIFO_CHANNEL))
            return fifoGetValue32(SPU_FIFO_CHANNEL) == m->cmd;
    }
    return false;
}

int audio_backlight_level(void)
{
    spu_msg_t m = { .cmd = SPU_CMD_GET_BACKLIGHT };
    while (fifoCheckValue32(SPU_FIFO_CHANNEL))
        (void)fifoGetValue32(SPU_FIFO_CHANNEL);
    if (!fifoSendDatamsg(SPU_FIFO_CHANNEL, sizeof(m), (u8 *)&m))
        return -1;
    for (int i = 0; i < 1000000; i++)
    {
        if (fifoCheckValue32(SPU_FIFO_CHANNEL))
        {
            uint32_t v = fifoGetValue32(SPU_FIFO_CHANNEL);
            return (v & 0xFF) == SPU_CMD_GET_BACKLIGHT ? (int)(v >> 8) : -1;
        }
    }
    return -1;
}

static void i2s_run(bool on)
{
    spu_msg_t m = { .cmd = on ? SPU_CMD_I2S_START : SPU_CMD_I2S_STOP };
    spu_command(&m);
}

// Called with everything flushed (fifo_rd == fifo_wr).
static bool spu_resume(void)
{
    memset(spu_left, 0, sizeof(spu_left));
    memset(spu_right, 0, sizeof(spu_right));
    DC_FlushRange(spu_left, sizeof(spu_left));
    DC_FlushRange(spu_right, sizeof(spu_right));
    spu_samples = 0;
    spu_clk_rem = 0;
    spu_audible_end = 0;
    spu_wr = SPU_LEAD;      // The silence above is the initial lead
    spu_playing = spu_starved = spu_faded_out = false;
    spu_zeros=SPU_RING;
    gap_count = gap_stamp = 0;
    memset(gap_bits,0,sizeof(gap_bits));
    spu_restart_ramp();

    soundExtSetRatio(8);

    // The ARM7 is main-RAM-addressed at 0x02000000 whatever mirror we use.
    spu_msg_t m = {
        .cmd = SPU_CMD_START,
        .left = 0x02000000 | ((uint32_t)(uintptr_t)spu_left & 0x00FFFFFF),
        .right = 0x02000000 | ((uint32_t)(uintptr_t)spu_right & 0x00FFFFFF),
        .words = SPU_RING * 2 / 4,
        .timer = SPU_TIMER_47K,
        .beat = 0x02000000 | ((uint32_t)(uintptr_t)beat_line & 0x00FFFFFF),
    };
    DC_FlushRange(beat_line, sizeof(beat_line));
    beat = memUncached(beat_line);
    int old = enterCriticalSection();
    TIMER_CR(2) = 0;
    TIMER_DATA(2) = SPU_RELOAD;
    irqSet(IRQ_TIMER2, spu_isr);
    leaveCriticalSection(old);

    if (!spu_command(&m))
        return false;
    // The channels run now: start counting samples right away.
    old = enterCriticalSection();
    spu_clk_last = bus_cycles();
    TIMER_CR(2) = TIMER_ENABLE | TIMER_DIV_64 | TIMER_IRQ_REQ;
    leaveCriticalSection(old);
    irqEnable(IRQ_TIMER2);
    backend = AUDIO_BACKEND_SPU;
    return true;
}

// Called with everything flushed; waits for the fade-out to play first.
static void spu_suspend(void)
{
    for (int i = 0; i < 3; i++)
        swiWaitForVBlank();
    spu_msg_t m = { .cmd = SPU_CMD_STOP };
    spu_command(&m);
    irqDisable(IRQ_TIMER2);
    TIMER_CR(2) = 0;
    backend = -1;
}

// ===========================================================================

void audio_power(void)
{
    soundEnable();
    soundExtSetFrequency(47);
}

bool audio_init(char *err, int errlen)
{
    memset(pcm_fifo, 0, sizeof(pcm_fifo));
    DC_FlushRange(pcm_fifo, sizeof(pcm_fifo));
    fifo_wr = fifo_rd = 0;
    total_written = total_pushed = 0;

    // The DSP backend is off by default: its BTDMP transmitter starts on a
    // random I2S slot (no slot status, not reset by stopping the I2S clock),
    // so left and right came out swapped on about half of the DSP starts.
    // Build with -DAUDIO_DSP_BACKEND=1 to bring it back for experiments.
#if AUDIO_DSP_BACKEND
    dsp_ok = dsp_load(dsp_error, sizeof(dsp_error));
    if (dsp_ok)
        dsp_suspend();
#else
    dsp_ok = false;
    snprintf(dsp_error, sizeof(dsp_error), "DSP output disabled (L/R phase)");
#endif

    if (spu_resume())
        return true;
    if (dsp_ok && dsp_start())
        return true;
    snprintf(err, errlen, "No audio output.\nSPU: ARM7 did not reply.\n%s",
             dsp_ok ? "DSP: resume failed." : dsp_error);
    return false;
}

void audio_shutdown(void)
{
    if (backend < 0)
        return;
    audio_flush();
    if (backend == AUDIO_BACKEND_SPU)
        spu_suspend();
    else
    {
        for (int i = 0; i < 6; i++)
            swiWaitForVBlank();
        dsp_suspend();
    }
    soundExtSetRatio(8);
}

int audio_get_backend(void)
{
    return backend;
}

bool audio_backend_available(int b)
{
    return b == AUDIO_BACKEND_SPU || (b == AUDIO_BACKEND_DSP && dsp_ok);
}

const char *audio_dsp_error(void)
{
    return dsp_ok ? NULL : dsp_error;
}

bool audio_set_backend(int b)
{
    if (b == backend || !audio_backend_available(b))
        return false;
    int prev = backend;
    audio_flush();
    if (prev == AUDIO_BACKEND_SPU)
        spu_suspend();
    else
        dsp_suspend();

    bool ok = b == AUDIO_BACKEND_SPU ? spu_resume() : dsp_start();
    if (!ok)
        ok = prev == AUDIO_BACKEND_SPU ? spu_resume() : dsp_start();
    return ok;
}

#ifdef MUSIC_USB
bool audio_restart(void)
{
    if (backend != AUDIO_BACKEND_SPU)
        return false;
    audio_flush();
    spu_suspend();
    return spu_resume();
}
#endif

uint32_t audio_fifo_space(void)
{
    uint32_t used = fifo_wr - fifo_rd + GUARD_FRAMES;
    return used >= ARM_FIFO_FRAMES - 1 ? 0 : ARM_FIFO_FRAMES - 1 - used;
}

uint32_t audio_fifo_level(void)
{
    return fifo_wr - fifo_rd;
}

static void append_frames(const uint32_t *src, uint32_t count)
{
    uint32_t wr = fifo_wr;
    uint32_t pos = wr & (ARM_FIFO_FRAMES - 1);
    uint32_t first = ARM_FIFO_FRAMES - pos;
    if (first > count)
        first = count;

    memcpy(&pcm_fifo[pos], src, first * 4);
    if (count > first)
    {
        memcpy(&pcm_fifo[0], src + first, (count - first) * 4);
    }

    // Only the direct DSP backend reads this FIFO from another processor.
    // SPU consumes it on the same ARM9 in an IRQ. Its separate L/R hardware
    // rings (also used for USB monitoring) are still flushed in spu_fill.
    if (backend==AUDIO_BACKEND_DSP)
    {
        DC_FlushRange(&pcm_fifo[pos],first*4);
        if (count>first) DC_FlushRange(pcm_fifo,(count-first)*4);
    }
    __atomic_signal_fence(__ATOMIC_RELEASE);
    fifo_wr = wr + count;
    total_written += count;
}

void audio_fifo_write(const int16_t *frames, uint32_t count)
{
    append_frames((const uint32_t *)frames, count);
}

uint64_t audio_frames_written(void)
{
    int old = enterCriticalSection();
    uint64_t v = total_written;
    leaveCriticalSection(old);
    return v;
}

// Frames taken from the FIFO but not played yet. Call with IRQs disabled.
static uint32_t backend_level(void)
{
    if (backend == AUDIO_BACKEND_SPU)
    {
        uint32_t pos=spu_pos();
        uint32_t ahead=spu_queued(pos);
        if (gap_count) expire_gaps(pos);
        return ahead>gap_count ? ahead-gap_count : 0;
    }
    return st_level;
}

uint64_t audio_frames_played(void)
{
    int old = enterCriticalSection();
    uint64_t pushed = total_pushed;
    uint32_t level = backend_level();
    leaveCriticalSection(old);
    return pushed > level ? pushed - level : 0;
}

static bool snapshot(int16_t *out, int frames, bool stereo)
{
    if (!out || frames <= 0 || frames > 4096) return false;
    int old = enterCriticalSection();
    uint32_t rd = fifo_rd, wr = fifo_wr;
    uint32_t level = backend_level();
    leaveCriticalSection(old);
    uint32_t pos = rd - level;          // The frame playing now
    if ((uint32_t)(wr - pos) < (uint32_t)frames || (uint32_t)(wr - pos) > ARM_FIFO_FRAMES || level > GUARD_FRAMES)
        return false;
    for (int i = 0; i < frames; i++)
    {
        uint32_t v = pcm_fifo[(pos + i) & (ARM_FIFO_FRAMES - 1)];
        if (stereo)
        {
            out[2*i] = (int16_t)v;
            out[2*i+1] = (int16_t)(v >> 16);
        }
        else out[i] = (int16_t)(((int16_t)(v & 0xFFFF) + (int16_t)(v >> 16)) >> 1);
    }
    return true;
}

bool audio_peek(int16_t *out, int frames) { return snapshot(out, frames, false); }
bool audio_peek_stereo(int16_t *out, int frames) { return snapshot(out, frames, true); }

void audio_play(void)
{
    if (backend == AUDIO_BACKEND_SPU)
        spu_play();
    else
    {
        publish_enabled = true;
        dsp_send_cmd(DSP_CMD_PLAY);
    }
}

void audio_pause(void)
{
    if (backend == AUDIO_BACKEND_SPU)
        spu_cut(false);
    else
        dsp_send_cmd(DSP_CMD_PAUSE);
}

bool audio_flush(void)
{
    if (backend == AUDIO_BACKEND_SPU)
    {
        spu_cut(true);
        return true;
    }
    return dsp_flush();
}

struct audio_pending {
    uint64_t first;
    uint32_t count;
    uint32_t data[];
};

audio_pending_t *audio_retain(uint64_t previous_end)
{
    // spu_cut kept its short fade in the hardware rings. Its first
    // discarded frame is exactly fifo_rd, which stays fixed until play.
    // No allocation or bulk copy takes place with interrupts disabled.
    if (backend != AUDIO_BACKEND_SPU || spu_playing || fifo_wr != fifo_rd) return NULL;
    uint64_t base = audio_frames_written();
    if (previous_end <= base || previous_end - base >= ARM_FIFO_FRAMES) return NULL;
    uint32_t n = previous_end - base;
    audio_pending_t *saved = malloc(sizeof(*saved) + n * sizeof(uint32_t));
    if (!saved) return NULL;
    saved->first = base;
    saved->count = n;
    uint32_t pos = fifo_rd & (ARM_FIFO_FRAMES - 1);
    uint32_t first = ARM_FIFO_FRAMES - pos;
    if (first > n) first = n;
    memcpy(saved->data, pcm_fifo + pos, first * 4);
    if (n > first) memcpy(saved->data + first, pcm_fifo, (n - first) * 4);
    return saved;
}

bool audio_requeue(const audio_pending_t *saved, uint64_t *advance)
{
    if (!saved || backend != AUDIO_BACKEND_SPU || spu_playing || fifo_wr != fifo_rd)
        return false;
    uint64_t start = audio_frames_written();
    if (start < saved->first || saved->count >= ARM_FIFO_FRAMES) return false;
    *advance = start - saved->first;
    // A paused SPU returns up to SPU_LEAD frames into the normal writer's
    // guard space. There are no unread frames in this stopped, empty FIFO.
    append_frames(saved->data, saved->count);
    return true;
}

void audio_set_eos(bool eos)
{
    eos_value = eos;
    eos_dirty = true;
}

void audio_set_dma(uint16_t frames, bool exclusive)
{
    dma_chunk = frames;
    dma_mode = exclusive;
    dma_chunk_dirty = true;
}

void audio_set_gain(uint16_t gain)
{
    gain_value = gain>GAIN_UNITY ? GAIN_UNITY : gain;
    gain_dirty = true;
}

uint32_t audio_take_window_min(void)
{
    int old = enterCriticalSection();
    uint32_t low = window_min;
    window_min = UINT32_MAX;
    leaveCriticalSection(old);
    return low;
}

void audio_reset_min(void)
{
    int old = enterCriticalSection();
    fifo_min = UINT32_MAX;
    leaveCriticalSection(old);
}

static void read_status(audio_status_t *st, bool consume)
{
    int old = enterCriticalSection();
    st->backend = backend;
    st->peak_l = acc_peak_l;
    st->peak_r = acc_peak_r;
    if (consume) acc_peak_l = acc_peak_r = 0;
    st->fifo_level = fifo_wr - fifo_rd;
    st->fifo_min = backend == AUDIO_BACKEND_SPU ? fifo_min : UINT32_MAX;
    st->out_level = backend_level();
    if (backend == AUDIO_BACKEND_SPU)
    {
        st->underruns = spu_underruns;
        st->late = spu_late;
    }
    else
    {
        st->underruns = st_underruns;
        st->late = 0;
    }
    st->dsp_state = st_state;
    st->heartbeat = st_heartbeat;
    st->chk_count = chk_count;
    st->chk_bad = chk_bad;
    st->idx_err = st_idx_err;
    st->stalls = st_stalls;
    st->dma_chunk = dma_chunk;
    st->loop_max_us = acc_loop_max;
    if (consume) acc_loop_max = 0;
    st->hw_empty = st_hw_empty;
    st->dma_max_us = acc_dma_max;
    if (consume) acc_dma_max = 0;
    st->dma_mode = dma_mode;
    leaveCriticalSection(old);
}

void audio_get_status(audio_status_t *st) { read_status(st, true); }
void audio_inspect(audio_status_t *st) { read_status(st, false); }

uint32_t audio_take_isr_time(void)
{
    int old = enterCriticalSection();
    uint32_t t = isr_time;
    isr_time = 0;
    leaveCriticalSection(old);
    return t;
}

bool audio_alive(void)
{
    static uint32_t last;
    static int stale;
    // DSP: its heartbeat (samples played); SPU: our fill IRQ.
    uint32_t hb = backend == AUDIO_BACKEND_DSP ? st_heartbeat : isr_ticks;
    if (hb != last)
    {
        last = hb;
        stale = 0;
        return true;
    }
    return ++stale < 120;
}
