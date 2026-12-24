// Parametric stereo of ISO/IEC 14496-3, 8.6.4: the complete tool with 20 or 34 bands
// and phase parameters, 32-bit fixed point.
#include <stdlib.h>
#include <string.h>
#include "ps.h"
#include "ps_tables.h"
#include "../common/trig.h"

enum { MAX_PARTS = 32, MAX_BANDS = 34, ENVELOPES = 5, WHOLE = 23 };         // All-pass filters up to band 23
enum { LATE = 35, LONG = 14, REACH = 6 };                                  // 14 slots of delay up to band 35, then 1

// Factors of the filters for one part or band, Q31
typedef struct { int32_t turn[2], link[3][2], decay[3]; } pass_t;
typedef struct { int32_t h[4], i[4]; } mix_t;                   // Q30. To left and right from sum, then from side

struct ps {
    bool ready, level_on, coherence_on, phase_on, extra, fine, other;       // other: the second way to mix
    uint8_t level_kind, coherence_kind;                         // 10, 20 or 34 values
    uint8_t envelopes;                                          // Row 0: the end of the frame before
    int8_t border[ENVELOPES + 1];
    int8_t level[ENVELOPES + 1][MAX_BANDS], coherence[ENVELOPES + 1][MAX_BANDS];
    int8_t ipd[ENVELOPES + 1][17], opd[ENVELOPES + 1][17];
    bool large, set, fresh;                                     // 34 bands. Tables are made. No frame yet.
    unsigned bands, parts, split;                               // split: whole bands from here
    unsigned envelope;
    uint8_t ipd_past[17], opd_past[17];
    mix_t now[MAX_BANDS], step[MAX_BANDS], next[MAX_BANDS];
    uint64_t peak[MAX_BANDS], mean[MAX_BANDS], drop[MAX_BANDS];
    unsigned at2, at3, at4, at5, at14;
    int32_t split_factor[24][6][2];
    pass_t pass[MAX_PARTS + WHOLE];
    cpx_t past[REACH][5];
    cpx_t delay2[2][MAX_PARTS + WHOLE], delay3[3][MAX_PARTS + WHOLE], delay4[4][MAX_PARTS + WHOLE], delay5[5][MAX_PARTS + WHOLE];
    cpx_t delay14[LONG][LATE - WHOLE], delay1[64 - LATE];
};

ps_t *ps_open(void)
{
    ps_t *p = calloc(1, sizeof(*p));
    if (p) ps_restart(p);
    return p;
}

static void clear(ps_t *p)
{
    memset(p->ipd_past, 0, sizeof(p->ipd_past));
    memset(p->opd_past, 0, sizeof(p->opd_past));
    size_t from = __builtin_offsetof(ps_t, peak), filters = __builtin_offsetof(ps_t, split_factor);
    memset((char *)p + from, 0, filters - from);
    memset(p->delay2, 0, sizeof(*p) - __builtin_offsetof(ps_t, delay2));
}

void ps_restart(ps_t *p)
{
    clear(p);
    memset(p->past, 0, sizeof(p->past));
    memset(p->level, 0, sizeof(p->level));
    memset(p->coherence, 0, sizeof(p->coherence));
    memset(p->ipd, 0, sizeof(p->ipd));
    memset(p->opd, 0, sizeof(p->opd));
    p->ready = p->level_on = p->coherence_on = p->phase_on = p->extra = p->set = p->large = false;
    p->envelopes = 0;
    p->border[0] = -1;
}

// --- Bit stream ------------------------------------------------------------------

static int symbol(bits_t *b, unsigned tree)
{
    unsigned at = tree;
    for (;;)
    {
        unsigned e = ps_tree[at][bits_get(b, 1)];
        if (e < 128) return (int)e - 64;
        at += e - 128;
        if (b->at >= b->end) return 0;
    }
}

static bool read_values(bits_t *b, int8_t *now, const int8_t *old, unsigned n, unsigned freq, unsigned time, int least, int most)
{
    bool differ = bits_get(b, 1);
    for (unsigned i = 0, v = 0; i < n; i++)
    {
        v = (differ ? (unsigned)old[i] : v) + symbol(b, differ ? time : freq);
        if (!least) v &= most;                      // Phases go round.
        else if ((int)v < least || (int)v > most) return false;
        now[i] = v;
    }
    return true;
}

bool ps_read(ps_t *p, bits_t *b)
{
    static const uint8_t counts[4] = {0, 1, 2, 4}, sizes[3] = {10, 20, 34};
    if (bits_get(b, 1))
    {
        if ((p->level_on = bits_get(b, 1)))
        {
            unsigned mode = bits_get(b, 3);
            if (mode > 5) return p->ready = false;
            p->fine = mode > 2;
            p->level_kind = sizes[mode % 3];
        }
        if ((p->coherence_on = bits_get(b, 1)))
        {
            unsigned mode = bits_get(b, 3);
            if (mode > 5) return p->ready = false;
            p->other = mode > 2;
            p->coherence_kind = sizes[mode % 3];
        }
        p->extra = bits_get(b, 1);
        p->ready = true;
    }
    if (!p->ready) return true;                     // Waits for its header
    bool own = bits_get(b, 1);
    unsigned n = own ? bits_get(b, 2) + 1 : counts[bits_get(b, 2)];
    p->envelopes = n;
    for (unsigned e = 1; e <= n; e++)
    {
        p->border[e] = own ? (int)bits_get(b, 5) : 0;       // 0: even parts, set when the length is known
        if (own && e > 1 && p->border[e] <= p->border[e - 1]) return p->ready = false;
    }
    if (!own) p->border[1] = -1;
    bool good = true;
    for (unsigned e = 1; e <= n; e++)
        if (!p->level_on) memset(p->level[e], 0, MAX_BANDS);
        else good = good && read_values(b, p->level[e], p->level[e - 1], p->level_kind, p->fine ? FINE_FREQ : IID_FREQ,
                                        p->fine ? FINE_TIME : IID_TIME, p->fine ? -15 : -7, p->fine ? 15 : 7);
    for (unsigned e = 1; e <= n; e++)
        if (!p->coherence_on) memset(p->coherence[e], 0, MAX_BANDS);
        else if (good)
        {
            bool differ = bits_get(b, 1);
            for (unsigned i = 0, v = 0; i < p->coherence_kind; i++)
            {
                v = (differ ? (unsigned)p->coherence[e - 1][i] : v) + symbol(b, differ ? ICC_TIME : ICC_FREQ);
                if (v > 7) { good = false; break; }
                p->coherence[e][i] = v;
            }
        }
    p->phase_on = false;
    if (good && p->extra)
    {
        unsigned bytes = bits_get(b, 4);
        if (bytes == 15) bytes += bits_get(b, 8);
        unsigned end = b->at + 8 * bytes;
        if (bytes && !bits_get(b, 2) && bits_get(b, 1))
        {
            unsigned count = p->level_kind == 10 ? 5 : p->level_kind == 34 ? 17 : 11;
            p->phase_on = p->level_on;
            for (unsigned e = 1; e <= n && p->phase_on; e++)
            {
                read_values(b, p->ipd[e], p->ipd[e - 1], count, IPD_FREQ, IPD_TIME, 0, 7);
                read_values(b, p->opd[e], p->opd[e - 1], count, OPD_FREQ, OPD_TIME, 0, 7);
            }
        }
        b->at = end;
    }
    if (!p->phase_on) memset(p->ipd, 0, sizeof(p->ipd)), memset(p->opd, 0, sizeof(p->opd));
    if (!good || b->at > b->end)
    {
        ps_restart(p);
        return false;
    }
    return true;
}

// --- Tables ------------------------------------------------------------------------

static void make_split(int32_t (*to)[6][2], const int32_t *filter, unsigned n)
{
    for (unsigned q = 0; q < n / 2; q++)
        for (unsigned j = 1; j <= 6; j++)
        {
            int32_t sine, cosine;
            sincos31((uint32_t)(((uint64_t)(2 * q + 1) * j << 31) / n), &sine, &cosine);
            to[q][j - 1][0] = mul31(filter[j], cosine);
            to[q][j - 1][1] = mul31(filter[j], sine);
        }
}

static void make_pass(pass_t *f, int centre, int unit, int over)
{
    // exp(-i pi x centre / unit) for the fractional delays
    static const uint32_t part[4] = {1675037245, 1846835937, 3221225472u, 1490353518};      // 0.39, 0.43, 0.75, 0.347 of 2^32
    static const int32_t gain[3] = {0x53625ae4, 0x4848aef5, 0x3ea94d15};
    for (unsigned i = 0; i < 4; i++)
    {
        int32_t sine, cosine, *to = i ? f->link[i - 1] : f->turn;
        sincos31((uint32_t)-(int64_t)((int64_t)part[i] * centre / (2 * unit)), &sine, &cosine);
        to[0] = cosine;
        to[1] = sine;
    }
    int slope = over <= 0 ? 20 : over >= 20 ? 0 : 20 - over;                // 1 - 0.05 * over
    for (unsigned i = 0; i < 3; i++) f->decay[i] = (int64_t)gain[i] * slope / 20;
}

static void set_kind(ps_t *p, bool large)
{
    if (p->set && p->large == large) return;
    if (p->set) clear(p);
    p->large = large;
    p->set = p->fresh = true;
    p->bands = large ? 34 : 20;
    p->parts = large ? 32 : 10;
    p->split = large ? 5 : 3;
    if (large)
    {
        make_split(p->split_factor, ps_filter[2], 12);
        make_split(p->split_factor + 6, ps_filter[3], 8);
        make_split(p->split_factor + 10, ps_filter[4], 4);
    }
    else make_split(p->split_factor, ps_filter[0], 8);
    int cutoff = large ? 32 : 10, move = (int)p->parts - (int)p->split;
    for (unsigned k = 0; k < p->parts; k++)
        make_pass(&p->pass[k], large ? ps_centre34[k] : ps_centre20[k], large ? 24 : 8, (int)k - cutoff);
    for (unsigned k = p->split; k < WHOLE; k++) make_pass(&p->pass[p->parts + k - p->split], 2 * k + 1, 2, (int)k + move - cutoff);
}

// Maps n values to all bands of a frame. Phases have values for the lower half only.
static void spread(int8_t *to, const int8_t *v, unsigned n, bool large, bool lower)
{
    if (!large)
    {
        unsigned most = lower ? 11 : 20;
        if (n == 10 || n == 5) for (unsigned i = 0; i < most; i++) to[i] = i / 2 < n ? v[i / 2] : 0;
        else if (n <= 20) memcpy(to, v, most);
        else
        {
            to[0] = (2 * v[0] + v[1]) / 3;
            to[1] = (v[1] + 2 * v[2]) / 3;
            to[2] = (2 * v[3] + v[4]) / 3;
            to[3] = (v[4] + 2 * v[5]) / 3;
            to[4] = (v[6] + v[7]) / 2;
            to[5] = (v[8] + v[9]) / 2;
            to[6] = v[10];
            to[7] = v[11];
            to[8] = (v[12] + v[13]) / 2;
            to[9] = (v[14] + v[15]) / 2;
            to[10] = v[16];
            if (lower) return;
            to[11] = v[17];
            to[12] = v[18];
            to[13] = v[19];
            for (unsigned i = 14; i < 18; i++) to[i] = (v[2 * i - 8] + v[2 * i - 7]) / 2;
            to[18] = (v[28] + v[29] + v[30] + v[31]) / 4;
            to[19] = (v[32] + v[33]) / 2;
        }
        return;
    }
    static const uint8_t from20[34] = {0, 0, 1, 2, 2, 3, 4, 4, 5, 5, 6, 7, 8, 8, 9, 9, 10, 11, 12, 13, 14, 14, 15, 15, 16, 16, 17, 17,
                                       18, 18, 18, 18, 19, 19};
    unsigned most = lower ? 17 : 34;
    if (n == 34 || n == 17) memcpy(to, v, most);
    else
        for (unsigned i = 0; i < most; i++) to[i] = n > 10 ? v[from20[i]] : v[from20[i] / 2 < n ? from20[i] / 2 : n - 1];
    if (n == 20 || n == 11)
    {
        to[1] = (v[0] + v[1]) / 2;
        to[4] = (v[2] + v[3]) / 2;
    }
}

static int32_t root30(const num_tables_t *t, int64_t v)              // Of Q30
{
    if (v <= 0) return 0;
    num_t r = num_root(t, num_make(v, 0));                      // sqrt(v): Q15 of the result, so 15 more bits
    int down = -r.e - 15;
    return down < 32 ? r.m >> down : 0;
}

// The gains for one band, Q30: left and right from the sum, left and right from the side signal
static void make_mix(const ps_t *p, const num_tables_t *t, int level, unsigned coherence, int32_t *h)
{
    const int32_t *pair = ps_level[(p->fine ? 8 : 0) + abs(level)];
    int32_t right = pair[level < 0], left = pair[level >= 0];   // c1 and c2: levels of the two outputs
    int32_t sine, cosine;
    if (!p->other)
    {
        // Both turn by half the angle, plus or minus, and a common one that keeps the sum.
        uint32_t angle = ps_angle[coherence];
        uint32_t common = (uint64_t)angle * (uint32_t)abs(right - left) / 1518500250u;          // sqrt(2), Q30
        if (right < left) common = 0u - common;
        sincos31(common + angle, &sine, &cosine);
        h[0] = mul31(left, cosine);
        h[2] = mul31(left, sine);
        sincos31(common - angle, &sine, &cosine);
        h[1] = mul31(right, cosine);
        h[3] = mul31(right, sine);
        return;
    }
    int32_t rho = ps_coherence[coherence];
    if (rho < 53687091) rho = 53687091;                         // 0.05
    // With l and r on the unit circle: 2 l r = 2 c / (1 + c^2) and l^2 - r^2 = (c^2 - 1) / (c^2 + 1)
    int64_t l = left, r = right;
    int64_t cross = l * r >> 30, apart = (l * l - r * r) >> 31; // Both Q30: 2lr/2 and (l^2 - r^2)/2 at l^2 + r^2 = 2
    int64_t y = cross * rho >> 30;
    int32_t size = root30(t, (y * y + apart * apart) >> 30);
    int64_t turn = size ? (apart << 30) / size : 0;
    if (turn > 1 << 30) turn = 1 << 30;
    if (turn < -(1 << 30)) turn = -(1 << 30);
    int32_t ac = root30(t, ((1 << 30) + turn) >> 1), as = root30(t, ((1 << 30) - turn) >> 1);
    // mu^2 = 1 - (1 - rho^2) * (2 c / (1 + c^2))^2
    int64_t part = (1 << 30) - ((int64_t)rho * rho >> 30);
    int32_t mu = root30(t, (1 << 30) - (part * (cross * cross >> 30) >> 30));
    int32_t gc = root30(t, ((1ll << 30) + mu) >> 1), gs = root30(t, ((1ll << 30) - mu) >> 1);
    const int64_t root2 = 1518500250;
    h[0] = root2 * ((int64_t)ac * gc >> 30) >> 30;
    h[1] = root2 * ((int64_t)as * gc >> 30) >> 30;
    h[2] = -(root2 * ((int64_t)as * gs >> 30) >> 30);
    h[3] = root2 * ((int64_t)ac * gs >> 30) >> 30;
}

// A phase from three values in eighths of a circle, the newest in the low bits
static void smooth_phase(const num_tables_t *t, unsigned past, int32_t *re, int32_t *im)
{
    static const int32_t cosine[8] = {1 << 30, 759250125, 0, -759250125, -(1 << 30), -759250125, 0, 759250125};
    unsigned a = past >> 6 & 7, b = past >> 3 & 7, c = past & 7;
    int64_t x = (cosine[a] >> 2) + (cosine[b] >> 1) + cosine[c];
    int64_t y = (cosine[(a + 6) & 7] >> 2) + (cosine[(b + 6) & 7] >> 1) + cosine[(c + 6) & 7];
    int64_t size = root30(t, (x * x + y * y) >> 30);
    *re = (x << 30) / size;
    *im = (y << 30) / size;
}

static void set_target(ps_t *p, const num_tables_t *t, unsigned e)
{
    int8_t level[MAX_BANDS], coherence[MAX_BANDS], ipd[17], opd[17];
    if (p->level_on) spread(level, p->level[e], p->level_kind, p->large, false);
    else memset(level, 0, sizeof(level));
    if (p->coherence_on) spread(coherence, p->coherence[e], p->coherence_kind, p->large, false);
    else memset(coherence, 0, sizeof(coherence));
    unsigned phases = p->large ? 17 : 11, count = p->level_kind == 10 ? 5 : p->level_kind == 34 ? 17 : 11;
    if (p->phase_on)
    {
        spread(ipd, p->ipd[e], count, p->large, true);
        spread(opd, p->opd[e], count, p->large, true);
    }
    for (unsigned b = 0; b < p->bands; b++)
    {
        mix_t *m = &p->next[b];
        make_mix(p, t, level[b], coherence[b], m->h);
        memset(m->i, 0, sizeof(m->i));
        if (!p->phase_on || b >= phases) continue;
        unsigned o = p->opd_past[b] << 3 | opd[b], i = p->ipd_past[b] << 3 | ipd[b];
        p->opd_past[b] = o & 63;
        p->ipd_past[b] = i & 63;
        int32_t a, c, d, f;
        smooth_phase(t, o, &a, &c);
        smooth_phase(t, i, &d, &f);
        int32_t re[2] = {a, ((int64_t)a * d + (int64_t)c * f) >> 30}, im[2] = {c, ((int64_t)c * d - (int64_t)a * f) >> 30};
        for (unsigned k = 0; k < 4; k++)
        {
            int32_t h = m->h[k];
            m->h[k] = (int64_t)h * re[k & 1] >> 30;
            m->i[k] = (int64_t)h * im[k & 1] >> 30;
        }
    }
}

// Straight lines to the values at the end of the envelope
static void set_steps(ps_t *p, const num_tables_t *t, unsigned e)
{
    int length = p->border[e] - p->border[e - 1];
    set_target(p, t, e);
    if (p->fresh) memcpy(p->now, p->next, sizeof(p->now));
    p->fresh = false;
    if (length < 1) length = 1;
    int32_t part = 0x7fffffff / length;
    for (unsigned b = 0; b < p->bands; b++)
        for (unsigned k = 0; k < 4; k++)
        {
            p->step[b].h[k] = ((int64_t)p->next[b].h[k] - p->now[b].h[k]) * part >> 31;
            p->step[b].i[k] = ((int64_t)p->next[b].i[k] - p->now[b].i[k]) * part >> 31;
        }
}

void ps_begin(ps_t *p, const num_tables_t *t, unsigned slots)
{
    bool large = (p->level_on && p->level_kind == 34) || (p->coherence_on && p->coherence_kind == 34);
    set_kind(p, p->ready ? large : p->large);
    unsigned n = p->envelopes;
    p->border[0] = -1;
    if (n && p->border[1] < 0) for (unsigned e = 1; e <= n; e++) p->border[e] = (int)(e * slots / n) - 1;
    if (!n || p->border[n] < (int)slots - 1)
    {
        // The last values hold until the end.
        unsigned from = n;
        if (++n > ENVELOPES) n = from;
        else
        {
            memcpy(p->level[n], p->level[from], sizeof(p->level[0]));
            memcpy(p->coherence[n], p->coherence[from], sizeof(p->coherence[0]));
            memcpy(p->ipd[n], p->ipd[from], sizeof(p->ipd[0]));
            memcpy(p->opd[n], p->opd[from], sizeof(p->opd[0]));
        }
        p->border[n] = slots - 1;
    }
    p->envelopes = n;
    p->envelope = 1;
    set_steps(p, t, 1);
}

void ps_end(ps_t *p, const cpx_t *low, unsigned width)
{
    unsigned n = p->envelopes;
    for (unsigned i = 0; i < REACH; i++) memcpy(p->past[i], low + i * width, sizeof(p->past[i]));
    memcpy(p->now, p->next, sizeof(p->now));
    memcpy(p->level[0], p->level[n], sizeof(p->level[0]));
    memcpy(p->coherence[0], p->coherence[n], sizeof(p->coherence[0]));
    memcpy(p->ipd[0], p->ipd[n], sizeof(p->ipd[0]));
    memcpy(p->opd[0], p->opd[n], sizeof(p->opd[0]));
    p->envelopes = 0;
}

// --- Signals -----------------------------------------------------------------------

#define Q30(a, x, b, y) ((int32_t)(((int64_t)(a) * (x) + (int64_t)(b) * (y)) >> 32) << 2)
#define Q31(a, x, b, y) ((int32_t)(((int64_t)(a) * (x) + (int64_t)(b) * (y)) >> 32) << 1)

// Parts q and n - 1 - q of a band, from the sums and differences around a slot
static void split(const int32_t (*f)[6][2], const int32_t *filter, unsigned n, const cpx_t *x[13], cpx_t *out)
{
    cpx_t sum[6], dif[6];
    int64_t mr = (int64_t)x[6]->re * filter[0], mi = (int64_t)x[6]->im * filter[0];
    for (unsigned j = 0; j < 6; j++)
    {
        const cpx_t *a = x[5 - j], *b = x[7 + j];               // Older and newer
        sum[j].re = a->re + b->re;
        sum[j].im = a->im + b->im;
        dif[j].re = a->re - b->re;
        dif[j].im = a->im - b->im;
    }
    for (unsigned q = 0; q < n / 2; q++)
    {
        int64_t cr = mr, ci = mi, sr = 0, si = 0;
        for (unsigned j = 0; j < 6; j++)
        {
            int32_t c = f[q][j][0], s = f[q][j][1];
            cr += (int64_t)sum[j].re * c;
            ci += (int64_t)sum[j].im * c;
            sr -= (int64_t)dif[j].im * s;
            si += (int64_t)dif[j].re * s;
        }
        out[q].re = (int32_t)((cr + sr) >> 31);
        out[q].im = (int32_t)((ci + si) >> 31);
        out[n - 1 - q].re = (int32_t)((cr - sr) >> 31);
        out[n - 1 - q].im = (int32_t)((ci - si) >> 31);
    }
}

static void split_all(const ps_t *p, const cpx_t *low[13], cpx_t *part)
{
    const cpx_t *x[13];
    if (p->large)
    {
        static const uint8_t filter[5] = {2, 3, 4, 4, 4}, count[5] = {12, 8, 4, 4, 4}, at[5] = {0, 6, 10, 10, 10};
        for (unsigned k = 0; k < 5; part += count[k++])
        {
            for (unsigned i = 0; i < 13; i++) x[i] = low[i] + k;
            split(p->split_factor + at[k], ps_filter[filter[k]], count[k], x, part);
        }
        return;
    }
    cpx_t y[8];
    split(p->split_factor, ps_filter[0], 8, low, y);
    part[0] = y[6];
    part[1] = y[7];
    part[2] = y[0];
    part[3] = y[1];
    part[4] = (cpx_t){y[2].re + y[5].re, y[2].im + y[5].im};
    part[5] = (cpx_t){y[3].re + y[4].re, y[3].im + y[4].im};
    for (unsigned k = 1; k < 3; k++)
    {
        // Two halves of a band. The first band has its lower half on top.
        int64_t re = 0, im = 0;
        for (unsigned j = 1; j < 6; j += 2)
        {
            int32_t g = ps_filter[1][j];
            re += (int64_t)(low[6 - j][k].re + low[6 + j][k].re) * g;
            im += (int64_t)(low[6 - j][k].im + low[6 + j][k].im) * g;
        }
        int32_t r = re >> 31, i = im >> 31, mr = low[6][k].re >> 1, mi = low[6][k].im >> 1;
        cpx_t a = {mr + r, mi + i}, b = {mr - r, mi - i};
        part[4 + 2 * k] = k == 1 ? b : a;
        part[5 + 2 * k] = k == 1 ? a : b;
    }
}

// The all-pass filters of n parts or bands
static void decorrelate(ps_t *p, unsigned first, const cpx_t *in, cpx_t *out, unsigned n)
{
    cpx_t *d2 = p->delay2[p->at2] + first, *d3 = p->delay3[p->at3] + first;
    cpx_t *d4 = p->delay4[p->at4] + first, *d5 = p->delay5[p->at5] + first;
    const pass_t *f = &p->pass[first];
    for (const cpx_t *end = in + n; in < end; in++, out++, f++)
    {
        cpx_t x = *d2, y;
        *d2++ = *in;
        CMUL_TEMP;
        CMUL(y.re, y.im, x.re, x.im, f->turn[0], f->turn[1]);
#define LINK(d, m) do { \
        int32_t g = f->decay[m]; \
        cpx_t v; \
        CMUL(v.re, v.im, d->re, d->im, f->link[m][0], f->link[m][1]); \
        v.re -= (int32_t)((int64_t)y.re * g >> 32) << 1; \
        v.im -= (int32_t)((int64_t)y.im * g >> 32) << 1; \
        d->re = y.re + ((int32_t)((int64_t)v.re * g >> 32) << 1); \
        d->im = y.im + ((int32_t)((int64_t)v.im * g >> 32) << 1); \
        d++; y = v; } while (0)
        LINK(d3, 0);
        LINK(d4, 1);
        LINK(d5, 2);
#undef LINK
        *out = y;
    }
}

// Lowers the side signal behind a sudden sound. The gain in Q30.
static int32_t follow(ps_t *p, const num_tables_t *t, unsigned b, uint64_t power)
{
    uint64_t peak = p->peak[b], mean = p->mean[b], drop = p->drop[b];
    peak = (peak >> 32) * 3289637164u + ((uint64_t)(uint32_t)peak * 3289637164u >> 32);          // 0.76592833836465
    if (peak < power) peak = power;
    mean += ((int64_t)(power - mean)) >> 2;
    drop += ((int64_t)(peak - power - drop)) >> 2;
    p->peak[b] = peak;
    p->mean[b] = mean;
    p->drop[b] = drop;
    uint64_t limit = drop + (drop >> 1);
    if (limit <= mean) return 1 << 30;
    num_t g = num_mul(num_make(mean, 0), num_inverse(t, num_make(limit, 0)));
    int down = -g.e - 30;
    return down < 32 ? g.m >> down : 0;
}

static inline void add_power(uint64_t *power, const cpx_t *x)
{
    uint64_t v = *power;
    v += (int64_t)x->re * x->re;
    v += (int64_t)x->im * x->im;
    *power = v;
}

static void mix(const mix_t *m, int32_t gain, bool phase, bool mirror, const cpx_t *s, const cpx_t *d, cpx_t *l, cpx_t *r, unsigned n)
{
    int32_t a = m->h[0], b = m->h[1], c = (int64_t)m->h[2] * gain >> 30, e = (int64_t)m->h[3] * gain >> 30;
    if (!phase)
    {
        for (; n; n--, s++, d++, l++, r++)
        {
            int32_t x = s->re, y = s->im, u = d->re, v = d->im;
            l->re = Q30(x, a, u, c);
            l->im = Q30(y, a, v, c);
            r->re = Q30(x, b, u, e);
            r->im = Q30(y, b, v, e);
        }
        return;
    }
    int32_t f = m->i[0], g = m->i[1], h = (int64_t)m->i[2] * gain >> 30, k = (int64_t)m->i[3] * gain >> 30;
    if (mirror) f = -f, g = -g, h = -h, k = -k;
    for (; n; n--, s++, d++, l++, r++)
    {
        int32_t x = s->re, y = s->im, u = d->re, v = d->im;
        l->re = Q30(x, a, u, c) - Q30(y, f, v, h);
        l->im = Q30(y, a, v, c) + Q30(x, f, u, h);
        r->re = Q30(x, b, u, e) - Q30(y, g, v, k);
        r->im = Q30(y, b, v, e) + Q30(x, g, u, k);
    }
}

void ps_slot(ps_t *p, const num_tables_t *t, unsigned slot, const cpx_t *low, unsigned width, cpx_t *left, cpx_t *right)
{
    const cpx_t *rows[13];
    cpx_t part[MAX_PARTS], side[MAX_PARTS];
    if ((int)slot > p->border[p->envelope] && p->envelope < p->envelopes)
    {
        memcpy(p->now, p->next, sizeof(p->now));
        set_steps(p, t, ++p->envelope);
    }
    // Six slots back, which may be those of the frame before
    for (int i = 0; i < 13; i++) rows[i] = (int)slot + i < 6 ? p->past[slot + i] : low + (i - 6) * (int)width;
    split_all(p, rows, part);
    const uint8_t *part_of = p->large ? ps_part34 : ps_part20, *band_of = p->large ? ps_band34 : ps_band20;
    unsigned parts = p->parts, first = p->split;
    uint64_t power[MAX_BANDS] = {0};
    int32_t gain[MAX_BANDS];
    for (unsigned k = 0; k < parts; k++) add_power(&power[part_of[k]], &part[k]);
    for (unsigned k = first; k < 64; k++) add_power(&power[band_of[k]], &left[k]);
    for (unsigned b = 0; b < p->bands; b++)
    {
        gain[b] = follow(p, t, b, power[b]);
        mix_t *m = &p->now[b];
        const mix_t *s = &p->step[b];
        for (unsigned k = 0; k < 4; k++) m->h[k] += s->h[k];
        if (p->phase_on) for (unsigned k = 0; k < 4; k++) m->i[k] += s->i[k];
    }
    decorrelate(p, 0, part, side, parts);
    decorrelate(p, parts, left + first, right + first, WHOLE - first);
    cpx_t *d = p->delay14[p->at14];
    for (unsigned k = WHOLE; k < LATE; k++, d++)
    {
        right[k] = *d;
        *d = left[k];
    }
    d = p->delay1;
    for (unsigned k = LATE; k < 64; k++, d++)
    {
        right[k] = *d;
        *d = left[k];
    }
    if (++p->at2 == 2) p->at2 = 0;
    if (++p->at3 == 3) p->at3 = 0;
    if (++p->at4 == 4) p->at4 = 0;
    if (++p->at5 == 5) p->at5 = 0;
    if (++p->at14 == LONG) p->at14 = 0;
    for (unsigned k = 0; k < parts; k++)
    {
        unsigned b = part_of[k];
        mix(&p->now[b], gain[b], p->phase_on, p->large ? k >= 9 && k < 14 : k < 2, &part[k], &side[k], &part[k], &side[k], 1);
    }
    for (unsigned k = first, end; k < 64; k = end)
    {
        unsigned b = band_of[k];
        for (end = k + 1; end < 64 && band_of[end] == b; end++) {}
        mix(&p->now[b], gain[b], p->phase_on, false, left + k, right + k, left + k, right + k, end - k);
    }
    static const uint8_t count20[3] = {6, 2, 2}, count34[5] = {12, 8, 4, 4, 4};
    const uint8_t *count = p->large ? count34 : count20;
    for (unsigned k = 0, i = 0; k < first; k++)
    {
        cpx_t l = {0, 0}, r = {0, 0};
        for (unsigned end = i + count[k]; i < end; i++)
        {
            l.re += part[i].re, l.im += part[i].im;
            r.re += side[i].re, r.im += side[i].im;
        }
        left[k] = l;
        right[k] = r;
    }
}
