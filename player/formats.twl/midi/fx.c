// Reverb and chorus at half of the output rate.
#include <stdlib.h>
#include <string.h>
#include "msynth.h"

enum {
    RATE = SYNTH_RATE / 2, FRAMES = BLOCK / 2,
    LINES = 8, PASSES = 3,
    CHORUS = 1024,
    SHIFT = VOLUME,         // From the sums to the 16 bits of the lines
    NEAREST = (FRAMES + 2) << 16,   // Shortest delay of the chorus
};
// Even lengths, half of them prime. From 32 to 71 ms, and of the diffusers in front.
#ifdef MUSIC_NTR
static const uint16_t length[PASSES + LINES] = {74, 118, 206, 526, 586, 662, 758, 838, 934, 1046, 1174};
#else
static const uint16_t length[PASSES + LINES] = {106, 166, 302, 758, 862, 974, 1082, 1214, 1366, 1522, 1706};
#endif

struct fx {
    // The first FRAMES samples of a line are repeated after its end, two times
    // as many of the chorus, so that a block is always in one piece.
    int16_t *line[PASSES + LINES], *chorus;
    uint16_t at[PASSES + LINES], chorus_at;
    uint16_t back[LINES];           // Feedback, Q15
    int32_t damp[LINES];            // State of the low-pass
    int16_t soft;                   // Its coefficient, Q15
    int16_t in, chorus_out, chorus_back;    // Q15
    int32_t cut;                    // State of the low-cut of the input
    uint32_t phase, turn;           // Chorus
    int32_t delay, depth;           // Q16 frames
    uint32_t tail, left;            // Frames that ring after the input, frames to go
    uint32_t chorus_left;
    int32_t data[];
};

struct fx *fx_open(void)
{
    unsigned n = CHORUS + 2 * FRAMES;
    for (int i = 0; i < PASSES + LINES; i++) n += length[i] + FRAMES;
    struct fx *f = calloc(1, sizeof(*f) + n * sizeof(int16_t));
    if (!f) return NULL;
    int16_t *p = (int16_t *)f->data;
    f->chorus = p;
    p += CHORUS + 2 * FRAMES;
    for (int i = 0; i < PASSES + LINES; p += length[i++] + FRAMES) f->line[i] = p;
    return f;
}

void fx_reset(struct fx *f)
{
    f->left = f->chorus_left = 0;
    f->phase = 0;
    f->cut = 0;
    memset(f->damp, 0, sizeof(f->damp));
    memset(f->data, 0, (uint8_t *)(f->line[PASSES + LINES - 1] + length[PASSES + LINES - 1] + FRAMES) - (uint8_t *)f->data);
}

bool fx_silent(const struct fx *f) { return !(f->left | f->chorus_left); }

void fx_setup(struct fx *f, int type, int time, int level, int chorus, int chorus_level)
{
    // Rooms, halls, plate, and the two delays of the GS list as short rooms.
    static const uint8_t time_of[8] = {90, 100, 110, 128, 128, 120, 80, 80};     // 128: as the time says
    static const uint8_t bright[8] = {40, 52, 60, 66, 60, 92, 70, 70};
    type &= 7;
    // 1.6 s at the middle, a factor of 4 over the range.
    uint32_t seconds = (uint64_t)midi_gain((127 - time) * 1024) * (6554 * time_of[type]) >> 38;      // Q10
    if (seconds < 100) seconds = 100;
    f->soft = bright[type] << 8;
    uint64_t power = 0;
    for (int i = 0; i < LINES; i++)
    {
        // 60 dB are 9.966 octaves.
        uint32_t loss = (uint64_t)length[PASSES + i] * 653133 * 1024 / (RATE * seconds);
        uint32_t back = midi_gain(loss) >> 16;
        f->back[i] = back > 32700 ? 32700 : back;
        power += 32768 - ((uint32_t)f->back[i] * f->back[i] >> 15);
    }
    // About the same loudness for every length.
    uint32_t root = midi_log2(power / LINES);
    uint32_t in = midi_gain(((15u << 16) - root) / 2) >> 16;
    f->in = in * level * 3 / 256 > 32767 ? 32767 : in * level * 3 / 256;
    f->tail = seconds * RATE >> 9;
    // Rate in 1/100 Hz, delay and depth in 1/10 ms, feedback in 1/128.
    static const uint8_t kind[8][4] = {
        {36, 80, 10, 0}, {40, 120, 32, 8}, {42, 120, 36, 10}, {55, 140, 60, 16},
        {24, 100, 40, 72}, {20, 24, 20, 100}, {1, 250, 0, 0}, {1, 250, 0, 80}};
    const uint8_t *k = kind[chorus & 7];
    f->turn = (uint32_t)(4294967296.0 / 100 / RATE) * k[0];
    f->delay = (uint32_t)(65536.0 / 10000 * RATE) * k[1];
    f->depth = (uint32_t)(65536.0 / 10000 * RATE) * k[2] / 2;
    f->chorus_back = k[3] << 8;
    f->chorus_out = chorus_level * 256;
}

static inline int16_t clip(int32_t v) { return v == (int16_t)v ? v : v >> 31 ^ 32767; }

// After a block was written at the position of a line: keeps the repeated part
// the same, and goes on.
static void move_on(int16_t *line, uint16_t *position, unsigned whole)
{
    unsigned at = *position, end = at + FRAMES;
    if (at < FRAMES) memcpy(line + whole + at, line + at, (FRAMES - at) * sizeof(*line));
    if (end >= whole)
    {
        end -= whole;
        memcpy(line, line + whole, end * sizeof(*line));
    }
    *position = end;
}

static __attribute__((noinline)) void reverb(struct fx *f, const int32_t *in, int32_t *sum)
{
    int32_t x[FRAMES], mid[FRAMES], side[2 * FRAMES];
    if (in)
    {
        f->left = f->tail;
        int32_t cut = f->cut, gain = f->in;
        for (unsigned i = 0; i < FRAMES; i++)
        {
            // Less below 150 Hz.
            int32_t v = in[i] >> 4;
            cut += (v - cut) >> 5;
            int64_t y = (int64_t)(v - cut) * gain >> (SHIFT - 5);
            x[i] = y == (int32_t)y ? y : y < 0 ? INT32_MIN : INT32_MAX;
        }
        f->cut = cut;
    }
    else
    {
        f->left = f->left > FRAMES ? f->left - FRAMES : 0;
        memset(x, 0, sizeof(x));
    }
    for (int i = 0; i < PASSES; i++)
    {
        midi_diffuse(f->line[i] + f->at[i], x, FRAMES);
        move_on(f->line[i], f->at + i, length[i]);
    }
    // The lines are read into both sides, then written back in place with the
    // reflection of a Householder matrix. Half of them have the other sign.
    memset(side, 0, sizeof(side));
    int16_t **line = f->line + PASSES;
    uint16_t *at = f->at + PASSES;
    for (int i = 0; i < LINES; i++) midi_side(line[i] + at[i], side + (i & 1), FRAMES, i & 2 ? -1 : 1);
    midi_wet(side, sum, mid, FRAMES);
    for (int i = 0; i < LINES; i++)
    {
        f->damp[i] = (i & 2 ? midi_feed_minus : midi_feed)(line[i] + at[i], mid, x, FRAMES, f->damp[i], (uint32_t)f->back[i] << 16 | f->soft);
        move_on(line[i], at + i, length[PASSES + i]);
    }
}

static __attribute__((noinline)) void chorus(struct fx *f, const int32_t *in, int32_t *sum)
{
    if (in) f->chorus_left = RATE;
    else f->chorus_left = f->chorus_left > FRAMES ? f->chorus_left - FRAMES : 0;
    int32_t back[FRAMES];
    unsigned at = f->chorus_at;
    for (int c = 0; c < 2; c++)
    {
        // The delay moves in a straight line within a block.
        int32_t delay[2];
        for (int e = 0; e < 2; e++)
        {
            uint32_t phase = f->phase + e * FRAMES * f->turn + c * (3u << 30);
            int32_t wave = (int32_t)((phase >> 31 ? ~phase : phase) >> 16);     // 0..32767, a triangle
            // Rounded: 3x^2 - 2x^3
            wave = (wave * wave >> 15) * (3 * 32768 - 2 * wave) >> 15;
            delay[e] = f->delay + ((int64_t)f->depth * (wave * 2 - 32768) >> 15);
            if (delay[e] < NEAREST) delay[e] = NEAREST;
        }
        uint32_t place = ((at + CHORUS) << 16) - delay[0], step = 65536 - (delay[1] - delay[0]) / FRAMES;
        const int16_t *p = f->chorus + (place >> 16 & (CHORUS - 1));
        place &= 0xffff;
        int gain = f->chorus_out;
        int32_t *out = sum + c;
        // The delay gets longer or shorter by less than a frame per block.
        for (unsigned i = 0; i < FRAMES; i++, out += 2)
        {
            const int16_t *q = p + (place >> 16);
            int32_t a = q[0], b = q[1];
            a += (b - a) * (int32_t)(place >> 1 & 32767) >> 15;
            place += step;
            *out += (a * gain >> 15) << SHIFT;
            if (!c) back[i] = a;
        }
    }
    f->phase += FRAMES * f->turn;
    int16_t *p = f->chorus + at;
    for (unsigned i = 0; i < FRAMES; i++) p[i] = clip((in ? in[i] >> SHIFT : 0) + (back[i] * f->chorus_back >> 15));
    if (at < 2 * FRAMES) memcpy(p + CHORUS, p, FRAMES * sizeof(*p));
    f->chorus_at = (at + FRAMES) & (CHORUS - 1);
}

void fx_run(struct fx *f, const int32_t *wet, const int32_t *dry, int32_t *sum)
{
    if (wet || f->left) reverb(f, wet, sum);
    if (dry || f->chorus_left) chorus(f, dry, sum);
}
