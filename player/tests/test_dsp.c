// Host test of the Teak output stage (teak/source/main.c compiled with mocks).
//
// Simulates the BTDMP FIFO being drained at the I2S rate, the DSP loop
// refilling it and pulling from the ARM9 FIFO by (mock) DMA, and the ARM9
// writing its FIFO/control words. Checks the multiply decomposition
// exhaustively, bit-exact passthrough, fades, pause/resume continuity, flush,
// underrun accounting, DMA page rules and volume.

#define HOST_TEST
#include "../teak/source/main.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

volatile uint16_t mock_ctrl[CTRL_WORDS];
volatile int16_t mock_ring[RING_WORDS];

#define FIFO_WORDS 16
static int16_t fifo[FIFO_WORDS];
static int fifo_count;

int mock_fifo_full(void)
{
    return fifo_count >= FIFO_WORDS;
}

void mock_fifo_write(int16_t v)
{
    if (fifo_count >= FIFO_WORDS)
    {
        printf("FAIL: FIFO overflow\n");
        exit(1);
    }
    fifo[fifo_count++] = v;
}

// Mock ARM9 main RAM FIFO and DMA ----------------------------------------------
#define MOCK_BASE 0x02100000u
static int16_t arm_fifo[ARM_FIFO_FRAMES * 2];
static int dma_pending;
static long dma_starts, dma_bad;

int mock_dma_start(uint32_t src, uint16_t dst_word, uint16_t words)
{
    uint32_t off = src - MOCK_BASE;
    // Rules the real AHBM DMA needs: <= 512 words, within one 1 KB page,
    // destination inside the ring.
    if (words == 0 || words > 512 || (off >> 10) != ((off + words * 2 - 1) >> 10) ||
        dst_word < IPC_RING_ADDR || dst_word + words > IPC_RING_ADDR + RING_WORDS ||
        off + words * 2 > sizeof(arm_fifo))
        dma_bad++;
    for (uint16_t i = 0; i < words; i++)
        mock_ring[dst_word - IPC_RING_ADDR + i] = arm_fifo[off / 2 + i];
    dma_starts++;
    dma_pending = 2;   // Reports busy for a couple of polls
    return 0;
}

int mock_dma_busy(void)
{
    if (dma_pending)
    {
        dma_pending--;
        return 1;
    }
    return 0;
}

static int failures;
static void check(const char *what, int ok)
{
    printf("  %-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok)
        failures++;
}

// ARM9 side model -----------------------------------------------------------
static uint16_t awr;
static uint16_t cmd_seq;
static int32_t next_value;       // Source signal: a counter pattern

static int16_t source_sample(int32_t n, int ch)
{
    // Distinct, full-range values: easy to verify bit-exactness and order.
    return (int16_t)((n * 7919 + ch * 104729) & 0xFFFF);
}

// Appends frames to the ARM9 FIFO and publishes the write index.
static void fifo_fill(int frames)
{
    for (int i = 0; i < frames; i++)
    {
        if ((uint16_t)(awr - CTRL_REF(CTRL_ARD)) >= ARM_FIFO_FRAMES - 1)
            break;
        arm_fifo[awr * 2] = source_sample(next_value, 0);
        arm_fifo[awr * 2 + 1] = source_sample(next_value, 1);
        next_value++;
        awr++;
    }
    CTRL_REF(CTRL_AWR) = awr;
}

static void command(uint16_t cmd)
{
    CTRL_REF(CTRL_CMD) = cmd;
    CTRL_REF(CTRL_CMD_SEQ) = ++cmd_seq;
    dsp_poll();
}

// Output capture --------------------------------------------------------------
#define CAP_MAX 200000
static int16_t cap[CAP_MAX][2];
static int cap_n;

// Runs 'frames' I2S frames: the hardware drains one frame per tick; the DSP
// loop refills the FIFO when it is at most half full and advances the DMA.
static void run(int frames)
{
    for (int f = 0; f < frames; f++)
    {
        if (fifo_count <= FIFO_WORDS / 2)
            dsp_fill_output();
        dsp_pull();
        if (fifo_count < 2)
        {
            printf("FAIL: FIFO starved (loop did not refill)\n");
            exit(1);
        }
        if (cap_n < CAP_MAX)
        {
            cap[cap_n][0] = fifo[0];
            cap[cap_n][1] = fifo[1];
            cap_n++;
        }
        memmove(fifo, fifo + 2, (fifo_count - 2) * sizeof(int16_t));
        fifo_count -= 2;
        if (f % 64 == 0)
            dsp_poll();
    }
}

static void reset_all(void)
{
    memset((void *)mock_ctrl, 0, sizeof(mock_ctrl));
    fifo_count = 0;
    cap_n = 0;
    awr = 0;
    ring_wr = 0;
    ard = 0;
    src_base = 0;
    dma_busy = 0;
    dma_pending = 0;
    cmd_seq = 0;
    next_value = 0;
    state = DSP_STATE_STOPPED;
    pending_cmd = DSP_CMD_NONE;
    fade = 0;
    gain = GAIN_UNITY;
    starved = 1;
    rd = 0;
    underruns = 0;
    last_seq = 0;
    last_peak_clear = 0;
    out_idx = 0;
    win_active = 0;
    idx_err = 0;
    dsp_init();
    update_eff();
    CTRL_REF(CTRL_SRC_LO) = MOCK_BASE & 0xFFFF;
    CTRL_REF(CTRL_SRC_HI) = MOCK_BASE >> 16;
}

// Finds 'value frame n' in the capture (for continuity checks).
static int find_frame(int32_t n, int from)
{
    for (int i = from; i < cap_n; i++)
        if (cap[i][0] == source_sample(n, 0) && cap[i][1] == source_sample(n, 1))
            return i;
    return -1;
}

int main(void)
{
    printf("mul_s16_q15 (8-bit partial products for the Teak)\n");
    {
        long bad = 0;
        for (int32_t s = -32768; s <= 32767; s++)
        {
            static const uint16_t gs[] = { 0, 1, 2, 127, 128, 255, 256, 257, 4095,
                                           12345, 16384, 23198, 29205, 32766, 32767 };
            for (unsigned i = 0; i < sizeof(gs) / sizeof(gs[0]); i++)
                if (mul_s16_q15((int16_t)s, gs[i]) != s * (int32_t)gs[i])
                    bad++;
        }
        for (int32_t g = 0; g <= 32767; g++)
        {
            static const int16_t ss[] = { -32768, -32767, -256, -255, -129, -128, -1, 0,
                                          1, 127, 128, 255, 256, 12345, 32767 };
            for (unsigned i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
                if (mul_s16_q15(ss[i], (uint16_t)g) != ss[i] * g)
                    bad++;
        }
        srand(1);
        for (int i = 0; i < 20000000; i++)
        {
            int16_t s = (int16_t)(rand() & 0xFFFF);
            uint16_t g = rand() & 0x7FFF;
            if (mul_s16_q15(s, g) != (int32_t)s * g)
                bad++;
        }
        check("exact for all s x 15 gains, all g x 15 s, 20M random", bad == 0);
    }

    printf("Start: stopped -> play\n");
    reset_all();
    fifo_fill(RING_FRAMES + 2000);
    run(1000);
    int silent = 1;
    for (int i = 0; i < cap_n; i++)
        silent &= cap[i][0] == 0 && cap[i][1] == 0;
    check("silence and no consumption while stopped", silent && CTRL_REF(CTRL_RD) == 0);
    check("ring prefilled by DMA while stopped (full)", CTRL_REF(CTRL_LEVEL) == RING_FRAMES - 1);

    cap_n = 0;
    command(DSP_CMD_PLAY);
    check("PLAY acknowledged", CTRL_REF(CTRL_ACK) == cmd_seq);
    run(3000);
    // After the fade-in (FADE_FRAMES), output must equal the source exactly.
    int first = find_frame(FADE_FRAMES + 8, 0);
    int exact = first >= 0;
    for (int i = first; exact && i < cap_n; i++)
    {
        int32_t n = FADE_FRAMES + 8 + (i - first);
        exact = cap[i][0] == source_sample(n, 0) && cap[i][1] == source_sample(n, 1);
    }
    check("bit-exact passthrough after fade-in at unity gain", exact);
    // Fade-in: |output| never exceeds |source|.
    int fade_ok = 1;
    for (int i = 0; i < first; i++)
    {
        int32_t n = i - (first - (FADE_FRAMES + 8));
        if (n < 0)
            continue;
        int32_t src = source_sample(n, 0);
        if (abs(cap[i][0]) > abs(src) + 1)
            fade_ok = 0;
    }
    check("fade-in never exceeds the source level", fade_ok);

    printf("Pause / resume continuity\n");
    fifo_fill(RING_FRAMES);
    command(DSP_CMD_PAUSE);
    int pause_at = cap_n;
    run(FADE_FRAMES + 200);
    check("PAUSE acknowledged after fade-out", CTRL_REF(CTRL_ACK) == cmd_seq);
    uint16_t rd_paused = CTRL_REF(CTRL_RD);
    int zeros = 1;
    for (int i = pause_at + FADE_FRAMES + 20; i < cap_n; i++)
        zeros &= cap[i][0] == 0 && cap[i][1] == 0;
    check("silence after pause fade-out", zeros);
    run(500);
    check("ring not consumed while paused", CTRL_REF(CTRL_RD) == rd_paused);
    // Fewer than RING_FRAMES frames have been consumed so far, so the read
    // position equals the source frame number. After resume, playback must
    // continue with exactly that frame (allowing for the few silent frames
    // already queued in the hardware FIFO).
    int32_t expect_next = (int32_t)rd_paused;
    command(DSP_CMD_PLAY);
    int resume_at = cap_n;
    run(FADE_FRAMES + 500);
    int idx = find_frame(expect_next + FADE_FRAMES + 20, resume_at);
    int lag = idx - (resume_at + FADE_FRAMES + 20);
    check("resume continues from the pause position (no skip/repeat)",
          idx >= 0 && lag >= 0 && lag <= FIFO_WORDS / 2);

    printf("Flush\n");
    command(DSP_CMD_FLUSH);
    run(FADE_FRAMES + 50);
    check("FLUSH acknowledged", CTRL_REF(CTRL_ACK) == cmd_seq);
    check("ring empty after flush", CTRL_REF(CTRL_LEVEL) == 0);
    check("ARM9 FIFO dropped after flush (ARD == AWR)", CTRL_REF(CTRL_ARD) == awr);
    check("state STOPPED after flush", CTRL_REF(CTRL_STATE) == DSP_STATE_STOPPED);

    printf("Underruns\n");
    uint16_t u0 = CTRL_REF(CTRL_UNDERRUNS);
    command(DSP_CMD_PLAY);
    run(100);
    check("empty ring right after PLAY is not an underrun", CTRL_REF(CTRL_UNDERRUNS) == u0);
    fifo_fill(500);
    run(1000);
    check("ring running dry mid-stream counts one underrun", CTRL_REF(CTRL_UNDERRUNS) == u0 + 1);
    CTRL_REF(CTRL_EOS) = 1;
    fifo_fill(500);
    run(1000);
    check("with EOS set, running dry is not an underrun", CTRL_REF(CTRL_UNDERRUNS) == u0 + 1);
    CTRL_REF(CTRL_EOS) = 0;

    printf("Volume\n");
    CTRL_REF(CTRL_GAIN) = 16384;   // -6.02 dB
    dsp_poll();
    fifo_fill(4000);
    int vstart = cap_n;
    run(3000);
    // Full-range source at half gain: output peaks near 16384, never above.
    int32_t vmax = 0;
    for (int i = vstart + 100; i < cap_n; i++)
    {
        int32_t a = abs(cap[i][0]);
        if (a > vmax)
            vmax = a;
    }
    check("gain 0.5 bounds the output to about half scale", vmax > 15000 && vmax <= 16385);
    // Direct check on the scale() path: half gain within +/-1 LSB (dither).
    int vol_ok = 1;
    eff = 16384;
    for (int32_t s = -32768; s <= 32767; s += 7)
    {
        int16_t o = scale((int16_t)s);
        int32_t ideal = (s * 16384) >> 15;
        if (abs(o - ideal) > 1)
            vol_ok = 0;
    }
    check("gain 0.5 within +/-1 LSB of ideal (TPDF dither)", vol_ok);
    CTRL_REF(CTRL_GAIN) = GAIN_UNITY;
    dsp_poll();
    check("unity gain restores bit-exact mode", gain == GAIN_UNITY);

    printf("DMA\n");
    printf("  %ld copies started\n", dma_starts);
    check("every DMA within one 1 KB page, <= 512 words, inside the ring", dma_bad == 0);

    printf("Long run across FIFO/ring wraparound (exclusive DMA mode)\n");
    reset_all();
    CTRL_REF(CTRL_DMA_MODE) = 1;
    CTRL_REF(CTRL_DMA_CHUNK) = 32;
    command(DSP_CMD_PLAY);
    long seen = 0;
    int ok_long = 1;
    int32_t expect = -1;
    for (int blk = 0; blk < 200; blk++)
    {
        fifo_fill(1000);
        cap_n = 0;
        run(1000);
        for (int i = 0; i < cap_n; i++)
        {
            if (expect < 0)
            {
                // Locate the first fully faded-in frame once.
                if (seen++ < FADE_FRAMES + 16)
                    continue;
                for (int32_t n = 0; n < 4096; n++)
                    if (cap[i][0] == source_sample(n, 0) && cap[i][1] == source_sample(n, 1))
                    {
                        expect = n;
                        break;
                    }
                if (expect < 0)
                    continue;
            }
            if (cap[i][0] != source_sample(expect, 0) || cap[i][1] != source_sample(expect, 1))
                ok_long = 0;
            expect++;
        }
    }
    check("200k frames through wraparounds: continuous and bit-exact", ok_long && expect > 190000);
    check("no underruns when the ARM9 keeps up", CTRL_REF(CTRL_UNDERRUNS) == 0);
    check("DMA rules held during the long run", dma_bad == 0);
    check("ring position always matched the ARM9 index", idx_err == 0);
    check("output windows published (seqlock even)", out_seq > 0 && (out_seq & 1) == 0);

    printf(failures ? "\n%d FAILURES\n" : "\nALL PASS\n", failures);
    return failures ? 1 : 0;
}
