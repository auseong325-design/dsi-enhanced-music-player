// The sequencer and the channels of the DS sound driver. 192 updates a second.
#include "nds.h"
#include <string.h>

enum { SILENCE = -723, UNSET = 0xff, BURST = 2000 };

// --- Voices ------------------------------------------------------------------

static int decay_rate(unsigned x)
{
    return x >= 127 ? 0xffff : x == 126 ? 0x3c00 : x < 50 ? (int)(2 * x + 1) : (int)(0x1e00 / (126 - x));
}

static int attack_rate(unsigned x)
{
    static const uint8_t fast[19] = {0x00, 0x01, 0x05, 0x0e, 0x1a, 0x26, 0x33, 0x3f, 0x49, 0x54,
                                     0x5c, 0x64, 0x6d, 0x74, 0x7b, 0x7f, 0x84, 0x89, 0x8f};
    return x >= 109 ? fast[127 - (x & 127)] : 255 - (int)x;
}

static uint32_t pitched(uint32_t step, int pitch)
{
    // pitch counts 1/64 semitones.
    int octave = 0;
    while (pitch < 0 && octave > -16) pitch += 768, octave--;
    while (pitch >= 768 && octave < 16) pitch -= 768, octave++;
    if (pitch < 0) pitch = 0;
    if (pitch > 767) pitch = 767;
    uint64_t v = (uint64_t)step * nds_semitone[pitch >> 6] >> 30;
    v = v * nds_cent[pitch & 63] >> 30;
    v = octave < 0 ? v >> -octave : v << octave;
    // The timer of the hardware has 16 bits, and the driver stops at 16.
    const uint32_t most = OUT_RATE_DEN / 2 * (NDS_ONE / 16), least = OUT_RATE_DEN / 2 * (uint64_t)NDS_ONE / 65535;
    return v > most ? most : v < least ? least : (uint32_t)v;
}

void nds_voice_move(nds_voice_t *v, int frames)
{
    uint64_t to = (uint64_t)v->step * (uint32_t)frames + v->fraction;
    uint32_t at = v->at + (uint32_t)(to >> 23);
    v->fraction = (uint32_t)to & (NDS_ONE - 1);
    if (v->kind == NDS_SQUARE) at &= 7;
    else if (v->kind == NDS_NOISE) { while (at >= 32767) at -= 32767; }
    else if (at >= v->wave->end)
    {
        const nds_wave_t *w = v->wave;
        if (w->loops) at = w->start + (at - w->start) % (w->end - w->start), v->wrapped = true;
        else if (at > w->end + 64) at = w->end + 64;
    }
    v->at = at;
}

static void stop(nds_state_t *s, nds_voice_t *v)
{
    if (v->track >= 0) s->track[v->track].held &= ~(1u << (v - s->voice));
    v->active = false;
    v->track = -1;
    v->priority = 0;
    v->level = -32768;
}

static void update_voice(nds_state_t *s, nds_voice_t *v)
{
    // A wave without a loop is over when it has left the filter.
    if (!v->first && v->kind == NDS_WAVE && !v->wave->loops && v->at >= v->wave->end + 8) { stop(s, v); return; }
    switch (v->state)
    {
    case NDS_ATTACK:
        v->envelope = -(-v->envelope * attack_rate(v->attack) >> 8);
        if (!v->envelope) v->state = NDS_DECAY;
        break;
    case NDS_DECAY:
        {
            int32_t hold = nds_level[v->sustain & 127] * 128;
            v->envelope -= decay_rate(v->decay);
            if (v->envelope <= hold) v->envelope = hold, v->state = NDS_SUSTAIN;
            break;
        }
    case NDS_RELEASE:
        v->envelope -= decay_rate(v->release);
        break;
    default: break;
    }
    int level = nds_level[v->velocity & 127] + (v->envelope >> 7) + v->user_level, pan = v->base_pan + v->user_pan, bend = 0;
    if (v->sweep && v->sweep_at < v->sweep_length)
    {
        bend = (int)((int64_t)v->sweep * (v->sweep_length - v->sweep_at) / v->sweep_length);
        if (v->auto_sweep) v->sweep_at++;
        v->retune = true;
    }
    // The vibrato runs on at depth 0: songs turn it up inside a note.
    if (v->lfo_delay < v->lfo.delay) v->lfo_delay++;
    else
    {
        if (v->lfo.depth)
        {
            unsigned x = v->lfo_phase >> 8 & 127;
            int64_t wave = x < 32 ? nds_sine[x] : x < 64 ? nds_sine[64 - x] : x < 96 ? -nds_sine[x - 64] : -nds_sine[128 - x];
            wave *= v->lfo.depth * v->lfo.range;
            if (v->lfo.type == 1) level += (int)(wave * 60 >> 14);
            else if (v->lfo.type == 2) pan += (int)(wave * 64 >> 14);
            else bend += (int)(wave * 64 >> 14), v->retune = true;
        }
        v->lfo_phase = (v->lfo_phase + (v->lfo.speed << 6)) & 0x7fff;
    }
    v->first = false;
    if (v->state == NDS_RELEASE && level <= SILENCE) { stop(s, v); return; }
    v->level = level < -32768 ? -32768 : level > 0 ? 0 : level;
    v->pan = pan < -64 ? 0 : pan > 63 ? 127 : pan + 64;
    if (v->retune)
    {
        // Once more after the last bend, to end on the plain pitch.
        v->step = pitched(v->base, (v->key - v->root) * 64 + v->user_pitch + bend);
        v->retune = bend != 0;
    }
}

// The free or least important channel of those in mask, or none.
static nds_voice_t *allocate(nds_state_t *s, unsigned mask, int priority)
{
    static const uint8_t order[NDS_VOICES] = {4, 5, 6, 7, 2, 0, 3, 1, 8, 9, 10, 11, 14, 12, 15, 13};
    nds_voice_t *best = NULL;
    for (int i = 0; i < NDS_VOICES; i++)
    {
        nds_voice_t *v = &s->voice[order[i]];
        if (!(mask >> order[i] & 1)) continue;
        if (!best || v->priority < best->priority || (v->priority == best->priority && v->level < best->level)) best = v;
    }
    if (!best || priority < best->priority) return NULL;
    if (best->active) stop(s, best);
    return best;
}

static void release(nds_voice_t *v)
{
    v->state = NDS_RELEASE;
    v->priority = 1;
}

// --- Tracks --------------------------------------------------------------------

static void let_go(nds_state_t *s, nds_track_t *t)
{
    for (; t->held; t->held &= t->held - 1)
    {
        nds_voice_t *v = &s->voice[__builtin_ctz(t->held)];
        release(v);
        v->track = -1;
    }
}

static void end_track(nds_state_t *s, nds_track_t *t)
{
    let_go(s, t);
    t->active = false;
}

static void open_track(nds_state_t *s, unsigned i, uint32_t pos)
{
    nds_track_t *t = &s->track[i];
    if (t->active) end_track(s, t);
    memset(t, 0, sizeof(*t));
    t->active = t->notewait = t->changed = t->flag = true;
    t->volume = t->expression = 127;
    t->priority = 64;
    t->bend_range = 2;
    t->porta_key = 60;
    t->attack = t->decay = t->sustain = t->release = UNSET;
    t->lfo = (nds_lfo_t){.speed = 16, .range = 1};
    t->pos = pos;
}

void nds_start(nds_player_t *p, const nds_song_t *song)
{
    nds_state_t *s = &p->s;
    memset(s, 0, sizeof(*s));
    p->song = song;
    p->waits = false;
    p->work = 0;
    s->random = 0x12345678;
    s->tempo = 120;
    s->clock = 240;
    s->volume = 127;
    for (int i = 0; i < 32; i++) s->vars[i] = -1;
    for (int i = 0; i < NDS_VOICES; i++) s->voice[i].track = -1, s->voice[i].level = -32768;
    open_track(s, 0, 0);
}

static unsigned byte(nds_player_t *p, nds_track_t *t)
{
    if (t->pos < p->song->seq_size) return p->song->seq[t->pos++];
    t->active = false;      // Closed by run_track
    return 0;
}

static uint32_t bytes(nds_player_t *p, nds_track_t *t, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= byte(p, t) << 8 * i;
    return v;
}

static uint32_t varlen(nds_player_t *p, nds_track_t *t)
{
    uint32_t v = 0;
    for (int i = 0; i < 5; i++)
    {
        unsigned b = byte(p, t);
        v = v << 7 | (b & 127);
        if (!(b & 128)) break;
    }
    return v;
}

static unsigned draw(nds_state_t *s)
{
    s->random = s->random * 1664525 + 1013904223;
    return s->random >> 16;
}

static void note(nds_player_t *p, nds_track_t *t, int key, unsigned velocity, int32_t length)
{
    nds_state_t *s = &p->s;
    unsigned me = t - s->track;
    nds_voice_t *v = NULL;
    if (t->tie && t->held)
    {
        v = &s->voice[t->held >> t->last & 1 ? t->last : __builtin_ctz(t->held)];
        v->key = key;
        v->velocity = velocity;
    }
    else
    {
        nds_region_t r;
        if (!nds_region(p->song, t->program, key, &r)) return;
        const nds_waves_t *from = r.type == NDS_WAVE ? &p->song->waves[r.archive & 3] : NULL;
        if (from && r.wave >= from->count) return;
        if (p->dry)
        {
            if (from) from->used[r.wave >> 3] |= 1 << (r.wave & 7);
            return;
        }
        if (from && !from->wave[r.wave]) return;
        unsigned mask = from ? 0xffff : r.type == NDS_SQUARE ? 0x3f00 : 0xc000;
        if (!p->song->bank) mask = 0xffff;          // No bank, no limits
        if (p->song->channels) mask &= p->song->channels;
        int priority = p->song->priority + t->priority;
        v = allocate(s, mask, priority > 255 ? 255 : priority);
        if (!v) return;
        memset(v, 0, sizeof(*v));
        v->active = v->first = v->begins = true;
        v->kind = r.type;
        v->key = key;
        v->root = r.root;
        v->velocity = velocity;
        v->priority = priority > 255 ? 255 : priority;
        v->track = me;
        v->attack = r.attack;
        v->decay = r.decay;
        v->sustain = r.sustain;
        v->release = r.release;
        v->base_pan = (int)r.pan - 64;
        v->envelope = SILENCE * 128;
        v->length = t->tie || length <= 0 ? -1 : length;
        if (r.release == UNSET) v->length = -1, v->release = 0;
        v->duty = r.wave & 7;
        v->wave = from ? from->wave[r.wave] : NULL;
        v->base = from ? v->wave->step : OUT_RATE_DEN / 2 * (uint64_t)NDS_ONE / 8006;
        t->held |= 1u << (v - s->voice);
        t->last = v - s->voice;
    }
    if (t->attack != UNSET) v->attack = t->attack;
    if (t->decay != UNSET) v->decay = t->decay;
    if (t->sustain != UNSET) v->sustain = t->sustain;
    if (t->release != UNSET) v->release = t->release;
    v->sweep = t->sweep;
    if (t->porta) v->sweep += (t->porta_key - key) * 64;
    v->sweep_at = 0;
    v->auto_sweep = t->porta_time != 0;
    if (v->auto_sweep) v->sweep_length = (uint32_t)((uint64_t)(t->porta_time * t->porta_time) * (uint32_t)(v->sweep < 0 ? -v->sweep : v->sweep) >> 11);
    else v->sweep_length = length > 0 ? length : 0;
    t->changed = v->retune = true;
}

// A track goes back to an earlier command.
static void went_back(nds_player_t *p, nds_track_t *t, uint32_t from)
{
    if (!p->loops) return;
    nds_loops_t *l = &p->loops[t - p->s.track];
    uint32_t hash = 2166136261u;
    for (int i = 0; i < 32; i++) hash = (hash ^ (uint16_t)p->s.vars[i]) * 16777619;
    for (int i = 0; i < t->depth; i++) hash = (hash ^ t->stack[i] ^ (uint32_t)t->loops[i] << 24) * 16777619;
    for (unsigned i = 0; i < 4; i++)
    {
        if (!l->back[i].count || l->back[i].from != from) continue;
        // Another state: it may still leave the loop, so start over.
        l->back[i].count = l->back[i].hash == hash ? l->back[i].count + 1 : 1;
        l->back[i].hash = hash;
        return;
    }
    l->back[l->next & 3].from = from;
    l->back[l->next & 3].hash = hash;
    l->back[l->next++ & 3].count = 1;
}

static void jump(nds_player_t *p, nds_track_t *t, uint32_t from, uint32_t to)
{
    t->pos = to;
    if (to <= from) went_back(p, t, from);
}

static void compute(nds_state_t *s, nds_track_t *t, unsigned op, unsigned index, int value)
{
    int16_t *x = &s->vars[index & 31];
    switch (op)
    {
    case 0xb0: *x = value; break;
    case 0xb1: *x += value; break;
    case 0xb2: *x -= value; break;
    case 0xb3: *x *= value; break;
    case 0xb4: if (value) *x /= value; break;
    case 0xb5: *x = value >= 0 ? value < 16 ? (int)((unsigned)*x << value) : 0 : *x >> (value > -16 ? -value : 15); break;
    case 0xb6:
        {
            int most = value < 0 ? -value : value, r = (int)(draw(s) * (uint32_t)(most + 1) >> 16);
            *x = value < 0 ? -r : r;
            break;
        }
    case 0xb8: t->flag = *x == value; break;
    case 0xb9: t->flag = *x >= value; break;
    case 0xba: t->flag = *x > value; break;
    case 0xbb: t->flag = *x <= value; break;
    case 0xbc: t->flag = *x < value; break;
    case 0xbd: t->flag = *x != value; break;
    }
}

static int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

enum { PLAIN, RANDOM, VARIABLE };

// The last argument of a command can come from a variable or be random.
static int argument(nds_player_t *p, nds_track_t *t, int mode, int kind)
{
    if (mode == RANDOM)
    {
        int low = (int16_t)bytes(p, t, 2), high = (int16_t)bytes(p, t, 2);
        return low + (int)((int64_t)draw(&p->s) * (high - low + 1) >> 16);
    }
    if (mode == VARIABLE) return p->s.vars[byte(p, t) & 31];
    return kind == 0 ? (int)varlen(p, t) : kind == 1 ? (int)byte(p, t) : (int16_t)bytes(p, t, 2);
}

static void command(nds_player_t *p, nds_track_t *t)
{
    nds_state_t *s = &p->s;
    uint32_t from = t->pos;
    unsigned c = byte(p, t);
    bool run = true;
    int mode = PLAIN;
    if (c == 0xa2) run = t->flag, c = byte(p, t);
    if (c == 0xa0) mode = RANDOM, c = byte(p, t);
    if (c == 0xa1) mode = VARIABLE, c = byte(p, t);
    if (c < 0x80)
    {
        unsigned velocity = byte(p, t);
        int32_t length = argument(p, t, mode, 0);
        if (!run || !t->active) return;
        int key = clamp((int)c + t->transpose, 0, 127);
        note(p, t, key, velocity & 127, length);
        t->porta_key = key;
        if (t->notewait)
        {
            t->wait = length > 0 ? length : 0;
            if (!t->wait) t->finish = true;
        }
        return;
    }
    if (c < 0x90)
    {
        int v = argument(p, t, mode, 0);
        if (!run) return;
        if (c == 0x80) t->wait = v > 0 ? v : 0;
        else if (c == 0x81) t->program = v & 0x7fff;
        return;
    }
    if (c < 0xa0)
    {
        unsigned index = c == 0x93 ? byte(p, t) : 0;
        if (c < 0x93 || c > 0x95) return;
        uint32_t to = bytes(p, t, 3);
        if (!run || !t->active) return;
        if (c == 0x93) { if (index < NDS_TRACKS && &s->track[index] != t) open_track(s, index, to); }
        else if (c == 0x94) jump(p, t, from, to);
        else if (t->depth < 3)
        {
            t->loops[t->depth] = 0;
            t->stack[t->depth++] = t->pos;
            t->pos = to;
        }
        return;
    }
    if (c >= 0xb0 && c < 0xc0)
    {
        unsigned index = byte(p, t);
        int v = argument(p, t, mode, 2);
        if (run) compute(s, t, c, index, v);
        return;
    }
    if (c >= 0xc0 && c < 0xf0)
    {
        int v = argument(p, t, mode, c < 0xe0 ? 1 : 2);
        if (!run) return;
        switch (c)
        {
        case 0xc0: t->pan = clamp((v & 255) - 64, -64, 63); t->changed = true; break;
        case 0xc1: t->volume = v & 127; t->changed = true; break;
        case 0xc2: s->volume = v & 127; for (int i = 0; i < NDS_TRACKS; i++) s->track[i].changed = true; break;
        case 0xc3: t->transpose = (int8_t)v; break;
        case 0xc4: t->bend = (int8_t)v; t->changed = true; break;
        case 0xc5: t->bend_range = v; t->changed = true; break;
        case 0xc6: t->priority = v; break;
        case 0xc7: t->notewait = v & 1; break;
        case 0xc8: t->tie = v & 1; let_go(s, t); break;
        case 0xc9: t->porta_key = clamp(v + t->transpose, 0, 127); t->porta = true; break;
        case 0xca: t->lfo.depth = v; t->changed = true; break;
        case 0xcb: t->lfo.speed = v; t->changed = true; break;
        case 0xcc: t->lfo.type = v; t->changed = true; break;
        case 0xcd: t->lfo.range = v; t->changed = true; break;
        case 0xce: t->porta = v & 1; break;
        case 0xcf: t->porta_time = v; break;
        case 0xd0: t->attack = v; break;
        case 0xd1: t->decay = v; break;
        case 0xd2: t->sustain = v; break;
        case 0xd3: t->release = v; break;
        case 0xd4:
            if (t->depth == 3) break;
            t->loops[t->depth] = v;
            t->stack[t->depth++] = t->pos;
            break;
        case 0xd5: t->expression = v & 127; t->changed = true; break;
        case 0xe0: t->lfo.delay = v; t->changed = true; break;
        case 0xe1: s->tempo = v; break;
        case 0xe3: t->sweep = v; break;
        }
        return;
    }
    if (c == 0xfe) bytes(p, t, 2);      // The tracks to come. They are always free here
    if (!run) return;
    if (c == 0xfc && t->depth)
    {
        uint8_t *left = &t->loops[t->depth - 1];
        if (*left && !--*left) t->depth--;
        else if (*left) t->pos = t->stack[t->depth - 1];
        else jump(p, t, from, t->stack[t->depth - 1]);
    }
    else if (c == 0xfd && t->depth) t->pos = t->stack[--t->depth];
    else if (c == 0xff) t->active = false;
}

static void run_track(nds_player_t *p, nds_track_t *t)
{
    nds_state_t *s = &p->s;
    for (unsigned held = t->held; held; held &= held - 1)
    {
        nds_voice_t *v = &s->voice[__builtin_ctz(held)];
        if (v->length > 0) v->length--;
        if (!v->auto_sweep && v->sweep_at < v->sweep_length) v->sweep_at++, v->retune = true;
    }
    if (t->finish)
    {
        if (t->held) return;
        t->finish = false;
    }
    if (t->wait && --t->wait) return;
    int burst = 0;
    while (t->active && !t->wait && !t->finish)
    {
        command(p, t);
        if (++burst > BURST) t->active = false;     // Never waits
        if (p->dry && t->finish)
        {
            // No voices here that could finish. Take a beat, to go on.
            p->waits = true;
            t->finish = false;
            t->wait = 48;
        }
    }
    p->work += burst;
    if (!t->active) end_track(s, t);
}

// Hands the controls of a track to its notes, and releases those that are over.
static void update_track(nds_player_t *p, nds_track_t *t)
{
    nds_state_t *s = &p->s;
    int level = 0, pitch = 0;
    if (t->changed && t->held)
    {
        level = nds_level[t->volume] + nds_level[t->expression] + nds_level[s->volume] + nds_level[p->song->volume & 127];
        if (level < -32768) level = -32768;
        pitch = t->bend * (t->bend_range << 6) >> 7;
    }
    for (unsigned held = t->held; held; held &= held - 1)
    {
        nds_voice_t *v = &s->voice[__builtin_ctz(held)];
        if (v->state == NDS_RELEASE) continue;
        if (t->changed)
        {
            v->retune |= v->user_pitch != pitch;
            v->user_level = level;
            v->user_pitch = pitch;
            v->user_pan = t->pan;
            v->lfo = t->lfo;
        }
        if (!v->length) release(v);
    }
    if (t->held) t->changed = false;
}

void nds_update(nds_player_t *p)
{
    nds_state_t *s = &p->s;
    for (; s->clock >= 240; s->clock -= 240)
        for (int i = 0; i < NDS_TRACKS; i++)
            if (s->track[i].active) run_track(p, &s->track[i]);
    s->clock += s->tempo;
    s->tick++;
    if (p->dry) return;
    for (int i = 0; i < NDS_TRACKS; i++)
        if (s->track[i].held) update_track(p, &s->track[i]);
    for (int i = 0; i < NDS_VOICES; i++)
        if (s->voice[i].active) update_voice(s, &s->voice[i]);
}

void nds_skip(nds_player_t *p, int frames)
{
    for (int i = 0; i < NDS_VOICES; i++)
        if (p->s.voice[i].active) nds_voice_move(&p->s.voice[i], frames);
}

bool nds_playing(const nds_player_t *p)
{
    for (int i = 0; i < NDS_TRACKS; i++) if (p->s.track[i].active) return true;
    return false;
}

bool nds_sounding(const nds_player_t *p)
{
    for (int i = 0; i < NDS_VOICES; i++) if (p->s.voice[i].active) return true;
    return false;
}

bool nds_looped(const nds_player_t *p, unsigned times)
{
    for (int i = 0; i < NDS_TRACKS; i++)
    {
        if (!p->s.track[i].active) continue;
        uint32_t most = 0;
        for (int k = 0; k < 4; k++) if (p->loops[i].back[k].count > most) most = p->loops[i].back[k].count;
        if (most < times) return false;
    }
    return true;
}
