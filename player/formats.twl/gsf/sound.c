// The four tone generators and the two sample channels. The generators write
// band-limited steps into a buffer that is summed up when it is taken.
#include <stdlib.h>
#include <string.h>
#include "decoder.h"
#include "gba.h"
#include "kernels.h"

enum { BLOCK = 512, FRAMES = BLOCK + SOUND_LAG + 32, SEQUENCER = 32768, HISTORY = 128 };

typedef struct {
    uint32_t next;              // Time of the next step
    uint32_t period;            // Cycles per step
    uint32_t skipped;           // Noise steps not run while muted
    int32_t left, right;        // Level in the output
    uint16_t frequency, length, noise;
    uint8_t phase, volume, count, amp;
    bool on, slow;              // slow: steps are long enough for exact edges
    // Sweep
    uint8_t sweep_count;
    bool sweep_on;
    uint16_t shadow;
} channel_t;

struct sound {
    // Saved in checkpoints, up to mark.
    uint8_t reg[0x40];          // 0x60..0x9f
    uint8_t wave[2][16];
    channel_t channel[4];
    uint32_t tick;              // Time of the next sequencer step
    uint8_t sequence;
    uint8_t mark;
    // Output
    gba_t *g;
    bool mute;
    uint32_t origin, fraction;  // Time of delta[0], and how far that is into the frame (Q24)
    int32_t sum[2], dc[2];
    struct {
        int16_t sample[HISTORY];
        unsigned count;
        uint32_t time, period;  // Time of the last sample
        int frame;              // Next frame to render, from delta[0]
    } fifo[2];
    int32_t delta[FRAMES][2], mix[FRAMES][2];
    int ahead;                  // End of the steps in delta. Zeros follow
};

#define REG(a) s->reg[(a) - 0x60]

int64_t sound_time(uint64_t frame) { return (int64_t)((frame * GBA_CLOCK + SYNTH_RATE - 1) / SYNTH_RATE); }
uint64_t sound_frame(int64_t time) { return ((uint64_t)time * SYNTH_RATE + GBA_CLOCK - 1) / GBA_CLOCK; }

// --- Tone generators --------------------------------------------------------

static void step(sound_t *s, uint32_t time, int32_t left, int32_t right)
{
    uint64_t p = (uint64_t)(time - s->origin) * SYNTH_RATE + s->fraction;
    uint32_t at = (uint32_t)(p >> 24);
    if (at > FRAMES - 16) at = FRAMES - 16;     // The machine ran far ahead. The level still counts
    const int16_t *k = gba_step_kernel[(uint32_t)p >> 18 & 63];
    int32_t *d = s->delta[at];
    if ((int)at + 16 > s->ahead) s->ahead = at + 16;
    for (int i = 0; i < 16; i += 2, d += 4)
    {
        int32_t a = k[i], b = k[i+1];
        d[0] += a * left;
        d[1] += a * right;
        d[2] += b * left;
        d[3] += b * right;
    }
}

static int gain(const sound_t *s, unsigned c, bool right)
{
    if (!(REG(0x84) & 0x80) || !(REG(0x81) >> (c + (right ? 0 : 4)) & 1)) return 0;
    unsigned ratio = REG(0x82) & 3, volume = (REG(0x80) >> (right ? 0 : 4) & 7) + 1;
    return volume << (ratio > 2 ? 7 : 5 + ratio);
}

static void level(sound_t *s, unsigned c, unsigned amp, uint32_t time)
{
    channel_t *ch = s->channel + c;
    ch->amp = amp;
    int32_t left = amp * gain(s, c, false), right = amp * gain(s, c, true);
    if (left == ch->left && right == ch->right) return;
    if (!s->mute) step(s, time, left - ch->left, right - ch->right);
    ch->left = left;
    ch->right = right;
}

static void run_square(sound_t *s, unsigned c, uint32_t end)
{
    // Steps of eight at which the output rises and falls.
    static const uint8_t edge[4][2] = {{7, 0}, {7, 1}, {5, 1}, {1, 7}};
    channel_t *ch = s->channel + c;
    unsigned duty = REG(c ? 0x68 : 0x62) >> 6;
    // Above the audible range only the average is left.
    if (ch->period < 6 * 16)
    {
        level(s, c, ch->volume >> 1, end);
        while ((int32_t)(end - ch->next) > 0) ch->next += ch->period * 8;
        return;
    }
    while ((int32_t)(end - ch->next) > 0)
    {
        unsigned p = ch->phase;
        if (p == edge[duty][0]) level(s, c, ch->volume, ch->next);
        else if (p == edge[duty][1]) level(s, c, 0, ch->next);
        unsigned a = (edge[duty][0] - p - 1) & 7, b = (edge[duty][1] - p - 1) & 7, skip = (a < b ? a : b) + 1;
        ch->phase = (p + skip) & 7;
        ch->next += skip * ch->period;
    }
}

static unsigned wave_at(const sound_t *s, unsigned phase)
{
    unsigned bank = REG(0x70) >> 6 & 1;
    if (REG(0x70) & 0x20) bank ^= phase >> 5;
    unsigned v = s->wave[bank][(phase & 31) >> 1];
    v = phase & 1 ? v & 15 : v >> 4;
    unsigned volume = REG(0x73) >> 5;
    return volume & 4 ? v * 3 >> 2 : volume ? v >> (volume - 1) : 0;
}

// Averages many short steps over each output frame. value() steps the source.
#define AVERAGE(s, c, ch, end, value) do { \
    while ((int32_t)((end) - (ch)->next) > 0) \
    { \
        uint32_t n = 0, sum = 0, stop = (ch)->next + 352, from = (ch)->next; \
        if ((int32_t)(stop - (end)) > 0) stop = (end); \
        do { sum += (value); n++; (ch)->next += (ch)->period; } while ((int32_t)(stop - (ch)->next) > 0); \
        fine(s, c, sum, n, from); \
    } \
} while (0)

// A level with a fraction, for the averages.
static void fine(sound_t *s, unsigned c, uint32_t sum, uint32_t n, uint32_t time)
{
    channel_t *ch = s->channel + c;
    int32_t left = (int32_t)(sum * gain(s, c, false) / n), right = (int32_t)(sum * gain(s, c, true) / n);
    if (!s->mute && (left != ch->left || right != ch->right)) step(s, time, left - ch->left, right - ch->right);
    ch->left = left;
    ch->right = right;
}

static void run_wave(sound_t *s, uint32_t end)
{
    channel_t *ch = s->channel + 2;
    unsigned mask = REG(0x70) & 0x20 ? 63 : 31;
    if (s->mute)
    {
        int32_t late = (int32_t)(end - ch->next);
        if (late <= 0) return;
        uint32_t n = (uint32_t)late / ch->period + 1;
        ch->phase = (ch->phase + n) & mask;
        ch->next += n * ch->period;
        level(s, 2, wave_at(s, ch->phase), end);
        return;
    }
    if (ch->slow)
        while ((int32_t)(end - ch->next) > 0)
        {
            ch->phase = (ch->phase + 1) & mask;
            level(s, 2, wave_at(s, ch->phase), ch->next);
            ch->next += ch->period;
        }
    else AVERAGE(s, 2, ch, end, wave_at(s, ch->phase = (ch->phase + 1) & mask));
}

static inline unsigned shift_noise(channel_t *ch, bool narrow)
{
    unsigned v = ch->noise, bit = (v ^ v >> 1) & 1;
    v = v >> 1 | bit << 14;
    if (narrow) v = (v & ~64u) | bit << 6;
    ch->noise = v;
    return ~v & 1;
}

static void run_noise(sound_t *s, uint32_t end)
{
    channel_t *ch = s->channel + 3;
    bool narrow = REG(0x7c) & 8;
    int32_t late = (int32_t)(end - ch->next);
    if (late <= 0) return;
    if (s->mute)
    {
        uint32_t n = (uint32_t)late / ch->period + 1;
        ch->skipped += n;
        ch->next += n * ch->period;
        return;
    }
    if (ch->skipped)
    {
        for (uint32_t n = ch->skipped % (narrow ? 127 : 32767); n; n--) shift_noise(ch, narrow);
        ch->skipped = 0;
    }
    if (ch->slow)
        while ((int32_t)(end - ch->next) > 0)
        {
            level(s, 3, shift_noise(ch, narrow) ? ch->volume : 0, ch->next);
            ch->next += ch->period;
        }
    else AVERAGE(s, 3, ch, end, shift_noise(ch, narrow) ? ch->volume : 0);
}

static void run_channels(sound_t *s, uint32_t end)
{
    if (s->channel[0].on) run_square(s, 0, end);
    if (s->channel[1].on) run_square(s, 1, end);
    if (s->channel[2].on) run_wave(s, end);
    if (s->channel[3].on) run_noise(s, end);
}

static const uint8_t envelope_reg[4] = {0x63, 0x69, 0, 0x79}, length_reg[4] = {0x65, 0x6d, 0x75, 0x7d};

static void stop(sound_t *s, unsigned c, uint32_t time)
{
    s->channel[c].on = false;
    level(s, c, 0, time);
}

static void set_period(sound_t *s, unsigned c)
{
    channel_t *ch = s->channel + c;
    if (c == 3)
    {
        unsigned v = REG(0x7c), ratio = v & 7;
        ch->period = (ratio ? ratio * 64 : 32) << (v >> 4);
        ch->slow = ch->period >= 256;
    }
    else
    {
        ch->period = (2048 - ch->frequency) * (c == 2 ? 8 : 16);
        ch->slow = ch->period >= 352;
    }
}

static unsigned swept(const sound_t *s, unsigned from)
{
    unsigned v = REG(0x60), d = from >> (v & 7);
    return v & 8 ? from - d : from + d;
}

static void sequencer(sound_t *s, uint32_t time)
{
    unsigned n = s->sequence++ & 7;
    if (!(n & 1))
        for (unsigned c = 0; c < 4; c++)
        {
            channel_t *ch = s->channel + c;
            if (ch->on && REG(length_reg[c]) & 0x40 && ch->length && !--ch->length) stop(s, c, time);
        }
    if ((n & 3) == 2 && s->channel[0].on && s->channel[0].sweep_on && !--s->channel[0].sweep_count)
    {
        channel_t *ch = s->channel;
        unsigned pace = REG(0x60) >> 4 & 7;
        ch->sweep_count = pace ? pace : 8;
        if (pace)
        {
            unsigned f = swept(s, ch->shadow);
            if (f > 2047) stop(s, 0, time);
            else if (REG(0x60) & 7)
            {
                ch->shadow = ch->frequency = f;
                set_period(s, 0);
                if (swept(s, f) > 2047) stop(s, 0, time);
            }
        }
    }
    if (n == 7)
        for (unsigned c = 0; c < 4; c++)
        {
            channel_t *ch = s->channel + c;
            unsigned v = c == 2 ? 0 : REG(envelope_reg[c]);
            if (!ch->on || !(v & 7) || --ch->count) continue;
            ch->count = v & 7;
            unsigned old = ch->volume;
            if (v & 8) ch->volume += old < 15;
            else ch->volume -= old > 0;
            if (ch->amp && ch->volume != old) level(s, c, ch->volume, time);
        }
}

static void psg_run(sound_t *s, uint32_t time)
{
    while ((int32_t)(time - s->tick) >= 0)
    {
        run_channels(s, s->tick);
        sequencer(s, s->tick);
        s->tick += SEQUENCER;
    }
    run_channels(s, time);
}

static void trigger(sound_t *s, unsigned c, uint32_t time)
{
    channel_t *ch = s->channel + c;
    bool dac = c == 2 ? REG(0x70) & 0x80 : REG(envelope_reg[c]) & 0xf8;
    if (!ch->length) ch->length = c == 2 ? 256 : 64;
    if (c < 2) ch->frequency = REG(c ? 0x6c : 0x64) | (REG(c ? 0x6d : 0x65) & 7) << 8;
    if (c == 2)
    {
        ch->frequency = REG(0x74) | (REG(0x75) & 7) << 8;
        ch->phase = 0;
    }
    if (c == 3)
    {
        ch->noise = 0x7fff;
        ch->skipped = 0;
    }
    set_period(s, c);
    if (!ch->on || c > 1) ch->next = time + ch->period;
    if (c != 2)
    {
        unsigned v = REG(envelope_reg[c]);
        ch->volume = v >> 4;
        ch->count = v & 7;
    }
    if (!c)
    {
        unsigned v = REG(0x60);
        ch->shadow = ch->frequency;
        ch->sweep_count = v >> 4 & 7 ? v >> 4 & 7 : 8;
        ch->sweep_on = v & 0x77;
        if (v & 7 && swept(s, ch->shadow) > 2047) dac = false;
    }
    if (!dac)
    {
        stop(s, c, time);
        return;
    }
    ch->on = true;
    if (ch->amp && c != 2) level(s, c, ch->volume, time);
}

static void write_tone(sound_t *s, uint32_t reg, uint32_t v, uint32_t time)
{
    REG(reg) = v;
    switch (reg)
    {
    case 0x62: s->channel[0].length = 64 - (v & 63); break;
    case 0x68: s->channel[1].length = 64 - (v & 63); break;
    case 0x72: s->channel[2].length = 256 - v; break;
    case 0x78: s->channel[3].length = 64 - (v & 63); break;
    case 0x63: case 0x69: case 0x79:
        if (!(v & 0xf8)) stop(s, reg == 0x63 ? 0 : reg == 0x69 ? 1 : 3, time);
        break;
    case 0x70:
        if (!(v & 0x80)) stop(s, 2, time);
        break;
    case 0x7c: set_period(s, 3); break;
    case 0x64: case 0x6c: case 0x74: case 0x65: case 0x6d: case 0x75:
    {
        unsigned c = reg < 0x68 ? 0 : reg < 0x70 ? 1 : 2, low = c == 0 ? 0x64 : c == 1 ? 0x6c : 0x74;
        s->channel[c].frequency = REG(low) | (REG(low + 1) & 7) << 8;
        set_period(s, c);
        if (reg & 1 && v & 0x80) trigger(s, c, time);
        break;
    }
    case 0x7d:
        if (v & 0x80) trigger(s, 3, time);
        break;
    }
}

uint32_t sound_read(sound_t *s, uint32_t reg)
{
    if (reg >= 0x90) return s->wave[~REG(0x70) >> 6 & 1][reg - 0x90];
    if (reg == 0x84)
    {
        s->g->dirty++;
        psg_run(s, (uint32_t)gba_now(s->g));
        uint32_t v = REG(0x84) & 0x80;
        for (unsigned c = 0; c < 4; c++) v |= s->channel[c].on << c;
        return v;
    }
    if (reg == 0x65 || reg == 0x6d || reg == 0x75 || reg == 0x7d) return REG(reg) & 0x40;
    return REG(reg);
}

void sound_write(sound_t *s, uint32_t reg, uint32_t v)
{
    uint32_t time = (uint32_t)gba_now(s->g);
    psg_run(s, time);
    if (reg >= 0x90)
    {
        s->wave[~REG(0x70) >> 6 & 1][reg - 0x90] = v;
        return;
    }
    if (reg < 0x80)
    {
        if (REG(0x84) & 0x80) write_tone(s, reg, v, time);
        return;
    }
    if (reg == 0x84)
    {
        if (!(v & 0x80))
        {
            for (unsigned c = 0; c < 4; c++) stop(s, c, time);
            memset(s->reg, 0, 0x22);
        }
        REG(0x84) = v & 0x80;
        return;
    }
    REG(reg) = v;
    if (reg <= 0x82)    // Volumes and sides
        for (unsigned c = 0; c < 4; c++) level(s, c, s->channel[c].amp, time);
}

// --- Sample channels --------------------------------------------------------

static void add_side(sound_t *s, unsigned side, int from, int to, int32_t value)
{
    unsigned v = REG(0x83) >> (side ? 4 : 0) & 3;
    if (!value || !v) return;
    if (!(REG(0x82) >> (side ? 3 : 2) & 1)) value >>= 1;
    for (int i = from; i < to; i++)
    {
        if (v & 2) s->mix[i][0] += value;
        if (v & 1) s->mix[i][1] += value;
    }
}

void sound_fifo(sound_t *s, unsigned side, const int8_t *data, unsigned n, int64_t time)
{
    enum { REACH = 8 };
    if (s->mute || !(REG(0x84) & 0x80)) return;
    typeof(s->fifo[0]) *f = &s->fifo[side];
    uint32_t period = gba_timer_period(s->g, s->g->io[0x82 >> 1] >> (side ? 14 : 10) & 1), t = (uint32_t)time;
    uint32_t start = t - (n - 1) * period;
    if (f->count + n + REACH > HISTORY)
    {
        memmove(f->sample, f->sample + f->count - REACH, REACH * 2);
        f->count = REACH;
    }
    if (!f->count || period != f->period || start - f->time != period)
    {
        // After a gap the last value was held until now.
        int16_t held = f->count ? f->sample[f->count - 1] : 0;
        for (unsigned i = 0; i < REACH; i++) f->sample[i] = held;
        f->count = REACH;
    }
    for (unsigned i = 0; i < n; i++) f->sample[f->count + i] = data[i];
    f->count += n;
    f->time = t;
    f->period = period;

    // The time of a frame in samples, Q16, from the oldest one held here.
    int64_t at = ((int64_t)f->frame << 24) - s->fraction;
    int32_t cycles = (int32_t)(at / SYNTH_RATE) - (int32_t)(t - s->origin);
    int32_t x = (int32_t)((((int64_t)cycles << 16) / (int32_t)period)) + ((int32_t)(f->count - 1) << 16);
    int32_t move = (int32_t)(((uint64_t)GBA_CLOCK << 16) / SYNTH_RATE / period);
    int32_t last = (int32_t)(f->count - 4) << 16;
    unsigned v = REG(0x83) >> (side ? 4 : 0) & 3, shift = REG(0x82) >> (side ? 3 : 2) & 1 ? 6 : 7;
    int i = f->frame;
    for (; x < 3 << 16 && i < FRAMES; i++, x += move) add_side(s, side, i, i + 1, f->sample[0] * 256);
    for (; x < last && i < FRAMES; i++, x += move)
    {
        const int16_t *p = f->sample + (x >> 16) - 3, *k = gba_sample_kernel[x >> 10 & 63];
        int32_t sum = p[0] * k[0] + p[1] * k[1] + p[2] * k[2] + p[3] * k[3] +
                      p[4] * k[4] + p[5] * k[5] + p[6] * k[6] + p[7] * k[7];
        sum >>= shift;
        if (v & 2) s->mix[i][0] += sum;
        if (v & 1) s->mix[i][1] += sum;
    }
    f->frame = i;
}

// --- Output -----------------------------------------------------------------

static void set_origin(sound_t *s, uint64_t frame)
{
    int64_t t = sound_time(frame);
    s->origin = (uint32_t)t;
    s->fraction = (uint32_t)((uint64_t)t * SYNTH_RATE - frame * GBA_CLOCK);
}

void sound_mute(sound_t *s) { s->mute = s->g->mute = true; }

// Takes n frames out of a buffer that is zero from end on.
static void take(int32_t (*p)[2], int n, int end)
{
    if (end <= 0) return;
    const int left = end > n ? end - n : 0;
    memmove(p, p + n, left * sizeof(p[0]));
    memset(p + left, 0, (end - left) * sizeof(p[0]));
}

int sound_take(sound_t *s, int16_t *out, int frames, uint64_t frame)
{
    enum { PIECE = 64 };
    psg_run(s, (uint32_t)s->g->time);
    if (s->mute) return 0;
    int mixed = 0;              // End of what the sample channels have written
    for (unsigned side = 0; side < 2; side++)
    {
        typeof(s->fifo[0]) *f = &s->fifo[side];
        if (f->count && f->frame < frames)
        {
            add_side(s, side, f->frame, frames, f->sample[f->count - 1] * 256);
            f->frame = frames;
        }
        if (f->count && f->frame > mixed) mixed = f->frame;
        f->frame = f->frame > frames ? f->frame - frames : 0;
    }
    const bool native = s->g->native && REG(0x84) & 0x80;
    int32_t a = s->sum[0], b = s->sum[1], x = s->dc[0], y = s->dc[1];
    for (int i = 0; i < frames; i += PIECE)
    {
        const int n = frames - i < PIECE ? frames - i : PIECE;
        int32_t piece[PIECE][2], *m = piece[0], *const stop = m + 2 * n;
        if (native) mp2k_mix(s->g->mp2k, piece, frame + i, n, REG(0x82) | REG(0x83) << 8);
        else if (i < mixed) memcpy(piece, s->mix + i, n * sizeof(piece[0]));
        else memset(piece, 0, n * sizeof(piece[0]));
        const bool still = i >= s->ahead;
        const int32_t *d = s->delta[i];
        for (; m < stop; m += 2)
        {
            if (!still)
            {
                a += *d++;
                b += *d++;
            }
            int32_t l = (a >> 14) + m[0], r = (b >> 14) + m[1];
            // The output stage blocks direct current.
            x += ((l << 8) - x) >> 10;
            y += ((r << 8) - y) >> 10;
            l -= x >> 8;
            r -= y >> 8;
            if (l != (int16_t)l) l = l >> 31 ^ 0x7fff;
            if (r != (int16_t)r) r = r >> 31 ^ 0x7fff;
            *out++ = (int16_t)l;
            *out++ = (int16_t)r;
        }
    }
    s->sum[0] = a;
    s->sum[1] = b;
    s->dc[0] = x;
    s->dc[1] = y;
    take(s->mix, frames, mixed);
    take(s->delta, frames, s->ahead);
    s->ahead = s->ahead > frames ? s->ahead - frames : 0;
    set_origin(s, frame + frames);
    return frames;
}

void sound_begin(sound_t *s, uint64_t frame)
{
    memset(s->delta, 0, sizeof(s->delta));
    memset(s->mix, 0, sizeof(s->mix));
    s->ahead = 0;
    memset(s->fifo, 0, sizeof(s->fifo));
    s->sum[0] = s->sum[1] = 0;
    for (unsigned c = 0; c < 4; c++)
    {
        s->sum[0] += s->channel[c].left * 16384;
        s->sum[1] += s->channel[c].right * 16384;
    }
    s->dc[0] = s->sum[0] >> 6;
    s->dc[1] = s->sum[1] >> 6;
    s->mute = s->g->mute = false;
    if (s->g->mp2k) mp2k_begin(s->g->mp2k, frame);
    set_origin(s, frame);
}

size_t sound_state(sound_t *s, void **state)
{
    *state = s;
    return offsetof(sound_t, mark);
}

void sound_reset(sound_t *s)
{
    gba_t *g = s->g;
    memset(s, 0, sizeof(*s));
    s->g = g;
    s->tick = SEQUENCER;
    sound_begin(s, 0);
}

sound_t *sound_open(gba_t *g)
{
    sound_t *s = calloc(1, sizeof(*s));
    if (s) s->g = g;
    return s;
}

unsigned sound_levels(const sound_t *s, uint8_t *level, bool samples)
{
    static const uint8_t part[8] = {0, 15, 7, 3, 11, 11, 11, 11};       // Of the wave
    for (unsigned c = 0; c < 4; c++)
    {
        const int left = gain(s, c, false), right = gain(s, c, true), volume = c == 2 ? part[REG(0x73) >> 5] : s->channel[c].volume;
        level[c] = s->channel[c].on ? decoder_level(volume * (left > right ? left : right), 14) : 0;
    }
    if (!samples) return 4;
    for (unsigned side = 0; side < 2; side++)
    {
        const typeof(s->fifo[0]) *f = &s->fifo[side];
        int low = 127, high = -128;
        for (unsigned i = f->count > 64 ? f->count - 64 : 0; i < f->count; i++)
        {
            if (f->sample[i] < low) low = f->sample[i];
            if (f->sample[i] > high) high = f->sample[i];
        }
        // Nothing came for a while: it stands still.
        const bool on = high > low && REG(0x83) >> 4 * side & 3 && (int32_t)(s->origin - f->time) < 1 << 19;
        level[4 + side] = on ? decoder_level(high - low, REG(0x82) >> (2 + side) & 1 ? 8 : 9) : 0;
    }
    return 6;
}

void sound_close(sound_t *s) { free(s); }
