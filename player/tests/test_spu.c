// Host simulation of the SPU output backend (arm9/source/audio_out.c).
//
// Models the sample clock shared by the SPU channels and the ARM9 timers,
// fill IRQs with random latency, and an SPU that plays the rings at the
// (optionally offset) true position. The input frames encode their index
// (L = n, R = 0x7FFF - n, mod 32768), so every unity-gain output frame tells
// which input frame it is; the checks verify order, gaps and accounting.
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

#define MUSIC_TEST_SPU 1
#include "../arm9/source/audio_out.c"
#include "../common/watch.h"
uint64_t spu_test_flush;

// --- Simulated hardware -----------------------------------------------------

static uint64_t sim_t;              // Sample clock
static int64_t timer_t0 = -1;       // Sample at which timer 2 was enabled
static int pos_offset;              // SPU position minus timer position
static bool spu_on;
static void (*isr_fn)(void);
static bool isr_en;
static uint64_t isr_due = UINT64_MAX;
static int jitter_max;              // Max IRQ latency, samples
static int64_t delay_once_at = -1;  // Period boundary that gets a long delay
static int delay_once;
static bool reply_pending;
static uint32_t reply;

#define OUT_MAX (48000 * 40)
static int16_t out_l[OUT_MAX], out_r[OUT_MAX];
static size_t out_n;

uint16_t mock_timer_cr[4];
static uint16_t td[4];

static void sync_timers(void)
{
    bool on = mock_timer_cr[2] & TIMER_ENABLE;
    if (on && timer_t0 < 0)
        timer_t0 = (int64_t)sim_t;
    else if (!on)
        timer_t0 = -1;
}

// Timers 0 + 1: the free-running bus cycle counter (cpuStartTiming(0)),
// started so that it wraps 32 bits a few seconds into every test.
#define CYCLES_BASE (0xFFFFFFFFu - 3u * 47605u * SPU_CYCLES)

uint16_t *mock_timer_data(int n)
{
    sync_timers();
    if (n == 0 || n == 1)
    {
        uint32_t c = CYCLES_BASE + (uint32_t)(sim_t * SPU_CYCLES);
        td[0] = (uint16_t)c;
        td[1] = (uint16_t)(c >> 16);
    }
    if (timer_t0 >= 0 && n == 2)
    {
        uint64_t ticks = (sim_t - (uint64_t)timer_t0) * SPU_TICKS;
        td[2] = (uint16_t)(SPU_RELOAD + ticks % (SPU_PERIOD * SPU_TICKS));
    }
    return &td[n];
}

void irqSet(uint32_t irq, void (*fn)(void)) { (void)irq; isr_fn = fn; }
void irqEnable(uint32_t irq) { (void)irq; isr_en = true; }
void irqDisable(uint32_t irq) { (void)irq; isr_en = false; }

bool fifoSendDatamsg(int ch, int bytes, u8 *data)
{
    (void)ch;
    spu_msg_t m;
    if (bytes != sizeof(m))
        return false;
    memcpy(&m, data, sizeof(m));
    spu_on = m.cmd == SPU_CMD_START;
    if (spu_on && (m.words != SPU_RING / 2 || m.timer != 352))
    {
        printf("FAIL: bad start message\n");
        exit(1);
    }
    reply = m.cmd;
    reply_pending = true;
    return true;
}

bool fifoCheckValue32(int ch) { (void)ch; return reply_pending; }
uint32_t fifoGetValue32(int ch) { (void)ch; reply_pending = false; return reply; }

static void run(int samples)
{
    for (int i = 0; i < samples; i++)
    {
        sync_timers();
        if (timer_t0 >= 0)
        {
            uint64_t el = sim_t - (uint64_t)timer_t0;
            if (el > 0 && el % SPU_PERIOD == 0 && isr_due == UINT64_MAX)
            {
                int lat = jitter_max ? rand() % (jitter_max + 1) : 0;
                if ((int64_t)(el / SPU_PERIOD) == delay_once_at)
                    lat = delay_once;
                isr_due = sim_t + lat;
            }
            if (isr_due == sim_t)
            {
                isr_due = UINT64_MAX;
                if (isr_en && isr_fn)
                    isr_fn();
            }
            if (spu_on)
            {
                int64_t p = (int64_t)el + pos_offset;
                uint32_t ri = p >= 0 ? (uint32_t)p & (SPU_RING - 1) : 0;
                if (out_n < OUT_MAX)
                {
                    out_l[out_n] = p >= 0 ? spu_left[ri] : 0;
                    out_r[out_n] = p >= 0 ? spu_right[ri] : 0;
                    out_n++;
                }
            }
        }
        sim_t++;
    }
}

void swiWaitForVBlank(void)
{
    run(798);
}

// --- Test driver --------------------------------------------------------------

static uint32_t gen;            // Next input frame index
static uint32_t gen_end;        // Stop feeding here

static void feed(void)
{
    static int16_t buf[2048 * 2];
    while (gen < gen_end)
    {
        uint32_t space = audio_fifo_space();
        uint32_t n = gen_end - gen;
        if (n > 2048)
            n = 2048;
        if (n > space)
            n = space;
        if (n == 0)
            return;
        for (uint32_t i = 0; i < n; i++)
        {
            int16_t l = (int16_t)((gen + i) & 0x7FFF);
            buf[2 * i] = l;
            buf[2 * i + 1] = (int16_t)(0x7FFF - l);
        }
        audio_fifo_write(buf, n);
        gen += n;
    }
}

static void frames(int vblanks)
{
    for (int i = 0; i < vblanks; i++)
    {
        swiWaitForVBlank();
        feed();
    }
}

static bool is_exact(size_t i)
{
    return out_l[i] >= 0 && out_l[i] + out_r[i] == 0x7FFF;
}

typedef struct {
    int jumps;
    int32_t jump[8];            // Index step at each discontinuity
    uint32_t first, last;       // First/last exact index (mod 32768)
    size_t n_exact;
    size_t first_at, last_at;
} scan_t;

static scan_t scan(size_t from, size_t to)
{
    scan_t s = { 0 };
    bool have = false;
    uint32_t prev = 0;
    for (size_t i = from; i < to; i++)
    {
        if (!is_exact(i))
            continue;
        uint32_t v = (uint32_t)out_l[i];
        if (!have)
        {
            s.first = v;
            s.first_at = i;
            have = true;
        }
        else if (((prev + 1) & 0x7FFF) != v)
        {
            if (s.jumps < 8)
                s.jump[s.jumps] = (int32_t)((v - prev) & 0x7FFF);
            s.jumps++;
        }
        prev = v;
        s.last = v;
        s.last_at = i;
        s.n_exact++;
    }
    return s;
}

static int failures;

static void check(bool ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failures++;
}

static void reset_world(int offset, int jitter)
{
    sim_t = 0;
    timer_t0 = -1;
    pos_offset = offset;
    jitter_max = jitter;
    delay_once_at = -1;
    isr_due = UINT64_MAX;
    out_n = 0;
    gen = 0;
    gen_end = UINT32_MAX;
    spu_underruns = spu_late = 0;
    memset(mock_timer_cr, 0, sizeof(mock_timer_cr));
    char err[128];
    if (!audio_init(err, sizeof(err)))
    {
        printf("FAIL: audio_init: %s\n", err);
        exit(1);
    }
    audio_set_eos(false);
}

static void start_playback(void)
{
    while (audio_fifo_level() < 24000)
        feed();
    audio_play();
}

static void test_continuous(int offset, int jitter)
{
    printf("continuous, offset %d, jitter %d\n", offset, jitter);
    reset_world(offset, jitter);
    frames(10);
    size_t mark = out_n;
    start_playback();
    frames(600);    // 10 s

    scan_t s = scan(mark, out_n);
    check(s.first == FADE_FRAMES, "first exact frame follows the 256-frame fade-in");
    check(s.jumps == 0, "no discontinuity");
    check(s.last_at + 1 == out_n && s.n_exact == s.last_at - s.first_at + 1,
          "every frame after the fade-in is exact");
    check(spu_late == 0 && spu_underruns == 0, "no late IRQ, no underrun");
    int64_t played = (int64_t)audio_frames_played();
    int64_t err = ((played - (int64_t)s.last - 1) % 32768 + 32768 + 16384) % 32768 - 16384;
    printf("       frames_played error %lld (offset %d)\n", (long long)err, offset);
    check(err >= -offset - 2 && err <= -offset + 2, "frames_played tracks the output");
}

static void test_pause(void)
{
    printf("pause / resume\n");
    reset_world(0, 300);
    start_playback();
    frames(120);
    audio_pause();
    frames(60);
    size_t quiet_from = out_n - 30000, quiet_to = out_n;
    audio_play();
    frames(120);

    scan_t s = scan(0, out_n);
    check(s.jumps == 1, "exactly one discontinuity");
    printf("       jump %d\n", (int)s.jump[0]);
    check(s.jump[0] == 1 + 2 * FADE_FRAMES, "resume continues after the fade-out frames");
    bool quiet = true;
    for (size_t i = quiet_from; i < quiet_to; i++)
        if (out_l[i] != 0 || out_r[i] != 0)
            quiet = false;
    check(quiet, "silence while paused");
    check(spu_late == 0 && spu_underruns == 0, "no late IRQ, no underrun");

    // Fades: l + r = k * 0x7FFF must fall (fade-out) and rise (fade-in)
    // smoothly, one step of ~128 per frame.
    size_t i = 0;
    while (!is_exact(i))
        i++;
    size_t pause_at = 0;
    for (size_t j = i; j < out_n && !pause_at; j++)
        if (!is_exact(j))
            pause_at = j;
    bool smooth = true;
    int prev = 0x7FFF;
    for (size_t j = pause_at; j < pause_at + FADE_FRAMES; j++)
    {
        int v = out_l[j] + out_r[j];
        if (v > prev + 2 || v < prev - 256)
            smooth = false;
        prev = v;
    }
    check(smooth && prev < 200, "fade-out is a smooth ramp to silence");
}

static void test_gain(void)
{
    printf("volume -6 dB\n");
    reset_world(0, 300);
    audio_set_gain(16384);
    start_playback();
    frames(60);
    size_t i = 0;
    while (out_l[i] == 0 && out_r[i] == 0)
        i++;
    bool ok = true;
    long sum = 0, cnt = 0;
    for (size_t j = i + FADE_FRAMES; j < out_n; j++)
    {
        int v = out_l[j] + out_r[j];    // 0x7FFF / 2 +- dither
        if (v < 16381 || v > 16386)
            ok = false;
        sum += v;
        cnt++;
    }
    printf("       mean l+r %.3f (ideal 16383.5)\n", (double)sum / cnt);
    check(ok, "scaled by 1/2 within the dither range");
    audio_set_gain(GAIN_UNITY);
}

static void test_flush(void)
{
    printf("flush / new stream\n");
    reset_world(0, 300);
    start_playback();
    frames(120);
    audio_flush();
    uint64_t w = audio_frames_written();
    gen = 20000;
    size_t mark = out_n;
    start_playback();
    frames(120);

    // The old stream plays on for SPU_MARGIN frames, then fades out over
    // FADE_FRAMES; the new one fades in right after.
    scan_t tail = scan(mark, mark + SPU_MARGIN + FADE_FRAMES);
    check(tail.n_exact == SPU_MARGIN && tail.jumps == 0 && tail.last_at == mark + SPU_MARGIN - 1,
          "old stream: 512 more frames, then its fade-out");
    scan_t s = scan(mark + SPU_MARGIN + FADE_FRAMES, out_n);
    check(s.first == 20000 + FADE_FRAMES && s.first_at == mark + SPU_MARGIN + 2 * FADE_FRAMES,
          "new stream starts at its first frame (after fade-in)");
    check(s.jumps == 0, "new stream continuous, no old frames");
    check(audio_frames_written() - w == gen - 20000, "written count restarts after the flush");
}

static void test_movie_handoff(void)
{
    printf("music / movie / music, both FIFO ranges wrap\n");
    reset_world(0, 80);
    start_playback();
    frames(120);
    uint64_t end = audio_frames_written();
    check(!audio_retain(end), "cannot borrow from a live SPU");
    audio_flush();
    uint64_t first = audio_frames_written(), shift = 0;
    check(!audio_retain(first) && !audio_retain(first + ARM_FIFO_FRAMES),
          "no empty or out of range snapshot");
    audio_pending_t *copy = audio_retain(end);
    check(copy && copy->count == end - first && copy->count > audio_fifo_space(),
          "snapshot includes frames returned by SPU into the FIFO guard");
    if (!copy) return;
    // Overwrite an entire FIFO, even the old samples behind the write head.
    gen = 13900;
    start_playback();
    frames(163);
    check(!audio_requeue(copy, &shift), "no restore while a movie is running");
    audio_pause();
    audio_flush();
    uint64_t base = audio_frames_written();
    check(audio_requeue(copy, &shift) && shift == base - first &&
          base - first > ARM_FIFO_FRAMES && audio_frames_written() == end + shift,
          "music timeline skips only the movie");
    free(copy);
    bool exact = true;
    for (uint32_t i = 0; i < audio_fifo_level(); ++i)
    {
        uint32_t l = (first + i) & 0x7FFF;
        if (pcm_fifo[(fifo_rd+i)&(ARM_FIFO_FRAMES-1)] != (l | ((0x7FFF-l)<<16)))
            exact = false;
    }
    check(exact, "all pending stereo samples restored at a different ring offset");
    gen = end;
    size_t mark = out_n;
    audio_play();
    frames(130);
    scan_t s = scan(mark + SPU_MARGIN + FADE_FRAMES, out_n);
    check(s.first == ((first + FADE_FRAMES) & 0x7FFF) && s.n_exact > end - first &&
          s.jumps == 0 && !spu_underruns, "handoff crosses back into fresh PCM without a skip");
}

static void test_underrun(void)
{
    printf("underrun and recovery\n");
    reset_world(0, 300);
    start_playback();
    frames(60);
    audio_reset_min();
    audio_status_t status = {0};
    audio_status_t probe;
    audio_inspect(&probe);
    audio_get_status(&status);
    check(probe.peak_l && probe.peak_r && probe.peak_l==status.peak_l &&
          probe.peak_r==status.peak_r,"log sampling leaves the meter intact");
    audio_inspect(&probe);
    check(!probe.peak_l && !probe.peak_r,"display alone resets peaks");
    check(status.fifo_min == UINT32_MAX, "reset begins a new interval");
    check(audio_take_window_min() != UINT32_MAX, "sampling independent of interval reset");
    check(audio_take_window_min() == UINT32_MAX, "unobserved tick has no minimum");
    frames(1);
    audio_get_status(&status);
    check(status.fifo_min > 0 && status.fifo_min <= status.fifo_level, "active refill minimum");
    gen_end = gen;          // Stop feeding
    frames(120);
    check(spu_underruns == 1, "one underrun counted");
    audio_get_status(&status);
    check(status.fifo_min == 0, "starvation captured between UI redraws");
    check(audio_take_window_min() == 0, "log window captures true starvation");
    audio_inspect(&probe);
    check(probe.fifo_min == 0, "interval minimum survives log tick");
    size_t last=SPU_MARGIN+gen_end;
    uint32_t stopped=gen_end;
    bool exact=last+FADE_FRAMES<out_n;
    for (size_t i=0;i<FADE_FRAMES;i++)
    {
        int j=last-FADE_FRAMES+i, src=(stopped-FADE_FRAMES+i)&32767;
        double k=(FADE_FRAMES-1-i)/(double)FADE_FRAMES;
        if (fabs(out_l[j]-src*k)>1.51 || fabs(out_r[j]-(32767-src)*k)>1.51) exact=false;
    }
    check(exact && !out_l[last-1] && !out_r[last-1],"every remaining input frame ramps to silence before the gap");
    size_t mark=out_n;
    gen_end = UINT32_MAX;
    frames(120);
    scan_t s = scan(0, out_n);
    scan_t after=scan(mark,out_n);
    check(s.jumps == 1 && s.jump[0] == 1 + 2*FADE_FRAMES && after.first==((stopped+FADE_FRAMES)&32767),
          "no source frames skipped between fade-out and recovery ramp");
    exact=after.n_exact && after.first_at>=mark+FADE_FRAMES;
    for (size_t i=0;exact && i<FADE_FRAMES;i++)
    {
        int j=after.first_at-FADE_FRAMES+i, src=(stopped+i)&32767;
        double k=i/(double)FADE_FRAMES;
        if (fabs(out_l[j]-src*k)>1.51 || fabs(out_r[j]-(32767-src)*k)>1.51) exact=false;
    }
    check(exact,"recovery ramp starts with the next real source frame");
}

static void test_eos(void)
{
    printf("end of stream\n");
    reset_world(0, 300);
    gen_end = 100000;
    start_playback();
    audio_set_eos(true);
    audio_reset_min();
    frames(300);
    check(fifo_min == UINT32_MAX, "intentional drain excluded from minimum");
    check(spu_underruns == 0, "no underrun at end of stream");
    check(audio_frames_played() == audio_frames_written(), "played == written at the end");
    scan_t s = scan(0, out_n);
    check(s.last == ((gen_end - 1) & 0x7FFF) && s.jumps == 0, "last frame played, in order");
}

static void test_snapshot(void)
{
    static int16_t stereo[2048], mono[1024];
    reset_world(0, 300);
    check(!audio_peek_stereo(NULL, 1) && !audio_peek_stereo(stereo, 4097), "reject invalid peek");
    start_playback();
    bool stable = true;
    for (int f=0; f<200; f++)
    {
        frames(1);
        unsigned rd=fifo_rd, wr=fifo_wr;
        uint64_t start=audio_frames_played();
        if (!audio_peek_stereo(stereo,1024) || !audio_peek(mono,1024)) {stable=false;break;}
        if (rd!=fifo_rd || wr!=fifo_wr || audio_frames_played()!=start) stable=false;
        for(int i=0;i<1024;i++)
        {
            int v=(start+i)&0x7fff;
            if (stereo[i*2]!=v || stereo[i*2+1]!=0x7fff-v || mono[i]!=16383) stable=false;
        }
    }
    check(stable, "stereo analysis snapshot matches audible cursor across wraps and never consumes frames");
}

static void test_long_clock(void)
{
    printf("sample and FIFO counter rollover\n");
    reset_world(0, 120);
    // Inject elapsed whole rings so the simulated physical ring still agrees.
    const uint32_t elapsed = 0u - 2u * SPU_RING;
    spu_samples += elapsed;
    spu_wr += elapsed;
    spu_audible_end = elapsed;
    fifo_wr = fifo_rd = elapsed;
    total_written = total_pushed = elapsed;
    start_playback();
    frames(150);
    scan_t s = scan(0, out_n);
    check(!s.jumps && s.n_exact + SPU_MARGIN + FADE_FRAMES == out_n,
          "stereo remains continuous across both 32-bit rollovers");
    check(audio_frames_played() == (uint64_t)elapsed + out_n - SPU_MARGIN &&
          audio_frames_written() == (uint64_t)elapsed + gen, "64-bit play time and written count");

    reset_world(0, 0);
    const uint32_t idle = 0x80000000u + SPU_RING;
    spu_samples += idle;
    spu_wr += idle;
    check(backend_level() == 0, "stale endpoint after 12.5h idle is silent");
    run(2 * SPU_PERIOD);
    audio_pause();
    check(fifo_rd == fifo_wr && total_pushed == 0 && spu_audible_end != 0,
          "pause after idle returns no phantom samples");
    size_t mark = out_n;
    start_playback();
    frames(60);
    s = scan(mark, out_n);
    check(!s.jumps && s.first == FADE_FRAMES &&
          audio_frames_played() == out_n - mark - SPU_MARGIN, "resume after idle");
}

static void test_brief_stall(void)
{
    printf("reclaim queued silence\n");
    reset_world(0,0);
    start_playback();
    frames(30);
    gen_end=gen;
    // Stop producing until the *input* FIFO really runs out. The SPU has
    // 4096 frames of lookahead, still enough to bridge a 24ms pause.
    while (!spu_starved) run(SPU_PERIOD);
    run(4*SPU_PERIOD);
    uint64_t before=audio_frames_played();
    gen_end=UINT32_MAX;
    feed();
    run(2*SPU_PERIOD);
    check(audio_frames_played()-before==2*SPU_PERIOD,"short stall does not alter the sample clock");
    frames(30);
    scan_t s=scan(0,out_n);
    check(!s.jumps && s.n_exact==out_n-FADE_FRAMES-SPU_MARGIN && s.last_at==out_n-1,
          "short stall recovered with bit-exact continuous output");
}

static void test_position_silence(void)
{
    printf("real frames across queued silence\n");
    reset_world(0,0);
    start_playback();
    frames(45);
    audio_pause();
    frames(10);
    uint64_t paused=audio_frames_played();
    audio_play();
    int64_t jump=(int64_t)(audio_frames_played()-paused);
    printf("       resume clock delta %lld\n",(long long)jump);
    check(jump==0,"queued startup silence never rewinds the media clock");
    gen_end=gen;
    frames(120);
    uint64_t drained=audio_frames_played();
    check(drained==audio_frames_written(),"all input consumed before a long stall");
    gen_end=UINT32_MAX;
    feed();
    run(SPU_PERIOD+1);
    uint64_t recovered=audio_frames_played();
    printf("       recovery clock delta %lld\n",(long long)(recovered-drained));
    check(recovered>=drained && recovered<=drained+SPU_PERIOD+1,"recovery clock monotonic");
    audio_pause();
    check(total_pushed>=drained && fifo_wr-fifo_rd<=ARM_FIFO_FRAMES,
          "pausing during recovery cannot return silent frames to the FIFO");
}

static void test_gain_edges(void)
{
    printf("volume and mute edges\n");
    reset_world(0,0);
    audio_set_gain(GAIN_UNITY);
    start_playback();
    frames(18);
    size_t mark=out_n;
    audio_set_gain(0);
    frames(15);
    unsigned largest=0, noise=0;
    for (size_t i=mark+1;i<out_n;i++)
    {
        int diff=abs(out_l[i]+out_r[i]-out_l[i-1]-out_r[i-1]);
        if (diff>(int)largest) largest=diff;
        if (i>=mark+SPU_LEAD+FADE_FRAMES && (out_l[i] || out_r[i])) noise++;
    }
    printf("       largest combined-channel step %u, nonzero muted frames %u\n",largest,noise);
    check(!noise,"digital mute stays exactly zero");
    check(largest<=134,"gain target ramps down smoothly");
    mark=out_n;
    audio_set_gain(GAIN_UNITY);
    frames(15);
    largest=0;
    for (size_t i=mark+1;i<out_n;i++)
    {
        unsigned diff=abs(out_l[i]+out_r[i]-out_l[i-1]-out_r[i-1]);
        if (diff>largest) largest=diff;
    }
    check(largest<=134 && is_exact(out_n-1),"gain target ramps back to exact unity");
}
static void test_publication(void)
{
    reset_world(0,0);
    spu_test_flush=0;
    gen_end=3333;
    feed();
    check(fifo_wr==gen_end && !spu_test_flush,"SPU input FIFO is CPU-only");
    audio_play();
    check(spu_test_flush>=gen_end*4,"both hardware rings still get written back");
    reset_world(0,0);
    backend=AUDIO_BACKEND_DSP;
    fifo_wr=fifo_rd=ARM_FIFO_FRAMES-123;
    spu_test_flush=0;
    gen_end=3333;
    feed();
    check(spu_test_flush==gen_end*4,"cross-processor DSP input publication includes wrapped buffers");
}

static void test_silence_cost(void)
{
    reset_world(0,0);
    start_playback();
    frames(21);
    audio_pause();
    run(SPU_RING+SPU_LEAD);
    spu_test_flush=0;
    size_t mark=out_n;
    uint32_t before=isr_ticks;
    run(2*47605);
    bool quiet=*beat==isr_ticks && beat==beat_line;
    for (size_t i=mark;i<out_n;i++) if (out_l[i] || out_r[i]) quiet=false;
    check(quiet && spu_test_flush==0 && isr_ticks-before>=398,
          "silent pause keeps the IRQ alive with no ring writeback");
    audio_play();
    frames(5);
    check(spu_test_flush>0 && is_exact(out_n-1),"output restarts after idle suppression");
}

static void test_interrupted_clock(void)
{
    reset_world(0,139);
    audio_set_gain(GAIN_UNITY);
    bool ok=true;
    uint64_t previous=0;
    unsigned pulses=0;
    for (unsigned n=0;n<20000;n++)
    {
        uint32_t r=rand();
        switch (r%11)
        {
            case 0: audio_pause(); break;
            case 1: audio_flush(); gen=audio_frames_written(); break;
            case 2: case 3: audio_play(); break;
            case 4: audio_set_gain(r%32769); break;
            default:
                gen_end=gen+(r>>8)%330;
                feed();
                break;
        }
        unsigned elapsed=(r>>16)%340;
        run(elapsed);
        uint64_t now=audio_frames_played();
        if (now<previous || now>previous+elapsed || now>audio_frames_written() ||
            fifo_wr-fifo_rd>=ARM_FIFO_FRAMES || gap_count>SPU_MARGIN)
        {
            printf("       event %u previous=%llu actual=%llu elapsed=%u wr-rd=%u gaps=%u\n",n,
                   (unsigned long long)previous,(unsigned long long)now,elapsed,fifo_wr-fifo_rd,gap_count);
            ok=false;
            break;
        }
        previous=now;
        int16_t samples[2];
        if (audio_peek_stereo(samples,1))
        {
            if (samples[0]!=(int16_t)(now&32767) || samples[0]+samples[1]!=32767) ok=false;
            pulses++;
        }
    }
    audio_set_gain(GAIN_UNITY);
    check(ok && pulses>5000,"20000 pause / flush / sparse feed events keep position and peek in sync");
}

static void test_late(void)
{
    printf("very late IRQ\n");
    reset_world(0, 0);
    start_playback();
    frames(30);
    // One IRQ held off for 100 ms.
    delay_once_at = (int64_t)((sim_t - (uint64_t)timer_t0) / SPU_PERIOD) + 3;
    delay_once = 4800;
    frames(60);
    check(spu_late == 1, "late IRQ detected");
}

static void test_ipc_limits(void)
{
    check(!spu_buffer_valid(0x02000000, UINT32_MAX), "reject overflowing length");
    check(!spu_buffer_valid(0x01fffffc, 1) && !spu_buffer_valid(0x03000000, 1),
          "reject non-RAM addresses");
    spu_cue_t cue = {0};
    check(spu_cue_valid(&cue), "explicit cue stop");
    cue.volume = SPU_CUE_VOLUME;
    check(spu_cue_valid(&cue), "volume of the running cue");
    cue.volume++;
    check(!spu_cue_valid(&cue), "reject excess gain of the running cue");
    cue = (spu_cue_t){0x03000000 - 4 * SPU_CUE_WORDS, SPU_CUE_WORDS, SPU_CUE_VOLUME};
    check(spu_cue_valid(&cue), "maximum cue at RAM boundary");
    cue.source += 4;
    check(!spu_cue_valid(&cue), "reject overrun");
    cue.source = 0x02000002;
    check(!spu_cue_valid(&cue), "reject misalignment");
    cue.source = 0x02000000;
    cue.words = 1;
    check(!spu_cue_valid(&cue), "reject ADPCM header without samples");
    cue.words = SPU_CUE_WORDS + 1;
    check(!spu_cue_valid(&cue), "reject long cue");
    cue.words = 2;
    cue.volume = SPU_CUE_VOLUME + 1;
    check(!spu_cue_valid(&cue), "reject excess gain");
    cue.volume = 0;
    check(!spu_cue_valid(&cue), "reject invalid stop");
    spu_msg_t m = {SPU_CMD_START, 0x02000000, 0x02004000, SPU_RING / 2, SPU_TIMER_47K, 0};
    check(spu_stream_valid(&m), "adjacent stereo rings");
    m.right -= 4;
    check(!spu_stream_valid(&m), "reject overlapping rings");
    m.right = 0x02ffc000;
    check(spu_stream_valid(&m), "ring ending at RAM boundary");
    m.timer++;
    check(!spu_stream_valid(&m), "reject wrong clock");
    m.timer--;
    m.words--;
    check(!spu_stream_valid(&m), "reject ring size mismatch");
    m.words++;
    m.beat = 0x02fffffc;
    check(spu_stream_valid(&m), "counter in the last word of RAM");
    m.beat = 0x02fffffe;
    check(!spu_stream_valid(&m), "reject misaligned counter");
    m.beat = 0x03000000;
    check(!spu_stream_valid(&m), "reject counter outside RAM");
}

// The ARM7 side: one step per VBlank.
static void test_watch(void)
{
    watch_t w = {0};
    uint32_t count = 0;
    bool same = true;
    for (int i = 0; i < 1000; i++) same &= watch_step(&w, true, count += 3) == WATCH_SAME;
    // A long interrupt lock or a slow frame is no stop.
    for (int i = 0; i < WATCH_STILL-1; i++) same &= watch_step(&w, true, count) == WATCH_SAME;
    same &= watch_step(&w, true, ++count) == WATCH_SAME;
    for (int i = 0; i < 1000; i++) same &= watch_step(&w, false, count) == WATCH_SAME;
    check(same && !w.stopped, "a counting or idle ARM9 is left alone");
    unsigned stopped = 0, at = 0;
    for (unsigned i = 1; i <= 600; i++)
        if (watch_step(&w, true, count) == WATCH_STOPPED) { stopped++; at = i; }
    check(stopped == 1 && at == WATCH_STILL && w.stopped, "a stopped ARM9 is noticed once, within 0.4 s");
    check(watch_leave(&w), "power button restarts at once when the ARM9 has stopped");
    check(watch_step(&w, true, count + 1) == WATCH_BACK && !w.stopped, "sound returns with the ARM9");
    w = (watch_t){0};
    int frames = 0;
    while (!watch_leave(&w)) frames++;
    check(frames == WATCH_LEAVE - 1, "power button restarts after 2 s when only the ARM7 main loop hangs");
    for (int i = 0; i <= WATCH_STILL; i++) watch_step(&w, true, 9);
    check(w.stopped && watch_step(&w, false, 9) == WATCH_BACK, "a stop command ends the watch");
}

int main(void)
{
    test_ipc_limits();
    test_watch();
    srand(1);
    test_continuous(0, 0);
    test_continuous(0, 2000);
    test_continuous(40, 1000);
    test_continuous(-40, 1000);
    test_pause();
    test_flush();
    test_movie_handoff();
    test_underrun();
    test_eos();
    test_gain();
    test_snapshot();
    test_long_clock();
    test_brief_stall();
    test_position_silence();
    test_gain_edges();
    test_publication();
    test_silence_cost();
    test_interrupted_clock();
    test_late();
    if (failures)
    {
        printf("%d FAILURES\n", failures);
        return 1;
    }
    printf("ALL PASS\n");
    return 0;
}
