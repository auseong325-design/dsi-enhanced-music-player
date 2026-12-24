// The microphone's ring and a loudspeaker ring of the voice page's own
// (voice_ipc.h). The music keeps its output, buffer and position.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "voice.h"
#include "voice_ipc.h"

#ifndef MUSIC_UI_TEST
static mic_ring_t *ring;
static unsigned at;
static uint32_t heard, words_read;
static bool dead, second;
static uint32_t loud;

static void send(uint32_t mode)
{
    ring->mode = mode;
    ring->gain = loud;
    for (int i = 0; i < MIC_WORDS; i++) ring->data[i] = MIC_MARK;
    DC_FlushRange(ring, sizeof(*ring));
    at = 0;
    words_read = 0;
    heard = ms();
    fifoSendValue32(VOICE_FIFO_CHANNEL, (uint32_t)ring);
}

// The ARM7 lets go of the ring in its next VBlank.
static bool let_go(void)
{
    fifoSendValue32(VOICE_FIFO_CHANNEL, 0);
    for (int i = 0; i < 12; i++)
    {
        swiWaitForVBlank();
        if (i && ((mic_ring_t *)memUncached(ring))->state == MIC_OFF) return true;
    }
    return false;
}

bool mic_start(int gain)
{
    if (ring) return true;
    loud = gain;
    ring = big_alloc(sizeof(*ring));
    if (!ring) return false;
    memset(ring, 0, offsetof(mic_ring_t, data));
    dead = second = false;
    send(MIC_BY_NDMA);
    return true;
}

int mic_read(int16_t *out, int max)
{
    if (!ring || dead) return 0;
    mic_ring_t *r = memUncached(ring);
    int n = 0;
    while (n + 16 <= max && mic_ring_come(r->data, at))
    {
        for (int i = 0; i < 8; i++)
        {
            const uint32_t w = r->data[at + i];
            r->data[at + i] = MIC_MARK;
            out[n++] = w;
            out[n++] = w >> 16;
        }
        at = (at + 8) & (MIC_WORDS - 1);
        words_read += 8;
    }
    if (n) heard = ms();
    else if (r->state == MIC_NONE) dead = true;
    else if (ms() - heard > 400)
    {
        if (second || !let_go()) { dead = true; return 0; }
        second = true;
        ring->state = MIC_OFF;
        send(MIC_BY_IRQ);
    }
    return n;
}

bool mic_dead(void) { return dead; }
unsigned mic_lost(void)
{
    if (!ring) return 0;
    const mic_ring_t *r = memUncached(ring);
    // The ring went round once more than it was read.
    const bool over = r->halves * (MIC_WORDS / 2) > words_read + MIC_WORDS;
    return r->lost + over;
}

void mic_stop(void)
{
    if (!ring) return;
    // Memory the ARM7 may still write to is never given back.
    if (let_go()) free(ring);
    ring = NULL;
}

static void play(const void *pcm, uint32_t words, int volume, bool loop)
{
    voice_play_t p = {words ? (uint32_t)pcm : 0x02000000, words, volume, loop};
    fifoSendDatamsg(VOICE_FIFO_CHANNEL, sizeof(p), (u8 *)&p);
}
#else
// Fake devices: a voice made of a gliding tone, on the test's clock.
void ui_test_voice(const void *pcm, unsigned words, int volume, bool loop) __attribute__((weak));
static bool deaf(void) { return getenv("MIC_DEAD") != NULL; }     // no microphone
static bool taking;
static uint32_t from_ticks, taken, phase;
bool mic_start(int gain) { (void)gain; taking = true; from_ticks = cpuGetTiming(); taken = 0; return true; }
int mic_read(int16_t *out, int max)
{
    const uint32_t have = (cpuGetTiming() - from_ticks) / 704 & ~15u;
    int n = 0;
    if (!taking || deaf()) return 0;
    for (; n < (max & ~15) && taken < have; n++, taken++)
    {
        const int beat = taken / 6000 % 8, loud = beat == 3 || beat == 7 ? 60 : 5200 - (int)(taken % 6000) / 2;
        phase += (140 + 9 * (taken / 9000 % 5)) * 90000;
        const int saw = (int)(phase >> 17) - 16384;
        out[n] = saw * loud / 16384;
    }
    return n;
}
bool mic_dead(void) { return deaf() && cpuGetTiming() - from_ticks > BUS_CLOCK / 2; }
unsigned mic_lost(void) { return 0; }
void mic_stop(void) { taking = false; }
static void play(const void *pcm, uint32_t words, int volume, bool loop)
{
    if (ui_test_voice) ui_test_voice(pcm, words, volume, loop);
}
#endif

// ---------------------------------------------------------------------------

enum { RING = 32768, AHEAD = 20000 };       // samples: 0.69 s, 0.42 s
static int16_t *out_ring;
static uint32_t written, played, clock_at, clock_rest;
static bool running;

bool speaker_open(void)
{
    if (!out_ring) out_ring = big_alloc(RING * 2);
    written = played = 0;
    running = false;
    return out_ring != NULL;
}

uint32_t speaker_written(void) { return written; }

uint32_t speaker_played(void)
{
    if (running)
    {
        const uint32_t t = cpuGetTiming();
        clock_rest += t - clock_at;
        clock_at = t;
        played += clock_rest / 704;     // the output's own rate
        clock_rest %= 704;
    }
    return played < written ? played : written;
}

int speaker_room(void)
{
    speaker_played();
    // Behind after a long stop: go on from here.
    if (played > written) played = written;
    return AHEAD - (int)(written - played);
}

void speaker_write(int16_t *s, int n, int vol_db)
{
    static int db = 1, gain;
    if (db != vol_db) { db = vol_db; gain = db <= -41 ? 0 : (int)(32768 * powf(10, db / 20.0f)); }
    while (n)
    {
        const uint32_t i = written % RING;
        int k = RING - i;
        if (k > n) k = n;
        for (int j = 0; j < k; j++) out_ring[i + j] = (s[j] * gain) >> 15;
        DC_FlushRange(out_ring + i, k * 2);
        written += k;
        s += k;
        n -= k;
    }
    // Silence behind it, in case nothing follows in time.
    const uint32_t i = written % RING, rest = RING - i;
    const uint32_t quiet = RING - AHEAD - 2048, first = quiet < rest ? quiet : rest;
    memset(out_ring + i, 0, first * 2);
    DC_FlushRange(out_ring + i, first * 2);
    memset(out_ring, 0, (quiet - first) * 2);
    if (quiet > first) DC_FlushRange(out_ring, (quiet - first) * 2);
    if (running) return;
    running = true;
    clock_at = cpuGetTiming();
    clock_rest = 0;
    play(out_ring, RING / 2, 127, true);
}

void speaker_stop(void)
{
    if (!running) return;
    // A slope over what is about to be heard, then silence.
    const uint32_t from = speaker_played() + 96;
    if (from < written)
    {
        for (int i = 0; i < 2048; i++)
        {
            int16_t *s = &out_ring[(from + i) % RING];
            *s = i < 256 ? *s * (256 - i) >> 8 : 0;
        }
        DC_FlushRange(out_ring, RING * 2);
        swiWaitForVBlank();
        swiWaitForVBlank();
    }
    play(NULL, 0, 0, false);
    running = false;
}

void speaker_close(void)
{
    if (!out_ring) return;
    speaker_stop();
    swiWaitForVBlank();             // the message arrives long before that
    free(out_ring);
    out_ring = NULL;
}

void speaker_clip(const int16_t *pcm, int samples, int volume)
{
    DC_FlushRange(pcm, samples * 2);
    play(pcm, samples / 2, volume, false);
}
