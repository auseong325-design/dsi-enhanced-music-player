// The telephone of 2004 whose screen lies down, and the key in the middle
// that nobody wanted to press by mistake. What it knows (the service TENA,
// its bill, the paper plane) is player/pocket; here are its body, its sounds,
// the stylus and the buttons.
#include <sys/stat.h>
#include "toy.h"
#include "lie_lcd.h"
#include "phys_lie.h"
#include "gen/lie.h"
#include "../pocket/gen/dims.h"
#include "../arm9/source/gfx.h"
#include "../arm9/source/storage.h"
#include "../arm9/source/utext.h"

enum { HAND, TURN };                        // the keys close at hand, or the whole thing to turn about
enum { K_SEND = 12, K_CLEAR, K_END, K_SOFTL, K_SOFTR, K_RING, K_OK, KEYS_N };
enum { LAMP = 2400, LIDS = 20, SECOND = 240, NOTES = 5 };
enum { GRAB_NONE, GRAB_HEAD, GRAB_LID, GRAB_ROLL, GRAB_FOLD };      // HEAD: the first dots tell whether it is turned or folded
static const uint8_t code[KEYS_N] = {PK_1, PK_2, PK_3, PK_4, PK_5, PK_6, PK_7, PK_8, PK_9, PK_STAR, PK_0, PK_HASH, PK_CALL, PK_SOFT, PK_END, PK_MENU, PK_SOFT, PK_UP, PK_OK};
static const float TIP = 8.1f, FACE = .35f;                         // the far end of the head, and how far behind the pin it lies

static pocket_t p;
static body_t b;
static lid_t lid;
static roll_t roll;
static float cam[4], lean[2], pivot, lid_dx, lid_dy, lid_ways[LIDS][3], hand_w, whirl, glow;
static int view_, under, tone_end, clock_, lamp, press_at, depth[KEYS_N];
static int grab, on_x, on_y, last_x, last_y, far_, drag_x, drag_y;
static int way = -1;                        // which way round it lies: 1 against the clock, -1 with it
static int back_in;                         // steps until the eye goes back to the keys, after the screen turned by itself
static bool started, shown_lying, live, moving, was_ring, by_button;
static int lit_as;
static uint32_t title_of, seen_ms;
static struct { const int8_t *tune; int at, wait; } jingle;

static mt toy_mt(void)
{
    const mt m = body_mt(&b, 0, 0, 0), c = mt_move(-cam[0], -cam[1], -cam[2]);
    return mt_mul(&m, &c);
}
static mt lid_mt(const mt *m)
{
    mt q = mt_move(0, DIM_HINGE_Y, DIM_HINGE_Z);
    const mt r = mt_turn(0, 180 - lid.a);
    q = mt_mul(m, &q);
    return mt_mul(&q, &r);
}
static mt head_mt(const mt *arm)
{
    mt q = mt_move(0, DIM_HEAD_Y, DIM_HEAD_Z);
    const mt r = mt_turn(2, way * roll.a);
    q = mt_mul(arm, &q);
    return mt_mul(&q, &r);
}
static bool is_open(void) { return lid.a > 100; }
static bool turning(void) { return roll.a > 0 && roll.a < ROLL_LIE; }

// ---- The lid follows the finger along the way its far end takes in the picture: see phone.c
static void lid_end(float a, float *y, float *z)
{
    const float t = (180 - a) * (3.14159265f / 180), s = sinf(t), c = cosf(t);
    *y = DIM_HINGE_Y + TIP * c + FACE * s;
    *z = DIM_HINGE_Z + TIP * s - FACE * c;
}
static void eye_at(float a, float *y, float *dist)
{
    const float o = a / LID_OPEN;
    *y = -4.2f + 3.8f * o;
    *dist = 24 + 18.5f * o;
}
static void lid_spot(const float to[3], float *x, float *y)
{
    const float *m = b.r.m, k = 415.8f / (to[2] - m[7] * to[0] - m[8] * to[1]);
    *x = 128 + (m[1] * to[0] + m[2] * to[1] + b.at[0]) * k;
    *y = 107.5f - (m[4] * to[0] + m[5] * to[1] + b.at[1]) * k;
}
static void lid_way(float a, float to[3])
{
    float eye;
    lid_end(a, &to[0], &to[1]);
    eye_at(a, &eye, &to[2]);
    to[0] -= eye;
    to[1] -= .5f;
}
static float lid_aim(void)
{
    const float px = drag_x - lid_dx, py = drag_y - lid_dy;
    float best = 1e9f, at = lid.hand;
    for (int i = 0; i < LIDS + 6; i++)
    {
        const float a = i < LIDS ? i * (LID_OPEN / (LIDS - 1)) : at + (i & 1 ? 1 : -1) * (float)(4 >> ((i - LIDS) / 2));
        if (a < 0 || a > LID_OPEN) continue;
        float x, y, to[3];
        if (i >= LIDS) lid_way(a, to);
        lid_spot(i < LIDS ? lid_ways[i] : to, &x, &y);
        const float d = (x - px) * (x - px) + (y - py) * (y - py) + (a - lid.hand) * (a - lid.hand) * .008f;
        if (d < best) { best = d; at = a; }
    }
    return at;
}
static void lid_take(int x, int y)
{
    float to[3];
    for (int i = 0; i < LIDS; i++) lid_way(i * (LID_OPEN / (LIDS - 1)), lid_ways[i]);
    lid_way(lid.a, to);
    lid_spot(to, &lid_dx, &lid_dy);
    lid_dx = x - lid_dx;
    lid_dy = y - lid_dy;
    hand_w = 0;
    grab = GRAB_FOLD;
    lid.held = true;
    lid.hand = lid.a;
}
static void lid_free(void)
{
    const float to = lid.hand + clampf(hand_w, -900, 900) * .09f, far = LID_OVER - lid.a;
    lid.held = false;
    if ((to > LID_OVER) == (lid.a > LID_OVER)) return;
    const float w = sqrtf(2 * (far > 0 ? 14000.f : 9800.f) * fabsf(far)) * 1.12f + 60;
    lid.w = far > 0 ? fmaxf(lid.w, w) : fminf(lid.w, -w);
}

// ---------------------------------------------------------------------------
// Sounds. A jingle: time (1/30 s after the one before), half tones above c'', ... , -1

static float two_12(int n) { return powf(2, n / 12.f); }
static void both(float a, float la, float c, float lc) { snd_tone(0, a, la); snd_tone(1, c, lc); }
static void quiet(void) { both(0, 0, 0, 0); tone_end = 0; was_ring = false; }
static void note(int n, float loud) { snd_take(S_BELL, 0, loud, two_12(n) * .397f, .1f); }

static const int8_t j_link[] = {0, 12, 3, 19, 3, 16, 5, 24, -1}, j_home[] = {0, 16, 3, 19, 3, 24, -1}, j_cut[] = {0, 12, 3, 7, -1}, j_free[] = {0, 12, 2, 16, 2, 19, 2, 24, -1},
    j_note[] = {0, 24, 4, 19, 4, 24, -1}, j_got[] = {0, 12, 3, 12, 3, 19, 4, 24, -1}, j_no[] = {0, 3, 3, 2, -1}, j_record[] = {0, 19, 3, 24, 3, 28, 4, 31, -1}, j_start[] = {0, 19, 2, 24, -1}, j_paid[] = {0, 23, 2, 28, -1};

static void play(const int8_t *t) { jingle.tune = t; jingle.at = 0; jingle.wait = t[0] * 8; }
static void sing(void)
{
    if (!jingle.tune || jingle.wait-- > 0) return;
    note(jingle.tune[jingle.at + 1], .55f);
    jingle.at += 2;
    if (jingle.tune[jingle.at] < 0) jingle.tune = NULL;
    else jingle.wait = jingle.tune[jingle.at] * 8 - 1;
}

static void hear(void)
{
    static const struct { uint16_t what; const int8_t *tune; } said[] = {{PZ_LINK, j_link}, {PZ_HOME, j_home}, {PZ_CUT, j_cut}, {PZ_FREE, j_free}, {PZ_NOTE, j_note},
                                                                        {PZ_GOT, j_got}, {PZ_NO, j_no}, {PZ_START, j_start}, {PZ_PAID, j_paid}, {PZ_RECORD, j_record}};
    static const int8_t scale[5] = {12, 14, 16, 19, 21};
    const unsigned z = pocket_sounds(&p);
    if (z)
    {
        for (unsigned i = 0; i < sizeof(said) / sizeof(*said); i++) if (z & said[i].what) play(said[i].tune);
        if (z & PZ_FLAP) snd(S_FLAP, .8f, 1, 0);
        if (z & PZ_PASS) note(scale[p.plane.passed % 5], .28f);
        if (z & PZ_CRASH) snd(S_CRASH, .9f, 1, .1f);
        if (z & PZ_RECORD) jingle.wait = 90;            // after the crash
        if (z & PZ_NOTE) glow = 1;
    }
    if (p.tone != was_ring) { if (p.tone) { both(440, .15f, 480, .15f); tone_end = 0; } else both(0, 0, 0, 0); was_ring = p.tone; }
    const int a = pocket_ask(&p);
    if (a && tune()->valid) { tune_key(a == PA_PAUSE ? TUNE_PAUSE : a == PA_NEXT ? TUNE_NEXT : TUNE_PREV); title_of = 0; }
}

static void dtmf(int i)
{
    static const uint16_t row_[4] = {697, 770, 852, 941}, col[3] = {1209, 1336, 1477};
    both(row_[i / 3], .215f, col[i % 3], .27f);         // the upper one 2 dB louder, as the exchanges asked
    tone_end = clock_ + 26;
}

// ---------------------------------------------------------------------------
// Kept on the card, in a file of its own

static const char *kept_file(void)
{
    static char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/drawer/pocket.dat", card());
    return path;
}
static void keep(void)
{
    if (!started || !p.changed || !toy_card()) return;      // without the card it waits: page_card()
    uint8_t to[POCKET_SAVE];
    char dir[64];
    snprintf(dir, sizeof(dir), "%s_dsimusic/drawer", card());
    mkdir(dir, 0777);
    if (store_save(kept_file(), to, pocket_save(&p, to))) p.changed = false;
}
static void page_card(void) { keep(); }

static void read_clock(void)
{
    static const uint8_t t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y, m, d, h, min, s;
    clock_now(&y, &m, &d, &h, &min, &s);
    const int k = m < 3 ? y - 1 : y;
    pocket_clock(&p, y, m, d, (k + k / 4 - k / 100 + k / 400 + t[(m + 11) % 12] + d) % 7, h, min);
}
static void read_song(void)
{
    static bool played;
    const tune_t *t = tune();
    const uint32_t id = t->valid ? t->id : 1;
    if (id == title_of && t->playing == played) return;
    title_of = id;
    played = t->playing;
    pocket_song(&p, t->valid ? t->title : NULL, t->valid ? t->artist : NULL, t->playing);
}

// ---------------------------------------------------------------------------

static void set_view(int v)
{
    view_ = v;
    b.home = v == HAND ? rot_axis(0, -13) : rot_rest(-27, 13);
    b.homing = true;
}
static bool gaming(void) { return p.screen == PS_PLAY && p.lying && !p.paused && p.pose < 0 && p.plane.state != PLANE_OVER; }
static bool busy(void) { return p.screen == PS_PLAY && p.lying; }       // the button B is a wing then

static void enter(void)
{
    if (!started)
    {
        uint8_t from[POCKET_SAVE];
        const size_t n = toy_card() ? store_load(kept_file(), from, sizeof(from), false) : 0;
        pocket_load(&p, from, (int)n);
        started = true;
    }
    else                                    // it was put down for a while: nothing goes on in the drawer, the open call least of all
    {
        pocket_key(&p, PK_END, true);
        p.screen = PS_IDLE;
        p.message = PM_NONE;
        p.paused = p.by_itself = p.tone = false;
        p.pose = -1;
        p.sounds = 0;
        p.ask = PA_NONE;
    }
    pocket_body(&p, true, false);
    p.pose = -1;
    body_set(&b, rot_rest(-27, 13));
    set_view(TURN);
    b.homing = false;
    lid = (lid_t){LID_OPEN, 0, false, LID_OPEN};
    roll = (roll_t){0, 0, false, 0, 0};
    eye_at(LID_OPEN, &cam[1], &cam[3]);
    cam[0] = 0;
    cam[2] = .5f;
    memset(depth, 0, sizeof(depth));
    under = lit_as = -1;
    lamp = LAMP;
    grab = GRAB_NONE;
    clock_ = tone_end = back_in = 0;
    glow = whirl = 0;
    shown_lying = moving = was_ring = by_button = false;
    jingle.tune = NULL;
    title_of = 0;
    seen_ms = toy_ms();
    lie_lcd_open(pack.data + LIE_ART_AT);
    read_clock();
    read_song();
    p.fresh++;
    snd(S_PLACE, .6f, 1.1f, 0);
}
static void leave(void) { quiet(); keep(); lie_lcd_close(); }

// ---------------------------------------------------------------------------
// Keys

static void press(int i, float lx, float ly)
{
    int k = code[i];
    if (!is_open()) return;
    under = i;
    press_at = clock_;
    lean[0] = clampf(lx, -.6f, .6f);
    lean[1] = clampf(ly, -.6f, .6f);
    if (i == K_RING) k = fabsf(lx) > fabsf(ly) ? (lx > 0 ? PK_RIGHT : PK_LEFT) : ly > 0 ? PK_UP : PK_DOWN;
    toy_read();                             // from now on its own screen is on the upper sheet
    lamp = LAMP;
    snd(S_DOME, busy() ? .55f : .95f, i < 12 ? 1 + (i % 3 - 1) * .03f - (i / 3) * .012f : i == K_OK ? .92f : 1.06f, (i < 12 ? i % 3 - 1 : 0) * .12f);
    if (i < 12 && (p.screen == PS_IDLE || p.screen == PS_DIAL || p.screen == PS_CALL)) dtmf(i);
    if (i == K_CLEAR && p.screen == PS_IDLE) return;        // nothing to take back
    pocket_key(&p, k, true);
    hear();
}
static void release(void)
{
    if (under < 0) return;
    pocket_key(&p, code[under], false);
    snd(S_DOME_UP, busy() ? .4f : .9f, under < 12 ? 1 : 1.06f, 0);
    under = -1;
}
static int find(int x, int y, float *lx, float *ly)
{
    const mt m = toy_mt();
    float px, py, bd = .20f;
    int best = -1;
    if (!is_open() || b.r.m[8] < .3f || !gx_pick(&m, x, y, LIE_KEYZ + .14f, &px, &py)) return -1;
    const float d = hypotf(px, py - DIM_KEYS_RING_Y);
    if (d < DIM_KEYS_RING + .06f) { *lx = px; *ly = py - DIM_KEYS_RING_Y; return d < DIM_KEYS_OK + .10f ? K_OK : K_RING; }
    for (int i = 0; i < K_RING; i++)
    {
        const float dx = fabsf(px - lie_spot[i].x) - lie_spot[i].w, dy = fabsf(py - lie_spot[i].y) - lie_spot[i].h, e = dx > dy ? dx : dy;
        if (e < bd) { bd = e; best = i; *lx = px - lie_spot[i].x; *ly = py - lie_spot[i].y; }
    }
    return best;
}

// The screen by itself: 1 lies down, 0 gets up.
static void turn_to(int lie)
{
    if (roll.held || (lie ? roll.a >= ROLL_LIE : roll.a <= 0)) return;
    if (roll.a <= 0) way = -1;
    roll.drive = lie ? 1 : -1;
    if (view_ == HAND) { set_view(TURN); back_in = SECOND * 7 / 10; }
}
static void lid_push(void)
{
    lid.held = false;
    if (lid.a > LID_OVER) { lid.w = -1500; lid.a = 44; if (view_ == HAND) set_view(TURN); back_in = 0; }
    else { lid.w = 900; lid.a = 46; }
    snd(S_HINGE, .8f, 1, 0);
    toy_read();
}

// ---------------------------------------------------------------------------
// Stylus

static bool on_head(int x, int y, float *lx, float *ly)
{
    const mt m = toy_mt(), a = lid_mt(&m), h = head_mt(&a);
    return gx_pick(&h, x, y, DIM_HEAD_D / 2, lx, ly) && fabsf(*lx) < DIM_HEAD_W / 2 + .3f && fabsf(*ly) < DIM_HEAD_H / 2 + .3f;
}

static void pen(int what, int x, int y)
{
    float lx, ly;
    if (what == PEN_ON)
    {
        on_x = last_x = drag_x = x;
        on_y = last_y = drag_y = y;
        far_ = 0;
        grab = GRAB_NONE;
        const int i = view_ == HAND ? find(x, y, &lx, &ly) : -1;
        // In the air every place is the key in the middle, but for the one that ends it.
        if (gaming()) { if (i == K_END) press(K_END, lx, ly); else press(K_OK, 0, 0); by_button = false; return; }
        if (i >= 0) { press(i, lx, ly); by_button = false; return; }
        if (view_ == TURN)
        {
            const mt m = toy_mt();
            float ex, ey, ez, wx, wy;
            if (is_open() && on_head(x, y, &lx, &ly)) { grab = GRAB_HEAD; return; }
            lid_end(lid.a, &ey, &ez);
            gx_where(&m, 0, ey, ez, &wx, &wy);
            const mt q = lid_mt(&m);
            if (hypotf(wx - x, wy - y) < 24 || (gx_pick(&q, x, y, -.8f, &ex, &ey) && fabsf(ex) < 2.8f && ey > (is_open() ? .6f : 4.2f) && ey < 8.6f)) { grab = GRAB_LID; return; }
        }
        body_down(&b, x, y);
    }
    else if (what == PEN_GO)
    {
        const int far = abs(x - on_x) + abs(y - on_y);
        if (far > far_) far_ = far;
        drag_x = x;
        drag_y = y;
        if (under >= 0) return;
        if (grab == GRAB_HEAD || grab == GRAB_ROLL)
        {
            const mt m = toy_mt(), a = lid_mt(&m);
            float cx, cy;
            gx_where(&a, 0, DIM_HEAD_Y, 0, &cx, &cy);
            const float face = m.m[2][2] < 0 ? -1 : 1;
            if (grab == GRAB_HEAD)
            {
                if (far_ < 5) return;
                // Sideways it is turned, and up or down beside its middle; up or down over the middle it is folded.
                const float rx = on_x - cx, ry = on_y - cy, dx = x - on_x, dy = y - on_y;
                const bool across = fabsf(dx) >= fabsf(dy);
                if (!across && (fabsf(rx) < 14 || fabsf(rx) < fabsf(ry))) { lid_take(on_x, on_y); return; }
                grab = GRAB_ROLL;
                pivot = across && fabsf(ry) < 16 ? ry + 18 : 0;     // straight through the middle: as if above it
                last_x = on_x;
                last_y = on_y;
                whirl = 0;
                roll.held = true;
                roll.hand = roll.a;
                back_in = 0;
                if (roll.a <= 0) way = ((ry - pivot) * dx - rx * dy) * face > 0 ? 1 : -1;
            }
            cy += pivot;
            float rx = last_x - cx, ry = last_y - cy, r2 = rx * rx + ry * ry;
            if (r2 < 18 * 18) { rx = 0; ry = -18; r2 = 18 * 18; }
            const float by = (ry * (x - last_x) - rx * (y - last_y)) / r2 * 57.3f * face * way;
            roll.hand = clampf(roll.hand + by, -6, ROLL_LIE + 6);
            whirl += (by * SECOND - whirl) * .12f;
            last_x = x;
            last_y = y;
            return;
        }
        if (grab == GRAB_LID) { if (far_ > 3) lid_take(on_x, on_y); return; }
        if (grab == GRAB_FOLD) return;
        if (view_ == HAND)
        {
            if (far_ <= 22) return;
            set_view(TURN);                 // taken in the fingers
            b.homing = false;
            back_in = 0;
            body_down(&b, x, y);
        }
        body_move(&b, x, y);
    }
    else
    {
        if (!by_button) release();
        const int had = grab;
        grab = GRAB_NONE;
        if (had == GRAB_FOLD) { lid_free(); return; }
        if (had == GRAB_ROLL)
        {
            roll.held = false;
            const float to = roll.a + clampf(whirl, -700, 700) * .10f;
            if ((to > ROLL_OVER) != (roll.a > ROLL_OVER)) roll.drive = to > ROLL_OVER ? 1 : -1;
            toy_read();
            return;
        }
        const bool tapped = far_ < 6;
        if (had == GRAB_HEAD) { if (tapped && p.screen != PS_PLAY) { toy_read(); turn_to(roll.a < ROLL_OVER); } return; }
        if (had == GRAB_LID) { if (tapped && !is_open()) lid_push(); return; }
        body_up(&b);
        if (view_ == HAND) { b.homing = true; return; }
        if (!tapped) return;
        const mt m = toy_mt();
        if (!is_open()) { if (gx_pick(&m, x, y, 1.2f, &lx, &ly) && fabsf(lx) < 2.7f && ly < .5f && ly > -8.6f) lid_push(); }
        else if (gx_pick(&m, x, y, LIE_KEYZ, &lx, &ly) && fabsf(lx) < 2.5f && ly < 0 && ly > -8.4f) { set_view(HAND); snd(S_DOME_UP, .5f, .7f, 0); }
    }
}

// ---------------------------------------------------------------------------
// Buttons: A the key in the middle, the cross its ring, X the screen (or the
// way out of whatever goes on), Y nearer and further. B is A in the air.

static bool x_ends(void) { return p.screen != PS_IDLE; }

static void keys(unsigned down, unsigned held, unsigned up)
{
    static const uint16_t cross[4] = {KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN};
    static const int8_t aim[4][2] = {{-1, 0}, {1, 0}, {0, 1}, {0, -1}};
    if (!is_open()) { if (down & (KEY_A | KEY_X | KEY_Y)) lid_push(); body_tilt(&b, held); return; }
    const bool ring = view_ == HAND || (p.screen != PS_IDLE && p.screen != PS_PLAY);
    if (down & (KEY_A | (busy() ? KEY_B : 0))) { release(); press(K_OK, 0, 0); by_button = true; }
    else if (down & KEY_X)
    {
        release();
        if (x_ends()) { press(K_END, 0, 0); by_button = true; }
        else { toy_read(); turn_to(roll.a < ROLL_OVER); }
    }
    else if (ring) for (int i = 0; i < 4; i++) if (down & cross[i]) { release(); press(K_RING, aim[i][0] * .8f, aim[i][1] * .8f); by_button = true; break; }
    if (by_button && under >= 0 && !(held & (KEY_A | KEY_B | KEY_X | KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN))) release();
    if (!ring) body_tilt(&b, held);
    if (down & KEY_Y) { release(); back_in = 0; set_view(view_ == HAND ? TURN : HAND); }
    (void)up;
}

// ---------------------------------------------------------------------------
// Time

static void step(void)
{
    body_step(&b);
    clock_++;
    if (lid.held || lid.w != 0 || (lid.a > 0 && lid.a < LID_OPEN))
    {
        const lid_hit_t h = lid_step(&lid, DT);
        moving = true;
        if (h.shut > 60)
        {
            snd(S_LID_SHUT, clampf(h.shut / 1150, .12f, 1), .98f - clampf(h.shut / 9000, 0, .1f), 0);
            body_nod(&b, 0, clampf(h.shut / 700, 0, 1.6f));
            quiet();
        }
        if (h.open > 60)
        {
            snd(S_LID_OPEN, clampf(h.open / 1300, .12f, 1), .96f, 0);
            body_nod(&b, 0, -clampf(h.open / 1100, 0, 1.2f));
            lamp = LAMP;
        }
        if (h.over && lid.held) snd(S_HINGE, .5f, .9f, 0);
        if (!lid.held && lid.a >= LID_OPEN && lid.w > -40) { lid.a = LID_OPEN; lid.w = 0; }
        if (!lid.held && lid.a <= 0 && lid.w <= 0) lid.w = 0;
        if (lid.a < 130 && roll.a > 0 && !roll.held && lid.w <= 0) roll.drive = -1;         // it cannot be shut while its screen lies
    }
    if (!roll_rests(&roll) || roll.drive)
    {
        const float was = roll.a;
        const roll_hit_t h = roll_step(&roll, DT);
        moving = true;
        if (was <= 0 || was >= ROLL_LIE) { if (turning()) { snd(S_CATCH, .3f, 1.25f, 0); snd_in(6, S_TURN, .8f, 1, 0); } }
        const float hard = h.up > h.lie ? h.up : h.lie;
        if (hard > 0)
        {
            snd(S_CATCH, clampf(hard / 700, .15f, 1), h.lie > 0 ? 1 : 1.05f, 0);
            body_nod(&b, 2, way * (h.lie > 0 ? 1 : -1) * clampf(hard / 900, 0, .9f));
            lamp = LAMP;
        }
        if (h.over && roll.held) snd(S_TURN, .5f, 1.2f, 0);
    }
    if (p.pose >= 0 && is_open() && !roll.held && !roll.drive && roll_rests(&roll)) turn_to(p.pose);
    pocket_body(&p, is_open(), roll.a >= ROLL_LIE);
    if (back_in > 0 && roll_rests(&roll) && --back_in == 0 && view_ == TURN) set_view(HAND);
    pocket_step(&p);
    hear();
    sing();
    if (lamp > 0) lamp--;
    if (tone_end && clock_ >= tone_end && !p.tone) { both(0, 0, 0, 0); tone_end = 0; }
    if (tone_end && under >= 0 && under < 12 && clock_ - press_at < 84 && tone_end < clock_ + 2) tone_end = clock_ + 2;    // while it is held
    if (glow > 0) glow -= DT / 6;
}

static void console_shut(void) { release(); quiet(); jingle.tune = NULL; if (p.plane.state == PLANE_FLIES && p.screen == PS_PLAY) p.paused = true; keep(); }

// ---------------------------------------------------------------------------
// A picture

static void screens(void)
{
    static unsigned fresh, turn;
    static int screen;
    static bool rolls;
    turn++;
    if ((turn & 15) == 0) read_clock();
    read_song();
    const bool lying = roll.a > 0 && (roll.a >= ROLL_LIE || shown_lying), other = lying != shown_lying || p.screen != screen;
    const int fast = p.plane.state == PLANE_FLIES || p.plane.state == PLANE_FALLS;
    bool draw_ = other || p.fresh != fresh;
    if (p.screen == PS_PLAY && fast && !p.paused && p.lying) draw_ |= (turn & 1) == 0;
    else if (p.screen == PS_PLAY && p.plane.since < 40) draw_ = true;
    else if (pocket_online(&p) || p.screen == PS_CUT || p.screen == PS_CALL) draw_ |= turn % 5 == 0;
    else if (rolls) draw_ |= turn % 4 == 0;
    if (!draw_ || !is_open() || turning()) return;
    fresh = p.fresh;
    screen = p.screen;
    shown_lying = lying;
    rolls = lie_lcd_draw(&p, lying, (int)(tune()->beat * 255), other);
    if (view_ == TURN || cam[3] > 18) { lie_lcd_shrink(lying); live = true; }
    toy_top();
}

static void lamps(void)                     // the light behind the keys, and the small one below the screen
{
    const bool on = lamp > 0 && is_open();
    const int now_ = (on ? 1 : 0) | (under + 1) << 1;
    if (now_ != lit_as)
    {
        lit_as = now_;
        for (int i = 0; i < LIE_KEY_PAL_N; i++)
        {
            const bool down = i == under;
            gx_word(lie_key_pal[i], LIE_CAPS_TPAL + (on && !down ? 32 : 0));
            gx_word(lie_key_lit[i], 0x8000 | RGB15(6, 6, 6) | (uint32_t)(on ? down ? RGB15(20, 22, 26) : RGB15(12, 13, 15) : down ? RGB15(5, 5, 6) : 0) << 16);
        }
        gx_word(lie_gap_pal[0], LIE_CAPS_TPAL + (on ? 32 : 0));
        gx_word(lie_gap_lit[0], (uint32_t)(on ? RGB15(9, 10, 13) : 0) << 16);
        for (int i = 0; i < LIE_FAR_PAL_N; i++)
        {
            gx_word(lie_far_pal[i], LIE_FIELD_TPAL + (on ? 32 : 0));
            gx_word(lie_far_lit[i], (uint32_t)(on ? RGB15(11, 12, 15) : 0) << 16);
        }
    }
    const bool dark_ = turning() || !is_open();
    for (int i = 0; i < LIE_LCD_INK_N; i++) gx_word(lie_lcd_ink[i], dark_ ? RGB15(3, 3, 4) : RGB15(31, 31, 31));
    const bool money = pocket_online(&p) || p.screen == PS_CUT, blink = (clock_ / 60 & 1) != 0;
    gx_tint(lie_lamp_lit[0], money ? blink ? RGB15(31, 12, 4) : RGB15(8, 2, 1) : glow > 0 && blink ? RGB15(31, 24, 6) : tune()->playing ? RGB15(3, 10 + (int)(tune()->beat * 14), 5) : RGB15(2, 5, 3));
}

static void frame(void)
{
    // A long pause of the picture: a menu lay over it, or the card was busy. Nobody falls out of the sky for that.
    const uint32_t t = toy_ms();
    if (t - seen_ms > 260 && p.screen == PS_PLAY && p.plane.state == PLANE_FLIES && !p.paused) { p.paused = true; p.fresh++; }
    seen_ms = t;
    float to[4] = {0, -4.02f, .3f, 16.6f};
    if (view_ == TURN) { eye_at(lid.a, &to[1], &to[3]); to[2] = .5f; }
    for (int i = 0; i < 4; i++)
    {
        const float d = to[i] - cam[i];
        cam[i] = fabsf(d) < .002f ? to[i] : cam[i] + d * (view_ == TURN ? .14f : .16f);
    }
    if (grab == GRAB_FOLD)
    {
        const float was = lid.hand;
        lid.hand = lid_aim();
        hand_w += ((lid.hand - was) * 60 - hand_w) * .6f;
    }
    for (int i = 0; i < KEYS_N; i++)
    {
        const int want = i == under ? 256 : 0;
        if (depth[i] == want) continue;
        depth[i] += (want - depth[i]) * (want ? 230 : 150) >> 8;
        if (abs(depth[i] - want) < 6) depth[i] = want;
    }
    screens();
    if (p.changed && p.since > SECOND && (p.screen == PS_IDLE || (p.screen == PS_GET && p.owned)) && under < 0 && grab == GRAB_NONE) { keep(); seen_ms = toy_ms(); }
    if (moving) { moving = false; toy_top(); }
}

static void draw(void)
{
    lamps();
    const mt m = toy_mt();
    gx_begin(cam[3], 0, 0);
    mt q, r;
    const bool afar = cam[3] > 21;
    if (cam[3] > 18.5f)
    {
        q = mt_move(b.at[0] + .8f, b.at[1] - 1.6f, -7.5f);
        r = mt_scale(1.15f + roll.a * .002f, .7f + lid.a / LID_OPEN * .72f, 1);
        q = mt_mul(&q, &r);
        gx_part(&q, &lie_part[LIE_SHADOW]);
    }
    gx_part(&m, &lie_part[LIE_BASE]);
    if (afar) { if (lid.a > 12) { q = mt_move(0, 0, LIE_KEYZ); q = mt_mul(&m, &q); gx_part(&q, &lie_part[LIE_PAD]); } }
    else for (int i = 0; i < KEYS_N; i++)
    {
        const float d = depth[i] / 256.f;
        q = mt_move(lie_spot[i].x, lie_spot[i].y, LIE_KEYZ - d * .11f);
        if (depth[i])
        {
            const mt u = mt_turn(1, lean[0] / (lie_spot[i].w + .1f) * 7 * d), v = mt_turn(0, -lean[1] / (lie_spot[i].h + .1f) * 7 * d);
            q = mt_mul(&q, &u);
            q = mt_mul(&q, &v);
        }
        q = mt_mul(&m, &q);
        gx_part(&q, &lie_part[lie_spot[i].part]);
    }
    const mt a = lid_mt(&m);
    gx_part(&a, &lie_part[LIE_ARM]);
    if (cam[3] < 17.5f) return;                 // the head is far above the picture
    q = head_mt(&a);
    gx_part(&q, &lie_part[LIE_HEAD]);
    if (shown_lying && way < 0) { r = mt_turn(2, 180); q = mt_mul(&q, &r); }
    gx_part(&q, &lie_part[shown_lying ? LIE_GLASS_LIE : LIE_GLASS_UP]);
}

static void vblank(void) { if (live && lie_lcd_live()) live = false; }

// ---------------------------------------------------------------------------
// The upper sheet: its screen dot for dot, with the edge of its frame; beside it what the buttons do now, and the bill

enum { FROM_Y = 41, UP_X = 27, LIE_X = 31, FACTS = 154, FACT_W = 88 };
#define INK_(r, g, b) ((uint16_t)(0x8000 | (r) >> 3 | (g) >> 3 << 5 | (b) >> 3 << 10))

static void lcd_show(int x, int w)
{
    gfx_dirty(TOP, x, FROM_Y, w, SMALL_TALL);
    uint16_t *fb = utext_fb(TOP) + FROM_Y * 256 + x;
    for (int y = 0; y < SMALL_TALL; y++) memcpy(fb + y * 256, lie_pix + y * LIE_ROW, w * 2);
}
static void hint(int i, const char *key, const char *what)
{
    const int y = 48 + i * 19;
    row(2 + i * 2, FACTS, y, 13, key, T->accent, LEFT);
    row(3 + i * 2, FACTS + 14, y, FACT_W - 14, what, T->text, LEFT);
}
static void fact(int i, const char *what, const char *value)
{
    row(10 + i * 2, FACTS, 116 + i * 34, FACT_W, what, T->sub, LEFT);
    row(11 + i * 2, FACTS, 130 + i * 34, FACT_W, value, T->text, LEFT);
}
static const char *a_word(void)
{
    switch (p.screen)
    {
    case PS_IDLE: return p.off ? TX("받은 게임", "My games") : TX("TENA 접속", "to TENA");
    case PS_DIAL: return TX("걸기", "Call");
    case PS_HOME: return TX("고르기", "Choose");
    case PS_OFFER: return p.owned ? TX("시작", "Start") : TX("받기", "Get it");
    case PS_GET: return p.owned ? TX("시작", "Start") : "-";
    case PS_BILL: case PS_NOTICE: return TX("닫기", "Close");
    case PS_REST: return TX("받은 게임", "My games");
    case PS_MINE: return p.owned || p.off ? TX("시작", "Start") : "-";
    case PS_PLAY: return TX("눕히기", "Lay down");
    default: return "-";
    }
}

static void top(bool all)
{
    static unsigned shown;
    const uint16_t silver = INK_(206, 210, 220), edge = INK_(140, 146, 160), shine = INK_(238, 240, 246), dark_ = INK_(40, 42, 50), glass = INK_(22, 23, 28);
    const int kind = !is_open() ? 1 : turning() ? 2 : shown_lying ? 4 : 3;
    if (area(0, 14, 46, 1, 1, kind, all))
    {
        // The telephone lies over the sheet: what it covered comes back first.
        if (!all) { fill(TOP, 4, 38, 248, 154, T->bg); panel(TOP, 8, 40, 240, 146); }
        for (int i = 2; i < 14; i++) part(i, 0);
        const int x = kind == 4 ? LIE_X - 11 : UP_X - 9, w = kind == 4 ? SMALL_LYING + 22 : SMALL_UP + 18;
        rrect(TOP, x, 38, w, 153, edge);
        rrect(TOP, x + 1, 39, w - 2, 151, silver);
        rect(TOP, x + 2, 41, 1, 147, shine);
        if (kind != 1) rrect(TOP, x + 5, 39, w - 10, 151, dark_);
        else
        {
            ring2(x + w / 2, 92, 19, 24, edge);
            ring2(x + w / 2, 92, 0, 19, dark_);
            ring2(x + w / 2, 92, 0, 11, INK_(26, 28, 48));
            ring2(x + w / 2 - 4, 87, 0, 3, INK_(120, 130, 176));
            for (int j = 0; j < 4; j++) for (int i = 0; i < 5; i++) rect(TOP, x + w / 2 - 11 + i * 5, 140 + j * 5, 2, 2, dark_);
        }
        if (kind == 2) rect(TOP, UP_X, FROM_Y, SMALL_UP, SMALL_TALL, glass);
        shown = lie_count - 1;
    }
    if (kind > 2 && lie_pix && shown != lie_count)
    {
        shown = lie_count;
        lcd_show(kind == 4 ? LIE_X : UP_X, kind == 4 ? SMALL_LYING : SMALL_UP);
    }
    if (kind == 4) return;
    char t[32];
    hint(0, "A", kind == 1 ? TX("펼치기", "Open it") : a_word());
    hint(1, "X", kind == 1 ? TX("펼치기", "Open it") : p.screen == PS_LINK || p.screen == PS_CUT ? TX("종료 연타!", "END, END!") : x_ends() ? TX("종료", "End") : TX("눕히기", "Lay down"));
    hint(2, "Y", kind == 1 ? TX("펼치기", "Open it") : view_ == HAND ? TX("멀리 보기", "Step back") : TX("글쇠 보기", "The keys"));
    const int won = pocket_won(p.money);
    snprintf(t, sizeof(t), TX("%d,%03d원", "%d,%03d won"), won / 1000, won % 1000);
    if (p.off) fact(0, "TENA", TX("꺼 둠", "off"));
    else fact(0, TX("이번 달 요금", "This month"), t);
    if (p.off || !p.escape) fact(1, "", "");
    else { snprintf(t, sizeof(t), TX("%d.%d초", "%d.%d s"), p.escape / SECOND, p.escape % SECOND * 10 / SECOND); fact(1, TX("빠른 탈출", "Fastest way out"), t); }
}

// ---------------------------------------------------------------------------
// START

static int menu(const char *items[3])
{
    items[0] = is_open() ? TX("접기", "Fold it") : TX("펼치기", "Open it");
    items[1] = p.off ? TX("TENA 켜기", "TENA on") : TX("TENA 끄기", "TENA off");
    return 2;
}
static void chosen(int i)
{
    if (i == 0) { release(); lid_push(); }
    else { pocket_switch(&p, p.off); toast(p.off ? TX("게임은 그냥 있고 요금은 없어요", "The game is simply there, no bill") : TX("가운데 글쇠로 접속해요", "The key in the middle calls it")); keep(); }
    toy_read();
}

static void taste(void) { snd(S_DOME, 1, 1, 0); snd_in(30, S_CATCH, .8f, 1, 0); play(j_link); }
static void forget(void)
{
    leave();
    pocket_new(&p);
    p.changed = true;
    keep();
    enter();
}

const toy_t toy_lie = {
    .id = "lie", .make = LIE_MAKE, .ko = "눕는 전화기", .en = "Lying-screen phone",
    .tip_ko = {"화면|옆으로 밀면 눕는다", "A|가운데 글쇠, TENA", "X · Y|눕히기 · 가까이 보기"},
    .tip_en = {"Screen|push it round", "A|middle key: TENA", "X · Y|lay down · come near"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .dark = console_shut, .top = top, .whole = true,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .card = page_card, .busy = busy};
