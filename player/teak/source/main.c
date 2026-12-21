// Teak DSP output stage for the DSi player.
//
// Pulls 47.605 kHz stereo s16 frames from the ARM9's PCM FIFO in main RAM
// with AHBM DMA into a local ring buffer, and feeds them to BTDMP channel 0
// (I2S -> DSi audio codec -> headphone/speaker drivers). With SNDEXCNT ratio
// 0 the I2S output is exactly these samples, with no NITRO mixer.
//
// At unity gain and full fade the samples are forwarded bit-exact. Volume
// changes and the short fades around play/pause/seek are the only processing,
// and they requantize with TPDF dither.
//
// Everything runs in one polling loop (no interrupts): top up the BTDMP FIFO,
// advance the DMA copy, handle commands.
//
// BTDMP setup follows the BlocksDS CC0 speakers_output example; the DMA
// configuration matches libteak / GBARunner2's DSP audio.

#include "audio_ipc.h"
#include "dsp_hw.h"   // Teak registers, or mocks for the host-side test

static volatile uint16_t state = DSP_STATE_STOPPED;
static volatile uint16_t pending_cmd = DSP_CMD_NONE;
static volatile uint16_t pending_seq = 0;
static volatile uint16_t fade = 0;      // 0..32768
static volatile uint16_t gain = GAIN_UNITY;
static volatile uint16_t eff = 0;       // (fade * gain) >> 15, 0..32768
static volatile uint16_t starved = 1;

static uint16_t rd = 0;                 // Ring read position (frames)
static uint16_t ring_wr = 0;            // Ring write position (frames)
static uint16_t ard = 0;                // ARM9 FIFO read index (frames)
static uint32_t src_base = 0;           // ARM9 FIFO base address, 0 = not set
static uint16_t dma_busy = 0;
static uint16_t dma_frames = 0;
static uint16_t dma_max = 0;            // Longest exclusive DMA copy (~us)
static uint16_t hw_empty = 0;           // BTDMP FIFO found empty while playing

// Output-side verification: ARM9 FIFO index of the next frame consumed from
// the ring, and a 16-bit sum over each 256-frame window of consumed frames
// (published only if the whole window went out bit-exact).
static uint16_t out_idx = 0;
static uint16_t win_sum = 0, win_start = 0, win_ok = 0, win_active = 0;
static uint16_t out_seq = 0;
static uint16_t idx_err = 0;            // out_idx disagreed with ard - level
static uint16_t loop_max = 0;           // Longest main loop pass (~us)
static uint16_t stalls = 0;             // Passes long enough to risk an I2S gap

static uint16_t underruns = 0;
static uint16_t heartbeat = 0;
static uint16_t peak_l = 0, peak_r = 0;
static uint16_t lfsr = 0xACE1;

static uint16_t rand16(void)
{
    // xorshift16
    lfsr ^= lfsr << 7;
    lfsr ^= lfsr >> 9;
    lfsr ^= lfsr << 8;
    return lfsr;
}

// s * g as a 32-bit value, for g in 0..32767.
//
// The Teak LLVM backend cannot select any multiply wider than 16 bits (it
// aborts with "Cannot select: i40 = mul"), so the product is assembled from
// 8-bit partial products, each of which fits a 16-bit multiply exactly.
int32_t mul_s16_q15(int16_t s, uint16_t g)
{
    int16_t sh = s >> 8;               // -128..127
    uint16_t sl = (uint16_t)s & 0xFF;  // 0..255
    int16_t gh = (int16_t)(g >> 8);    // 0..127
    int16_t gl = (int16_t)(g & 0xFF);  // 0..255

    int32_t r = (int32_t)(int16_t)(sh * gh) << 16;     // |.| <= 16256
    r += (int32_t)(int16_t)(sh * gl) << 8;             // |.| <= 32640
    r += (int32_t)(int16_t)((int16_t)sl * gh) << 8;    // <= 32385
    r += (int32_t)(uint16_t)(sl * (uint16_t)gl);       // <= 65025
    return r;
}

// 32768 (unity) is handled without multiplying.
static void update_eff(void)
{
    if (fade >= 32768)
        eff = gain;
    else if (gain >= 32768)
        eff = fade;
    else
        eff = (uint16_t)(mul_s16_q15((int16_t)fade, gain) >> 15);
}

// Apply the effective gain (< unity) with rounding and TPDF dither.
static int16_t scale(int16_t s)
{
    int32_t tpdf = (int32_t)(rand16() & 0x7FFF) - (int32_t)(rand16() & 0x7FFF);
    int32_t v = mul_s16_q15(s, eff) + tpdf + 16384;
    v >>= 15;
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

static void publish_positions(void)
{
    CTRL_REF(CTRL_RD) = rd;
    CTRL_REF(CTRL_LEVEL) = (ring_wr - rd) & RING_MASK;
    CTRL_REF(CTRL_ARD) = ard;
}

static void finish_fade_out(void)
{
    if (pending_cmd == DSP_CMD_FLUSH)
    {
        // Drop everything buffered: an in-flight copy, the ring, and what the
        // ARM9 has queued but we have not copied yet.
        if (dma_busy)
        {
            for (uint16_t spin = 0; HW_DMA_BUSY() && spin < 60000; spin++)
                ;
            dma_busy = 0;
        }
        rd = ring_wr;
        ard = CTRL_REF(CTRL_AWR);
        out_idx = ard;
        win_active = 0;
        publish_positions();
    }
    state = DSP_STATE_STOPPED;
    fade = 0;
    update_eff();
    CTRL_REF(CTRL_ACK) = pending_seq;
    pending_cmd = DSP_CMD_NONE;
}

// Tops up the BTDMP transmit FIFO.
void dsp_fill_output(void)
{
    uint16_t written = 0;

    // An empty hardware FIFO means the I2S output already ran dry (the loop
    // came back too late): an audible gap the ring-level counter can't see.
    if (state == DSP_STATE_PLAYING && HW_FIFO_EMPTY())
        CTRL_REF(CTRL_HW_EMPTY) = ++hw_empty;

    // At most one FIFO's worth (8 stereo frames) per call, so the rest of the
    // loop (DMA, commands) keeps running.
    while (written < 8 && !HW_FIFO_FULL())
    {
        written++;
        int16_t l = 0, r = 0;

        if (state != DSP_STATE_STOPPED)
        {
            if (rd != ring_wr)
            {
                if (starved)
                {
                    // Data is back after a gap: restart with a fade-in.
                    starved = 0;
                    if (state == DSP_STATE_PLAYING)
                    {
                        fade = 0;
                        update_eff();
                    }
                }

                // Index invariant: the frame at rd is ARM9 FIFO index
                // ard - (frames still in the ring).
                uint16_t expect = ard - ((ring_wr - rd) & RING_MASK);
                if (expect != out_idx)
                {
                    CTRL_REF(CTRL_IDX_ERR) = ++idx_err;
                    out_idx = expect;
                    win_active = 0;
                }
                if ((out_idx & (DMA_CHUNK_FRAMES - 1)) == 0)
                {
                    win_active = 1;
                    win_ok = 1;
                    win_sum = 0;
                    win_start = out_idx;
                }

                l = RING_REF(rd * 2);
                r = RING_REF(rd * 2 + 1);
                rd = (rd + 1) & RING_MASK;
                win_sum = (uint16_t)(win_sum + (uint16_t)l);
                win_sum = (uint16_t)(win_sum + (uint16_t)r);
                if (eff != GAIN_UNITY)
                    win_ok = 0;
                out_idx++;
                if (win_active && (out_idx & (DMA_CHUNK_FRAMES - 1)) == 0)
                {
                    win_active = 0;
                    if (win_ok)
                    {
                        // Seqlock for the ARM9 reader.
                        CTRL_REF(CTRL_OUT_SEQ1) = ++out_seq;
                        CTRL_REF(CTRL_OUT_START) = win_start;
                        CTRL_REF(CTRL_OUT_SUM) = win_sum;
                        CTRL_REF(CTRL_OUT_SEQ1) = ++out_seq;
                        CTRL_REF(CTRL_OUT_SEQ2) = out_seq;
                    }
                }

                if (eff != GAIN_UNITY)
                {
                    if (eff == 0)
                    {
                        l = 0;
                        r = 0;
                    }
                    else
                    {
                        l = scale(l);
                        r = scale(r);
                    }
                }

                if (state == DSP_STATE_PLAYING)
                {
                    if (fade < 32768)
                    {
                        fade = (fade > 32768 - FADE_STEP) ? 32768 : fade + FADE_STEP;
                        update_eff();
                    }
                }
                else // DSP_STATE_FADING
                {
                    fade = (fade < FADE_STEP) ? 0 : fade - FADE_STEP;
                    update_eff();
                    if (fade == 0)
                        finish_fade_out();
                }
            }
            else
            {
                if (!starved)
                {
                    starved = 1;
                    if (!CTRL_REF(CTRL_EOS))
                        underruns++;
                }
                if (state == DSP_STATE_FADING)
                    finish_fade_out();
            }
        }

        uint16_t al = abs16(l), ar = abs16(r);
        if (al > peak_l)
            peak_l = al;
        if (ar > peak_r)
            peak_r = ar;

        // The FIFO drains one word at a time (L, then R), so it can hold an
        // odd count: check before each word. A write to a full FIFO is
        // dropped (seen on hardware as a 2x frame rate). The wait is at most
        // one word period (~10 us); the bound only guards against a stopped
        // I2S clock.
        HW_FIFO_WRITE(l);
        for (uint16_t spin = 0; HW_FIFO_FULL() && spin < 30000; spin++)
            ;
        HW_FIFO_WRITE(r);
    }

    if (written == 0)
        return;

    publish_positions();
    CTRL_REF(CTRL_STATE) = state;
    CTRL_REF(CTRL_UNDERRUNS) = underruns;
    // Frames written (mod 65536): the ARM9 derives the real output rate.
    heartbeat += written;
    CTRL_REF(CTRL_HEARTBEAT) = heartbeat;
    CTRL_REF(CTRL_PEAK_L) = peak_l;
    CTRL_REF(CTRL_PEAK_R) = peak_r;
}

// Microseconds (about 5% high) between two timer reads. The count
// direction is not documented (v0.2.4 assumed down and read 65535 us), so
// take whichever difference is small.
static uint16_t elapsed_us(uint32_t a, uint32_t b)
{
    uint32_t d1 = a - b, d2 = b - a;
    uint32_t dt = (d1 < d2 ? d1 : d2) >> 3;   // 16 cycles per tick
    return dt > 0xFFFF ? 0xFFFF : (uint16_t)dt;
}

// Advances the ARM9 FIFO -> ring copy: completes a finished DMA and starts
// the next one. Never blocks.
void dsp_pull(void)
{
    if (src_base == 0)
    {
        uint16_t hi = CTRL_REF(CTRL_SRC_HI);
        if (hi == 0)
            return;
        src_base = ((uint32_t)hi << 16) | CTRL_REF(CTRL_SRC_LO);
    }

    if (dma_busy)
    {
        if (HW_DMA_BUSY())
            return;
        HW_DMA_DONE();
        dma_busy = 0;

        ring_wr = (ring_wr + dma_frames) & RING_MASK;
        ard = ard + dma_frames;
        publish_positions();
    }

    if (pending_cmd == DSP_CMD_FLUSH)
        return;   // About to drop everything; don't start new copies

    uint16_t avail = (uint16_t)(CTRL_REF(CTRL_AWR) - ard);
    uint16_t ring_free = RING_FRAMES - 1 - ((ring_wr - rd) & RING_MASK);
    uint16_t n = avail;
    if (n > ring_free)
        n = ring_free;
    uint16_t page_left = DMA_CHUNK_FRAMES - (ard & (DMA_CHUNK_FRAMES - 1));
    if (n > page_left)
        n = page_left;
    uint16_t ring_left = RING_FRAMES - ring_wr;
    if (n > ring_left)
        n = ring_left;
    // Transfer size chosen by the ARM9 (A/B testing): a long copy may hold
    // the DSP data bus while the I2S FIFO (168 us) needs refilling.
    uint16_t chunk = CTRL_REF(CTRL_DMA_CHUNK);
    if (chunk == 0 || chunk > DMA_CHUNK_FRAMES)
        chunk = DMA_CHUNK_FRAMES;
    if (n > chunk)
        n = chunk;
    if (n == 0)
        return;

    uint32_t src = src_base + ((uint32_t)ard << 2);   // 4 bytes per frame
    uint16_t dst = IPC_RING_ADDR + ring_wr * 2;

    if (CTRL_REF(CTRL_DMA_MODE))
    {
        // Exclusive mode: top up the I2S FIFO, then copy and wait, so no
        // BTDMP write ever happens while the DMA runs. Hardware tests showed
        // fewer clicks with shorter copies although the loop never ran late,
        // which points at FIFO writes being disturbed during DMA.
        dsp_fill_output();
        uint32_t t0 = HW_TIMER_READ();
        if (HW_DMA_START(src, dst, n * 2) != 0)
            return;   // AHBM busy: retry on the next pass
        for (uint16_t spin = 0; HW_DMA_BUSY() && spin < 60000; spin++)
            ;
        uint16_t us = elapsed_us(t0, HW_TIMER_READ());
        HW_DMA_DONE();
        if (us > dma_max)
        {
            dma_max = us;
            CTRL_REF(CTRL_DMA_MAX) = dma_max;
        }
        ring_wr = (ring_wr + n) & RING_MASK;
        ard = ard + n;
        publish_positions();
        return;
    }

    // Overlapped mode: start and return; completion is picked up above.
    // Busy AHBM: not an error, retried on the next loop pass.
    if (HW_DMA_START(src, dst, n * 2) == 0)
    {
        dma_busy = 1;
        dma_frames = n;
    }
}

static void execute(uint16_t cmd, uint16_t seq)
{
    if (cmd == DSP_CMD_PLAY)
    {
        if (state == DSP_STATE_STOPPED)
        {
            fade = 0;
            starved = 1;
        }
        // From FADING, reverse direction from the current fade level.
        state = DSP_STATE_PLAYING;
        pending_cmd = DSP_CMD_NONE;
        update_eff();
        CTRL_REF(CTRL_ACK) = seq;
    }
    else if (cmd == DSP_CMD_PAUSE || cmd == DSP_CMD_FLUSH)
    {
        pending_cmd = cmd;
        pending_seq = seq;
        if (state == DSP_STATE_STOPPED || fade == 0)
            finish_fade_out();
        else
            state = DSP_STATE_FADING;
    }
    else
    {
        CTRL_REF(CTRL_ACK) = seq;
    }
}

void dsp_init(void)
{
    for (uint16_t i = 0; i < CTRL_WORDS; i++)
        CTRL_REF(i) = 0;
    for (uint16_t i = 0; i < RING_WORDS; i++)
        RING_REF(i) = 0;
    CTRL_REF(CTRL_GAIN) = GAIN_UNITY;
    CTRL_REF(CTRL_VERSION) = IPC_VERSION;
}

static uint16_t last_seq = 0;
static uint16_t last_peak_clear = 0;

// One pass of the command/gain/peak polling loop.
void dsp_poll(void)
{
    uint16_t seq = CTRL_REF(CTRL_CMD_SEQ);
    if (seq != last_seq)
    {
        last_seq = seq;
        execute(CTRL_REF(CTRL_CMD), seq);
    }

    uint16_t g = CTRL_REF(CTRL_GAIN);
    if (g > GAIN_UNITY)
        g = GAIN_UNITY;
    if (g != gain)
    {
        gain = g;
        update_eff();
    }

    uint16_t pc = CTRL_REF(CTRL_PEAK_CLEAR);
    if (pc != last_peak_clear)
    {
        last_peak_clear = pc;
        peak_l = 0;
        peak_r = 0;
        loop_max = 0;
        dma_max = 0;
    }
}

#ifndef HOST_TEST
int main(void)
{
    teakInit();
    dsp_init();

    // Configures BTDMP channel 0 for I2S output. Its interrupt is left
    // disabled at the CPU; the FIFO is serviced by polling below.
    btdmpSetupOutputSpeakers(0, 1);

    // L/R alignment. The FIFO feeds I2S slots L, R, L, R... and has no slot
    // status. The ARM9 stops the I2S clock before starting us and restarts it
    // after the handshake; I2S restarts with the left slot. Prime the stopped
    // transmitter with an even number of words so the first word it sends
    // (and every even one after it) is a left sample. The main loop always
    // writes whole frames and never lets the FIFO run dry, so this holds.
    btdmpDisableTransmit(0);
    btdmpFlushTransmitFifo(0);
    for (int i = 0; i < 16; i++)
        HW_FIFO_WRITE(0);
    btdmpEnableTransmit(0);

    apbpSendData(0, IPC_MAGIC);
    apbpSendData(1, IPC_CTRL_ADDR);
    apbpSendData(2, IPC_RING_ADDR);

    HW_TIMER_INIT();
    uint32_t last = HW_TIMER_READ();
    uint16_t loops = 0;
    while (1)
    {
        dsp_fill_output();
        dsp_pull();
        dsp_poll();
        CTRL_REF(CTRL_LOOPS) = ++loops;
        CTRL_REF(CTRL_HWSTAT) = HW_FIFO_STAT();

        // Longest pass, in ~us (timer ticks are 16 cycles at 134 MHz; >> 3
        // reads about 5% high). The I2S FIFO lasts 168 us (8 frames).
        uint32_t now = HW_TIMER_READ();
        uint16_t us = elapsed_us(last, now);
        last = now;
        if (us > loop_max)
        {
            loop_max = us;
            CTRL_REF(CTRL_LOOP_MAX) = loop_max;
        }
        if (us > 120 && state == DSP_STATE_PLAYING)
            CTRL_REF(CTRL_STALLS) = ++stalls;
    }

    return 0;
}
#endif
