// The sound chip: 24 ADPCM voices with envelopes, noise, modulation, reverb.
#include <stdlib.h>
#include <string.h>
#include "../../codecs/helix/player_buffers.h"
#include "decoder.h"
#include "psx.h"
#include "spu.h"

typedef uint32_t u32;

enum { VOICES = 24, CHUNK = 64, HALF = CHUNK / 2, PAST = 19, KEEP = 8, SAMPLES = 28, LAG = 8, PAGES = SPU_RAM >> LINE_BITS };
enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };
enum { A_ENABLE = 0x8000, A_UNMUTE = 0x4000, A_REVERB = 0x80, A_IRQ = 0x40 };
// Registers after those of the voices
enum { MVOL = 0x180, EVOL = 0x184, KON = 0x188, KOF = 0x18c, PMON = 0x190, NON = 0x194, EON = 0x198, ENDX = 0x19c,
       ESA = 0x1a2, IRQA = 0x1a4, TSA = 0x1a6, DATA = 0x1a8, ATTR = 0x1aa, STATX = 0x1ae, NOW = 0x200 };

// A volume that moves: the envelope of a voice, or a sweep.
typedef struct {
    int32_t level;              // -0x8000..0x7fff
    int32_t step;               // 0 if it stands still
    uint16_t counter;
    uint8_t rate;               // The counter gains 1 << rate per frame
    bool down, curved, negative;
    uint8_t shift;
} ramp_t;

typedef struct {
    u32 pos;                    // Q12, from the first sample of the block
    u32 next, repeat;           // Addresses of blocks
    ramp_t env, side[2];
    uint8_t phase, flags;
    bool swept, fixed;          // fixed: the program set the repeat address
    bool blank;                 // Nothing but zeros in its buffer
    u32 step, inverse;          // 2^32 / step, rounded up
    // The blocks from here to the present one lie in a row. If period is not 0,
    // it is a loop of so many. Known for one state of the memory.
    u32 from, period, loads;
    u32 when;                   // Frame it is at while it lags behind
} voice_t;

// What the inner loops read and write all the time. If possible it lies in the
// memory without cache misses.
typedef struct {
    int16_t gauss[256][4] __attribute__((aligned(8)));
    spu_buffer_t buf[VOICES];
    int32_t dry[CHUNK * 2], wet[CHUNK * 2];
    // Every side of the reverb has every second frame. Its input there, in
    // between, and its output, with what the filters need from the past.
    uint32_t window[2][(PAST + HALF + 1) / 2], middle[2][(PAST + HALF + 1) / 2], back[2][(PAST + HALF + 1) / 2];
    uint32_t keep[KEEP][HALF / 2];
    int16_t modulator[CHUNK], noises[CHUNK];
} work_t;

struct spu {
    // Saved in checkpoints, up to mark
    int64_t at;                 // Time of the next frame
    uint16_t reg[0x100];
    voice_t voice[VOICES];
    ramp_t main[2];
    u32 ended, address;         // ENDX, transfer address
    int32_t noise_timer;
    int16_t noise;
    bool irq;
    // While muted, a voice goes on when somebody looks at it or changes it.
    bool lazy;
    u32 now, all;               // Frame of the chip, and one that all voices have reached
    u32 loads;                  // Changes with the contents of the memory
    // Reverb
    u32 cursor;
    uint8_t mark;
    // Output
    psx_t *p;
    int16_t *to;
    int room, fill;             // Frames of space, frames that have their voices
    bool mute, sent;            // sent: something went to the reverb
    int32_t was[2];             // Main volume at the start of the chunk
    work_t *w, *own;
    void *fast;                 // Where w is, if borrowed
    u32 still;                  // Bytes of silence it has gone through
    bool checked, simple, dead; // See reverb_plan
    uint8_t kept[32];           // Slot in keep + 1 of what a register reads
    uint8_t clean[PAGES];
    uint8_t *ram;
};

#define REG(a) s->reg[(a) >> 1]

static inline int32_t clamp16(int32_t v) { return v != (int16_t)v ? v >> 31 ^ 0x7fff : v; }
static u32 pair(const spu_t *s, unsigned reg) { return REG(reg) | (u32)(REG(reg + 2) & 0xff) << 16; }

// --- Ramps ------------------------------------------------------------------

// rate: 5 bits of shift, 2 bits of step
static void ramp_set(ramp_t *r, unsigned rate, bool down, bool curved, bool negative)
{
    unsigned shift = rate >> 2;
    int32_t step = 7 - (int32_t)(rate & 3);
    r->down = down;
    r->curved = curved;
    r->negative = negative;
    if (down != negative) step = ~step;
    r->step = step * (1 << (shift < 11 ? 11 - shift : 0));
    int up = 15 - (shift > 11 ? (int)shift - 11 : 0);
    r->rate = up > 0 ? up : 0;
    r->shift = shift;
    r->counter = 0;
    if (rate == 0x7f) r->step = 0;
}

static inline void ramp_step(ramp_t *r)
{
    int32_t step = r->step, v = r->level;
    if (r->curved && r->down) step = step * v >> 15;
    v += step;
    if (!r->down) v = v < -0x8000 ? -0x8000 : v > 0x7fff ? 0x7fff : v;
    else if (r->negative) v = v < -0x8000 ? -0x8000 : v > 0 ? 0 : v;
    else if (v < 0) v = 0;
    r->level = v;
}

// Moves on by at most n frames, but only until the level leaves low..high.
// Returns the frames that took.
static int ramp_run(ramp_t *r, int n, int32_t low, int32_t high)
{
    if (!r->step) return n;
    if (!r->curved || (!r->down && r->level < 0x6000))
    {
        // A straight line. Is it one until the end?
        const int first = (int)((0x8000u - r->counter + (1u << r->rate) - 1) >> r->rate), rest = n - first;
        if (rest < 0)
        {
            r->counter += (uint16_t)((u32)n << r->rate);
            return n;
        }
        const int32_t to = r->level + r->step * (1 + (rest >> (15 - r->rate)));
        if (to > low && to < high && to < (r->curved ? 0x6000 : 0x7fff) && to > (r->negative ? -0x8000 : 0) && !(r->negative && to >= 0))
        {
            r->level = to;
            r->counter = (rest & ((1 << (15 - r->rate)) - 1)) << r->rate;
            return n;
        }
    }
    int done = 0;
    while (done < n)
    {
        // An exponential rise slows down to a quarter near the top.
        unsigned rate = r->rate;
        ramp_t now = *r;
        if (r->curved && !r->down && r->level > 0x6000)
        {
            if (r->shift < 10) now.step >>= 2;
            else if (r->shift > 10) rate = rate > 2 ? rate - 2 : 0;
            else now.step >>= 1, rate--;
        }
        const int wait = (int)((0x8000u - r->counter + (1u << rate) - 1) >> rate), rest = n - done - wait;
        if (rest < 0)
        {
            r->counter += (uint16_t)((u32)(n - done) << rate);
            return n;
        }
        int count = 1 + (rest >> (15 - rate));
        if (count > 4 && !r->negative)
        {
            // All steps are the same until the level gets to a certain place.
            int32_t step = now.step, to;
            if (!r->down) to = r->curved && r->level <= 0x6000 ? 0x6001 : 0x7fff;
            else if (!r->curved) to = 0;
            else
            {
                step = step * r->level >> 15;
                to = step < 0 && step >= -32 ? (int32_t)(((u32)~step << 15) / (u32)-now.step) : r->level;
            }
            if (to < low) to = low;
            if (to > high) to = high;
            const int32_t gap = r->down ? r->level - to : to - r->level, size = abs(step);
            if (gap <= size) count = 1;
            else if (size * count >= gap) count = (int)((u32)(gap + size - 1) / (u32)size);
            now.level += step * (count - 1);
        }
        else count = 1;
        done += wait + ((count - 1) << (15 - rate));
        r->counter = 0;
        ramp_step(&now);
        r->level = now.level;
        if (r->level <= low || r->level >= high) break;
        if (r->level == (r->down ? r->negative ? -0x8000 : 0 : 0x7fff))
        {
            r->step = 0;                            // At the end, for good
            return n;
        }
    }
    return done;
}

static void phase_begin(spu_t *s, unsigned i, unsigned phase)
{
    voice_t *v = s->voice + i;
    unsigned a = REG(i * 16 + 8), b = REG(i * 16 + 10);
    v->phase = phase;
    switch (phase)
    {
    case ATTACK: ramp_set(&v->env, a >> 8 & 0x7f, false, a >> 15, false); break;
    case DECAY: ramp_set(&v->env, a >> 2 & 0x3c, true, true, false); break;
    case SUSTAIN: ramp_set(&v->env, b >> 6 & 0x7f, b >> 14 & 1, b >> 15, false); break;
    case RELEASE: ramp_set(&v->env, (b & 31) << 2, true, b >> 5 & 1, false); if ((b & 31) == 31) v->env.step = 0; break;
    }
}

// To the next phase, if the level is there.
static void phase_check(spu_t *s, unsigned i)
{
    voice_t *v = s->voice + i;
    if (v->phase == ATTACK && v->env.level >= 0x7fff) phase_begin(s, i, DECAY);
    if (v->phase == DECAY && v->env.level <= (((REG(i * 16 + 8) & 15) + 1) << 11)) phase_begin(s, i, SUSTAIN);
    else if (v->phase == RELEASE && v->env.level <= 0) v->phase = OFF;
}

// Moves the envelope of a voice on, until its phase changes.
static int envelope(spu_t *s, unsigned i, int n)
{
    voice_t *v = s->voice + i;
    int32_t low = -1, high = 0x10000;
    if (v->phase == ATTACK) high = 0x7fff;
    else if (v->phase == DECAY) low = ((REG(i * 16 + 8) & 15) + 1) << 11;
    else if (v->phase == RELEASE) low = 0;
    int done = ramp_run(&v->env, n, low, high);
    phase_check(s, i);
    return done;
}

static void side_set(ramp_t *r, unsigned v)
{
    if (v & 0x8000) ramp_set(r, v & 0x7f, v >> 13 & 1, v >> 14 & 1, v >> 12 & 1);
    else
    {
        r->level = (int16_t)(v << 1);
        r->step = 0;
    }
}

// --- Voices -----------------------------------------------------------------

static uint32_t *buffer(spu_t *s, const voice_t *v) { return s->w->buf[v - s->voice]; }

static void clear(spu_t *s, voice_t *v)
{
    memset(buffer(s, v), 0, sizeof(spu_buffer_t));
    v->blank = true;
}

static void decode(spu_t *s, voice_t *v, const uint8_t *in)
{
    // Weights of the last two samples in Q14
#define WEIGHTS(a, b) ((uint16_t)((a) * 256) | (u32)((b) * 256) << 16)
    static const u32 predict[8] = {0, WEIGHTS(60, 0), WEIGHTS(115, -52), WEIGHTS(98, -55), WEIGHTS(122, -60)};
    const unsigned head = in[0], shift = (head & 15) > 12 ? 9 : head & 15;
    spu_adpcm(buffer(s, v), in, predict[head >> 4 & 7], 1u << (14 - shift));
}

static void next_block(spu_t *s, voice_t *v)
{
    const u32 at = v->next;
    v->flags = s->ram[at + 1];
    v->next = (at + 16) & (SPU_RAM - 16);
    if (v->flags & 4 && !v->fixed) v->repeat = at;
}

static void read_block(spu_t *s, voice_t *v)
{
    const u32 at = v->next;
    next_block(s, v);
    if (REG(ATTR) & A_IRQ && (u32)REG(IRQA) * 8 - at < 16 && !s->irq)
    {
        s->irq = true;
        psx_irq(s->p, IRQ_SPU);
    }
    // Without sound only the flags count, unless another voice listens.
    if (!s->mute || pair(s, PMON))
    {
        v->blank = false;
        decode(s, v, s->ram + at);
    }
    else if (!v->blank) clear(s, v);
}

// Behind the last block of a sample: back to the start of its loop.
static void jump(spu_t *s, voice_t *v)
{
    const u32 at = (v->next - 16) & (SPU_RAM - 16), to = v->repeat;
    v->period = v->loads == s->loads && to >= v->from && to <= at ? (at - to) / 16 + 1 : 0;
    v->from = v->next = to;
    v->loads = s->loads;
    s->ended |= 1u << (v - s->voice);
}

// The block is over. Returns false if the voice ends with it.
static bool turn_block(spu_t *s, voice_t *v)
{
    v->pos -= SAMPLES << 12;
    if (v->flags & 1)
    {
        jump(s, v);
        if (!(v->flags & 2))
        {
            v->phase = OFF;
            v->env.level = 0;
            return false;
        }
    }
    read_block(s, v);
    return true;
}

static void key_on(spu_t *s, unsigned i)
{
    voice_t *v = s->voice + i;
    v->from = v->next = (u32)REG(i * 16 + 6) * 8 & (SPU_RAM - 16);
    v->period = 0;
    v->loads = s->loads;
    v->pos = 0;
    v->fixed = false;
    if (!v->blank) clear(s, v);
    v->env.level = 0;
    phase_begin(s, i, ATTACK);
    s->ended &= ~(1u << i);
    read_block(s, v);
}

static void pitch(spu_t *s, unsigned i)
{
    voice_t *v = s->voice + i;
    u32 step = REG(i * 16 + 4);
    if (step > 0x3fff) step = 0x4000;
    if (step == v->step) return;
    v->step = step;
    v->inverse = step > 1 ? ~0u / step + 1 : ~0u;
}

// Everything rare, one frame after the other: noise, modulated pitch, and
// voices that modulate the next one. Returns the frames until the block ends.
static int voice_slow(spu_t *s, unsigned i, int32_t *out, int first, int n, spu_gain_t *g)
{
    voice_t *v = s->voice + i;
    bool noise = pair(s, NON) >> i & 1, bent = i && pair(s, PMON) >> i & 1, bends = i < VOICES - 1 && pair(s, PMON) >> (i + 1) & 1;
    const uint32_t *buf = buffer(s, v);
    u32 pos = v->pos, step = v->step;
    int done = 0;
    for (; done < n && pos < SPU_BLOCK_END; done++, first++, g->level += g->change)
    {
        const int16_t *k = g->weights[pos >> 4 & 255], *x = (const int16_t *)(buf + (pos >> 13) + (pos >> 12 & 1) * 16);
        // Rounded like the hardware does, small errors of a pitch add up.
        int32_t y = noise ? s->w->noises[first] : (x[0] * k[0] >> 15) + (x[1] * k[1] >> 15) + (x[2] * k[2] >> 15) + (x[3] * k[3] >> 15);
        y = y * (g->level >> 15) >> 15;
        if (bent)
        {
            int32_t f = s->w->modulator[first] + 0x8000;
            step = (u32)((int32_t)(int16_t)REG(i * 16 + 4) * f >> 15) & 0xffff;
            if (step > 0x3fff) step = 0x4000;
        }
        if (bends) s->w->modulator[first] = (int16_t)y;
        out[2*first] += y * g->left >> 3;
        out[2*first + 1] += y * g->right >> 3;
        pos += step;
    }
    v->pos = pos;
    return done;
}

// Volumes move whether the voice is on or not.
static void sweep(voice_t *v, int n)
{
    if (!v->swept) return;
    ramp_run(v->side, n, -0x10000, 0x10000);
    ramp_run(v->side + 1, n, -0x10000, 0x10000);
}

// A voice that is off does not bend the next one.
static void straight(spu_t *s, unsigned i, int from, int to)
{
    if (i < VOICES - 1 && pair(s, PMON) >> (i + 1) & 1) memset(s->w->modulator + from, 0, (to - from) * 2);
}

// n frames of a voice. out is NULL while muted.
static void voice_run(spu_t *s, unsigned i, int32_t *out, int n)
{
    // Frames over which a curve is near enough to a line, by the shift.
    static const uint8_t reach[11] = {4, 4, 4, 4, 4, 4, 8, 16, 32, 64, 128};
    // 65536 / n, for lines of up to CHUNK frames
    static const uint16_t part[CHUNK + 1] = {0, 65535, 32768, 21845, 16384, 13107, 10922, 9362, 8192, 7281, 6553, 5957, 5461, 5041, 4681, 4369, 4096,
        3855, 3640, 3449, 3276, 3120, 2978, 2849, 2730, 2621, 2520, 2427, 2340, 2259, 2184, 2114, 2048, 1985, 1927, 1872, 1820, 1771, 1724, 1680, 1638,
        1598, 1560, 1524, 1489, 1456, 1424, 1394, 1365, 1337, 1310, 1285, 1260, 1236, 1213, 1191, 1170, 1149, 1129, 1110, 1092, 1074, 1057, 1040, 1024};
    voice_t *v = s->voice + i;
    u32 step = v->step, modes = pair(s, NON) | pair(s, PMON) | pair(s, PMON) >> 1;
    bool slow = modes >> i & 1;
    int first = 0, swept = 0;
    while (first < n && v->phase != OFF)
    {
        int m = n - first;
        const int32_t from = v->env.level;
        if (v->swept && m > 8) m = 8;
        if (v->env.step)
        {
            if (v->env.curved && v->env.shift < 10 && m > reach[v->env.shift]) m = reach[v->env.shift];
            m = envelope(s, i, m);
        }
        sweep(v, m);
        swept += m;
        int32_t change = v->phase == OFF && !v->env.level ? -from : v->env.level - from;
        spu_gain_t g = {(const int16_t (*)[4])s->w->gauss, from << 15, (change * part[m]) >> 1, v->side[0].level >> 1, v->side[1].level >> 1};
        bool last = v->phase == OFF;
        while (m > 0)
        {
            if (v->pos >= SPU_BLOCK_END)
            {
                if (turn_block(s, v)) continue;
                sweep(v, n - swept);
                straight(s, i, first, n);
                return;
            }
            int k = m;
            if (slow)
            {
                // Pitch and output of its neighbour matter even while muted.
                if (!out) g.left = g.right = 0;
                k = voice_slow(s, i, out ? out : s->w->dry, first, m, &g);
            }
            else
            {
                // Just as far as the end of the block
                const u32 room = SPU_BLOCK_END - v->pos;
                if (step * (u32)m >= room) k = (int)((uint64_t)(room + step - 1) * v->inverse >> 32);
                // Its level moves every second frame only, too coarse for a steep attack.
                if (!k || abs(g.change) >= 1 << 23) k = 1;
                // Between the levels of the two
                const int32_t half = k > 1 ? g.change >> 1 : 0;
                g.level += half;
                if (out && (g.left | g.right)) spu_voice(out + 2 * first, s->w->buf[i], v->pos, step, k, &g);
                v->pos += step * k;
                g.level += g.change * k - half;
            }
            first += k;
            m -= k;
        }
        if (last) break;
    }
    sweep(v, n - swept);
    if (first < n) straight(s, i, first, n);
}

// Moves a voice on by n frames without any sound, in a few steps.
static void skip(spu_t *s, unsigned i, int n)
{
    voice_t *v = s->voice + i;
    int left = n;
    while (left && v->env.step && v->phase != OFF) left -= envelope(s, i, left);
    if (v->phase == OFF) n -= left;
    // A block turns with the first frame behind it.
    u32 blocks = (v->pos + v->step * (u32)(n - 1)) / SPU_BLOCK_END;
    v->pos += v->step * (u32)n - blocks * SPU_BLOCK_END;
    if (blocks && !v->blank) clear(s, v);
    while (blocks)
    {
        if (v->period && v->loads == s->loads && v->repeat == v->from)
        {
            u32 k = ((v->next - 16) & (SPU_RAM - 16)) - v->from;
            k = k / 16 + blocks;
            if (k >= v->period)
            {
                s->ended |= 1u << i;
                k %= v->period;
            }
            v->next = v->from + k * 16;
            next_block(s, v);
            return;
        }
        if (v->flags & 1)
        {
            jump(s, v);
            if (!(v->flags & 2))
            {
                v->phase = OFF;
                v->env.level = 0;
                return;
            }
        }
        next_block(s, v);
        blocks--;
    }
}

static void catch_up(spu_t *s, unsigned i)
{
    voice_t *v = s->voice + i;
    if (!s->lazy) return;
    const int n = (int)(s->now - v->when);
    v->when = s->now;
    if (!n) return;
    sweep(v, n);
    if (v->phase != OFF) skip(s, i, n);
}

static void all_catch_up(spu_t *s)
{
    if (!s->lazy || s->all == s->now) return;
    for (unsigned i = 0; i < VOICES; i++) catch_up(s, i);
    s->all = s->now;
}

// Decodes again what a voice has in its buffer after a time without sound. The
// blocks before settle the filter.
static void refill(spu_t *s, voice_t *v)
{
    u32 list[16], at = (v->next - 16) & (SPU_RAM - 16);
    unsigned n = 0;
    while (n < 16)
    {
        list[n++] = at;
        if (at != v->from) at = (at - 16) & (SPU_RAM - 16);
        else if (v->period && v->loads == s->loads && v->repeat == at) at += (v->period - 1) * 16;
        else break;                                 // The start of the note, or somewhere
    }
    v->blank = false;
    while (n) decode(s, v, s->ram + list[--n]);
}

// Everything up to date, as if it had not been muted.
static void wake(spu_t *s)
{
    all_catch_up(s);
    s->lazy = false;
    for (unsigned i = 0; i < VOICES; i++) if (s->voice[i].phase != OFF && s->voice[i].blank) refill(s, s->voice + i);
}

static void make_noise(spu_t *s, int n)
{
    unsigned a = REG(ATTR), shift = a >> 10 & 15;
    int32_t step = 4 + (a >> 8 & 3), reload = 0x20000 >> shift;
    for (int i = 0; i < n; i++)
    {
        s->noise_timer -= step;
        if (s->noise_timer < 0)
        {
            unsigned v = (uint16_t)s->noise, bit = (v >> 15 ^ v >> 12 ^ v >> 11 ^ v >> 10 ^ 1) & 1;
            s->noise = (int16_t)(v << 1 | bit);
            s->noise_timer += reload;
            if (s->noise_timer < 0) s->noise_timer += reload;
        }
        s->w->noises[i] = s->noise;
    }
}

// --- Reverb -----------------------------------------------------------------

enum { dAPF1, dAPF2, vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2, mSAME, mCOMB1 = 12, mCOMB2 = 14, dSAME = 16,
       mDIFF = 18, mCOMB3 = 20, mCOMB4 = 22, dDIFF = 24, mAPF1 = 26, mAPF2 = 28, vIN = 30 };
#define ROOM(i) REG(0x1c0 + 2 * (i))
#define GAIN(i) ((int32_t)(int16_t)ROOM(i))

static u32 area(const spu_t *s) { return (u32)REG(ESA) * 8; }

// Address of an offset in units of 8 bytes, less another one.
static u32 place(const spu_t *s, u32 units, u32 less)
{
    const u32 base = area(s), size = SPU_RAM - base;
    if (units * 8 >= size) units %= size / 8;
    if (less * 8 >= size) less %= size / 8;
    u32 a = s->cursor - base + units * 8 + size - less * 8;
    while (a >= size) a -= size;
    return base + a;
}

// Memory that wraps around, or a copy of some of it
typedef struct { uint8_t *at, *begin, *end; } line_t;

static line_t line(spu_t *s, u32 units, u32 less)
{
    return (line_t){s->ram + place(s, units, less), s->ram + area(s), s->ram + SPU_RAM};
}

static line_t source(spu_t *s, unsigned reg)
{
    if (s->kept[reg])
    {
        uint8_t *k = (uint8_t *)s->w->keep[s->kept[reg] - 1];
        return (line_t){k, k, k + 2 * HALF};
    }
    return line(s, ROOM(reg), reg < mAPF1 || reg >= vIN ? 0 : ROOM(reg < mAPF2 ? dAPF1 : dAPF2));
}

// Goes on by n samples, and returns how many of left follow without a gap.
static int go_on(line_t *l, int n, int left)
{
    l->at += 2 * n;
    if (l->at >= l->end) l->at = l->begin;
    int room = (l->end - l->at) >> 1;
    return room < left ? room : left;
}

static int32_t before(const line_t *l) { return ((int16_t *)(l->at == l->begin ? l->end : l->at))[-1]; }

static void reflect(spu_t *s, const uint32_t *in, unsigned from, unsigned to)
{
    line_t a = source(s, from), b = line(s, ROOM(to), 0);
    for (int left = HALF, n = 0; left; left -= n)
    {
        int room = go_on(&a, n, left);
        n = go_on(&b, n, room);
        spu_reflect(in, (uint32_t *)a.at, (uint32_t *)b.at, n, ROOM(vWALL) | (u32)ROOM(vIIR) << 16, before(&b) * 0x10000);
        in += n / 2;
    }
}

static void comb(spu_t *s, unsigned side, int32_t *v)
{
    const uint32_t volumes[2] = {(uint16_t)(GAIN(vCOMB1) >> 1) | (u32)(GAIN(vCOMB2) >> 1) << 16, (uint16_t)(GAIN(vCOMB3) >> 1) | (u32)(GAIN(vCOMB4) >> 1) << 16};
    line_t a[4] = {source(s, mCOMB1 + side), source(s, mCOMB2 + side), source(s, mCOMB3 + side), source(s, mCOMB4 + side)};
    for (int left = HALF, n = 0; left; left -= n)
    {
        const uint32_t *from[4];
        int room = left;
        for (unsigned i = 0; i < 4; i++)
        {
            room = go_on(a + i, n, room);
            from[i] = (const uint32_t *)a[i].at;
        }
        n = room;
        spu_comb(v, from, n, volumes);
        v += n;
    }
}

static void allpass(spu_t *s, unsigned side, unsigned k, int32_t *v)
{
    uint32_t nowhere[HALF / 2];
    line_t a = source(s, mAPF1 + 2 * k + side), b = line(s, ROOM(mAPF1 + 2 * k + side), 0);
    for (int left = HALF, n = 0; left; left -= n)
    {
        int room = go_on(&a, n, left);
        n = go_on(&b, n, room);
        spu_allpass(v, (uint32_t *)a.at, REG(ATTR) & A_REVERB ? (uint32_t *)b.at : nowhere, n, GAIN(vAPF1 + k));
        v += n;
    }
}

// The unit makes one sample of the left side, one of the right side, and so
// on. We take blocks of every part of it. Usual rooms are packed: where one
// part reads its oldest samples, another one writes just behind. So this finds
// out what has to be read before the others write, and whether that is enough.
// dead: nobody reads what the reflections to the other side write.
static bool reverb_plan(spu_t *s, bool dead)
{
    // In the order of the unit. gain: if this register is 0 it does not matter what we read.
    static const struct { uint8_t at, step, write, gain; } all[] = {
        {dSAME, 0, 0, vWALL}, {mSAME, 0, 1, 0}, {dDIFF + 1, 1, 0, vWALL}, {mDIFF, 1, 1, 0},
        {mCOMB1, 2, 0, vCOMB1}, {mCOMB2, 2, 0, vCOMB2}, {mCOMB3, 2, 0, vCOMB3}, {mCOMB4, 2, 0, vCOMB4},
        {mAPF1, 3, 0, 0}, {mAPF1, 3, 1, 0}, {mAPF2, 4, 0, 0}, {mAPF2, 4, 1, 0},
        {dSAME + 1, 5, 0, vWALL}, {mSAME + 1, 5, 1, 0}, {dDIFF, 6, 0, vWALL}, {mDIFF + 1, 6, 1, 0},
        {mCOMB1 + 1, 7, 0, vCOMB1}, {mCOMB2 + 1, 7, 0, vCOMB2}, {mCOMB3 + 1, 7, 0, vCOMB3}, {mCOMB4 + 1, 7, 0, vCOMB4},
        {mAPF1 + 1, 8, 0, 0}, {mAPF1 + 1, 8, 1, 0}, {mAPF2 + 1, 9, 0, 0}, {mAPF2 + 1, 9, 1, 0}};
    enum { COUNT = sizeof(all) / sizeof(all[0]) };
    const int32_t size = SPU_RAM - area(s), near = 2 * HALF;
    int32_t at[COUNT];
    int16_t over[COUNT];                            // How soon it is written again
    unsigned slots = 0;
    memset(s->kept, 0, sizeof(s->kept));
    if (size < 4 * near) return false;
    for (unsigned i = 0; i < COUNT; i++)
        at[i] = place(s, ROOM(all[i].at), all[i].write || all[i].at < mAPF1 ? 0 : ROOM(all[i].at < mAPF2 ? dAPF1 : dAPF2));
    for (unsigned pass = 0; pass < 2; pass++)
        for (unsigned i = 0; i < COUNT; i++)
        {
            bool ours = dead && all[i].step % 5 == 1, first = false, new = false;
            if (!all[i].write && (ours || (all[i].gain && !ROOM(all[i].gain)))) continue;
            if (!pass) over[i] = near;
            for (unsigned j = 0; j < COUNT; j++)
            {
                if (i == j) continue;
                int32_t d = at[i] - at[j];          // j gets there d / 2 samples later
                if (d > size / 2) d -= size;
                if (d < -size / 2) d += size;
                bool lost = dead && all[j].step % 5 == 1, sooner = all[j].step < all[i].step;
                if (ours)
                {
                    if (!pass && all[j].write && !lost && d > 0 && d < over[i]) over[i] = d;
                    continue;
                }
                if (!all[j].write || d >= near || d <= -near) continue;
                if (lost)
                {
                    if (pass && (all[i].write ? !d : d <= 0 && -d < over[j])) return false;
                    continue;
                }
                if (all[i].write)
                {
                    if (!d || (d > 0 && sooner)) return false;
                }
                else if (all[i].step == all[j].step || !sooner)
                {
                    if (d < 0) return false;
                }
                else if (d > 0) first = true;
                else new = true;
            }
            if (ours && over[i] >= near) return false;
            if (first && new) return false;
            if (!pass || !first) continue;
            if (slots == KEEP) return false;
            s->kept[all[i].at] = ++slots;
        }
    return true;
}

static void keep(spu_t *s)
{
    for (unsigned reg = mSAME; reg < vIN; reg++)
    {
        const unsigned slot = s->kept[reg];
        if (!slot) continue;
        s->kept[reg] = 0;
        line_t l = source(s, reg);
        s->kept[reg] = slot;
        const int room = l.end - l.at < 2 * HALF ? l.end - l.at : 2 * HALF;
        memcpy(s->w->keep[slot - 1], l.at, room);
        memcpy((uint8_t *)s->w->keep[slot - 1] + room, l.begin, 2 * HALF - room);
    }
}

// The same, sample by sample.
static void reverb_slow(spu_t *s, uint32_t in[2][HALF / 2], int32_t out[2][HALF])
{
    enum { COMBS = 4, TAILS = 8, HEADS = 10, PLACES = 12 };
    const bool on = REG(ATTR) & A_REVERB;
    const int32_t wall = GAIN(vWALL), iir = GAIN(vIIR), volume[4] = {GAIN(vCOMB1), GAIN(vCOMB2), GAIN(vCOMB3), GAIN(vCOMB4)};
    line_t l[2][PLACES];
    memset(s->kept, 0, sizeof(s->kept));
    for (unsigned side = 0; side < 2; side++)
    {
        const uint8_t from[PLACES - 2] = {dSAME + side, mSAME + side, dDIFF + (side ^ 1), mDIFF + side,
            mCOMB1 + side, mCOMB2 + side, mCOMB3 + side, mCOMB4 + side, mAPF1 + side, mAPF2 + side};
        for (unsigned i = 0; i < PLACES - 2; i++) l[side][i] = source(s, from[i]);
        for (unsigned k = 0; k < 2; k++) l[side][HEADS + k] = line(s, ROOM(mAPF1 + 2 * k + side), 0);
    }
    for (int first = 0, n = 0; first < HALF; first += n)
    {
        int room = HALF - first;
        for (unsigned i = 0; i < 2 * PLACES; i++) room = go_on(&l[0][0] + i, n, room);
        n = room;
        for (int i = 0; i < 2 * n; i++)
        {
            const line_t *a = l[i & 1];
            const int at = i >> 1;
#define AT(k) ((int16_t *)a[k].at)[at]
            if (on)
                for (unsigned k = 0; k < 4; k += 2)
                {
                    int32_t old = at ? ((int16_t *)a[k + 1].at)[at - 1] : before(a + k + 1);
                    int32_t x = clamp16(((int16_t *)in[i & 1])[first + at] + (AT(k) * wall >> 15) - old);
                    AT(k + 1) = (int16_t)clamp16((x * iir >> 15) + old);
                }
            int32_t v = clamp16((AT(COMBS) * volume[0] >> 15) + (AT(COMBS + 1) * volume[1] >> 15) + (AT(COMBS + 2) * volume[2] >> 15) + (AT(COMBS + 3) * volume[3] >> 15));
            for (unsigned k = 0; k < 2; k++)
            {
                int32_t old = AT(TAILS + k), gain = GAIN(vAPF1 + k);
                v = clamp16(v - (old * gain >> 15));
                if (on) AT(HEADS + k) = (int16_t)v;
                v = clamp16((v * gain >> 15) + old);
            }
            out[i & 1][first + at] = v * 0x10000;
#undef AT
        }
    }
}

// Adds the wet sum and its reverb to the dry one. Their unit is 2^-11 of a step
// of 16 bits.
static void reverb(spu_t *s)
{
    static const uint32_t zeros[HALF / 2];
    int32_t v[2][HALF], top = 0;
    uint32_t low[2][HALF / 2], *const to[4] = {s->w->window[0] + PAST / 2, s->w->middle[0] + 5, s->w->middle[1] + 4, s->w->window[1] + PAST / 2};
    spu_split(s->w->wet, s->w->dry, CHUNK, to);
    for (unsigned side = 0; side < 2; side++)
    {
        spu_fir(v[side], s->w->window[side], s->w->middle[side], HALF, GAIN(vIN + side));
        spu_pack(low[side], v[side], HALF);
        memcpy(s->w->window[side], s->w->window[side] + HALF / 2, PAST * 2);
        memcpy(s->w->middle[side], s->w->middle[side] + HALF / 2, 10 * 2);
    }
    if (!s->checked)
    {
        s->dead = reverb_plan(s, true);
        s->simple = s->dead || reverb_plan(s, false);
        s->checked = true;
    }
    if (!s->simple) reverb_slow(s, low, v);
    else
    {
        keep(s);
        for (unsigned side = 0; side < 2; side++)
        {
            if (REG(ATTR) & A_REVERB)
            {
                reflect(s, low[side], dSAME + side, mSAME + side);
                if (!s->dead) reflect(s, low[side], dDIFF + (side ^ 1), mDIFF + side);
            }
            comb(s, side, v[side]);
            for (unsigned k = 0; k < 2; k++) allpass(s, side, k, v[side]);
        }
    }
    for (unsigned side = 0; side < 2; side++)
    {
        top |= spu_pack_odd(s->w->back[side] + PAST / 2, v[side], HALF);
        // The samples of this side. The places between them get just the middle tap.
        spu_fir(v[side], s->w->back[side], zeros, HALF, (int16_t)REG(EVOL + 2 * side));
    }
    const spu_echo_t echo = {v[0], v[1], s->w->back[0] + 5, s->w->back[1] + 4, (int32_t)(REG(EVOL) | (u32)REG(EVOL + 2) << 16)};
    spu_echo(s->w->dry, &echo, HALF);
    for (unsigned side = 0; side < 2; side++) memcpy(s->w->back[side], s->w->back[side] + HALF / 2, PAST * 2);
    s->still = s->sent || top ? 0 : s->still + CHUNK;
}

// Samples are not part of the state. Muted voices make them again, see refill.
void spu_restored(spu_t *s)
{
    for (unsigned i = 0; i < VOICES; i++) clear(s, s->voice + i);
    if (pair(s, PMON) && !s->lazy) wake(s);
}

// Empties the memory of the reverb. It is not in the log of the checkpoints.
void spu_quiet(spu_t *s)
{
    u32 base = area(s);
    if (REG(ATTR) & A_REVERB && base) memset(s->ram + base, 0, SPU_RAM - base);
    memset(s->w->window, 0, sizeof(s->w->window));
    memset(s->w->middle, 0, sizeof(s->w->middle));
    memset(s->w->back, 0, sizeof(s->w->back));
    s->still = 0;
}

// --- Output -----------------------------------------------------------------

// The place of the reverb goes round.
static void wind(spu_t *s, int n)
{
    s->cursor += n;
    if (s->cursor >= SPU_RAM) s->cursor = area(s) + (s->cursor - SPU_RAM) % (SPU_RAM - area(s));
}

// All voices are in the chunk.
static void finish(spu_t *s)
{
    int32_t level[2], step[2];
    for (unsigned i = 0; i < 2; i++)
    {
        ramp_run(s->main + i, CHUNK, -0x10000, 0x10000);
        bool on = (REG(ATTR) & (A_ENABLE | A_UNMUTE)) == (A_ENABLE | A_UNMUTE);
        level[i] = on ? s->was[i] * 0x10000 : 0;
        step[i] = on ? (s->main[i].level - s->was[i]) * (0x10000 / CHUNK) : 0;
        s->was[i] = s->main[i].level;
    }
    s->fill = 0;
    if (!s->mute)
    {
        if (REG(EVOL) | REG(EVOL + 2) && s->still <= SPU_RAM - area(s)) reverb(s);
        else if (s->sent) for (int i = 0; i < 2 * CHUNK; i++) s->w->dry[i] += s->w->wet[i];
        spu_output(s->to, s->w->dry, CHUNK, level, step);
        s->to += 2 * CHUNK;
        if (s->sent) memset(s->w->wet, 0, sizeof(s->w->wet));
    }
    s->sent = false;
    wind(s, CHUNK);
}

static void render(spu_t *s, int n)
{
    const u32 echo = pair(s, EON);
    const int at = 2 * s->fill;
    if (pair(s, NON)) make_noise(s, n);
    for (unsigned i = 0; i < VOICES; i++)
    {
        if (s->voice[i].phase == OFF)
        {
            sweep(s->voice + i, n);
            straight(s, i, 0, n);
            continue;
        }
        bool sent = echo >> i & 1;
        voice_run(s, i, s->mute ? NULL : (sent ? s->w->wet : s->w->dry) + at, n);
        if (sent) s->sent = true, s->still = 0;
    }
    s->room -= n;
    s->fill += n;
    if (s->fill == CHUNK) finish(s);
}

// Muted frames. The voices come later.
static void pass(spu_t *s, int n)
{
    if (!s->lazy)
    {
        s->lazy = true;
        for (unsigned i = 0; i < VOICES; i++) s->voice[i].when = s->now;
        s->all = s->now;
    }
    s->at += n * SPU_CYCLES;
    s->now += n;
    s->room -= n;
    s->fill += n;
    if (pair(s, NON)) for (int i = 0; i < n; i += CHUNK) make_noise(s, n - i < CHUNK ? n - i : CHUNK);
    const int whole = s->fill & ~(CHUNK - 1);
    if (whole)
    {
        s->fill -= whole;
        s->sent = false;
        for (unsigned i = 0; i < 2; i++) ramp_run(s->main + i, whole, -0x10000, 0x10000);
        wind(s, whole);
    }
    if (s->now - s->all >= 1 << 16) all_catch_up(s);
}

// Up to a processor cycle, in chunks of the same places in a block of output.
void spu_run(spu_t *s, int64_t time)
{
    int64_t late = time - s->at;
    if (late < SPU_CYCLES) return;
    u32 n = (u32)late / SPU_CYCLES;
    if (n > (u32)s->room) n = s->room;
    if (s->mute)
    {
        // An interrupt has to come in time, and modulation takes the real samples.
        if (!pair(s, PMON) && !(REG(ATTR) & A_IRQ && !s->irq))
        {
            pass(s, n);
            return;
        }
        if (s->lazy) wake(s);
    }
    while (n)
    {
        int m = CHUNK - s->fill;
        if (n < (u32)m) m = n;
        s->at += m * SPU_CYCLES;                    // First, an interrupt may end the slice
        render(s, m);
        n -= m;
    }
}

void spu_open_block(spu_t *s, int16_t *out, int frames)
{
    s->to = out;
    s->room = frames;
}

void spu_mute(spu_t *s, bool on)
{
    s->mute = on;
    if (on) return;
    wake(s);
    // The reverb starts from silence. The state may be another one.
    spu_quiet(s);
    s->checked = false;
    for (unsigned i = 0; i < 2; i++) s->was[i] = s->main[i].level;
}

bool spu_echoes(const spu_t *s) { return REG(EVOL) | REG(EVOL + 2); }

// --- Registers --------------------------------------------------------------

bool spu_waiting(const spu_t *s) { return REG(ATTR) & A_IRQ && !s->irq && s->p->i_mask & IRQ_SPU; }
uint8_t *spu_ram(spu_t *s) { return s->ram; }
uint8_t *spu_clean(spu_t *s) { return s->clean; }

// Before a write to the memory
static void touch(spu_t *s, u32 at)
{
    all_catch_up(s);
    s->loads++;
    if (!s->clean[at >> LINE_BITS]) return;
    s->clean[at >> LINE_BITS] = 0;
    if (s->p->touch) s->p->touch(s->p, LINES + (at >> LINE_BITS));
}

void spu_dma(spu_t *s, u32 at, u32 bytes, bool to_ram)
{
    while (bytes)
    {
        u32 n = (1 << LINE_BITS) - (s->address & ((1 << LINE_BITS) - 1));
        if (n > bytes) n = bytes;
        if (to_ram) memcpy(s->p->ram + at, s->ram + s->address, n);
        else
        {
            touch(s, s->address);
            memcpy(s->ram + s->address, s->p->ram + at, n);
        }
        s->address = (s->address + n) & (SPU_RAM - 2);
        at += n;
        bytes -= n;
    }
}

u32 spu_read(spu_t *s, u32 reg)
{
    if (reg >= NOW && reg < NOW + VOICES * 4) catch_up(s, (reg - NOW) >> 2);
    if (reg >= NOW)
        return reg < NOW + VOICES * 4 ? (uint16_t)s->voice[(reg - NOW) >> 2].side[reg >> 1 & 1].level : 0;
    if (reg < VOICES * 16)
    {
        const voice_t *v = s->voice + (reg >> 4);
        if ((reg & 15) >= 12) catch_up(s, reg >> 4);
        if ((reg & 15) == 12) return (uint16_t)v->env.level;
        if ((reg & 15) == 14) return v->repeat >> 3;
    }
    if ((reg & ~2u) == ENDX) all_catch_up(s);
    switch (reg)
    {
    case ENDX: return s->ended & 0xffff;
    case ENDX + 2: return s->ended >> 16;
    case STATX: return (REG(ATTR) & 0x3f) | (REG(ATTR) & 0x20) << 2 | (s->irq ? 0x40 : 0);
    case 0x1b8: case 0x1ba: return (uint16_t)s->main[reg >> 1 & 1].level;
    }
    return REG(reg);
}

void spu_write(spu_t *s, u32 reg, u32 v)
{
    if (reg >= NOW) return;
    int64_t now = psx_now(s->p);
    // A burst of writes counts as one moment.
    if (now - s->at >= LAG * SPU_CYCLES) spu_run(s, now);
    if (reg == ENDX || reg == ENDX + 2 || reg == STATX) return;
    if (reg >= 0x1c0 && REG(reg) != v) s->checked = false;
    if ((reg & ~2u) == EVOL && v && !(REG(EVOL) | REG(EVOL + 2))) spu_quiet(s);
    // A volume that stands still does not depend on the time.
    if (reg < VOICES * 16 && ((reg & 15) >= 4 || v & 0x8000 || s->voice[reg >> 4].swept)) catch_up(s, reg >> 4);
    REG(reg) = v;
    if (reg < VOICES * 16)
    {
        unsigned i = reg >> 4;
        voice_t *o = s->voice + i;
        switch (reg & 15)
        {
        case 0: case 2:
            side_set(o->side + (reg >> 1 & 1), v);
            o->swept = (REG(i * 16) | REG(i * 16 + 2)) >> 15;
            break;
        case 4: pitch(s, i); break;
        case 8: case 10:
        {
            // A new rate counts at once, the phase stays.
            uint16_t counter = o->env.counter;
            if (o->phase != OFF) phase_begin(s, i, o->phase);
            o->env.counter = counter;
            phase_check(s, i);
            break;
        }
        case 12:
            o->env.level = (int16_t)v;
            if (o->phase != OFF) phase_begin(s, i, o->phase);       // It may have stopped
            phase_check(s, i);
            break;
        case 14: o->repeat = v * 8 & (SPU_RAM - 16); o->fixed = true; break;
        }
        return;
    }
    switch (reg)
    {
    case MVOL: case MVOL + 2:
        side_set(s->main + (reg >> 1 & 1), v);
        if (!(v & 0x8000)) s->was[reg >> 1 & 1] = s->main[reg >> 1 & 1].level;
        break;
    case KON: case KON + 2:
        for (unsigned i = reg == KON ? 0 : 16; v && i < VOICES; i++, v >>= 1)
            if (v & 1)
            {
                catch_up(s, i);
                key_on(s, i);
            }
        break;
    case KOF: case KOF + 2:
        for (unsigned i = reg == KOF ? 0 : 16; v && i < VOICES; i++, v >>= 1)
            if (v & 1)
            {
                catch_up(s, i);
                if (s->voice[i].phase != OFF) phase_begin(s, i, RELEASE);
                phase_check(s, i);
            }
        break;
    case ESA: s->cursor = v * 8; s->checked = false; break;
    case TSA: s->address = v * 8; break;
    case DATA:
        touch(s, s->address);
        *(uint16_t *)(s->ram + s->address) = v;
        s->address = (s->address + 2) & (SPU_RAM - 2);
        break;
    case ATTR:
        all_catch_up(s);
        if (!(v & A_IRQ)) s->irq = false;
        if (!(v & A_ENABLE))
            for (unsigned i = 0; i < VOICES; i++) s->voice[i].phase = OFF, s->voice[i].env.level = 0;
        break;
    }
}

// --- Set-up -----------------------------------------------------------------

size_t spu_state(spu_t *s, void **state)
{
    *state = s;
    return offsetof(spu_t, mark);
}

void spu_reset(spu_t *s)
{
    memset(s, 0, offsetof(spu_t, p));
    s->noise = 1;
    s->mute = false;
    s->room = s->fill = 0;
    s->sent = s->checked = false;
    memset(s->was, 0, sizeof(s->was));
    for (unsigned i = 0; i < VOICES; i++) clear(s, s->voice + i);
    memset(s->w->dry, 0, sizeof(s->w->dry));
    memset(s->w->wet, 0, sizeof(s->w->wet));
    spu_quiet(s);
    memset(s->ram, 0, SPU_RAM);
}

spu_t *spu_open(psx_t *p)
{
    spu_t *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->p = p;
    s->ram = aligned_alloc(32, SPU_RAM);
    s->w = s->own = aligned_alloc(32, (sizeof(work_t) + 31) & ~31u);
    if (s->ram && s->w)
    {
        memset(s->w, 0, sizeof(*s->w));
        memcpy(s->w->gauss, spu_gauss, sizeof(spu_gauss));
        return s;
    }
    spu_close(s);
    return NULL;
}

// Another song may still have the fast memory. So this asks again before every block.
void spu_borrow(spu_t *s)
{
    _Static_assert(sizeof(work_t) + 8 <= FAST_BYTES, "work_t");
    if (s->fast || !(s->fast = fast_take(sizeof(work_t) + 8))) return;
    s->w = memcpy((void *)(((uintptr_t)s->fast + 7) & ~(uintptr_t)7), s->own, sizeof(work_t));
}

unsigned spu_levels(const spu_t *s, uint8_t *level)
{
    for (unsigned i = 0; i < VOICES; i++)
    {
        const voice_t *v = s->voice + i;
        const int32_t left = abs(v->side[0].level), right = abs(v->side[1].level);
        const bool on = v->phase != OFF && !v->blank && v->env.level > 0;
        level[i] = on ? decoder_level((u32)v->env.level * (left > right ? left : right), 30) : 0;
    }
    return VOICES;
}

void spu_close(spu_t *s)
{
    if (!s) return;
    fast_give(s->fast);
    free(s->own);
    free(s->ram);
    free(s);
}
