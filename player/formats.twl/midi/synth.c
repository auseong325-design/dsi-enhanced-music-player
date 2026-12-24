// Channels, controllers and voices.
#include <stdlib.h>
#include <string.h>
#include "msynth.h"

enum {
    SILENCE = CENTIBELS(1000),              // 100 dB
    GONE = CENTIBELS(750),                  // Less than the last bit of the output: a voice at 0 dB has -24
    SHORTEST = SYNTH_RATE / 100,            // Frames from a note on to its release
    CHOKE = -9000,                          // Timecents of a fade that frees a voice, 100 dB in 5.5 ms
};

const int16_t midi_defaults[PARAMS] = {
    [P_ROOT] = 60, [P_SCALE] = 100, [P_CUTOFF] = 13500,
    [P_VDELAY] = -12000, [P_VATTACK] = -12000, [P_VHOLD] = -12000, [P_VDECAY] = -12000, [P_VRELEASE] = -12000,
    [P_VSLOPE] = 32767,
    [P_MDELAY] = -12000, [P_MATTACK] = -12000, [P_MHOLD] = -12000, [P_MDECAY] = -12000, [P_MRELEASE] = -12000,
    [P_LDELAY] = -12000, [P_BDELAY] = -12000,
    [P_VELOCITY] = 960, [P_VELCUTOFF] = -2400, [P_WHEEL] = 50, [P_TOUCH] = 50,
};

// --- Arithmetic ----------------------------------------------------------------

uint32_t midi_log2(uint32_t v)
{
    if (!v) return 0;
    int n = 31 - __builtin_clz(v);
    uint32_t x = v << (31 - n), part = 0;       // 1.31
    for (int bit = 15; bit >= 0; bit--)
    {
        x = (uint64_t)x * x >> 32;              // 2.30
        if (x >> 31) part |= 1u << bit;
        else x <<= 1;
    }
    return ((uint32_t)n << 16) + part;
}

// 2^(y / 65536), Q30, for y below 65536.
static inline uint32_t mantissa(uint32_t y)
{
    uint32_t a = midi_exp2[y >> 8], b = midi_exp2[(y >> 8) + 1];
    return a + ((b - a) >> 8) * (y & 255);
}

uint32_t midi_gain(uint32_t x)
{
    return x < 32u << 16 ? mantissa(65535 - (x & 0xffff)) >> (x >> 16) : 0;
}

// k * 2^(x / 65536)
static uint32_t scaled(uint32_t k, int32_t x)
{
    uint64_t v = (uint64_t)k * mantissa(x & 0xffff);
    int shift = 30 - (x >> 16);
    if (shift > 63) return 0;
    if (shift < 0) return UINT32_MAX;
    v >>= shift;
    return v >> 32 ? UINT32_MAX : v;
}

static uint32_t square_root(uint32_t v)
{
    uint32_t root = 0;
    for (uint32_t bit = 1u << 15; bit; bit >>= 1)
        if ((root | bit) * (root | bit) <= v) root |= bit;
    return root;
}

static inline int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static uint32_t frames_of(int timecents)
{
    return timecents <= -12000 ? 0 : scaled(SYNTH_RATE, CENTS(clamp(timecents, -12000, 9000)));
}
// What moves by span in the given time, per frame.
static uint32_t rate_of(uint32_t span, int timecents)
{
    uint32_t v = scaled(span / SYNTH_RATE, -CENTS(clamp(timecents, -12000, 9000)));
    return v ? v : 1;
}
#define DROP_SPAN ((uint32_t)SILENCE << 10)     // 100 dB in the unit of voice_t.drop

static inline int triangle(uint32_t phase)     // Q15, starts at 0 and rises
{
    phase += 1u << 30;
    return (int)((phase >> 31 ? ~phase : phase) >> 15) - 32768;
}

// --- Modulators ------------------------------------------------------------------

// A source of a modulator, Q15.
static int source(const chan_t *c, const voice_t *v, unsigned src)
{
    unsigned n = src & 127, x;
    bool negative = src >> 8 & 1, bipolar = src >> 9 & 1;
    int fine = -1;                              // 14 bits
    if (src & 128) x = c->cc[n];
    else switch (n)
    {
    case 0: return 32767;
    case 2: x = v->velocity; break;
    case 3: x = v->key; break;
    case 13: x = c->pressure; break;
    case 14: fine = c->bend + 8192; x = fine >> 7; break;
    case 16: x = clamp(c->bend_range / 100, 0, 127); break;
    default: x = 0;
    }
    if (fine < 0) fine = x << 7;
    if (negative) { x = 127 - x; fine = 16384 - fine; }
    switch (src >> 10)
    {
    case 1:
    case 2:
    {
        bool convex = src >> 10 == 2;
        if (!bipolar) return convex ? 32768 - midi_concave[127 - x] : midi_concave[x];
        int d = (int)x - 64, m = clamp(d < 0 ? -d * 2 : d * 2, 0, 127);
        int y = convex ? 32768 - midi_concave[127 - m] : midi_concave[m];
        return d < 0 ? -y : y;
    }
    case 3: return x >= 64 ? 32767 : bipolar ? -32767 : 0;
    default: return bipolar ? (fine - 8192) * 4 : fine * 2;
    }
}

// The parameters of a voice with the modulators of its region applied.
static const int16_t *modulated(const synth_t *s, const voice_t *v, int16_t *copy)
{
    const region_t *r = v->region;
    if (!r->mods) return r->p;
    memcpy(copy, r->p, sizeof(r->p));
    const chan_t *c = s->chan + v->channel;
    for (unsigned i = 0; i < r->mods; i++)
    {
        const modulator_t *m = s->bank.mod + r->first_mod + i;
        int a = source(c, v, m->source);
        if (m->amount_source) a = a * source(c, v, m->amount_source) >> 15;
        a = a * m->amount >> 15;
        if (m->absolute && a < 0) a = -a;
        if (m->to == P_ATTENUATION) a = a * 5 / 2;      // Only the generator is scaled later
        copy[m->to] = clamp(copy[m->to] + a, -32768, 32767);
    }
    return copy;
}

// --- Voices ------------------------------------------------------------------------

static void set_bus(synth_t *s, voice_t *v, const int16_t *p)
{
    const chan_t *c = s->chan + v->channel;
    int pan = p[P_PAN], reverb = p[P_REVERB], chorus = p[P_CHORUS];
    if (c->drums)
    {
        const drum_t *d = &s->drum[c->drums - 1][v->key];
        pan += (d->pan - 64) * 125 >> 4;
        chorus += d->chorus;
    }
    pan = clamp(pan + ((c->cc[10] - 64) * 125 >> 4), -500, 500);
    v->pan_to = 64 + (pan * 131 + (pan < 0 ? -511 : 512)) / 1024;
    if (v->fresh) v->pan = v->pan_to;
    // Region sends in steps of 3%.
    unsigned share = c->drums ? s->drum[c->drums - 1][v->key].reverb >> 4 : 7;
    v->bus = (uint32_t)v->half << 31 | (uint32_t)v->channel << 24 | share << 18 |
             (uint32_t)clamp(reverb >> 5, 0, 31) << 13 | (uint32_t)clamp(chorus >> 5, 0, 31) << 8 | v->pan;
}

enum { WAIT, ATTACK, KEEP, DECAY, SLOPE, RELEASE };

// Everything that depends on controllers, not on time.
static void halt(voice_t *v);
static void voice_update(synth_t *s, voice_t *v)
{
    int16_t copy[PARAMS];
    const int16_t *p = modulated(s, v, copy);
    const chan_t *c = s->chan + v->channel;
    const region_t *r = v->region;
    halt(v);
    v->serial = c->serial;
    v->moving = true;

    int key = r->key < 128 ? r->key : v->key, velocity = r->velocity < 128 ? r->velocity : v->velocity;
    int cents = (key - p[P_ROOT]) * p[P_SCALE] + p[P_TUNE] + c->fine;
    // Sound cards scale the generator, and all fonts are made for that.
    int32_t level = CENTIBELS(p[P_ATTENUATION]) * 2 / 5 + p[P_VELOCITY] * midi_concave[127 - velocity] / 32768 * 34832 / 32;
    if (v->soft) level += CENTIBELS(50);
    if (c->drums)
    {
        const drum_t *d = &s->drum[c->drums - 1][v->key];
        cents += d->pitch * 100;
        level += CENTIBELS(960 * midi_concave[127 - d->level] >> 15);
    }
    else cents += c->scale[v->key % 12] + c->coarse * 100 + s->transpose;
    int resonance = clamp(p[P_Q] + c->resonance * 4, 0, 240);
    int32_t q = CENTIBELS(resonance) - 32768;       // The standard's Q is 3 dB above ours
    v->resonance = midi_gain(q + 65536) >> 15;
    v->ring = square_root(UINT32_MAX - (uint32_t)v->resonance * v->resonance);
    v->fixed_level = (level > 0 ? level : 0) + CENTIBELS(resonance) / 2;
    v->fixed_pitch = CENTS(cents) + s->bank.sample[r->sample].rate + (int32_t)((int64_t)c->bend * CENTS(c->bend_range) >> 13) +
                     (v->half ? 65536 : 0);

    int wheel = p[P_WHEEL] * c->cc[1] + p[P_TOUCH] * c->pressure;
    int depth = p[P_BPITCH] + (wheel >> 7) + (c->vib_depth > 0 ? c->vib_depth * 2 : 0);
    if (c->vib_depth < 0) depth = depth * (64 + c->vib_depth) >> 6;
    v->bpitch = CENTS(clamp(depth, -12000, 12000));
    v->lpitch = CENTS(clamp(p[P_LPITCH], -12000, 12000));
    v->mpitch = CENTS(clamp(p[P_MPITCH], -12000, 12000));
    v->lcutoff = CENTS(clamp(p[P_LCUTOFF], -12000, 12000));
    v->mcutoff = CENTS(clamp(p[P_MCUTOFF], -12000, 12000));
    v->lvolume = CENTIBELS(clamp(p[P_LVOLUME], -960, 960));
    // In blocks between two looks at the LFOs. A deep one needs more of them.
    v->waves = !(v->bpitch | v->lpitch | v->lcutoff | v->lvolume) ? 0 :
        (v->bpitch < 0 ? -v->bpitch : v->bpitch) + (v->lpitch < 0 ? -v->lpitch : v->lpitch) < CENTS(25) && !v->lvolume ? 4 : 2;
    v->swept = (v->mpitch | v->mcutoff) && !(v->mstage == DECAY && v->mvalue == v->msustain) && !(v->mstage == RELEASE && !v->mvalue);

    int cut = p[P_CUTOFF] + c->cutoff * 75 + (p[P_VELCUTOFF] * (127 - velocity) >> 7);
    // log2(8.1758 Hz / rate) with the cents of the standard on top
    enum { ZERO = (int32_t)(65536 *
#ifdef MUSIC_NTR
        -11.96695
#else
        -12.50748
#endif
        ) };
    v->cutoff = CENTS(clamp(cut, 1500, 13500)) + ZERO;
    // Open filters are left out. So are those with a corner above the band.
    enum { OPEN = CENTS(13400) + ZERO < -76000 ? CENTS(13400) + ZERO : -76000 };
    if (v->fresh) v->filter = v->cutoff < OPEN || r->mods | v->lcutoff | v->mcutoff || c->sweeps;
    if (v->half) v->cutoff += 65536;
    v->cutoff_now = INT32_MIN;
    set_bus(s, v, p);
    s->reorder = true;
}

// Two poles where the analog filter has them, carried over by exp(). Unlike the usual
// bilinear ones they stay tame up to the edge of the band.
static void set_filter(voice_t *v, int32_t cutoff)
{
    int32_t by = cutoff - v->cutoff_now;
    if (by < CENTS(5) && by > -CENTS(5) && v->cutoff_now != INT32_MIN) return;
    v->cutoff_now = cutoff;
    cutoff = clamp(cutoff, -11 * 65536, -75500);            // 0.45 of the rate
    uint32_t turn = mantissa(cutoff & 0xffff) >> (-(cutoff >> 16) - 2);      // Q32
    // Radius Q31: exp(-2 pi f / 2Q). Then the half angle, Q30.
    uint32_t r = midi_gain((uint64_t)turn * (v->resonance * 37129u) >> 44);
    uint32_t y = ((uint64_t)turn * v->ring >> 16) * 1686629713ull >> 31, y2 = (uint64_t)y * y >> 30;
    uint32_t sine = (uint64_t)y * ((1u << 30) - y2 / 6 + (uint32_t)((uint64_t)y2 * y2 >> 30) / 120) >> 30;
    // 1 - r^2 and 1 + r^2 - 2 r cos
    uint32_t rest = (1u << 31) - r, square = (uint64_t)sine * sine >> 30;
    uint32_t power = (((uint64_t)rest * rest >> 34) + (uint32_t)((uint64_t)r * square >> 31) + (1 << 14)) >> 15;
    int damp = (int)(((1u << 30) - (uint32_t)((uint64_t)r * r >> 32) + (1 << 15)) >> 16);
    v->coef = (-damp & 0xffff) | clamp(power, 1, 32767) << 16;
}

static void set_step(voice_t *v, int32_t pitch)
{
    if (pitch > 5 * 65536 - 4096) pitch = 5 * 65536 - 4096;      // Below 32 samples per frame
    if (pitch < -12 * 65536) pitch = -12 * 65536;
    uint64_t step = (uint64_t)mantissa(pitch & 0xffff) << 7 >> (5 - (pitch >> 16));
    v->step = step;
    v->skip = (uint32_t)(step >> 32) * 2;
}

// Moves the volume envelope on by n frames. An attack is never stepped over.
static void volume_envelope(voice_t *v, uint32_t n)
{
    switch (v->stage)
    {
    case ATTACK:
    {
        uint64_t level = v->level + (uint64_t)v->level_step * n;
        if (level < 0x7fffffff) { v->level = level; return; }
        v->level = 0x7fffffff;
        v->stage = KEEP;
        v->left = v->keep;
        return;
    }
    case KEEP:
        if (v->left > n) { v->left -= n; return; }
        n -= v->left;
        v->left = 0;
        v->stage = DECAY;
        // fall through
    case DECAY:
    {
        uint64_t drop = v->drop + (uint64_t)v->drop_step * n;
        if (drop < v->sustain) { v->drop = drop; return; }
        v->drop = v->sustain;
        v->stage = SLOPE;
        return;                             // At most a block early
    }
    case SLOPE:
    case RELEASE:
    {
        uint64_t drop = v->drop + (uint64_t)(v->stage == SLOPE ? v->slope_step : v->release_step) * n;
        v->drop = drop < 2 * (uint64_t)DROP_SPAN ? drop : 2 * DROP_SPAN;
        return;
    }
    }
}

// The attack is convex.
static inline uint32_t attack_curve(const voice_t *v) { return 32768 - midi_concave[127 - (v->mvalue >> 23)]; }

// Returns the value for the depths, Q15.
static int modulation_envelope(voice_t *v, uint32_t n)
{
    enum { TOP = 1 << 30 };
    for (; n;)
        switch (v->mstage)
        {
        case WAIT:
        case KEEP:
            if (v->mleft > n) { v->mleft -= n; n = 0; break; }
            n -= v->mleft;
            v->mleft = 0;
            v->mstage++;
            break;
        case ATTACK:
        {
            uint64_t value = v->mvalue + (uint64_t)v->mattack * n;
            n = 0;
            if (value < TOP) { v->mvalue = value; break; }
            v->mvalue = TOP;
            v->mstage = KEEP;
            v->mleft = v->mkeep;
            break;
        }
        case DECAY:
        {
            uint64_t fall = (uint64_t)v->mdecay * n;
            v->mvalue = v->mvalue > v->msustain + fall ? v->mvalue - (uint32_t)fall : v->msustain;
            n = 0;
            break;
        }
        default:
        {
            uint64_t fall = (uint64_t)v->mrelease * n;
            v->mvalue = v->mvalue > fall ? v->mvalue - (uint32_t)fall : 0;
            n = 0;
            break;
        }
        }
    return v->mstage == ATTACK ? attack_curve(v) : v->mvalue >> 15;
}

static inline int lfo(uint32_t age, uint32_t delay, uint32_t rate)
{
    return age > delay ? triangle((age - delay) * rate) : 0;
}
static inline int32_t scale15(int32_t depth, int value) { return (int64_t)depth * value >> 15; }

// Moves everything on by n frames and leaves the settings of the mixer.
// Returns the gain to reach, Q31.
static uint32_t control(synth_t *s, voice_t *v, uint32_t n)
{
    volume_envelope(v, n);
    v->age += n;
    int modulation = 0, slow = 0;
    bool still = !(v->moving | v->waves | v->swept) && !v->glide;
    if (v->swept)
    {
        modulation = modulation_envelope(v, n);
        // At rest this is the last time.
        if (v->mstage == DECAY) v->swept = v->mvalue != v->msustain;
        else if (v->mstage == RELEASE) v->swept = v->mvalue;
    }
    else if (v->mstage >= DECAY) modulation = v->mvalue >> 15;
    int32_t level = v->fixed_level + (v->drop >> 10);
    if (v->lvolume | v->lpitch | v->lcutoff)
    {
        slow = lfo(v->age, v->ldelay, v->lrate);
        level -= scale15(v->lvolume, slow);
    }
    uint32_t gain = midi_gain(level > 0 ? level : 0);
    if (v->stage == ATTACK) gain = (uint64_t)gain * v->level >> 31;
    if (still) return gain;

    bool again = false;
    if (v->moving | v->bpitch | v->lpitch | v->mpitch | v->glide)
    {
        int32_t pitch = v->fixed_pitch + scale15(v->lpitch, slow) + scale15(v->mpitch, modulation);
        if (v->bpitch) pitch += scale15(v->bpitch, lfo(v->age, v->bdelay, v->brate));
        if (v->glide)
        {
            pitch += v->glide;
            int32_t by = v->glide_step * (int32_t)(n < BLOCK ? n : BLOCK) / BLOCK;
            v->glide = v->glide > by ? v->glide - by : v->glide < -by ? v->glide + by : 0;
            again = !v->glide;
        }
        set_step(v, pitch);
    }
    if (v->filter && (v->moving | v->lcutoff | v->mcutoff))
        set_filter(v, v->cutoff + scale15(v->lcutoff, slow) + scale15(v->mcutoff, modulation));
    v->moving = again;
    return gain;
}

static void voice_free(voice_t *v)
{
    v->state = V_FREE;
    v->ahead = 0;
}

// Most voices only fade slowly. They are worked out for up to four blocks
// (5 ms), within one stage of each envelope and as long as the steps are small.
// 0: the attack ends in this block.
static uint32_t blocks_ahead(const voice_t *v)
{
    enum { SMALL = CENTS(60) };
    if (v->glide) return 1;
    uint32_t n = v->waves ? v->waves : 4, step = 0;
    switch (v->stage)
    {
    case ATTACK:
        if (v->level + (uint64_t)v->level_step * BLOCK >= 0x7fffffff) return 0;
        if (v->level + (uint64_t)v->level_step * n * BLOCK >= 0x7fffffff) return 1;
        break;
    case KEEP: if (v->left <= n * BLOCK) return 1; break;
    case DECAY:
        step = v->drop_step;
        if (v->drop + (uint64_t)step * n * BLOCK >= v->sustain) return 1;
        break;
    case SLOPE: step = v->slope_step; break;
    default: step = v->release_step; break;
    }
    if (step >= DROP_SPAN / (16 * 4 * BLOCK)) return 1;     // 6 dB
    if (!v->swept) return n;

    uint32_t room = v->mvalue;
    switch (v->mstage)
    {
    case ATTACK: step = v->mattack; room = (1u << 30) - 1 - v->mvalue; break;
    case DECAY: step = v->mdecay; room = v->mvalue - v->msustain; break;
    case RELEASE: step = v->mrelease; break;
    default: return v->mleft > n * BLOCK ? n : 1;
    }
    uint32_t most = (v->mcutoff < 0 ? -v->mcutoff : v->mcutoff) + (v->mpitch < 0 ? -v->mpitch : v->mpitch) * 4;
    uint32_t move = ((uint64_t)step * BLOCK >> 10) * most >> 20;        // Per block
    while (n > 1 && (n * move > SMALL || (uint64_t)step * n * BLOCK >= room)) n >>= 1;
    return n;
}

// Before something changes: takes back what the envelopes are ahead of the sound.
static void halt(voice_t *v)
{
    uint32_t n = (v->ahead & ~EASY) * BLOCK;
    v->ahead = 0;
    if (!n) return;
    v->last = false;
    v->age -= n;
    if (v->stage == ATTACK) v->level -= n * v->level_step;
    else if (v->stage == KEEP) v->left += n;
    else v->drop -= n * (v->stage == DECAY ? v->drop_step : v->stage == SLOPE ? v->slope_step : v->release_step);
    if (!v->swept) return;
    switch (v->mstage)
    {
    case ATTACK: v->mvalue -= n * v->mattack; break;
    case DECAY: v->mvalue += n * v->mdecay; break;
    case RELEASE: v->mvalue += n * v->mrelease; break;
    default: v->mleft += n; break;
    }
}

// The position after n steps. False at the end of the sample.
static bool advance(voice_t *v, uint32_t n)
{
    uint64_t part = (uint64_t)v->step * n + v->part;
    uint64_t whole = (uint64_t)(v->skip >> 1) * n + (part >> 32);
    v->part = part;
    uint32_t left = v->end - v->at;
    if (whole < left) { v->at += whole; return true; }
    if (!v->loop) return false;
    whole -= left;
    v->at = v->end - v->loop + (whole < v->loop ? whole : whole % v->loop);
    return true;
}

// Mixes n steps. False at the end of the sample.
static bool mix(voice_t *v, int32_t *bus, uint32_t n, mix_t *run, const uint32_t *taps)
{
    while (n)
    {
        uint32_t left = v->end - v->at, k = n, step = v->skip << 15 | v->step >> 16;
        if (((uint64_t)step * n >> 16) + 1 >= left)
        {
            k = ((left << 16) - (v->part >> 16) + step - 1) / step;
            if (!k) k = 1;
            if (k > n) k = n;
        }
        run(v, bus, k, taps);
        bus += k;
        n -= k;
        while (v->at >= v->end)
        {
            if (!v->loop) return false;
            v->at -= v->loop;
        }
    }
    return true;
}

// If the sample goes on for more than n steps.
static bool roomy(const voice_t *v, uint32_t n)
{
    return (((uint64_t)v->step * n + v->part) >> 32) + (uint64_t)(v->skip >> 1) * n + 1 < (uint32_t)(v->end - v->at);
}

// One block of a voice. bus is NULL for a silent run.
static __attribute__((noinline)) void voice_run(synth_t *s, voice_t *v, int32_t *bus, mix_t *run, const uint32_t *taps)
{
    uint32_t at = v->start;
    uint32_t n = 0;
    if (v->ahead & ~EASY) n = v->ahead--;
    else if (!at && !v->fresh && v->stage != WAIT && (n = blocks_ahead(v)))
    {
        v->slope = ((int32_t)control(s, v, n * BLOCK) - v->gain) >> ((v->half ? 3 : 4) + (n >> 1));
        v->last = (uint32_t)v->fixed_level + (v->drop >> 10) > GONE || (v->state == V_FADING && v->drop > DROP_SPAN / 10 * 7);
        v->ahead = n - 1;
        if (!v->last && roomy(v, (v->half ? BLOCK / 2 : BLOCK) * n)) v->ahead |= EASY;
    }
    if (n)
    {
        uint32_t steps = v->half ? BLOCK / 2 : BLOCK;
        bool more = true;
        if (!bus)
        {
            more = advance(v, steps);
            v->gain = (v->gain & ~255) + (v->slope & ~255) * (int32_t)(steps >> 2);
        }
        else if (v->ahead & EASY) run(v, bus, steps, taps);
        else more = mix(v, bus, steps, run, taps);
        if (!more || (v->last && !v->ahead)) voice_free(v);
        return;
    }
    v->start = 0;
    while (at < BLOCK)
    {
        uint32_t n = BLOCK - at;
        if (v->stage == WAIT)
        {
            uint32_t k = v->left < n ? v->left : n;
            v->left -= k;
            v->age += k;
            at += k;
            if (!v->left) v->stage = ATTACK;
            continue;
        }
        if (v->stage == ATTACK && v->level + (uint64_t)v->level_step * n > 0x7fffffff)
        {
            uint32_t need = (0x7fffffff - v->level) / v->level_step + 1;
            if (need < n) n = need;
        }
        uint32_t gain = control(s, v, n);
        // The grid of the path with half the rate has the even frames.
        uint32_t steps = v->half ? ((at + n + 1) >> 1) - ((at + 1) >> 1) : n;
        if (v->fresh)
        {
            v->fresh = false;
            if (v->half && at & 1)
            {
                uint64_t half = ((uint64_t)(v->skip >> 1) << 32 | v->step) >> 1;
                v->part = half;
                v->at += half >> 32;
            }
        }
        bool more;
        if (!bus) more = advance(v, steps);
        else
        {
            uint32_t groups = steps >> 2;
            int32_t rise = (int32_t)gain - v->gain;
            v->slope = steps == BLOCK ? rise >> 4 : steps == BLOCK / 2 ? rise >> 3 : groups ? rise / (int32_t)groups : 0;
            more = mix(v, bus + (v->half ? (at + 1) >> 1 : at), steps, run, taps);
        }
        v->gain = gain;
        at += n;
        if (!more) { voice_free(v); return; }
    }
}

static void release(synth_t *s, voice_t *v)
{
    v->pending = v->down = v->held = false;
    if (v->stage == RELEASE) return;
    halt(v);
    if (v->stage == WAIT) { voice_free(v); return; }
    if (v->stage == ATTACK) v->drop = v->level ? (31u * 65536 - midi_log2(v->level)) << 10 : DROP_SPAN;
    if (v->mstage == ATTACK) v->mvalue = attack_curve(v) << 15;
    v->swept = v->mvalue && v->mpitch | v->mcutoff;
    v->stage = v->mstage = RELEASE;
    const sample_t *data = s->bank.sample + v->region->sample;
    if (v->region->mode & UNTIL_RELEASE && data->full)
    {
        v->end = data->data + data->full;
        v->loop = 0;
    }
}

// Ends a voice without a click, in a few milliseconds.
static void fade(synth_t *s, voice_t *v)
{
    if (v->state != V_ON) return;
    if (v->start) { voice_free(v); return; }
    release(s, v);
    if (v->state == V_FREE) return;
    halt(v);
    v->state = V_FADING;
    v->release_step = rate_of(DROP_SPAN, CHOKE);
}

// The voice that is missed the least: quiet, released or old.
static voice_t *victim(synth_t *s, uint32_t note)
{
    voice_t *best = NULL;
    int32_t most = INT32_MIN;
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state != V_ON || v->note == note) continue;
        int32_t value = v->fixed_level + (int32_t)(v->drop >> 10);
        const chan_t *c = s->chan + v->channel;
        value += (32767 - c->gain_to) << 2;
        if (v->stage == RELEASE) value += 3 * 65536;
        if (c->drums) value -= 65536;
        value += (int32_t)(v->age < 64 * SYNTH_RATE ? v->age : 64 * SYNTH_RATE) >> 4;
        if (value > most) { most = value; best = v; }
    }
    return best;
}

static voice_t *allocate(synth_t *s, uint32_t note)
{
    unsigned on = 0;
    voice_t *empty = NULL, *fading = NULL;
    for (unsigned i = 0; i < VOICES + SPARE; i++)
    {
        voice_t *v = s->voice + i;
        if (v->state == V_ON) on++;
        else if (v->state == V_FREE) { if (!empty) empty = v; }
        else if (!fading || v->drop > fading->drop) fading = v;
    }
    if (on >= VOICES)
    {
        voice_t *v = victim(s, note);
        if (!v) return NULL;
        fade(s, v);
        if (v->state == V_FREE && !empty) empty = v;
        else if (!fading) fading = v;
    }
    return empty ? empty : fading;
}

static void voice_start(synth_t *s, const region_t *r, unsigned channel, unsigned key, unsigned velocity, unsigned offset)
{
    const sample_t *data = s->bank.sample + r->sample;
    if (!data->data) return;
    voice_t *v = allocate(s, s->note);
    if (!v) return;
    bool listed = v->listed;
    chan_t *c = s->chan + channel;
    memset(v, 0, sizeof(*v));
    v->state = V_ON;
    v->region = r;
    v->channel = channel;
    v->key = key;
    v->velocity = velocity;
    v->down = v->fresh = true;
    v->note = s->note;
    v->start = offset;
    v->soft = c->cc[67] >= 64;
    v->at = data->data;
    v->end = data->data + data->end;
    v->loop = r->mode & LOOP ? data->loop : 0;
    if (r->p[P_START] > 0) v->at += (uint64_t)data->end * r->p[P_START] / 1000;
    voice_update(s, v);

    int16_t copy[PARAMS];
    const int16_t *p = modulated(s, v, copy);
    int away = 60 - (int)key;
    v->left = frames_of(p[P_VDELAY]);
    v->stage = v->left ? WAIT : ATTACK;
    v->level_step = rate_of(0x7fffffff, p[P_VATTACK] + c->attack * 110);
    v->keep = frames_of(p[P_VHOLD] + away * p[P_VKEYHOLD]);
    v->sustain = (uint32_t)CENTIBELS(clamp(p[P_VSUSTAIN], 0, 1440)) << 10;
    v->drop_step = rate_of(DROP_SPAN, p[P_VDECAY] + away * p[P_VKEYDECAY] + c->decay * 110);
    v->slope_step = p[P_VSLOPE] == 32767 ? 0 : rate_of(DROP_SPAN, p[P_VSLOPE] + away * p[P_VKEYDECAY]);
    // Shorter ones click.
    int fall = p[P_VRELEASE] + c->release * 110;
    v->release_step = rate_of(DROP_SPAN, fall < -7200 ? -7200 : fall);

    v->mleft = frames_of(p[P_MDELAY]);
    v->mattack = rate_of(1 << 30, p[P_MATTACK]);
    v->mkeep = frames_of(p[P_MHOLD] + away * p[P_MKEYHOLD]);
    v->mdecay = rate_of(1 << 30, p[P_MDECAY] + away * p[P_MKEYDECAY]);
    v->msustain = (1000 - clamp(p[P_MSUSTAIN], 0, 1000)) * ((1 << 30) / 1000);
    v->mrelease = rate_of(1 << 30, p[P_MRELEASE]);

    enum { UNIT = (uint32_t)(8.1757989156 * 4294967296.0 / SYNTH_RATE) };
    v->ldelay = frames_of(p[P_LDELAY]);
    v->lrate = scaled(UNIT, CENTS(clamp(p[P_LRATE], -16000, 8000)));
    v->bdelay = scaled(frames_of(p[P_BDELAY]), CENTS(c->vib_delay * 60)) + (c->vib_delay > 0 ? c->vib_delay * (SYNTH_RATE / 100) : 0);
    v->brate = scaled(UNIT, CENTS(clamp(p[P_BRATE] + c->vib_rate * 25, -16000, 8000)));

    if (c->cc[65] >= 64 && c->last_key < 128 && c->last_key != key && !c->drums)
    {
        v->glide = CENTS(((int)c->last_key - (int)key) * 100);
        // From 2 ms to 4 s for an octave.
        uint32_t blocks = scaled(SYNTH_RATE / 500, c->cc[5] * 5650) / BLOCK + 1;
        v->glide_step = 65536 / blocks + 1;
    }
    // A step below a half has nothing above a quarter of the output rate, so
    // the voice can run at half of it.
    bool ringing = v->filter && p[P_Q] > 60 && v->cutoff > -3 * 65536;
    int32_t top = v->fixed_pitch + (v->mpitch > 0 ? v->mpitch : 0) + (v->lpitch < 0 ? -v->lpitch : v->lpitch) +
                  (v->glide > 0 ? v->glide : 0) + CENTS(100);
    if (top < -65536 && !ringing)
    {
        v->half = true;
        v->bus |= 1u << 31;
        v->fixed_pitch += 65536;
        v->cutoff += 65536;
    }
    v->listed = true;
    if (!listed) s->order[s->sounding++] = v - s->voice;
    s->reorder = true;
}

// --- Notes ----------------------------------------------------------------------------

static unsigned bank_of(const synth_t *s, const chan_t *c)
{
    if (c->drums) return 128;
    unsigned high = c->cc[0], low = c->cc[32];
    if (s->mode == M_XG) return high == 64 || high == 126 ? 0 : low;
    if (high == 121) return low;            // GM 2
    return high > 127 ? 0 : high;
}

static void note_off(synth_t *s, unsigned channel, unsigned key)
{
    chan_t *c = s->chan + channel;
    bool pedal = c->cc[64] >= 64;
    if (s->held)
    {
        for (unsigned i = 0; i < s->holds; i++)
        {
            held_t *h = s->held + i;
            if (h->channel != channel || h->key != key) continue;
            if (pedal) h->pedal = true;
            else s->held[i--] = s->held[--s->holds];
        }
        return;
    }
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state != V_ON || v->channel != channel || v->key != key || !v->down) continue;
        v->down = false;
        if (pedal || v->held) v->held = true;
        else v->pending = true;
    }
}

static void note_on(synth_t *s, unsigned channel, unsigned key, unsigned velocity, unsigned offset, uint32_t at)
{
    chan_t *c = s->chan + channel;
    if (s->want)
    {
        unsigned bank = bank_of(s, c), i = 0;
        while (i < s->wants && (s->want[i].bank != bank || s->want[i].program != c->program)) i++;
        if (i == s->wants)
        {
            if (i == s->wants_room) return;
            s->wants++;
            memset(s->want + i, 0, sizeof(*s->want));
            s->want[i].bank = bank;
            s->want[i].program = c->program;
        }
        s->want[i].keys[key >> 5] |= 1u << (key & 31);
        s->want[i].velocities |= 1u << (velocity >> 3);
        return;
    }
    if (s->held)
    {
        note_off(s, channel, key);
        if (c->cc[126]) for (unsigned i = 0; i < s->holds; i++)
            if (s->held[i].channel == channel) s->held[i--] = s->held[--s->holds];
        if (s->holds == HOLDS) memmove(s->held, s->held + 1, --s->holds * sizeof(*s->held));
        s->held[s->holds++] = (held_t){ .at = at, .channel = channel, .key = key, .velocity = velocity };
        return;
    }
    if (!c->preset) c->preset = bank_pick(&s->bank, bank_of(s, c), c->program);
    if (!c->preset) return;
    s->note++;
    const region_t *r = s->bank.region + c->preset->first, *last = r + c->preset->count;
    uint32_t classes = 0;                   // Exclusive classes of this note
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state != V_ON || v->channel != channel) continue;
        // The same key again, or another one on a mono channel.
        if (v->key == key) { if (v->down | v->held) { v->down = v->held = false; v->pending = true; } }
        else if (c->mono && !c->drums) fade(s, v);
    }
    for (; r < last; r++)
    {
        if (key < r->key_low || key > r->key_high || velocity < r->vel_low || velocity > r->vel_high) continue;
        if (r->exclusive && !(classes >> (r->exclusive & 31) & 1))
        {
            classes |= 1u << (r->exclusive & 31);
            for (unsigned i = 0; i < s->sounding; i++)
            {
                voice_t *v = s->voice + s->order[i];
                if (v->state == V_ON && v->channel == channel && v->note != s->note && v->region->exclusive == r->exclusive) fade(s, v);
            }
        }
        voice_start(s, r, channel, key, velocity, offset);
    }
    c->last_key = key;
}

static void pedal_up(synth_t *s, unsigned channel)
{
    if (s->held)
    {
        for (unsigned i = 0; i < s->holds; i++)
            if (s->held[i].channel == channel && s->held[i].pedal) s->held[i--] = s->held[--s->holds];
        return;
    }
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state != V_ON || v->channel != channel || !v->held) continue;
        v->held = false;
        if (!v->down) v->pending = true;
    }
}

static void all_off(synth_t *s, unsigned channel, bool now)
{
    if (s->held)
        for (unsigned i = 0; i < s->holds; i++)
            if (s->held[i].channel == channel) s->held[i--] = s->held[--s->holds];
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state != V_ON || v->channel != channel) continue;
        if (now) fade(s, v);
        else if (s->chan[channel].cc[64] >= 64) { v->held |= v->down; v->down = false; }
        else if (v->down) { v->down = false; v->pending = true; }
    }
}

void synth_release_all(synth_t *s)
{
    s->touched = true;
    s->holds = 0;
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state == V_ON && (v->down | v->held)) { v->down = v->held = false; v->pending = true; }
    }
}

void synth_stop(synth_t *s)
{
    memset(s->voice, 0, sizeof(s->voice));
    s->sounding = 0;
    s->limit = 32768;
    s->warm = false;
    s->quality = 4;
    memset(s->tail, 0, sizeof(s->tail));
    memset(s->half_tail, 0, sizeof(s->half_tail));
    for (unsigned i = 0; i < CHANNELS; i++) s->chan[i].gain = s->chan[i].gain_to;
    if (s->fx) fx_reset(s->fx);
}

void synth_restart(synth_t *s)
{
    s->touched = true;
    held_t *held = s->held;
    unsigned count = s->holds;
    s->held = NULL;
    s->holds = 0;
    for (unsigned i = 0; i < count; i++)
    {
        const held_t *h = held + i;
        note_on(s, h->channel, h->key, h->velocity, 0, h->at);
        uint32_t age = s->now > h->at ? s->now - h->at : 0;
        for (unsigned k = 0; k < s->sounding; k++)
        {
            voice_t *v = s->voice + s->order[k];
            if (v->state != V_ON || v->note != s->note) continue;
            // Whole seconds, so that no stage of an envelope is far off.
            uint32_t left = age;
            while (left && v->state == V_ON)
            {
                uint32_t n = left < BLOCK * 16 ? left : BLOCK * 16;
                if (v->stage == WAIT)
                {
                    if (n > v->left) n = v->left;
                    v->left -= n;
                    v->age += n;
                    if (!v->left) v->stage = ATTACK;
                    left -= n;
                    if (!n) break;
                    continue;
                }
                v->gain = control(s, v, n);
                v->fresh = false;
                if (!advance(v, v->half ? n >> 1 : n)) voice_free(v);
                left -= n;
            }
            if (h->pedal) { v->down = false; v->held = true; }
        }
    }
}

// --- Channels ---------------------------------------------------------------------------

static void set_gain(synth_t *s, chan_t *c)
{
    uint32_t v = c->cc[7] * c->cc[11];
    uint32_t g = (uint64_t)(v * v) * 540985 >> 32;      // (volume * expression)^2, Q15
    c->gain_to = g * s->master / 127 * s->master / 127;
    s->moves |= 1u << (c - s->chan);
    uint32_t down = c->gain_to ? (15u * 65536 - midi_log2(c->gain_to)) >> 12 : 127;
    c->view_drop = down < 127 ? down : 127;
}

static void set_gains(synth_t *s) { for (int i = 0; i < CHANNELS; i++) set_gain(s, s->chan + i); }

static void controllers(synth_t *s, chan_t *c)
{
    c->cc[1] = c->cc[2] = c->cc[64] = c->cc[65] = c->cc[66] = c->cc[67] = 0;
    c->cc[11] = 127;
    c->pressure = 0;
    c->bend = 0;
    c->rpn_on = c->nrpn_on = false;
    c->serial++;
    set_gain(s, c);
}

static void channel_reset(synth_t *s, unsigned i)
{
    chan_t *c = s->chan + i;
    uint32_t serial = c->serial;
    uint8_t view = c->view;
    int32_t gain = c->gain;
    memset(c, 0, sizeof(*c));
    c->serial = serial;
    c->view = view;
    c->gain = gain;
    c->cc[7] = 100;
    c->cc[10] = 64;
    c->cc[91] = 40;
    c->bend_range = s->mode == M_MT32 ? 1200 : 200;
    c->last_key = 255;
    c->drums = (i & 15) == 9 ? 1 + (i >> 4) : 0;
    controllers(s, c);
}

// Programs of the MT-32 and the parts it starts with, as General MIDI sounds.
static const uint8_t mt32_program[128] = {
    0, 1, 0, 2, 4, 4, 5, 3, 16, 17, 18, 16, 16, 19, 20, 21, 6, 6, 6, 7, 7, 7, 8, 112, 62, 62, 63, 63, 38, 38, 39, 39,
    88, 95, 52, 98, 97, 99, 14, 54, 102, 96, 53, 102, 81, 100, 14, 80, 48, 48, 49, 45, 41, 40, 42, 42, 43, 46, 45, 24, 25, 28, 27, 104,
    32, 32, 34, 33, 36, 37, 35, 35, 79, 73, 72, 72, 74, 75, 64, 65, 66, 67, 71, 71, 68, 69, 70, 22, 56, 59, 57, 57, 60, 60, 58, 61,
    61, 11, 11, 12, 14, 9, 14, 13, 12, 107, 111, 77, 78, 78, 76, 121, 47, 117, 127, 118, 118, 116, 115, 119, 115, 112, 55, 124, 123, 0, 14, 117
};

void synth_reset(synth_t *s, unsigned mode)
{
    s->touched = true;
    s->mode = mode;
    s->master = 127;
    s->transpose = 0;
    for (int m = 0; m < 2; m++)
        for (int k = 0; k < 128; k++) s->drum[m][k] = (drum_t){ 0, 127, 64, 127, 0 };
    for (int i = 0; i < CHANNELS; i++) channel_reset(s, i);
    if (mode == M_MT32)
    {
        static const uint8_t start[8] = {68, 48, 95, 78, 41, 3, 110, 122};
        for (int i = 0; i < 8; i++) s->chan[i + 1].program = mt32_program[start[i]];
    }
    s->reverb_type = 4;
    s->reverb_time = 64;
    s->reverb_level = 64;
    s->chorus_type = 2;
    s->chorus_level = 64;
    s->effects = true;
}

static void set_drums(synth_t *s, unsigned channel, unsigned map)
{
    chan_t *c = s->chan + channel;
    if (c->drums == map) return;
    all_off(s, channel, false);
    c->drums = map;
    c->preset = NULL;
    c->serial++;
}

static int8_t centred(unsigned v) { return (int8_t)((int)v - 64); }

static void parameter(synth_t *s, unsigned channel, unsigned value)
{
    chan_t *c = s->chan + channel;
    if (c->nrpn_on)
    {
        unsigned high = c->cc[99], low = c->cc[98];
        drum_t *d = c->drums ? &s->drum[c->drums - 1][low] : NULL;
        if (high == 1) switch (low)
        {
        case 0x08: c->vib_rate = centred(value); break;
        case 0x09: c->vib_depth = centred(value); break;
        case 0x0a: c->vib_delay = centred(value); break;
        case 0x20: c->cutoff = centred(value); c->sweeps = true; break;
        case 0x21: c->resonance = centred(value); break;
        case 0x63: c->attack = centred(value); break;
        case 0x64: c->decay = centred(value); break;
        case 0x66: c->release = centred(value); break;
        }
        else if (d) switch (high)
        {
        case 0x18: d->pitch = centred(value); break;
        case 0x19: if (s->mode == M_XG && value < 64) d->pitch = 0; break;
        case 0x1a: d->level = value; break;
        case 0x1c: d->pan = value ? value : 64; break;
        case 0x1d: d->reverb = value; break;
        case 0x1e: d->chorus = value; break;
        }
    }
    else if (c->rpn_on && !c->cc[101]) switch (c->cc[100])
    {
    case 0: c->bend_range = clamp(value, 0, 24) * 100 + c->cc[38] * 100 / 128; break;
    case 1: c->fine = ((int)(value << 7 | c->cc[38]) - 8192) * 100 / 8192; break;
    case 2: c->coarse = centred(value); break;
    }
    c->serial++;
}

static void controller(synth_t *s, unsigned channel, unsigned number, unsigned value)
{
    chan_t *c = s->chan + channel;
    unsigned old = c->cc[number];
    if (number < 120) c->cc[number] = value;
    switch (number)
    {
    case 0:
    case 32:
        if (s->mode == M_XG && !number)
        {
            // Bank 127 makes any part a drum part, part 10 always is one.
            set_drums(s, channel, value == 127 || (channel & 15) == 9 ? 1 + (channel >> 4) : 0);
        }
        else if (value >= 120 && !number && value != 127) set_drums(s, channel, value == 120 || (channel & 15) == 9 ? 1 + (channel >> 4) : 0);
        break;
    case 6: parameter(s, channel, value); break;
    case 38: if (c->rpn_on && c->cc[100] < 2) parameter(s, channel, c->cc[6]); break;
    case 7:
    case 11: set_gain(s, c); break;
    case 64: if (value < 64 && old >= 64) pedal_up(s, channel); break;
    case 66:
        for (unsigned i = 0; i < s->sounding; i++)
        {
            voice_t *v = s->voice + s->order[i];
            if (v->state == V_ON && v->channel == channel && value >= 64 && old < 64 && v->down) v->held = true;
        }
        if (value < 64 && old >= 64 && c->cc[64] < 64) pedal_up(s, channel);
        break;
    case 71: c->resonance = centred(value); c->serial++; break;
    case 72: c->release = centred(value); break;
    case 73: c->attack = centred(value); break;
    case 74: c->cutoff = centred(value); c->sweeps = true; c->serial++; break;
    case 75: c->decay = centred(value); break;
    case 76: c->vib_rate = centred(value); break;
    case 77: c->vib_depth = centred(value); c->serial++; break;
    case 78: c->vib_delay = centred(value); break;
    case 84: c->last_key = value; break;
    case 98:
    case 99: c->nrpn_on = true; c->rpn_on = false; c->cc[38] = 0; break;
    case 100:
    case 101: c->rpn_on = c->cc[100] != 127 || c->cc[101] != 127; c->nrpn_on = false; c->cc[38] = 0; break;
    case 120: all_off(s, channel, true); break;
    case 121: controllers(s, c); pedal_up(s, channel); break;
    case 123:
    case 124:
    case 125: all_off(s, channel, false); break;
    case 126: c->mono = true; all_off(s, channel, false); break;
    case 127: c->mono = false; all_off(s, channel, false); break;
    case 1:
    case 10: c->serial++; break;
    }
    // A SoundFont may use any controller.
    if (s->bank.mods && number < 120) c->serial++;
}

void synth_event(synth_t *s, unsigned kind, unsigned channel, unsigned a, unsigned b, unsigned offset)
{
    s->touched = true;
    enum { OFF, ON, CC, PROGRAM, BEND, PRESSURE };      // As in seq.h
    chan_t *c = s->chan + channel;
    switch (kind)
    {
    case OFF: note_off(s, channel, a); break;
    case ON: note_on(s, channel, a, b, offset, s->now + offset); break;
    case CC: controller(s, channel, a, b); break;
    case PROGRAM:
        c->program = s->mode == M_MT32 && !c->drums ? mt32_program[a] : a;
        c->preset = NULL;
        break;
    case BEND: c->bend = (int)(b << 7 | a) - 8192; c->serial++; break;
    case PRESSURE: c->pressure = a; c->serial++; break;
    }
}

// Parts of Roland blocks: 0 is channel 10.
static unsigned part_channel(unsigned part) { return part == 0 ? 9 : part < 10 ? part - 1 : part; }

static void roland(synth_t *s, unsigned port, const uint8_t *p, unsigned n)
{
    // 41 device 42 12 address(3) data... checksum
    unsigned high = p[4], mid = p[5], low = p[6], value = p[7];
    n -= 8;
    if (high == 0x40 && !(mid & 0x40) && low == 0x7f && !mid) { synth_release_all(s); synth_reset(s, M_GS); return; }
    if (high == 0 && !mid && low == 0x7f) { synth_release_all(s); synth_reset(s, M_GS); return; }
    if (high != 0x40 && high != 0x50) return;
    unsigned base = high == 0x50 ? 16 : port << 4;
    for (unsigned i = 0; i < n; i++, low++)
    {
        value = p[7 + i];
        if (mid == 0) switch (low)
        {
        case 0x04: s->master = value; set_gains(s); break;
        case 0x05: s->transpose = clamp(centred(value), -24, 24) * 100; for (int k = 0; k < CHANNELS; k++) s->chan[k].serial++; break;
        }
        else if (mid == 1) switch (low)
        {
        case 0x30:
        {
            static const uint8_t time[8] = {80, 56, 64, 72, 64, 88, 32, 64};
            s->reverb_type = value & 7;
            s->reverb_time = time[value & 7];
            s->reverb_level = 64;
            s->effects = true;
            break;
        }
        case 0x33: s->reverb_level = value; s->effects = true; break;
        case 0x34: s->reverb_time = value; s->effects = true; break;
        case 0x38: s->chorus_type = value & 7; s->chorus_level = 64; s->effects = true; break;
        case 0x3a: s->chorus_level = value; s->effects = true; break;
        }
        else if (mid >> 4 == 1)
        {
            unsigned channel = base + part_channel(mid & 15);
            chan_t *c = s->chan + channel;
            switch (low)
            {
            case 0x00: controller(s, channel, 0, value); break;
            case 0x01: synth_event(s, 3, channel, value, 0, 0); break;
            case 0x13: c->mono = !value; break;
            case 0x15: set_drums(s, channel, value > 2 ? 0 : value); break;
            case 0x16: c->coarse = clamp(centred(value), -24, 24); c->serial++; break;
            case 0x19: controller(s, channel, 7, value); break;
            case 0x1c: controller(s, channel, 10, value ? value : 64); break;
            case 0x21: controller(s, channel, 93, value); break;
            case 0x22: controller(s, channel, 91, value); break;
            case 0x30: c->vib_rate = centred(value); break;
            case 0x31: c->vib_depth = centred(value); c->serial++; break;
            case 0x32: c->cutoff = centred(value); c->sweeps = true; c->serial++; break;
            case 0x33: c->resonance = centred(value); c->serial++; break;
            case 0x34: c->attack = centred(value); break;
            case 0x35: c->decay = centred(value); break;
            case 0x36: c->release = centred(value); break;
            case 0x37: c->vib_delay = centred(value); break;
            case 0x40 ... 0x4b: c->scale[low - 0x40] = centred(value); c->serial++; break;
            }
        }
        else if (mid >> 4 == 2 && low == 0x10)
        {
            chan_t *c = s->chan + base + part_channel(mid & 15);
            c->bend_range = clamp(centred(value), 0, 24) * 100;
            c->serial++;
        }
    }
}

static void yamaha(synth_t *s, unsigned port, const uint8_t *p, unsigned n)
{
    // 43 1n 4c address(3) data
    unsigned high = p[3], mid = p[4], low = p[5], value = p[6];
    if (high == 0 && mid == 0)
    {
        if (low == 0x7e || low == 0x7f) { synth_release_all(s); synth_reset(s, M_XG); }
        else if (low == 4) { s->master = value; set_gains(s); }
        else if (low == 6) { s->transpose = clamp(centred(value), -24, 24) * 100; for (int k = 0; k < CHANNELS; k++) s->chan[k].serial++; }
    }
    else if (high == 2 && mid == 1)
    {
        if (low == 0)
        {
            // Hall 1 and 2, room, stage, plate... as the nearest type here.
            s->reverb_type = value == 1 ? 4 : value == 2 ? 1 : value == 4 ? 5 : 3;
            s->reverb_time = value == 2 ? 50 : 64;
            if (!value) s->reverb_level = 0;
        }
        else if (low == 0x0c) s->reverb_level = value;
        else if (low == 0x2c) s->chorus_level = value;
        s->effects = true;
    }
    else if (high == 8 && mid < 16)
    {
        unsigned channel = (port << 4) + mid;
        chan_t *c = s->chan + channel;
        for (unsigned i = 0; i + 7 <= n; i++, low++)
        {
            value = p[6 + i];
            switch (low)
            {
            case 0x01: controller(s, channel, 0, value); break;
            case 0x02: controller(s, channel, 32, value); break;
            case 0x03: synth_event(s, 3, channel, value, 0, 0); break;
            case 0x05: c->mono = !value; break;
            case 0x07: set_drums(s, channel, value ? 1 + (port & 1) : 0); break;
            case 0x08: c->coarse = clamp(centred(value), -24, 24); c->serial++; break;
            case 0x0b: controller(s, channel, 7, value); break;
            case 0x0e: controller(s, channel, 10, value ? value : 64); break;
            case 0x12: controller(s, channel, 93, value); break;
            case 0x13: controller(s, channel, 91, value); break;
            case 0x15: c->vib_rate = centred(value); break;
            case 0x16: c->vib_depth = centred(value); c->serial++; break;
            case 0x17: c->vib_delay = centred(value); break;
            case 0x18: c->cutoff = centred(value); c->sweeps = true; c->serial++; break;
            case 0x19: c->resonance = centred(value); c->serial++; break;
            case 0x1a: c->attack = centred(value); break;
            case 0x1b: c->decay = centred(value); break;
            case 0x1c: c->release = centred(value); break;
            case 0x41 ... 0x4c: c->scale[low - 0x41] = centred(value); c->serial++; break;
            }
        }
    }
    else if (high >> 4 == 3 && n >= 7)
    {
        // Drum setup: note in mid.
        drum_t *d = &s->drum[high & 1][mid & 127];
        switch (low)
        {
        case 0: d->pitch = centred(value); break;
        case 2: d->level = value; break;
        case 4: d->pan = value ? value : 64; break;
        case 5: d->reverb = value; break;
        case 6: d->chorus = value; break;
        }
    }
}

void synth_exclusive(synth_t *s, unsigned port, const uint8_t *p, unsigned n)
{
    s->touched = true;
    if (n >= 4 && p[0] == 0x7e && p[2] == 9)
    {
        if (p[3] == 1 || p[3] == 3) { synth_release_all(s); synth_reset(s, M_GM); }
    }
    else if (n >= 6 && p[0] == 0x7f && p[2] == 4)
    {
        if (p[3] == 1) { s->master = p[5]; set_gains(s); }
        else if (p[3] == 4) { s->transpose = clamp(centred(p[5]), -24, 24) * 100; for (int k = 0; k < CHANNELS; k++) s->chan[k].serial++; }
    }
    else if (n >= 9 && p[0] == 0x41 && p[2] == 0x42 && p[3] == 0x12) roland(s, port, p, n);
    else if (n >= 9 && p[0] == 0x41 && p[2] == 0x16 && p[3] == 0x12)
    {
        // A song for the MT-32, unless it has introduced itself as something else.
        if (s->mode == M_GM) synth_reset(s, M_MT32);
        if (p[4] == 0x10 && !p[5] && p[6] == 0x16) { s->master = clamp(p[7], 0, 100) * 127 / 100; set_gains(s); }
    }
    else if (n >= 7 && p[0] == 0x43 && p[1] >> 4 == 1 && p[2] == 0x4c) yamaha(s, port, p, n);
}

// --- Blocks -----------------------------------------------------------------------------

// Cycles of a frame of a voice, measured, and what a block of a voice takes on top.
// The buses and the effects need another 10 to 20% of the processor.
enum {
    COST4 = 29, COST4F = 39, COST8 = 53, COST8F = 69, COST_BLOCK = 350,
    MOST = CYCLES * 2 / 5, FINE = CYCLES / 4, FINER = CYCLES / 5,
};

static unsigned cost(const voice_t *v, bool best)
{
    unsigned c = best ? v->filter ? COST8F : COST8 : v->filter ? COST4F : COST4;
    return c * (v->half ? BLOCK / 2 : BLOCK) + COST_BLOCK;
}

// Moves the voices on, releases what is due and sorts by bus.
static void prepare(synth_t *s)
{
    if (!s->touched && s->now & 3 * BLOCK) return;
    s->touched = false;
    unsigned n = 0, fast = 0, best = 0;
    for (unsigned i = 0; i < s->sounding; i++)
    {
        voice_t *v = s->voice + s->order[i];
        if (v->state == V_ON)
        {
            if (v->pending)
            {
                if (v->age - (v->ahead & ~EASY) * BLOCK >= SHORTEST) release(s, v);
                else s->touched = true;
            }
            if (v->state == V_ON && v->serial != s->chan[v->channel].serial) voice_update(s, v);
        }
        if (v->state == V_FREE) { v->listed = false; continue; }
        if (v->pan != v->pan_to)
        {
            int by = clamp(v->pan_to - v->pan, -4, 4);
            v->pan += by;
            v->bus += by;
            s->reorder = s->touched = true;
        }
        fast += cost(v, false);
        best += cost(v, true);
        s->order[n++] = s->order[i];
    }
    s->sounding = n;
    if (n > s->most) s->most = n;
    s->quality = best < (s->quality == 8 ? FINE : FINER) ? 8 : 4;
    // More than the processor can take: the quietest voices go.
    for (int i = 0; i < 4 && fast > MOST; i++)
    {
        voice_t *v = victim(s, UINT32_MAX);
        if (!v) break;
        fast -= cost(v, false);
        fade(s, v);
        s->touched = true;
    }
    if (!s->reorder) return;
    s->reorder = false;
    for (unsigned i = 1; i < n; i++)
    {
        uint8_t k = s->order[i];
        uint32_t bus = s->voice[k].bus;
        unsigned j = i;
        for (; j && s->voice[s->order[j-1]].bus > bus; j--) s->order[j] = s->order[j-1];
        s->order[j] = k;
    }
}

static inline void show(synth_t *s, const voice_t *v)
{
    chan_t *c = s->chan + v->channel;
    uint32_t down = ((uint32_t)v->fixed_level + (v->drop >> 10)) >> 12;
    down += c->view_drop;
    if (v->stage > WAIT && down < 127u - c->view) c->view = 127 - down;
}

// Mixes the voices from number i on that run at one of the two rates. Returns the next.
static __attribute__((noinline)) unsigned voices(synth_t *s, unsigned i, bool half, int32_t *sum, int32_t *wet, const uint32_t *taps)
{
    int32_t bus[BLOCK];
    unsigned frames = half ? BLOCK / 2 : BLOCK;
    const unsigned count = s->sounding;
    mix_t *plain = s->quality == 8 ? midi_mix8 : midi_mix4, *filter = s->quality == 8 ? midi_mix8f : midi_mix4f;
    while (i < count)
    {
        uint32_t key = s->voice[s->order[i]].bus;
        if (key >> 31 != half) break;
        memset(bus, 0, frames * sizeof(*bus));
        for (; i < count; i++)
        {
            voice_t *v = s->voice + s->order[i];
            if (v->bus != key) break;
            mix_t *run = v->filter ? filter : plain;
            if (v->ahead > EASY)
            {
                v->ahead--;
                run(v, bus, frames, taps);
                continue;
            }
            if (v->state == V_FREE) continue;
            if (!v->ahead || v->ahead == EASY) show(s, v);
            voice_run(s, v, bus, run, taps);
        }
        const chan_t *c = s->chan + (key >> 24 & 31);
        if (!(c->gain | c->gain_to)) continue;
        unsigned pan = key & 255, shift = half ? 3 : 4;
        int32_t gain[4] = { c->gain * midi_sine[128 - pan] * 2, c->gain * midi_sine[pan] * 2 };
        gain[2] = (c->gain_to * midi_sine[128 - pan] * 2 - gain[0]) >> shift;
        gain[3] = (c->gain_to * midi_sine[pan] * 2 - gain[1]) >> shift;
        midi_pan(bus, sum, frames, gain);
        void (*send)(const int32_t *, int32_t *, unsigned, int) = half ? midi_send1 : midi_send2;
        // The parts of the channel and of the region, Q7 and 1/32.
        int reverb = c->cc[91] * (key >> 18 & 7) * 37 + (key >> 13 & 31) * 1024;
        int chorus = c->cc[93] * 256 + (key >> 8 & 31) * 1024;
        if (reverb > 32767) reverb = 32767;
        if (chorus > 32767) chorus = 32767;
        reverb = c->gain_to * reverb >> 15;
        chorus = c->gain_to * chorus >> 15;
        if (reverb) { send(bus, wet, frames, reverb); s->sends |= 1; }
        if (chorus) { send(bus, wet + BLOCK / 2, frames, chorus); s->sends |= 2; }
    }
    return i;
}

// The voices at half the rate and the effects.
static __attribute__((noinline)) void half_block(synth_t *s, unsigned i, int32_t *sum, int32_t *wet, const uint32_t *taps)
{
    int32_t x[2 * (DELAY + BLOCK / 2)];
    memcpy(x, s->half_tail, sizeof(s->half_tail));
    memset(x + 2 * DELAY, 0, BLOCK * sizeof(*x));
    voices(s, i, true, x + 2 * DELAY, wet, taps);
    if (s->fx) fx_run(s->fx, s->sends & 1 ? wet : NULL, s->sends & 2 ? wet + BLOCK / 2 : NULL, x + 2 * DELAY);
    midi_double(x + 2 * DELAY, sum, BLOCK);
    memcpy(s->half_tail, x + BLOCK, sizeof(s->half_tail));
}

// Louder than this is turned down before it clips. Sums are 1 << 25 for a
// full scale sample in the middle at -3 dB.
enum { LOUD = 27000 << VOLUME, KNEE = 28000 };

static int bend(int v)
{
    int x = v < 0 ? -v : v;
    x = KNEE + (x - KNEE) * (32767 - KNEE) / (x - KNEE + 32767 - KNEE);
    return v < 0 ? -x : x;
}

static void finish(synth_t *s, const int32_t *sum, int16_t *out)
{
    enum { HALF = 1 << (VOLUME - 1), QUIET = 14 + VOLUME };
    // Written as if nothing was too loud, with an upper bound of the peak.
    uint32_t bits = 0, *pair = (uint32_t *)out;
    for (const int32_t *p = sum; p < sum + 2 * BLOCK; p += 4, pair += 2)
    {
        int32_t a = p[0], b = p[1], c = p[2], d = p[3];
        bits |= (a ^ a >> 31) | (b ^ b >> 31) | (c ^ c >> 31) | (d ^ d >> 31);
        pair[0] = (uint32_t)(a + HALF) << (16 - VOLUME) >> 16 | (uint32_t)((b + HALF) >> VOLUME) << 16;
        pair[1] = (uint32_t)(c + HALF) << (16 - VOLUME) >> 16 | (uint32_t)((d + HALF) >> VOLUME) << 16;
    }
    if (s->limit == 32768 && !(bits >> QUIET)) return;
    int32_t peak = 0;
    for (const int32_t *p = sum; p < sum + 2 * BLOCK; p++)
    {
        int32_t v = *p ^ *p >> 31;
        if (v > peak) peak = v;
    }
    int32_t from = s->limit, to = from + ((32768 - from) >> 7) + 1;
    if (to > 32768) to = 32768;
    if (peak > LOUD)
    {
        int32_t most = (uint32_t)LOUD / (((uint32_t)peak >> 15) + 1);
        if (to > most) to = most;
    }
    s->limit = to;
    if (from == 32768 && to == 32768 && peak <= LOUD) return;
    for (int i = 0; i < BLOCK; i++)
    {
        // Down within 16 frames, up over the whole block.
        int32_t gain = to < from ? i < 16 ? from + ((to - from) * (i + 1) >> 4) : to : from + ((to - from) * i >> 6);
        for (int k = 0; k < 2; k++, sum++)
        {
            int32_t v = (int64_t)*sum * gain >> (VOLUME + 15);
            *out++ = v > KNEE || v < -KNEE ? bend(v) : v;
        }
    }
}

// The gains of the channels have got where they went.
static void arrive(synth_t *s)
{
    for (int i = 0; s->moves; i++, s->moves >>= 1) if (s->moves & 1) s->chan[i].gain = s->chan[i].gain_to;
}

void synth_block(synth_t *s, int16_t *out, const uint32_t *taps)
{
    prepare(s);
    s->now += BLOCK;
    if (s->silent)
    {
        for (unsigned i = 0; i < s->sounding; i++)
        {
            voice_t *v = s->voice + s->order[i];
            if (v->state != V_FREE) voice_run(s, v, NULL, NULL, NULL);
        }
        arrive(s);
        return;
    }
    if (!(s->now & 3 * BLOCK))
        for (chan_t *c = s->chan; c < s->chan + CHANNELS; c++) c->view = c->view > 4 ? c->view - 4 : 0;
    if (s->quality == 8) taps = midi_tap8;
    if (s->fx && s->effects)
    {
        s->effects = false;
        fx_setup(s->fx, s->reverb_type, s->reverb_time, s->reverb_level, s->chorus_type, s->chorus_level);
    }
    int32_t sum[2 * (DELAY + BLOCK)], wet[BLOCK];
    memcpy(sum, s->tail, sizeof(s->tail));
    memset(sum + 2 * DELAY, 0, 2 * BLOCK * sizeof(*sum));
    memset(wet, 0, sizeof(wet));
    s->sends = 0;
    unsigned i = voices(s, 0, false, sum + 2 * DELAY, wet, taps);
    bool live = i < s->sounding || s->sends || (s->fx && !fx_silent(s->fx));
    if (live | s->warm) half_block(s, i, sum, wet, taps);
    s->warm = live;
    arrive(s);
    finish(s, sum, out);
    memcpy(s->tail, sum + 2 * BLOCK, sizeof(s->tail));
}

unsigned synth_active(const synth_t *s) { return s->sounding; }
