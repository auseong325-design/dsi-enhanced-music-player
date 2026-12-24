// A snow globe with a wind-up movement of eighteen teeth in its foot. The
// snow swims with the hand and, gently, with the song; in front of the house
// stands a snowman, or one of the user's own stickers cut out of card.
//
// While a song plays the movement waits, unless the user wants it quiet
// instead: a comb in C beside a song in any other key and tempo is only
// noise. The little lever is in, spring and place stay, and it goes on where
// it was when the song pauses.
#include "toy.h"
#include "phys_globe.h"
#include "gen/globe.h"
#include "../arm9/source/studio/stamp.h"

enum { CUT = 64, CUT_BYTES = CUT * CUT * 2, BOX_W = 44, BOX_H = 46, FULL_TURN = 210 };
enum { FIG_SNOWMAN, FIG_OWN, FIG_BUILT_IN };
static body_t b;
static globe_t snow;
static float key_turn, last_angle, tempo, platform_, ratchet, pluck[TEETH], beat;
static int at, auto_turn, clock_, slosh_wait, moved_px, down_x, down_y, month, hour, full_at;
static bool key_hand, under, holds, awake;
static int8_t teeth[TEETH];
static uint8_t tooth[128];
static uint16_t *cut;                   // front and back of the cut-out
static bool cut_there;                  // it holds a picture
static uint8_t cut_new;
static bool picking;
static int place;                       // in the box of stickers while one is chosen; -1: the snowman
static struct { float wound, beat; uint32_t name; uint8_t used, song, quiet, figure, number; uint8_t zero[3]; } keep;

_Static_assert(sizeof(globe_silent[0]) == sizeof(pluck_t) && sizeof(globe_silent) / 4 <= 128, "tunes");
static const struct { const void *n; int count, steps; const char *ko, *en; float pace; } songs[2] = {
    {globe_silent, sizeof(globe_silent) / 4, 288, "고요한 밤 (1818)", "Silent Night (1818)", 7.2f},
    {globe_bells, sizeof(globe_bells) / 4, 256, "징글벨 (1857)", "Jingle Bells (1857)", 10.5f}};
static const pluck_t *note(int i) { return (const pluck_t *)songs[keep.song].n + i; }

static mt toy_mt(void) { return body_mt(&b, 0, .62f, 0); }
static void stand(bool upside_down)
{
    under = upside_down;
    if (under) { const rot_t x = rot_axis(0, -68), y = rot_axis(1, -12); b.home = rot_mul(&x, &y); }
    else b.home = rot_rest(14, -12);
}

static void set_song(void)
{
    comb_file(note(0), songs[keep.song].count, teeth, tooth);
    for (at = 0; at < songs[keep.song].count && note(at)->at < beat; at++);
}

static void look_at_clock(void)
{
    int y, d, mi, s;
    clock_now(&y, &month, &d, &hour, &mi, &s);
    // A light behind the window from the evening on.
    for (int i = 0; i < GLOBE_WINDOW_LIT_N; i++) gx_tint(globe_window_lit[i], hour >= 17 || hour < 7 ? RGB15(31, 27, 15) : RGB15(17, 21, 25));
}

// ---- The cut-out
static uint32_t name_hash(const char *path)
{
    const char *name = strrchr(path, '/');
    uint32_t h = 2166136261u;
    for (name = name ? name + 1 : path; *name; name++) h = (h ^ (uint8_t)*name) * 16777619u;
    return h;
}

// Any picture up to 64 x 64: its painted part, at most 44 x 46, with a white edge as scissors leave it.
static bool cut_out(int stamp)
{
    stamp_t p;
    if (!cut || !stamps_get(stamp, &p, true) || !p.px || p.w < 1 || p.h < 1 || p.w > STAMP_SIZE || p.h > STAMP_SIZE) return false;
    int x0 = p.w, y0 = p.h, x1 = -1, y1 = -1;
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++)
            if (p.px[y * p.w + x] & 0x8000)
            {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                y1 = y;
            }
    if (x1 < x0) return false;
    const int sw = x1 - x0 + 1, sh = y1 - y0 + 1;
    int w = sw, h = sh;
    if (w * 2 <= BOX_W && h * 2 <= BOX_H) { w *= 2; h *= 2; }           // small ones twice as large, dot for dot
    if (w > BOX_W) { h = h * BOX_W / w; w = BOX_W; }
    if (h > BOX_H) { w = w * BOX_H / h; h = BOX_H; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    uint16_t *front = cut, *back = cut + CUT * CUT;
    memset(cut, 0, CUT_BYTES * 2);
    const int left = (CUT - w) / 2, top = CUT - 2 - h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            // The mean of the dots that fall on this one; painted when half of them are.
            const int ax = x * sw / w, ay = y * sh / h;
            int bx = (x + 1) * sw / w, by = (y + 1) * sh / h, n = 0, on = 0, r = 0, g = 0, bl = 0;
            if (bx <= ax) bx = ax + 1;
            if (by <= ay) by = ay + 1;
            for (int v = ay; v < by; v++)
                for (int u = ax; u < bx; u++)
                {
                    const uint16_t c = p.px[(y0 + v) * p.w + x0 + u];
                    n++;
                    if (c & 0x8000) { on++; r += c & 31; g += c >> 5 & 31; bl += c >> 10 & 31; }
                }
            if (on * 2 >= n && on) front[(top + y) * CUT + left + x] = 0x8000 | r / on | g / on << 5 | bl / on << 10;
        }
    static const int8_t near_[12][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {-2, 0}, {2, 0}, {0, -2}, {0, 2}};
    for (int y = 0; y < CUT; y++)
        for (int x = 0; x < CUT; x++)
        {
            uint16_t *c = front + y * CUT + x;
            for (int i = 0; !*c && i < 12; i++)
            {
                const int u = x + near_[i][0], v = y + near_[i][1];
                if (u >= 0 && u < CUT && v >= 0 && v < CUT && (front[v * CUT + u] & 0x8000)) *c = 1;    // marked only: an edge has no edge
            }
        }
    for (int y = 0; y < CUT; y++)
        for (int x = 0; x < CUT; x++)
        {
            uint16_t *c = front + y * CUT + x;
            if (!*c) continue;
            const bool edge = !(*c & 0x8000);
            back[y * CUT + CUT - 1 - x] = edge ? RGB15(29, 28, 26) | 0x8000 : RGB15(27, 26, 23) | 0x8000;    // grey card behind
            if (edge) *c = RGB15(31, 31, 30) | 0x8000;
        }
    cut_there = true;
    cut_new = 3;
    return true;
}

static void find_figure(void)           // what was chosen last time; gone: the snowman again
{
    cut_there = false;
    if (keep.figure == FIG_SNOWMAN || !stamps_open()) return;
    for (int i = 0; i < stamps_count(); i++)
    {
        const int k = stamps_at(i);
        const bool own = stamps_own(k);
        if (own != (keep.figure == FIG_OWN)) continue;
        if (own ? name_hash(stamps_path(k)) != keep.name : k != keep.number) continue;
        place = i;
        cut_out(k);
        break;
    }
    stamps_free();
}

static void pick(int by)                // the next one that can be read
{
    const int all = stamps_count() + 1;
    for (int tries = 0; tries < 12; tries++)
    {
        place = (place + 1 + by + all) % all - 1;
        if (place < 0) { cut_there = false; break; }
        if (cut_out(stamps_at(place))) break;
        if (!by) by = 1;
    }
    snd(S_CARD, .8f, 1, by * .2f);
    toy_top();
}

static void pick_start(void)
{
    if (picking) return;
    if (!cut || !stamps_open()) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    picking = true;
    stand(false);
    b.homing = true;
    if (!cut_there) { place = -1; pick(1); }            // the newest one at once
    toy_top();
}

static void pick_end(void)
{
    if (!picking) return;
    const int k = place < 0 ? -1 : stamps_at(place);
    keep.figure = !cut_there || k < 0 ? FIG_SNOWMAN : stamps_own(k) ? FIG_OWN : FIG_BUILT_IN;
    if (keep.figure == FIG_OWN) keep.name = name_hash(stamps_path(k));
    if (keep.figure == FIG_BUILT_IN) keep.number = k;
    picking = false;
    stamps_free();
    toy_changed();
    toy_top();
}

// ----
static void enter(void)
{
    body_set(&b, rot_id());
    stand(false);
    b.r = b.home;
    if (!keep.used) { memset(&keep, 0, sizeof(keep)); keep.wound = 2.5f; keep.used = 1; }
    if (!(keep.wound >= 0 && keep.wound < 6)) keep.wound = keep.wound >= 6 ? 6 : 2.5f;
    keep.song = keep.song == 1;
    keep.quiet = keep.quiet == 1;
    if (keep.figure > FIG_BUILT_IN) keep.figure = FIG_SNOWMAN;
    beat = keep.beat >= 0 && keep.beat < songs[keep.song].steps ? keep.beat : 0;
    if (!awake) { globe_reset(&snow); awake = true; }
    set_song();
    key_hand = picking = holds = false;
    auto_turn = clock_ = slosh_wait = 0;
    full_at = -9999;
    tempo = 0;
    place = -1;
    cut = malloc(CUT_BYTES * 2);
    cut_new = 0;
    find_figure();
    look_at_clock();
    snd(S_PLACE, .9f, .8f, 0);
}

static void leave(void)
{
    pick_end();
    keep.beat = beat;
    toy_changed();
    free(cut);
    cut = NULL;
    cut_there = false;
}

static bool key_angle(int x, int y, float *a, bool near_)
{
    const mt d = mt_move(0, -5.5f, 0), t = mt_turn(0, 90);
    mt m = toy_mt();
    float lx, ly;
    m = mt_mul(&m, &d);
    m = mt_mul(&m, &t);
    if (b.r.m[7] > -.2f || !gx_pick(&m, x, y, 0, &lx, &ly)) return false;      // the foot has to look at you
    if (lx * lx + ly * ly < .1f) return false;                                  // over the middle the angle says nothing
    *a = atan2f(ly, lx);
    return !near_ || lx * lx + ly * ly < 5;
}

static void other_song(void)
{
    keep.song = !keep.song;
    beat = 0;
    set_song();
    snd(S_WIND, .7f, .7f, 0);           // the cylinder slides along by one pin
    toy_changed();
    toy_top();
}

static void tap_glass(float x, float y)
{
    snd(S_GLASS, .85f, 1, x * .12f);
    globe_tap(&snow, x, y);
    body_nod(&b, 0, 1.1f);
}

static void tap(int x, int y)
{
    if (picking)
    {
        if (x < 86) pick(-1);
        else if (x > 170) pick(1);
        else pick_end();
        return;
    }
    const mt m = toy_mt();
    float cx, cy;
    gx_where(&m, 0, 0, 0, &cx, &cy);
    cx = (x - cx) / 17.3f;
    cy = (cy - y) / 17.3f;
    if (cx * cx + cy * cy < 9.6f && b.r.m[4] > .2f) tap_glass(cx, cy);
    else if (fabsf(cx) < 3.4f && fabsf(cy) < 5.4f && !under) { snd(S_PLACE, .5f, 1.25f, 0); other_song(); }     // the wooden foot
}

static void pen(int what, int x, int y)
{
    float a;
    if (what == PEN_ON)
    {
        moved_px = 0;
        down_x = x;
        down_y = y;
        if (key_angle(x, y, &a, true)) { key_hand = true; last_angle = a; return; }
        body_down(&b, x, y);
    }
    else if (what == PEN_GO)
    {
        const int far = abs(x - down_x) + abs(y - down_y);
        if (far > moved_px) moved_px = far;
        if (!key_hand) { body_move(&b, x, y); return; }
        if (!key_angle(x, y, &a, false)) return;
        float d = a - last_angle;
        last_angle = a;
        if (d > 3.14159f) d -= 6.28319f;
        if (d < -3.14159f) d += 6.28319f;
        d = -d;                         // clockwise, seen from below, as on every such key
        if (d > 0 && keep.wound < 5.5f) { key_turn += d; ratchet += d; keep.wound += d * (1 / 6.2832f); }
        else if (d > 0) full_at = clock_;
        else key_turn += d * .12f;      // the ratchet holds it
    }
    else
    {
        body_up(&b);
        if (!key_hand && moved_px < 5) tap(x, y);
        key_hand = false;
    }
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    (void)up;
    if (picking)
    {
        if (down & KEY_LEFT) pick(-1);
        else if (down & KEY_RIGHT) pick(1);
        else if (down & (KEY_A | KEY_X | KEY_Y)) pick_end();
        return;
    }
    body_tilt(&b, held);
    if (down & KEY_Y) { stand(!under); b.homing = true; snd(S_PLACE, .4f, 1.2f, 0); }
    if (down & KEY_A && !auto_turn) { if (keep.wound < 5) auto_turn = FULL_TURN; else { full_at = clock_; snd(S_WIND, .4f, .7f, 0); } }
    if (down & KEY_X) other_song();
}

static void step(void)
{
    body_step(&b);
    clock_++;
    if (picking && platform_ != 0)      // the new figure comes to the front
    {
        platform_ += clampf((platform_ > 180 ? 360 : 0) - platform_, -1.2f, 1.2f);
        if (platform_ >= 360) platform_ = 0;
    }
    if (auto_turn)                      // two grips to the turn
    {
        auto_turn--;
        if (auto_turn % 105 > 26) { key_turn += 6.2832f / 158; ratchet += 6.2832f / 158; keep.wound += 1 / 158.f; }
    }
    if (ratchet > .5236f)               // twelve clicks a turn, tighter as it fills
    {
        ratchet -= .5236f;
        snd(S_WIND, .62f + keep.wound * .06f, .94f + keep.wound * .03f, 0);
    }
    // The movement: a spring, a cylinder, a comb and a fan that keeps it from racing.
    const bool song = tune()->playing, wait = song && !keep.quiet;
    if (wait != holds)
    {
        holds = wait;
        if (keep.wound > 0 && clock_ > 60) snd(S_WIND, .22f, 1.35f, 0);        // its lever
        toy_top();
    }
    const bool run = keep.wound > 0 && !key_hand && !auto_turn && !holds && !picking;
    const float want = run ? .58f + .42f * clampf(keep.wound * .83f, 0, 1) : 0;
    if (tempo == 0 && want == 0) return;
    tempo += (want - tempo) * (run ? .006f : .05f);
    if (tempo < .02f) { if (!run) tempo = 0; return; }
    if (keep.wound <= 0) return;
    keep.wound -= tempo * (DT / 34);
    platform_ += tempo * (DT * 14);
    if (platform_ > 360) platform_ -= 360;
    key_turn -= tempo * (DT * 6.2832f / 34);
    if (keep.wound < 0) keep.wound = 0;
    beat += tempo * songs[keep.song].pace * DT;
    while (at < songs[keep.song].count && note(at)->at <= beat)
    {
        const int i = tooth[at++], tone = teeth[i];
        pluck[i] = 1;
        for (unsigned k = 0; k < sizeof(globe_comb) / sizeof(globe_comb[0]); k++)
            if (globe_comb[k].tone == tone)
                snd_take(S_COMB, globe_comb[k].clip, (tone < 0 ? .50f : .82f) * (.86f + (i * 3 & 3) * .04f) * (song ? .4f : 1), globe_comb[k].twice ? 2 : 1, (i - TEETH / 2) * .04f);
    }
    if (beat >= songs[keep.song].steps) { beat -= songs[keep.song].steps; at = 0; }
}

static void frame(void)
{
    const float *m = b.r.m;
    float down[3], spin[3];
    for (int c = 0; c < 3; c++)
    {
        down[c] = -.98f * m[3 + c] - .2f * m[6 + c];
        spin[c] = m[c] * b.w[0] + m[3 + c] * b.w[1] + m[6 + c] * b.w[2];
    }
    const float before = snow.swirl;
    const tune_t *t = tune();
    // The song only takes the snow along: from its middle loudness on, slowly.
    globe_step(&snow, down, spin, b.jolt > 1.2f ? b.jolt : 0, t->playing ? clampf((t->level - .12f) * 1.5f, 0, 1) : 0);
    if (slosh_wait > 0) slosh_wait--;
    else if (snow.swirl > before + .12f && snow.swirl > 1.6f)
    {
        snd(S_SLOSH, clampf(snow.swirl * .12f, .2f, .9f), .9f + snow.swirl * .02f, clampf(b.w[1] * .05f, -.5f, .5f));
        slosh_wait = 20;
    }
    snd_loop(0, S_FAN, tempo > .05f ? tempo * (t->playing ? .4f : 1) : 0, .6f + tempo * .4f);
    for (int i = 0; i < TEETH; i++) pluck[i] *= .82f;
    static int minute;
    if (++minute > 1800) { minute = 0; look_at_clock(); }
}

static void vblank(void)
{
    if (!cut || !cut_there) return;
    if ((cut_new & 1) && gx_live(GLOBE_CUT_AT, cut, CUT_BYTES)) cut_new &= ~1;
    else if ((cut_new & 2) && gx_live(GLOBE_CUT_BACK_AT, cut + CUT * CUT, CUT_BYTES)) cut_new &= ~2;
}

static void flakes(const mt *m)         // flat to the eye
{
    static const uint8_t size[4] = {174, 127, 92, 92};
    const int32_t (*q)[4] = m->m;
    gx_plain(&mt_one, SOLID, RGB15(31, 31, 31), RGB15(25, 26, 28));
    gx_strip(QUADS);
    nrmi(0, 0, 505);
    for (int i = 0; i < SNOW_N; i++)
    {
        const int32_t *p = snow.p[i], a = (p[0] >> 5) * 277 >> 8, c = (p[1] >> 5) * 277 >> 8, d = (p[2] >> 5) * 277 >> 8, r = size[i & 3];
        const int x = ((q[0][0] * a + q[0][1] * c + q[0][2] * d) >> 12) + (q[0][3] >> 1), y = ((q[1][0] * a + q[1][1] * c + q[1][2] * d) >> 12) + (q[1][3] >> 1),
                  z = ((q[2][0] * a + q[2][1] * c + q[2][2] * d) >> 12) + (q[2][3] >> 1);
        vtxi(x - r, y - r, z);
        vtxi(x + r, y - r, z);
        vtxi(x + r, y + r, z);
        vtxi(x - r, y + r, z);
    }
    gx_done();
}

static void small_lights(const mt *m)
{
    static const uint16_t colour[4] = {RGB15(31, 9, 7), RGB15(31, 24, 8), RGB15(9, 26, 11), RGB15(10, 17, 31)};
    const int now = clock_ / 170;
    enum { N = sizeof(globe_light) / sizeof(globe_light[0]) };
    gx_plain(&mt_one, SOLID, 0, 0);
    for (int i = 0; i < N; i++)
    {
        const mt p = mt_move(globe_light[i].x, globe_light[i].y, globe_light[i].z), q = mt_mul(m, &p);
        const int x = q.m[0][3] >> 1, y = q.m[1][3] >> 1, z = (q.m[2][3] >> 1) + 180, r = 105;
        const uint16_t c = colour[i & 3], dim = (c >> 1 & 0x3DEF);
        gx_color(c, (i + now) % 3 ? c : dim);
        gx_strip(QUADS);
        nrmi(0, 0, 505);
        vtxi(x, y - r, z);
        vtxi(x + r, y, z);
        vtxi(x, y + r, z);
        vtxi(x - r, y, z);
        gx_done();
    }
}

static void draw(void)
{
    gx_begin(24, 0, 0);
    const mt m = toy_mt();
    mt s;
    if (!under)
    {
        const mt f = mt_turn(0, -76);
        s = mt_move(b.at[0] + .4f, b.at[1] - 4.35f, 0);
        s = mt_mul(&s, &f);
    }
    else s = mt_move(.5f, -1.6f, -5);
    gx_part(&s, &globe_part[GLOBE_SHADOW]);
    gx_part(&m, &globe_part[GLOBE_BASE]);
    if (b.r.m[7] < .25f)
    {
        const mt k = mt_move(0, -4.6f, 0), x = mt_turn(0, 90), z = mt_turn(2, -key_turn * 57.2958f);
        mt q = mt_mul(&m, &k);
        q = mt_mul(&q, &x);
        q = mt_mul(&q, &z);
        gx_part(&q, &globe_part[GLOBE_KEY]);
    }
    if (b.r.m[7] < -.86f) return;       // straight from below the foot hides the rest
    gx_part(&m, &globe_part[GLOBE_SNOW]);
    // Water and glass make a lens: across, everything looks larger. The town turns with the movement.
    const mt turn = mt_turn(1, platform_), w = mt_scale(1.16f, 1.10f, 1.16f), up = mt_move(0, .16f, 0);
    mt t = mt_mul(&m, &turn);
    t = mt_mul(&t, &w);
    t = mt_mul(&t, &up);
    gx_part(&t, &globe_part[GLOBE_HOUSE]);
    gx_part(&t, &globe_part[GLOBE_TREES]);
    gx_part(&t, &globe_part[cut_there && !cut_new ? GLOBE_CUTOUT : GLOBE_SNOWMAN]);
    if (month == 12) small_lights(&t);
    flakes(&m);
    const mt u = mt_move(snow.bubble[0], snow.bubble[1], snow.bubble[2]), v = mt_mul(&m, &u);
    mt face = mt_one;
    for (int i = 0; i < 3; i++) face.m[i][3] = v.m[i][3];
    gx_part(&face, &globe_part[GLOBE_BUBBLE]);
    gx_part(&m, &globe_part[GLOBE_GLASS]);
}

// ---- The upper sheet: the comb and the pins that are coming, as if one looked into the foot
static void top(bool all)
{
    char s[64];
    const int now = (int)(beat * 1.5f), count = songs[keep.song].count;
    uint32_t key = keep.song + 2 * now;
    for (int k = 0; k < TEETH; k++) key = key * 3 + (pluck[k] > .3f);
    if (area(0, 16, 121, 224, 29, key + 1, all))
    {
        const uint16_t steel = blend(T->panel, T->text, 110), pin = blend(T->panel, T->text, 200);
        line2(16, 149, 239, 149, blend(T->panel, T->text, 70));
        for (int k = 0; k < TEETH; k++)
        {
            const bool rings = pluck[k] > .3f;
            const int x = 22 + k * 12, up = rings ? 2 : 0;
            for (int i = 0; i < 5; i++) line2(x + i, 148, x + i, 137 + k / 4 - up, rings ? T->accent : steel);
        }
        for (int i = at, seen = 0; seen < count; i++, seen++)
        {
            const pluck_t *n = note(i % count);
            const int y = 133 - (n->at + (i >= count ? songs[keep.song].steps : 0)) * 3 / 2 + now;
            if (y < 121) break;
            const int x = 22 + tooth[i % count] * 12;
            line2(x + 1, y, x + 3, y, pin);
            line2(x + 1, y + 1, x + 3, y + 1, pin);
        }
    }
    row(1, 16, 153, 136, language_en ? songs[keep.song].en : songs[keep.song].ko, T->text, LEFT);
    const int w = (int)(keep.wound * 10 + .5f);
    const bool full = clock_ - full_at < 360;
    if (full) snprintf(s, sizeof(s), "%s", TX("다 감겼어요", "fully wound"));
    else snprintf(s, sizeof(s), TX("태엽 %d.%d바퀴", "%d.%d turns"), w / 10, w % 10);
    row(2, 152, 153, 88, s, full ? T->accent : T->sub, RIGHT);
    if (picking)
    {
        if (place < 0) snprintf(s, sizeof(s), "%s", TX("눈사람", "The snowman"));
        else snprintf(s, sizeof(s), TX("스티커 %d/%d", "Sticker %d of %d"), place + 1, stamps_count());
        row(3, 16, 168, 100, s, T->accent, LEFT);
        row(4, 116, 168, 124, TX("← → 고르기 · A 넣기", "← → choose, A done"), T->sub, RIGHT);
        return;
    }
    const int fly = SNOW_N - snow.lying;
    if (fly) snprintf(s, sizeof(s), TX("날리는 눈 %d송이", "%d flakes in the water"), fly);
    else snprintf(s, sizeof(s), "%s", TX("눈이 다 가라앉았어요", "All the snow lies"));
    row(3, 16, 168, 136, s, T->sub, LEFT);
    row(4, 152, 168, 88, holds && keep.wound > 0 ? TX("노래 뒤에 계속", "after the song") : keep.wound <= 0 ? TX("태엽이 풀렸어요", "run down") : "", T->sub, RIGHT);
}

static char line[3][40];
static int menu(const char *items[3])
{
    snprintf(line[0], sizeof(line[0]), "%s", TX("내 스티커 넣기", "Put a sticker in"));
    snprintf(line[1], sizeof(line[1]), "%s", keep.quiet ? TX("노래 중: 작게", "With songs: quiet") : TX("노래 중: 쉬기", "With songs: wait"));
    snprintf(line[2], sizeof(line[2]), "%s", TX("유리 두드리기", "Tap the glass"));
    for (int i = 0; i < 3; i++) items[i] = line[i];
    return 3;
}
static void chosen(int i)
{
    if (i == 0) pick_start();
    else if (i == 1) { keep.quiet ^= 1; toy_changed(); }
    else tap_glass(0, -1.6f);
}
static void taste(void)
{
    static const uint8_t up[4] = {0, 2, 4, 7};
    for (int i = 0; i < 4; i++) snd_in(1 + i * 50, S_WIND, .3f, 1, 0);
    for (int i = 0; i < 4; i++) snd_exact(S_COMB, up[i], .7f, 0);
}
static void forget(void)
{
    picking = false;
    stamps_free();
    leave();
    memset(&keep, 0, sizeof(keep));
    awake = false;
    enter();
    toy_changed();
}

const toy_t toy_globe = {
    .id = "globe", .make = GLOBE_MAKE, .ko = "눈 유리구슬", .en = "Snow globe",
    .tip_ko = {"흔들기|눈이 날렸다 가라앉는다", "A·Y|태엽 감기 · 뒤집기", "받침·X|오르골의 다른 곡"},
    .tip_en = {"Shake|snow flies and settles", "A Y|wind it, turn it over", "Foot X|its other tune"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
