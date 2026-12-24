// The sound chip of the Super Nintendo, after Spc_Dsp of Game_Music_Emu 0.6.6.
// Copyright (C) 2007 Shay Green, LGPL 2.1 or later (LICENSE).
#include <string.h>
#include "spc_dsp.h"

enum { RELEASE, ATTACK, DECAY, SUSTAIN };
enum { VOLL, VOLR, PITCHL, PITCHH, SRCN, ADSR0, ADSR1, GAIN, ENVX, OUTX };
enum { MVOLL = 0x0c, MVOLR = 0x1c, EVOLL = 0x2c, EVOLR = 0x3c, KOFF = 0x5c, FLG = 0x6c, ENDX = 0x7c, EFB = 0x0d,
       PMON = 0x2d, NON = 0x3d, EON = 0x4d, DIR = 0x5d, ESA = 0x6d, EDL = 0x7d, FIR = 0x0f };

// The table of the chip, [2i] and [2i + 1] are 256 apart there.
extern const int16_t spc_gauss[512];
const int16_t spc_gauss[512] __attribute__((aligned(32))) = {
    370, 1305, 366, 1305, 362, 1304, 358, 1304, 354, 1304, 351, 1304, 347, 1304, 343, 1303, 339, 1303, 336, 1303, 332,
    1302, 328, 1302, 325, 1301, 321, 1300, 318, 1300, 314, 1299, 311, 1298, 307, 1297, 304, 1297, 300, 1296, 297,
    1295, 293, 1294, 290, 1293, 286, 1292, 283, 1291, 280, 1290, 276, 1288, 273, 1287, 270, 1286, 267, 1284, 263,
    1283, 260, 1282, 257, 1280, 254, 1279, 251, 1277, 248, 1275, 245, 1274, 242, 1272, 239, 1270, 236, 1269, 233,
    1267, 230, 1265, 227, 1263, 224, 1261, 221, 1259, 218, 1257, 215, 1255, 212, 1253, 210, 1251, 207, 1248, 204,
    1246, 201, 1244, 199, 1241, 196, 1239, 193, 1237, 191, 1234, 188, 1232, 186, 1229, 183, 1227, 180, 1224, 178,
    1221, 175, 1219, 173, 1216, 171, 1213, 168, 1210, 166, 1207, 163, 1205, 161, 1202, 159, 1199, 156, 1196, 154,
    1193, 152, 1190, 150, 1186, 147, 1183, 145, 1180, 143, 1177, 141, 1174, 139, 1170, 137, 1167, 134, 1164, 132,
    1160, 130, 1157, 128, 1153, 126, 1150, 124, 1146, 122, 1143, 120, 1139, 118, 1136, 117, 1132, 115, 1128, 113,
    1125, 111, 1121, 109, 1117, 107, 1113, 106, 1109, 104, 1106, 102, 1102, 100, 1098, 99, 1094, 97, 1090, 95, 1086,
    94, 1082, 92, 1078, 90, 1074, 89, 1070, 87, 1066, 86, 1061, 84, 1057, 83, 1053, 81, 1049, 80, 1045, 78, 1040, 77,
    1036, 76, 1032, 74, 1027, 73, 1023, 71, 1019, 70, 1014, 69, 1010, 67, 1005, 66, 1001, 65, 997, 64, 992, 62, 988,
    61, 983, 60, 978, 59, 974, 58, 969, 56, 965, 55, 960, 54, 955, 53, 951, 52, 946, 51, 941, 50, 937, 49, 932, 48,
    927, 47, 923, 46, 918, 45, 913, 44, 908, 43, 904, 42, 899, 41, 894, 40, 889, 39, 884, 38, 880, 37, 875, 36, 870,
    36, 865, 35, 860, 34, 855, 33, 851, 32, 846, 32, 841, 31, 836, 30, 831, 29, 826, 29, 821, 28, 816, 27, 811, 27,
    806, 26, 802, 25, 797, 24, 792, 24, 787, 23, 782, 23, 777, 22, 772, 21, 767, 21, 762, 20, 757, 20, 752, 19, 747,
    19, 742, 18, 737, 17, 732, 17, 728, 16, 723, 16, 718, 15, 713, 15, 708, 15, 703, 14, 698, 14, 693, 13, 688, 13,
    683, 12, 678, 12, 674, 11, 669, 11, 664, 11, 659, 10, 654, 10, 649, 10, 644, 9, 640, 9, 635, 9, 630, 8, 625, 8,
    620, 8, 615, 7, 611, 7, 606, 7, 601, 6, 596, 6, 592, 6, 587, 6, 582, 5, 577, 5, 573, 5, 568, 5, 563, 4, 559, 4,
    554, 4, 550, 4, 545, 4, 540, 3, 536, 3, 531, 3, 527, 3, 522, 3, 517, 2, 513, 2, 508, 2, 504, 2, 499, 2, 495, 2,
    491, 2, 486, 1, 482, 1, 477, 1, 473, 1, 469, 1, 464, 1, 460, 1, 456, 1, 451, 1, 447, 1, 443, 1, 439, 0, 434, 0,
    430, 0, 426, 0, 422, 0, 418, 0, 414, 0, 410, 0, 405, 0, 401, 0, 397, 0, 393, 0, 389, 0, 385, 0, 381, 0, 378, 0,
    374
};

// A block in the making. Voices with echo go to wet, the others to dry.
typedef struct {
    int32_t dry[SPC_BLOCK][2], wet[SPC_BLOCK][2];   // wet right behind dry
    int16_t noise[SPC_BLOCK], last[SPC_BLOCK];  // last: the voice before, for pitch modulation
    int n, poll;                                // poll: first sample that looks at key on and off
    bool sound;
} block_t;

// Many samples of a voice. spc_mix.s knows the places.
typedef struct {
    int32_t (*to)[2];
    uint32_t volume;                            // Left in the low half
    const uint32_t *envelope;                   // Level | (samples - 1) << 16, or one of these:
} run_t;
#define FALL 0x80000000u                        // 8 less from sample to sample
#define STOP 0xc0000000u

static inline int clamp16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

// --- Envelopes ----------------------------------------------------------------------------

// Rates come in three families, each with half the period of the one before:
// 2048 samples and less, 1536, 1280.
static const int16_t slowest[3] = {2048, 1536, 1280};

static inline unsigned period(unsigned rate)
{
    return rate == 31 ? 1 : slowest[(rate + 2) % 3] >> (rate - 1) / 3;
}

// Samples from sample i until something with this rate happens, 0 is now.
static uint32_t next_event(const spc_dsp_t *s, int i, unsigned rate)
{
    static const uint8_t family[32] = {0, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 0, 0};
    static const uint8_t half[32] = {0, 11, 9, 8, 10, 8, 7, 9, 7, 6, 8, 6, 5, 7, 5, 4, 6, 4, 3, 5, 3, 2, 4, 2, 1, 3, 1, 0, 2, 0, 1, 0};
    if (!rate) return ~0u;
    int which = family[rate], x = s->count[which] - i;
    while (x < 0) x += slowest[which];
    unsigned k = half[rate], high = x >> k, low = x & ((1 << k) - 1);
    if (!which) return low;
    // The rest of a division by 3 or 5
    high -= which == 1 ? 3 * (high * 21846 >> 16) : 5 * (high * 13108 >> 16);
    return high << k | low;
}

// One step of the envelope: the new level and mode, to be used when the rate says so.
static int env_step(spc_voice_t *v, const uint8_t *r, unsigned *rate, int *mode)
{
    int env = v->env, data = r[ADSR1];
    *mode = v->mode;
    if (r[ADSR0] & 128)
    {
        if (v->mode == ATTACK)
        {
            *rate = (r[ADSR0] & 15) * 2 + 1;
            env += *rate < 31 ? 0x20 : 0x400;
        }
        else
        {
            env--;
            env -= env >> 8;
            *rate = v->mode == DECAY ? (r[ADSR0] >> 3 & 14) + 16 : data & 31;
            if (v->mode == SUSTAIN) return v->hidden = env;
        }
    }
    else
    {
        data = r[GAIN];
        *rate = data & 31;
        switch (data >> 5)
        {
        case 4: env -= 0x20; break;
        case 5: env--, env -= env >> 8; break;
        case 6: env += 0x20; break;
        case 7: env += (unsigned)(int)v->hidden >= 0x600 ? 8 : 0x20; break;
        default: env = data * 16, *rate = 31; break;
        }
    }
    if (env >> 8 == data >> 5 && v->mode == DECAY) *mode = SUSTAIN;
    v->hidden = env;
    if ((unsigned)env > 0x7ff)
    {
        env = env < 0 ? 0 : 0x7ff;
        if (*mode == ATTACK) *mode = DECAY;
    }
    return env;
}

// --- Samples ----------------------------------------------------------------------------------

static inline unsigned pointer(const spc_dsp_t *s, const uint8_t *ram, const uint8_t *r, int which)
{
    const uint8_t *p = ram + ((s->reg[DIR] * 256 + r[SRCN] * 4) & 0xffff) + which * 2;
    return p[0] | p[1] << 8;
}

#ifdef __arm__
void spc_decode(int32_t *to, const uint8_t *p, unsigned header, int groups);
int spc_mix(const int32_t *in, uint32_t pos, uint32_t pitch, const run_t *q);
#else
// Groups of four samples from two bytes each. The older samples lie before to.
static void spc_decode(int32_t *to, const uint8_t *p, unsigned header, int groups)
{
    unsigned scale = header >> 4;
    for (; groups; groups--, p += 2)
    {
        unsigned nibbles = p[0] << 8 | p[1];
        for (int i = 0; i < 4; i++, to++, nibbles <<= 4)
        {
            int x = (int16_t)nibbles >> 12, p1 = to[-1], p2 = to[-2] >> 1;
            x = scale > 12 ? (x >> 3) * 2048 : x * (1 << scale) >> 1;
            switch (header >> 2 & 3)
            {
            case 1: x += (p1 >> 1) + (-p1 >> 5); break;
            case 2: x += p1 - p2 + (p2 >> 4) + (p1 * -3 >> 6); break;
            case 3: x += p1 - p2 + (p1 * -13 >> 7) + (p2 * 3 >> 4); break;
            }
            *to = (int16_t)(clamp16(x) * 2);
        }
    }
}

// Plays the samples of the envelope and returns the last one.
static int spc_mix(const int32_t *in, uint32_t pos, uint32_t pitch, const run_t *q)
{
    int x = 0, i = 0;
    for (const uint32_t *e = q->envelope; *e != STOP; e++)
    {
        int env = *e & 0xffff;
        for (int left = (*e >> 16 & 31) + 1; left; left--, i++, pos += pitch)
        {
            unsigned offset = pos >> 3 & 0x1fe;
            const int16_t *f = spc_gauss + offset, *g = spc_gauss + 510 - offset;
            const int32_t *p = in + (pos >> 12);
            x = (f[0] * p[0] + f[1] * p[1] + g[1] * p[2] + g[0] * p[3]) >> 11;
            x = x * env >> 11;
            q->to[i][0] += x * (int16_t)q->volume;
            q->to[i][1] += x * ((int32_t)q->volume >> 16);
            if (*e & FALL) env -= 8;
        }
    }
    return x;
}
#endif

// Goes to the next BRR block.
static void next_block(spc_dsp_t *s, spc_voice_t *v, const uint8_t *ram, int c, unsigned header)
{
    v->at = 1;
    if (!(header & 1)) { v->addr += 9; return; }
    v->addr = pointer(s, ram, s->reg + c * 16, 1);
    if (!v->delay) s->reg[ENDX] |= 1 << c;
}

// Decodes groups of the block and maybe goes to the next one.
static void groups(spc_dsp_t *s, const uint8_t *ram, int c, int32_t *to, int n)
{
    spc_voice_t *v = s->voice + c;
    unsigned header = ram[v->addr];
    const uint8_t *p = ram + v->addr + v->at;
    uint8_t copy[9];
    if (v->addr > 0xfff7)
    {
        // Around the end of the memory.
        for (int i = 0; i < 9; i++) copy[i] = ram[(v->addr + i) & 0xffff];
        p = copy + v->at;
    }
    if (to) spc_decode(to, p, header, n);
    v->at += n * 2;
    if (v->at == 9) next_block(s, v, ram, c, header);
}

// Runs the envelope for count samples from sample i on and lists its levels, if
// there is a list. In release the level must not get to 0. Returns the level of
// the last sample.
static int envelope(const spc_dsp_t *s, spc_voice_t *v, const uint8_t *r, int i, int count, uint32_t *list)
{
    int env = v->env, last = env;
    if (v->mode == RELEASE)
    {
        if (list) list[0] = env | (count - 1) << 16 | FALL, list[1] = STOP;
        v->env = env - count * 8;
        return v->env + 8;
    }
    while (count)
    {
        unsigned rate;
        int mode, hidden = v->hidden, next = env_step(v, r, &rate, &mode), n = count;
        uint32_t still = next_event(s, i, rate);
        last = env;
        if (mode == SUSTAIN && v->mode == SUSTAIN && r[ADSR0] & 128)
        {
            // Mostly this: the same step again and again.
            unsigned gap = rate ? period(rate) : 0;
            for (; still < (uint32_t)count; still = gap - 1)
            {
                if (list) *list++ = env | still << 16;
                count -= still + 1;
                last = env;
                env--;
                env -= env >> 8;
            }
            v->hidden = env;
            if (!count) break;
            last = env;
            if (list) *list++ = env | (count - 1) << 16;
            v->hidden = env - 1 - ((env - 1) >> 8);
            break;
        }
        // One sample if the mode changes, or if a bent line may change its mind at the bend.
        if (mode != v->mode || ((hidden ^ v->hidden) & 0x600 && r[GAIN] >= 0xe0)) n = 1;
        else if (still < (uint32_t)n && next != env) n = still + 1;
        if (list) *list++ = env | (n - 1) << 16;
        if (still < (uint32_t)n) env = next;
        v->env = env;
        v->mode = mode;
        count -= n;
        i += n;
    }
    v->env = env;
    if (list) *list = STOP;
    return last;
}

static inline void copy_past(int32_t *to, const int32_t *from)
{
    for (int i = 0; i < SPC_PAST; i++) to[i] = from[i];
}

// Up to count samples from sample i on, to a block that ends the voice. Returns how many.
static int stretch(spc_dsp_t *s, const uint8_t *ram, int c, int i, int count, int32_t (*to)[2], bool sound)
{
    spc_voice_t *v = s->voice + c;
    uint8_t *r = s->reg + c * 16;
    int32_t in[SPC_PAST + SPC_BLOCK * 4];
    uint32_t list[SPC_BLOCK + 1], pitch = (r[PITCHL] | r[PITCHH] << 8) & 0x3fff, pos = v->pos;
    int all = (pos + (count - 1) * pitch) >> 14, done = 0;
    if (sound) copy_past(in, v->buf);
    while (done < all)
    {
        if (!sound && v->at == 1 && all - done >= 4 && !(ram[v->addr] & 1)) v->addr += 9, done += 4;
        else
        {
            int n = (9 - v->at) >> 1;
            if (n > all - done) n = all - done;
            groups(s, ram, c, sound ? in + SPC_PAST + done * 4 : NULL, n);
            done += n;
        }
        if (v->at > 1 || (ram[v->addr] & 3) != 1) continue;
        // The voice ends behind the sample that took the last group.
        uint32_t need = done << 14;
        count = need > pos ? (need - pos + pitch - 1) / pitch + 1 : 1;
        break;
    }
    v->pos = pos + count * pitch - (done << 14);
    r[ENVX] = envelope(s, v, r, i, count, sound ? list : NULL) >> 4;
    if (!sound) return count;
    copy_past(v->buf, in + done * 4);
    // A level of 0 for all samples
    if (list[1] == STOP && !(list[0] & 0xffff)) { r[OUTX] = 0; return count; }
    run_t q = {to + i, (uint16_t)(int8_t)r[VOLL] | (uint32_t)(int8_t)r[VOLR] << 16, list};
    r[OUTX] = spc_mix(in, pos, pitch, &q) >> 8;
    return count;
}

// One sample with everything that can happen.
static void one(spc_dsp_t *s, block_t *b, const uint8_t *ram, int c, int i, int32_t (*to)[2])
{
    spc_voice_t *v = s->voice + c;
    uint8_t *r = s->reg + c * 16, bit = 1 << c;
    unsigned header = ram[v->addr];
    int pitch = (r[PITCHL] | r[PITCHH] << 8) & 0x3fff, output = 0;
    // Noise and what modulates the next voice, like the chip to the last bit.
    bool fine = (s->reg[PMON] >> 1 | s->reg[NON]) & bit;
    if (s->reg[PMON] & bit && c && b->sound) pitch += ((b->last[i] >> 5) * pitch) >> 10;
    if (v->delay)
    {
        if (--v->delay == 4)
        {
            v->addr = pointer(s, ram, r, 0);
            v->at = 1;
            header = 0;
        }
        v->env = v->hidden = 0;
        // The first samples are decoded before the note starts.
        v->pos = v->delay & 3 ? 0x4000 : 0;
        pitch = 0;
    }
    int env = v->env;
    r[ENVX] = env >> 4;
    if (env && b->sound)
    {
        if (s->reg[NON] & bit) output = b->noise[i];
        else
        {
            unsigned offset = v->pos >> 3 & 0x1fe;
            const int16_t *f = spc_gauss + offset, *g = spc_gauss + 510 - offset;
            const int32_t *in = v->buf + (v->pos >> 12);
            if (fine)
            {
                output = (f[0] * in[0] >> 11) + (f[1] * in[1] >> 11) + (g[1] * in[2] >> 11);
                output = clamp16((int16_t)output + (g[0] * in[3] >> 11)) & ~1;
            }
            else output = (f[0] * in[0] + f[1] * in[1] + g[1] * in[2] + g[0] * in[3]) >> 11;
        }
        output = output * env >> 11 & (fine ? ~1 : ~0);
        to[i][0] += output * (int8_t)r[VOLL];
        to[i][1] += output * (int8_t)r[VOLR];
    }
    if (b->sound) b->last[i] = output;
    r[OUTX] = output >> 8;
    if (s->reg[FLG] & 128 || (header & 3) == 1) v->mode = RELEASE, env = 0;
    if (i >= b->poll && !((i - b->poll) & 1))
    {
        if (s->koff & bit) v->mode = RELEASE;
        if (i == b->poll && s->kon & bit)
        {
            v->delay = 5;
            v->mode = ATTACK;
            s->reg[ENDX] &= ~bit;
        }
    }
    if (!v->delay)
    {
        if (v->mode == RELEASE)
        {
            v->env = env > 8 ? env - 8 : 0;
            if (!v->env) return;
        }
        else
        {
            unsigned rate;
            int mode, next = env_step(v, r, &rate, &mode);
            v->mode = mode;
            if (!next_event(s, i, rate)) v->env = next;
        }
    }
    unsigned pos = v->pos;
    v->pos = (pos & 0x3fff) + pitch;
    if (v->pos > 0x7fff) v->pos = 0x7fff;
    if (pos < 0x4000) return;
    // The header does not count when a note starts, but there is no group to decode then.
    memmove(v->buf, v->buf + 4, sizeof(v->buf) - 4 * sizeof(v->buf[0]));
    groups(s, ram, c, b->sound ? v->buf + SPC_PAST - 4 : NULL, 1);
}

static void voice(spc_dsp_t *s, block_t *b, const uint8_t *ram, int c)
{
    spc_voice_t *v = s->voice + c;
    uint8_t *r = s->reg + c * 16, bit = 1 << c;
    int32_t (*to)[2] = s->reg[EON] & bit ? b->wet : b->dry;
    // Pitch modulation takes the exact output of the voice before.
    bool modulates = s->reg[PMON] >> 1 & bit;
    bool fine = (b->sound && (modulates || (s->reg[PMON] | s->reg[NON]) & bit)) || s->reg[FLG] & 128;
    bool idle = v->mode == RELEASE && !v->delay;
    int event = s->kon & bit || (s->koff & bit && !idle) ? b->poll : b->n;
    for (int i = 0; i < b->n;)
    {
        int end = i < event ? event : b->n;
        if (!v->env && v->mode == RELEASE && !v->delay && i != event)
        {
            // Silence until a new note.
            if (modulates && b->sound) memset(b->last + i, 0, (end - i) * sizeof(b->last[0]));
            r[ENVX] = r[OUTX] = 0;
            i = end;
            continue;
        }
        if (fine || v->delay || i == event || (ram[v->addr] & 3) == 1 || (v->mode == RELEASE && v->env <= 8))
        {
            one(s, b, ram, c, i++, to);
            continue;
        }
        int count = end - i;
        if (v->mode == RELEASE && count > (v->env - 1) >> 3) count = (v->env - 1) >> 3;
        i += stretch(s, ram, c, i, count, to, b->sound);
    }
}

// --- Echo and output ------------------------------------------------------------------------------

// Samples whose place in the echo memory is in one piece. spc_mix.s knows the places.
typedef struct {
    int32_t fir[4];                             // Two factors each, the first in the low half
    int32_t efb, main[2], echo[2];
    int16_t (*out)[2];
    const int32_t (*end)[2];                    // Of dry
} echo_t;

#ifdef __arm__
void spc_echo(const echo_t *e, uint32_t *hist, uint32_t *ram, const int32_t (*dry)[2], bool write);
#else
static void spc_echo(const echo_t *e, uint32_t *hist, uint32_t *ram, const int32_t (*dry)[2], bool write)
{
    int16_t (*out)[2] = e->out;
    for (; dry < e->end; dry++, out++, ram++)
    {
        const int32_t *wet = dry[SPC_BLOCK];
        hist[7] = *ram;
        // Unsigned, because the largest settings overflow.
        uint32_t l = 0, r = 0;
        for (int k = 0; k < 8; k++)
        {
            int f = (int16_t)(e->fir[k >> 1] >> (k & 1) * 16);
            l += (int16_t)hist[k] * f;
            r += (int16_t)(hist[k] >> 16) * f;
        }
        hist++;
        if (write)
        {
            int x = clamp16((wet[0] >> 7) + ((int32_t)(l * e->efb) >> 14)), y = clamp16((wet[1] >> 7) + ((int32_t)(r * e->efb) >> 14));
            *ram = (uint16_t)x | (uint32_t)y << 16;
        }
        (*out)[0] = clamp16((int32_t)((uint32_t)(dry[0][0] + wet[0]) * e->main[0] + l * e->echo[0]) >> 14);
        (*out)[1] = clamp16((int32_t)((uint32_t)(dry[0][1] + wet[1]) * e->main[1] + r * e->echo[1]) >> 14);
    }
}
#endif

static void finish(spc_dsp_t *s, uint8_t *ram, const block_t *b, int16_t (*out)[2])
{
    const uint8_t *g = s->reg;
    uint32_t hist[8 + SPC_BLOCK];
    echo_t e = {.efb = (int8_t)g[EFB], .main = {(int8_t)g[MVOLL], (int8_t)g[MVOLR]}, .echo = {(int8_t)g[EVOLL], (int8_t)g[EVOLR]}};
    for (int i = 0; i < 4; i++) e.fir[i] = (uint16_t)(int8_t)g[FIR + i * 32] | (uint32_t)(int8_t)g[FIR + 16 + i * 32] << 16;
    bool write = !(g[FLG] & 32), silent = !(e.echo[0] | e.echo[1]) && !write;
    memcpy(hist, s->hist + 1, sizeof(s->hist) - 4);
    for (int at = 0, n; at < b->n; at += n)
    {
        unsigned from = (g[ESA] * 256 + s->echo_at) & 0xffff;
        n = 1;
        if (!s->echo_at) s->echo_end = (g[EDL] & 15) * 0x800;
        if (s->echo_at < s->echo_end) n = (s->echo_end - s->echo_at) >> 2;
        if (n > b->n - at) n = b->n - at;
        if (n > (int)(0x10000 - from) >> 2) n = (0x10000 - from) >> 2;
        s->echo_at += n * 4;
        if (s->echo_at >= s->echo_end) s->echo_at = 0;
        uint32_t *p = (uint32_t *)(void *)(ram + from);
        if (silent) { memcpy(hist + 7 + at, p, n * 4); continue; }
        e.out = out + at;
        e.end = b->dry + at + n;
        spc_echo(&e, hist + at, p, b->dry + at, write);
    }
    for (int i = 0; i < 8; i++) s->hist[i] = hist[b->n - 1 + i];
    if (silent) for (int i = 0; i < b->n; i++)
    {
        out[i][0] = clamp16((int32_t)((uint32_t)(b->dry[i][0] + b->wet[i][0]) * e.main[0]) >> 14);
        out[i][1] = clamp16((int32_t)((uint32_t)(b->dry[i][1] + b->wet[i][1]) * e.main[1]) >> 14);
    }
    if (g[FLG] & 64) memset(out, 0, b->n * sizeof(out[0]));
}

static void echo_pass(spc_dsp_t *s, uint32_t n)
{
    for (n *= 4; n;)
    {
        if (!s->echo_at) s->echo_end = (s->reg[EDL] & 15) * 0x800;
        if (!s->echo_end) return;
        uint32_t step = s->echo_at < s->echo_end ? s->echo_end - s->echo_at : 4;
        if (step > n) step = n;
        s->echo_at += step;
        n -= step;
        if (s->echo_at >= s->echo_end) s->echo_at = 0;
    }
}

void spc_dsp_init(spc_dsp_t *s, const uint8_t reg[128])
{
    memset(s, 0, sizeof(*s));
    memcpy(s->reg, reg, sizeof(s->reg));
    for (int c = 0; c < 8; c++) s->voice[c].at = 1;
    s->new_kon = reg[0x4c];
    s->noise = 0x4000;
    s->odd = 1;
    s->count[0] = 2032;
    s->count[2] = 8;
}

void spc_dsp_run(spc_dsp_t *s, uint8_t *ram, int16_t (*out)[2], int n)
{
    block_t b;
    b.n = n;
    b.sound = out;
    if (b.sound) memset(b.dry, 0, n * sizeof(b.dry[0])), memset(b.wet, 0, n * sizeof(b.wet[0]));
    // Key on and off count at every other sample.
    b.poll = s->odd;
    if (b.poll < n)
    {
        s->new_kon &= ~s->kon;
        s->kon = s->new_kon;
        s->koff = s->reg[KOFF];
    }
    else b.poll = n;
    for (int i = 0; i < 3; i++) if (--s->count[i] < 0) s->count[i] += slowest[i];
    uint32_t event = next_event(s, 0, s->reg[FLG] & 31), noise = s->noise;
    bool hiss = s->reg[NON] && out;
    for (int i = hiss ? 0 : event; i >= 0 && i < n;)
    {
        if ((uint32_t)i == event) noise = ((noise << 13 ^ noise << 14) & 0x4000) ^ noise >> 1, event += period(s->reg[FLG] & 31);
        if (hiss) b.noise[i++] = noise * 2;
        else i = event;
    }
    s->noise = noise;
    for (int c = 0; c < 8; c++) voice(s, &b, ram, c);
    if (out) finish(s, ram, &b, out);
    else echo_pass(s, n);
    for (int i = 0; i < 3; i++) for (s->count[i] -= n - 1; s->count[i] < 0;) s->count[i] += slowest[i];
    s->odd = (s->odd + n) & 1;
    if (b.poll + 2 < n) s->new_kon = s->kon = 0;
}
