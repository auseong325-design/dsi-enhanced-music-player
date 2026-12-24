#include <math.h>
#include <string.h>
#include <nds.h>
#include "snd.h"

enum { FIRST = 5, LAST = 15, QUEUE = 24, GROUPS = 64 };
#define SPU_HZ 16756991.f

unsigned snd_count;
static bank_t bank;
static int wear;
static float master = 1;
static int free_at[16];                 // tick when a channel is silent again
static bool keep[16];                   // a loop or a tone lives there
static int now_, loop_on[SND_LOOPS] = {-1, -1, -1, -1}, loop_of[SND_LOOPS], tone_on[SND_TONES] = {-1, -1};
static uint8_t last_take[GROUPS];
// A tone is a whole number of waves in a short loop at the rate of the sound
// circuit itself, so nothing is skipped or doubled. Two loops a voice: the
// old one may still be sounding while the new one is made.
enum { TONE_LONG = 768, TONE_TIMER = 352 };
static int16_t sine[1024], tone_pcm[SND_TONES][2][TONE_LONG] __attribute__((aligned(32)));
static int tone_turn[SND_TONES], tone_fade[SND_TONES];
static float tone_loud[SND_TONES];
static struct { int at; int16_t group; int8_t pan; uint8_t loud; uint16_t pitch; } queue[QUEUE];
static uint32_t seed = 7;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 12; }

#ifdef MUSIC_UI_TEST
// The host has no such circuit; the last sound is kept for the tests.
int snd_test_group = -1;
static void hw_play(int c, const void *p, int format, uint32_t bytes, float hz, int v, int pan, bool loop, int point)
{ (void)c; (void)p; (void)format; (void)bytes; (void)hz; (void)v; (void)pan; (void)loop; (void)point; }
static void hw_read(bool all) { (void)all; }
static void hw_kill(int c) { (void)c; }
static void hw_volume(int c, int v) { (void)c; (void)v; }
static void hw_rate(int c, float hz) { (void)c; (void)hz; }
enum { PCM16, ADPCM };
#else
#include <nds/fifomessages.h>
enum { PCM16 = SoundFormat_16Bit, ADPCM = SoundFormat_ADPCM };
static int owed;                        // answers of the ARM7 still to come
static void hw_play(int c, const void *p, int format, uint32_t bytes, float hz, int v, int pan, bool loop, int point)
{
    // Not the call of the library: it waits for the answer of the ARM7, and an
    // answer that comes between its look and its sleep leaves it asleep until
    // the next message, up to a whole picture later. The channel is known here,
    // so the answers are only taken away, a step later.
    FifoMessage m = {.type = SOUND_PLAY_MESSAGE};
    m.SoundPlay.data = p;
    m.SoundPlay.dataSize = bytes >> 2;
    m.SoundPlay.loopPoint = (u16)point;
    m.SoundPlay.freq = (u16)hz;
    m.SoundPlay.volume = (u8)v;
    m.SoundPlay.pan = (u8)pan;
    m.SoundPlay.loop = loop;
    m.SoundPlay.format = (u8)format;
    m.SoundPlay.channel = (s8)c;
    if (fifoSendDatamsg(FIFO_SOUND, sizeof(m), (u8 *)&m)) owed++;
}
static void hw_read(bool all)
{
    // The microphone reads an answer of the same line, so none may be left there.
    for (int i = 0; owed && i < (all ? 200 : 1); i++)
    {
        while (owed && fifoCheckValue32(FIFO_SOUND)) { fifoGetValue32(FIFO_SOUND); owed--; }
        if (all && owed) swiDelay(200);
    }
}
static void hw_kill(int c) { soundKill(c); }
static void hw_volume(int c, int v) { soundSetVolume(c, (u8)v); }
static void hw_rate(int c, float hz) { soundSetFreq(c, (u16)hz); }
#endif

static int level(float v)
{
    v = v * master + .5f;
    return v <= 0 ? 0 : v >= 127 ? 127 : (int)v;
}

void snd_open(const bank_t *b, int state)
{
    snd_quiet();
    bank = *b;
    wear = state;
    if (!sine[256]) for (int i = 0; i < 1024; i++) sine[i] = (int16_t)(sinf(i * 6.2831853f / 1024) * 30000);
    for (int i = 0; i < QUEUE; i++) queue[i].at = -1;
}

void snd_volume(float k) { master = k < 0 ? 0 : k > 1 ? 1 : k; }

static int channel(void)
{
    int best = -1, soon = 0x7FFFFFFF;
    for (int c = FIRST; c <= LAST; c++)
    {
        if (keep[c]) continue;
        if (free_at[c] <= now_) return c;
        if (free_at[c] < soon) { soon = free_at[c]; best = c; }
    }
    return best;
}

static int start(const clip_t *k, float loud, float pitch, float pan)
{
    const int c = channel(), v = level(loud * k->volume);
    int p = 64 + (int)(pan * 50);
    if (c < 0 || !v || !bank.sound) return -1;
    float hz = SPU_HZ / k->timer * pitch;
    if (hz > 65000) hz = 65000;
    if (hz < 1000) hz = 1000;
    p = p < 0 ? 0 : p > 127 ? 127 : p;
    hw_play(c, bank.sound + k->at, ADPCM, k->loop ? k->size - 4 : k->size, hz, v, p, k->loop, k->loop ? 1 : 0);
    free_at[c] = now_ + (int)(k->size * 2 / hz * 240) + 2;
    snd_count++;
    return c;
}

static const clip_t *clip_of(int group, int take)
{
    if ((unsigned)group >= (unsigned)bank.groups || !bank.group[group].count) return NULL;
    const group_t *g = &bank.group[group];
    return &bank.clip[wear * bank.clips + g->first + (unsigned)take % g->count];
}

int snd_take(int group, int take, float loud, float pitch, float pan)
{
    const clip_t *k = clip_of(group, take);
#ifdef MUSIC_UI_TEST
    if (k) snd_test_group = group;
#endif
    return k ? start(k, loud > 1 ? 1 : loud, pitch, pan) : -1;
}

void snd_exact(int group, int take, float loud, float pan) { snd_take(group, take, loud, 1, pan); }

void snd(int group, float loud, float pitch, float pan)
{
    // Never the same take twice in a row, and no two hits alike.
    if ((unsigned)group >= (unsigned)bank.groups || group >= GROUPS) return;
    const int n = bank.group[group].count, t = n > 1 ? (last_take[group] + 1 + rnd() % (n - 1)) % n : 0;
    last_take[group] = t;
    snd_take(group, t, loud, pitch * (.965f + (rnd() & 63) * .0011f), pan);
}

void snd_in(int ticks, int group, float loud, float pitch, float pan)
{
    for (int i = 0; i < QUEUE; i++)
        if (queue[i].at < 0)
        {
            queue[i].at = now_ + ticks;
            queue[i].group = group;
            queue[i].loud = (uint8_t)((loud > 1 ? 1 : loud < 0 ? 0 : loud) * 255);
            queue[i].pitch = (uint16_t)(pitch * 4096);
            queue[i].pan = (int8_t)(pan * 100);
            return;
        }
}

void snd_tick(void)
{
    now_++;
    hw_read(false);
    for (int i = 0; i < SND_TONES; i++)
        if (tone_fade[i])                                   // four steps down in 16 ms instead of a crack
        {
            if (--tone_fade[i]) snd_level(tone_on[i], tone_loud[i] * tone_fade[i] * .2f);
            else { snd_stop(tone_on[i]); tone_on[i] = -1; }
        }
    for (int i = 0; i < QUEUE; i++)
        if (queue[i].at >= 0 && queue[i].at <= now_)
        {
            queue[i].at = -1;
            snd(queue[i].group, queue[i].loud / 255.f, queue[i].pitch / 4096.f, queue[i].pan / 100.f);
        }
}

void snd_stop(int c)
{
    if (c < FIRST || c > LAST) return;
    hw_kill(c);
    free_at[c] = now_;
    keep[c] = false;
}

void snd_level(int c, float loud) { if (c >= FIRST && c <= LAST) hw_volume(c, level(loud * 127)); }

void snd_quiet(void)
{
    for (int c = FIRST; c <= LAST; c++) snd_stop(c);
    hw_read(true);
    for (int i = 0; i < SND_LOOPS; i++) loop_on[i] = -1;
    for (int i = 0; i < SND_TONES; i++) { tone_on[i] = -1; tone_fade[i] = 0; }
    for (int i = 0; i < QUEUE; i++) queue[i].at = -1;
}

void snd_loop(int slot, int group, float loud, float pitch)
{
    if ((unsigned)slot >= SND_LOOPS) return;
    const clip_t *k = clip_of(group, 0);
    int c = loop_on[slot];
    if (c >= 0 && (!k || loop_of[slot] != group || loud < .02f)) { snd_stop(c); c = loop_on[slot] = -1; }
    if (!k || loud < .02f) return;
    if (c < 0)
    {
        c = start(k, loud, pitch, 0);
        if (c < 0) return;
        keep[c] = true;
        loop_on[slot] = c;
        loop_of[slot] = group;
        return;
    }
    hw_volume(c, level(loud * k->volume));
    hw_rate(c, SPU_HZ / k->timer * pitch);
}

static int tone_make(int16_t *o, float hz)                  // bytes in the loop
{
    const float rate = SPU_HZ / TONE_TIMER;
    int best_n = 64, best_k = 1;
    float best = 1e9f;
    for (int n = TONE_LONG; n >= TONE_LONG / 2; n -= 4)
    {
        const float k = hz * n / rate;
        const int w = (int)(k + .5f);
        const float e = fabsf(k - w) / k;
        if (w && e < best) { best = e; best_n = n; best_k = w; }
    }
    const uint32_t step = (uint32_t)(((uint64_t)best_k << 32) / best_n);
    uint32_t at = 0;
    for (int i = 0; i < best_n; i++, at += step)
    {
        const uint32_t p = wear == 2 ? at - i % 4 * step : at;      // worn: every fourth sample only, and few steps
        int v = sine[p >> 22];
        if (wear) v = v * 7 / 8 + sine[(p * 3) >> 22] / (wear == 2 ? 10 : 22);  // a small loudspeaker bends the wave
        o[i] = wear == 2 ? (v + 32768) / 2600 * 2600 - 32768 + 1300 : wear ? v & ~255 : v;
    }
    DC_FlushRange(o, best_n * 2);
    return best_n * 2;
}

void snd_tone(int slot, float hz, float loud)
{
    if ((unsigned)slot >= SND_TONES) return;
    int c = tone_on[slot];
    if (hz <= 0 || loud <= 0) { if (c >= 0 && !tone_fade[slot]) tone_fade[slot] = 5; return; }
    if (c < 0)
    {
        c = channel();
        if (c < 0) return;
        keep[c] = true;
        tone_on[slot] = c;
    }
    int16_t *o = tone_pcm[slot][tone_turn[slot] ^= 1];
    const int bytes = tone_make(o, hz);
    tone_loud[slot] = loud;
    tone_fade[slot] = 0;
    hw_play(c, o, PCM16, bytes, SPU_HZ / TONE_TIMER, level(loud * 127), 64, true, 0);
    snd_count++;
}
