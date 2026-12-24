// The sound driver from Nintendo's development kit ("MP2K" or "Sappy") is in most
// cartridges. The program keeps running its sequencer, but the software mixer,
// which costs most of the time and sounds like 13 kHz, is replaced with one at
// the output rate.
//
// The replacement has to prove itself: while the file opens, the original mixer
// runs and every channel must move the way this one predicts. Changed drivers
// fail there and are simply emulated.
#include <stdlib.h>
#include <string.h>
#include "decoder.h"
#include "../../codecs/helix/player_buffers.h"
#include "gba.h"
#include "kernels.h"

enum {
    IDENT = 0x68736d53, INFO_POINTER = 0x03007ff0, CHANNELS = 12,
    RING = 16384, SEGMENT = 800, RAMP = 32,
    STRIDE = 248, LINE = STRIDE - 16,       // mix.s knows STRIDE
};
// Offsets in the driver's memory
enum {
    I_COUNTER = 4, I_REVERB = 5, I_CHANNELS = 6, I_VOLUME = 7, I_PERIOD = 0x0b, I_SAMPLES = 0x10, I_STEP = 0x18,
    I_CHANNEL = 0x50, I_BYTES = 0xfb0,
    C_STATUS = 0, C_TYPE = 1, C_RIGHT = 2, C_LEFT = 3, C_ATTACK = 4, C_DECAY = 5, C_SUSTAIN = 6, C_RELEASE = 7,
    C_ENVELOPE = 9, C_OUT_RIGHT = 10, C_OUT_LEFT = 11, C_ECHO = 12, C_ECHO_LENGTH = 13, C_COUNT = 0x18,
    C_FRACTION = 0x1c, C_FREQUENCY = 0x20, C_WAVE = 0x24, C_POINTER = 0x28, C_BYTES = 0x40,
};
enum { START = 0x80, STOP = 0x40, LOOP = 0x10, ECHO = 4, PHASE = 3, ON = 0xc7 };
enum { FIXED = 8, REVERSE = 0x10, PACKED = 0x20 };

typedef struct {
    uint32_t wave, size, loop;  // loop: start of the loop, or size
    uint32_t count, fraction, step;
    uint8_t status, type, envelope, right, left, echo_length;
} voice_t;

typedef struct {
    int8_t past[3];             // Samples before the position
    uint8_t right, left;        // Volume at the end of the last frame
    bool on;
} trail_t;

// What the mixer needs all the time, in the memory without cache misses if that is free.
typedef struct {
    int16_t kernel[64][8];      // mix.s expects it right before the lines
    // The samples twice, the second time one further on: any place is an aligned one.
    int16_t line[2][STRIDE];
    int32_t mix[SEGMENT][2];
    int8_t raw[STRIDE];
} work_t;

struct mp2k {
    // For checkpoints
    trail_t trail[CHANNELS];
    // The trial
    voice_t guess[CHANNELS];
    bool guessed[CHANNELS];
    int good, bad, calls;
    uint32_t address;
    // Output
    uint64_t filled;            // End of what was mixed
    uint32_t ring[RING];        // Left, and right in the upper half. The reverb reads it too
    int8_t packed[64];
    work_t *w, own;             // w: own, or in fast
    void *fast;
};

// --- One frame of a channel -------------------------------------------------

// Reads a channel and moves its envelope. False if it is silent.
static bool envelope(gba_t *g, uint32_t c, unsigned master, voice_t *v)
{
    unsigned status = gba_r8(g, c + C_STATUS);
    if (!(status & ON)) return false;
    v->type = gba_r8(g, c + C_TYPE);
    v->wave = gba_r32(g, c + C_WAVE);
    v->size = gba_r32(g, v->wave + 12);
    v->loop = gba_r8(g, v->wave + 3) & 0xc0 ? gba_r32(g, v->wave + 8) : v->size;
    v->echo_length = gba_r8(g, c + C_ECHO_LENGTH);
    unsigned env = gba_r8(g, c + C_ENVELOPE), echo = gba_r8(g, c + C_ECHO);
    bool attack = false, fell = false;
    if (status & START)
    {
        if (status & STOP) return false;
        status = PHASE;
        if (v->loop < v->size) status |= LOOP;
        v->count = v->size;
        v->fraction = 0;
        env = 0;
        attack = true;
    }
    else
    {
        v->count = gba_r32(g, c + C_COUNT);
        v->fraction = gba_r32(g, c + C_FRACTION);
        if (status & ECHO)
        {
            v->echo_length--;
            if ((int8_t)v->echo_length <= 0) return false;
        }
        else if (status & STOP)
        {
            env = env * gba_r8(g, c + C_RELEASE) >> 8;
            fell = env <= echo;
        }
        else if ((status & PHASE) == 2)
        {
            env = env * gba_r8(g, c + C_DECAY) >> 8;
            unsigned sustain = gba_r8(g, c + C_SUSTAIN);
            if (env <= sustain)
            {
                env = sustain;
                if (!env) fell = true;
                else status--;
            }
        }
        else if ((status & PHASE) == 3) attack = true;
    }
    if (fell)
    {
        if (!echo) return false;
        env = echo;
        status |= ECHO;
    }
    if (attack)
    {
        env += gba_r8(g, c + C_ATTACK);
        if (env >= 255)
        {
            env = 255;
            status--;
        }
    }
    v->status = status;
    v->envelope = env;
    unsigned volume = (master + 1) * env >> 4;
    v->right = gba_r8(g, c + C_RIGHT) * volume >> 8;
    v->left = gba_r8(g, c + C_LEFT) * volume >> 8;
    return true;
}

// Moves the position on. False at the end of the sample.
static bool advance(voice_t *v, uint32_t samples)
{
    uint64_t moved = (uint64_t)v->step * samples + v->fraction, whole = moved >> 23;
    v->fraction = (uint32_t)moved & 0x7fffff;
    if (whole < v->count)
    {
        v->count -= (uint32_t)whole;
        return true;
    }
    if (!(v->status & LOOP) || v->loop >= v->size) return false;
    v->count = (v->size - v->loop) - (uint32_t)((whole - v->count) % (v->size - v->loop));
    return true;
}

// --- Samples ----------------------------------------------------------------

static void copy(gba_t *g, uint32_t a, int8_t *to, uint32_t n)
{
    while (n)
    {
        uint32_t at = a & 0x0fffffff, run = PAGE - (at & (PAGE - 1));
        uintptr_t p = g->page[at >> PAGE_BITS].read;
        if (run > n) run = n;
        if (p) memcpy(to, (const void *)(p + at), run);
        else memset(to, 0, run);
        a += run;
        to += run;
        n -= run;
    }
}

// Blocks of 33 bytes with 64 samples: one as it is, then differences.
static void unpack(gba_t *g, uint32_t a, int8_t out[64])
{
    static const int8_t difference[16] = {0, 1, 4, 9, 16, 25, 36, 49, -64, -49, -36, -25, -16, -9, -4, -1};
    int8_t in[33];
    copy(g, a, in, 33);
    int v = in[0];
    out[0] = (int8_t)v;
    out[1] = (int8_t)(v += difference[in[1] & 15]);
    for (int i = 2; i < 33; i++)
    {
        out[2*i - 2] = (int8_t)(v += difference[in[i] >> 4 & 15]);
        out[2*i - 1] = (int8_t)(v += difference[in[i] & 15]);
    }
}

// n samples from the position on, silence after the end.
static void read_line(mp2k_t *m, gba_t *g, const voice_t *v, int8_t *to, uint32_t n)
{
    uint32_t left = v->count, data = v->wave + 16;
    while (n)
    {
        if (!left)
        {
            if (!(v->status & LOOP) || v->loop >= v->size)
            {
                memset(to, 0, n);
                return;
            }
            left = v->size - v->loop;
        }
        uint32_t at = v->size - left, run = left < n ? left : n;
        if (v->type & PACKED)
        {
            if (v->type & REVERSE) at = left - 1;
            unsigned off = at & 63;
            unpack(g, data + (at >> 6) * 33, m->packed);
            if (v->type & REVERSE)
            {
                if (run > off + 1) run = off + 1;
                for (uint32_t i = 0; i < run; i++) to[i] = m->packed[off - i];
            }
            else
            {
                if (run > 64 - off) run = 64 - off;
                memcpy(to, m->packed + off, run);
            }
        }
        else if (v->type & REVERSE)
        {
            copy(g, data + left - run, to, run);
            for (uint32_t i = 0; i < run / 2; i++)
            {
                int8_t t = to[i];
                to[i] = to[run - 1 - i];
                to[run - 1 - i] = t;
            }
        }
        else copy(g, data + at, to, run);
        to += run;
        n -= run;
        left -= run;
    }
}

// --- Mixer ------------------------------------------------------------------

// n samples from raw to the two lines, in pairs.
static void spread(work_t *w, uint32_t n)
{
    const int8_t *p = w->raw;
    uint32_t *a = (uint32_t *)w->line[0], *b = (uint32_t *)w->line[1];
    int32_t x = p[0];
    for (uint32_t i = 0; i < n; i += 2, p += 2)
    {
        int32_t y = p[1], z = p[2];
        *a++ = (uint16_t)x | (uint32_t)y << 16;
        *b++ = (uint16_t)y | (uint32_t)z << 16;
        x = z;
    }
}

// Adds n frames at a constant volume. line: three samples before the position,
// then the samples, after the kernel. pos, step: Q16. volume: right | left << 16, Q7. Output Q5.
#ifdef __arm__
void mp2k_voice(int32_t (*out)[2], const int16_t *line, uint32_t pos, uint32_t step, int n, uint32_t volume);
#else
static void mp2k_voice(int32_t (*out)[2], const int16_t *line, uint32_t pos, uint32_t step, int n, uint32_t volume)
{
    for (int i = 0; i < n; i++, pos += step)
    {
        const int16_t *p = line + (pos >> 16);
        const int16_t *k = line - 64 * 8 + (pos >> 10 & 63) * 8;
        int32_t sum = 0;
        for (int t = 0; t < 8; t++) sum += p[t] * k[t];
        out[i][0] += (int32_t)((int64_t)sum * (int16_t)(volume >> 16) >> 16);
        out[i][1] += (int32_t)((int64_t)sum * (int16_t)volume >> 16);
    }
}
#endif

static void render(mp2k_t *m, gba_t *g, voice_t v, trail_t *t, uint32_t samples, int frames)
{
    uint64_t span = (uint64_t)v.step * samples;                 // Q23
    uint32_t step = (uint32_t)(span / (uint32_t)frames >> 7);
    if (!t->on)
    {
        memset(t->past, 0, sizeof(t->past));
        t->right = v.right;
        t->left = v.left;
    }
    work_t *w = m->w;
    int from_right = t->right << 7, from_left = t->left << 7, right = (v.right << 7) - from_right, left = (v.left << 7) - from_left;
    int done = 0, move_right = (right << 8) / frames, move_left = (left << 8) / frames;
    while (done < frames)
    {
        // As much as fits into the line
        uint32_t room = ((uint32_t)(LINE - 8) << 16) - (v.fraction >> 7);
        int n = frames - done;
        if (step && (uint32_t)n > room / step)
        {
            n = (int)(room / step);
            if (n >= RAMP) n -= n % RAMP;
            else if (!n) n = 1;
        }
        uint32_t pos = v.fraction >> 7, whole = (uint32_t)((pos + (uint64_t)step * (uint32_t)n) >> 16);
        if (whole > LINE - 8) return;       // Far above the audible range
        memcpy(w->raw, t->past, 3);
        read_line(m, g, &v, w->raw + 3, whole + 5);
        spread(w, whole + 8);
        if (right | left)
            for (int i = 0; i < n; i += RAMP)
            {
                int k = n - i < RAMP ? n - i : RAMP, at = done + i + k;
                uint32_t a = (uint32_t)(from_right + (move_right * at >> 8)), b = (uint32_t)(from_left + (move_left * at >> 8));
                mp2k_voice(w->mix + done + i, w->line[0], pos + step * (uint32_t)i, step, k, a | b << 16);
            }
        else if (v.right | v.left)
            mp2k_voice(w->mix + done, w->line[0], pos, step, n, (uint32_t)from_right | (uint32_t)from_left << 16);
        done += n;
        memcpy(t->past, w->raw + whole, 3);
        // The remainder of the division stays below one sample.
        uint32_t before = v.count;
        uint64_t to = ((uint64_t)pos + (uint64_t)step * (uint32_t)n) << 7;
        v.fraction = (uint32_t)to & 0x7fffff;
        if (whole < before) v.count = before - whole;
        else if (v.status & LOOP && v.loop < v.size) v.count = (v.size - v.loop) - (whole - before) % (v.size - v.loop);
        else break;
    }
    t->right = v.right;
    t->left = v.left;
    t->on = true;
}

static uint64_t frame_at(int64_t time) { return ((uint64_t)time * SYNTH_RATE + GBA_CLOCK - 1) / GBA_CLOCK; }

static inline int32_t clip(int32_t v) { return v == (int16_t)v ? v : v >> 31 ^ 0x7fff; }
static inline int32_t middle(uint32_t v) { return ((int16_t)v + ((int32_t)v >> 16)) >> 1; }

static void silence(mp2k_t *m, uint64_t to)
{
    uint64_t from = m->filled + RING < to ? to - RING : m->filled;
    for (; from < to; from++) m->ring[from % RING] = 0;
}

static void borrow(mp2k_t *m)
{
    _Static_assert(sizeof(work_t) + 8 <= FAST_BYTES, "work_t");
    if (m->fast || !(m->fast = fast_take(sizeof(work_t) + 8))) return;
    m->w = (work_t *)(((uintptr_t)m->fast + 7) & ~(uintptr_t)7);
    memcpy(m->w->kernel, gba_sample_kernel, sizeof(gba_sample_kernel));
}

// What the driver does once per frame, into the next frame of the output.
static void run_frame(mp2k_t *m, gba_t *g, uint32_t info)
{
    unsigned channels = gba_r8(g, info + I_CHANNELS), master = gba_r8(g, info + I_VOLUME) & 15;
    uint32_t samples = gba_r32(g, info + I_SAMPLES), divide = gba_r32(g, info + I_STEP);
    if (channels > CHANNELS) channels = CHANNELS;
    uint64_t start = frame_at(g->vblank), end = frame_at(g->vblank + FRAME_CYCLES);
    int frames = (int)(end - start);
    if (!g->mute)
    {
        borrow(m);
        silence(m, start);
        int32_t reverb = gba_r8(g, info + I_REVERB) & 127;
        unsigned period = gba_r8(g, info + I_PERIOD);
        if (reverb && period > 1 && period < 18)
        {
            uint32_t a = period * (uint32_t)((uint64_t)FRAME_CYCLES * SYNTH_RATE * 16 / GBA_CLOCK) >> 4;
            uint32_t b = (period - 1) * (uint32_t)((uint64_t)FRAME_CYCLES * SYNTH_RATE * 16 / GBA_CLOCK) >> 4;
            if (b < (uint32_t)frames) b = frames;
            uint32_t at = (uint32_t)start;
            a = (at - a) % RING;
            b = (at - b) % RING;
            for (int i = 0; i < frames;)
            {
                uint32_t n = frames - i, wrap = RING - (a > b ? a : b);
                if (n > wrap) n = wrap;
                const uint32_t *p = m->ring + a, *q = m->ring + b, *stop = p + n;
                int32_t *to = m->w->mix[i];
                while (p < stop)
                {
                    int32_t v = (middle(*p++) + middle(*q++)) * reverb >> 3;
                    *to++ = v;
                    *to++ = v;
                }
                i += n;
                a = (a + n) % RING;
                b = (b + n) % RING;
            }
        }
        else memset(m->w->mix, 0, frames * sizeof(m->w->mix[0]));
    }
    for (unsigned i = 0; i < channels; i++)
    {
        uint32_t c = info + I_CHANNEL + i * C_BYTES;
        voice_t v;
        unsigned status = gba_r8(g, c + C_STATUS);
        if (status & START) m->trail[i].on = false;
        if (!envelope(g, c, master, &v))
        {
            if (status & ON) gba_w8(g, c + C_STATUS, 0);
            m->trail[i].on = false;
            continue;
        }
        v.step = v.type & FIXED ? 1u << 23 : divide * gba_r32(g, c + C_FREQUENCY);
        if (g->mute)
        {
            // Volumes go on from here when the sound comes back.
            m->trail[i] = (trail_t){{0}, v.right, v.left, true};
        }
        else render(m, g, v, &m->trail[i], samples, frames);
        bool on = advance(&v, samples);
        if (!on) m->trail[i].on = false;
        gba_w8(g, c + C_STATUS, on ? v.status : 0);
        gba_w8(g, c + C_ENVELOPE, v.envelope);
        gba_w8(g, c + C_OUT_RIGHT, v.right);
        gba_w8(g, c + C_OUT_LEFT, v.left);
        gba_w8(g, c + C_ECHO_LENGTH, v.echo_length);
        gba_w32(g, c + C_COUNT, v.count);
        gba_w32(g, c + C_FRACTION, v.fraction);
        gba_w32(g, c + C_POINTER, v.wave + 16 + v.size - v.count);
    }
    if (g->mute) return;
    const int32_t *p = m->w->mix[0];
    for (uint32_t i = 0, at = (uint32_t)start; i < (uint32_t)frames; i++, p += 2)
        m->ring[(at + i) % RING] = (uint16_t)clip(p[0] >> 5) | (uint32_t)clip(p[1] >> 5) << 16;
    m->filled = end;
}

void mp2k_mix(mp2k_t *m, int32_t (*out)[2], uint64_t frame, int frames, unsigned control)
{
    int have = frame >= m->filled ? 0 : m->filled - frame < (uint64_t)frames ? (int)(m->filled - frame) : frames;
    // The left side goes through FIFO B, the right one through A, as a rule.
    unsigned a = control >> 8 & 3, b = control >> 12 & 3, soft_a = !(control & 4), soft_b = !(control & 8);
    const uint32_t at = (uint32_t)frame;
    if (a == 1 && b == 2)
        for (int i = 0; i < have; i++)
        {
            uint32_t v = m->ring[(at + i) % RING];
            out[i][0] = (int16_t)v >> soft_b;
            out[i][1] = (int32_t)v >> 16 >> soft_a;
        }
    else
        for (int i = 0; i < have; i++)
        {
            uint32_t v = m->ring[(at + i) % RING];
            int32_t left = (int16_t)v >> soft_b, right = (int32_t)v >> 16 >> soft_a;
            out[i][0] = (a & 2 ? right : 0) + (b & 2 ? left : 0);
            out[i][1] = (a & 1 ? right : 0) + (b & 1 ? left : 0);
        }
    memset(out + have, 0, (frames - have) * sizeof(out[0]));
}

void mp2k_begin(mp2k_t *m, uint64_t frame)
{
    memset(m->ring, 0, sizeof(m->ring));
    m->filled = frame;
}

// --- The hook ---------------------------------------------------------------

// Compares the channels with what was expected of the last frame, then expects
// the next one.
static void try_frame(mp2k_t *m, gba_t *g, uint32_t info)
{
    unsigned channels = gba_r8(g, info + I_CHANNELS), master = gba_r8(g, info + I_VOLUME) & 15;
    uint32_t samples = gba_r32(g, info + I_SAMPLES), divide = gba_r32(g, info + I_STEP);
    if (channels > CHANNELS) channels = CHANNELS;
    for (unsigned i = 0; i < channels; i++)
    {
        uint32_t c = info + I_CHANNEL + i * C_BYTES;
        unsigned status = gba_r8(g, c + C_STATUS);
        voice_t *v = m->guess + i;
        if (m->guessed[i] && !(status & START))
        {
            // The sequencer may have asked for the end meanwhile.
            bool same = !((status ^ v->status) & ~STOP & 0xff);
            if (v->status)
            {
                uint32_t off = gba_r32(g, c + C_COUNT) - v->count;
                same = same && gba_r8(g, c + C_ENVELOPE) == v->envelope;
                if (!(v->type & (REVERSE | PACKED))) same = same && off + 2 < 5;
            }
            if (same) m->good++;
            else m->bad++;
        }
        m->guessed[i] = status & ON;
        if (!m->guessed[i]) continue;
        if (!envelope(g, c, master, v))
        {
            v->status = 0;
            continue;
        }
        v->step = v->type & FIXED ? 1u << 23 : divide * gba_r32(g, c + C_FREQUENCY);
        if (!advance(v, samples)) v->status = 0;
    }
}

int mp2k_verdict(const mp2k_t *m)
{
    if (m->bad > 4 && m->bad * 8 > m->good) return -1;
    return m->good >= 60 ? 1 : 0;
}

bool mp2k_plausible(const mp2k_t *m) { return m->calls && !m->bad; }

bool mp2k_hook(mp2k_t *m, gba_t *g)
{
    uint32_t info = gba_r32(g, INFO_POINTER), sp = g->r[13];
    unsigned region = info >> 24;
    bool ok = (region == 2 || region == 3) && !(info & 3) && gba_r32(g, sp + 0x18) == info &&
              gba_r32(g, info) == IDENT + 1 && gba_r32(g, info + I_SAMPLES) - 1 < 1584 &&
              gba_r32(g, info + I_STEP);
    m->calls++;
    if (!g->native)
    {
        if (ok) try_frame(m, g, info);
        else m->bad += 5;
        return false;
    }
    if (!ok) return false;
    run_frame(m, g, info);
    // Back to the caller, as at the end of the original
    gba_w32(g, info, IDENT);
    sp += 0x1c;
    for (unsigned i = 0; i < 4; i++, sp += 4) g->r[8 + i] = gba_r32(g, sp);
    uint32_t back = 0;
    for (unsigned i = 4; i < 9; i++, sp += 4)
        if (i < 8) g->r[i] = gba_r32(g, sp);
        else back = gba_r32(g, sp);
    g->r[13] = sp;
    g->r[0] = back;
    g->r[15] = back & ~1u;
    if (!(back & 1)) g->cpsr &= ~(uint32_t)FLAG_T;
    g->cycles -= 400;
    return true;
}

// --- Set-up -----------------------------------------------------------------

// The constants of the driver's main routine stand together: its memory, the
// ident, the size of the output buffer, and the mixer, which runs in fast RAM.
mp2k_t *mp2k_open(gba_t *g)
{
    enum { REACH = 16 };
    uint32_t found = 0;
    for (unsigned i = 0; i < ROM_PAGES && !found; i++)
    {
        const uint32_t *p = (const uint32_t *)g->rom[i];
        if (i && g->rom[i] == g->rom[ROM_PAGES - 1]) continue;      // Empty
        for (unsigned k = REACH; k < PAGE / 4 - REACH; k++)
        {
            if (p[k] != IDENT) continue;
            bool info = false, size = false, offset = false;
            uint32_t mixer = 0;
            for (unsigned n = k - REACH; n < k + REACH; n++)
            {
                info |= p[n] == INFO_POINTER;
                size |= p[n] == 0x630;
                offset |= p[n] == 0x350;
                if (p[n] >> 15 == 0x03000000 >> 15 && p[n] & 1 && n > k && !mixer) mixer = p[n];
            }
            if (info && size && offset && mixer)
            {
                found = mixer & ~1u;
                break;
            }
        }
    }
    if (!found) return NULL;
    mp2k_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->address = found;
    m->w = &m->own;
    memcpy(m->own.kernel, gba_sample_kernel, sizeof(gba_sample_kernel));
    return m;
}

uint32_t mp2k_address(const mp2k_t *m) { return m->address; }

void mp2k_close(mp2k_t *m)
{
    if (m) fast_give(m->fast);
    free(m);
}

unsigned mp2k_levels(const mp2k_t *m, uint8_t *level)
{
    for (unsigned i = 0; i < CHANNELS; i++)
    {
        const trail_t *t = m->trail + i;
        level[i] = t->on ? decoder_level(t->left > t->right ? t->left : t->right, 8) : 0;
    }
    return CHANNELS;
}

size_t mp2k_state(mp2k_t *m, void **state)
{
    *state = m->trail;
    return sizeof(m->trail);
}
