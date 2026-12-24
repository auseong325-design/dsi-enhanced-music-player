// Four key switches on a ring: linear, tactile, clicky and double click-bar.
// Every contact of a stroke has its own sound at its own depth. As keys of
// the player they act where the switch closes, not where the finger lands.
#include "toy.h"
#include "gen/keys.h"

enum { MIXED = 0, TRAIL = 40, LEFT_ = 34, TOP_ = 118, WIDE = 200, HIGH = 50 };      // the graph on the upper sheet: 4 mm, 100 gf
static body_t b;
static sw_t sw[4];
static float force[4], lean[4][2], tail, tail_v, glow, flash[4];
static int touch_ = -1, press_x, press_y, last_key, chain_wait, wish = -1;
static bool pad[4], away, b_due;        // b_due: the B key has closed; it counts when it comes up, for holding it puts the toy down
static int strokes;                     // since it was taken: the tips make room for the graph after a few
extern void toy_read(void) __attribute__((weak));
static unsigned ticks;
typedef struct { uint8_t x, y; } spot_t;
static spot_t trail[TRAIL];
static unsigned trail_n, trail_shown;
static struct { uint8_t mix, slow, music, dark; } keep;     // dark: the lamps are off
static const uint16_t button[4] = {KEY_Y, KEY_X, KEY_B, KEY_A};     // from left to right

static int kind(int i) { return keep.mix == MIXED ? i : keep.mix - 1; }
static float key_x(int i) { return (i - 1.5f) * KEYS_PITCH; }
static mt toy_mt(void) { return body_mt(&b, -.95f, -.15f, 0); }

static void enter(void)
{
    if (keep.mix > SW_KINDS) keep.mix = MIXED;
    body_set(&b, rot_rest(-46, -5));
    memset(sw, 0, sizeof(sw));
    memset(force, 0, sizeof(force));
    memset(lean, 0, sizeof(lean));
    memset(pad, 0, sizeof(pad));
    memset(flash, 0, sizeof(flash));
    memset(trail, 0, sizeof(trail));
    touch_ = wish = -1;
    last_key = 0;
    tail = tail_v = glow = 0;
    chain_wait = 0;
    away = b_due = false;
    strokes = 0;
    snd(S_RING, .8f, 1, .4f);
    snd(S_PLACE, .6f, 1.2f, 0);
}

static int find(int x, int y, float *lx, float *ly)
{
    const mt m = toy_mt();
    if (b.r.m[8] < .25f) return -1;
    for (int pass = 0; pass < 2; pass++)                    // the top of the cap first, then its foot
        if (gx_pick(&m, x, y, pass ? .75f : 1.45f, lx, ly))
            for (int i = 0; i < 4; i++)
            {
                const float dx = *lx - key_x(i);
                if (fabsf(dx) < .9f && *ly > (pass ? -1.05f : -.95f) && *ly < .98f) { *lx = dx; return i; }
            }
    return -1;
}

static void pen(int what, int x, int y)
{
    float lx = 0, ly = 0;
    if (what == PEN_ON)
    {
        const int i = find(x, y, &lx, &ly);
        if (i < 0) { body_down(&b, x, y); return; }
        touch_ = last_key = i;
        press_x = x;
        press_y = y;
        force[i] = keep.slow ? 8 : 172;
        lean[i][0] = lx;
        lean[i][1] = ly;
    }
    else if (what == PEN_GO)
    {
        if (touch_ < 0) { body_move(&b, x, y); return; }
        if (keep.slow) { force[touch_] = clampf(8 + (y - press_y) * 1.9f, 1, 200); return; }
        const int i = find(x, y, &lx, &ly);
        if (i >= 0 && i != touch_ && abs(x - press_x) >= 10)        // a finger that slides over the row
        {
            if (!pad[touch_]) force[touch_] = 0;
            touch_ = last_key = i;
            force[i] = 150;
            press_x = x;
        }
        if (i == touch_) { lean[i][0] = lx; lean[i][1] = ly; }
    }
    else
    {
        if (touch_ >= 0 && !pad[touch_]) force[touch_] = 0;
        touch_ = -1;
        body_up(&b);
    }
}

static void act(int i)                      // what a key of the player does
{
    flash[i] = 1;
    if (i == 3) wish = STUDIO_STICKY;       // another page opens after this picture, see frame()
    else if (tune()->valid) tune_key(i == 0 ? TUNE_PAUSE : i == 1 ? TUNE_PREV : TUNE_NEXT);
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    body_tilt(&b, held);
    for (int i = 0; i < 4; i++)
    {
        const bool on = (down | (pad[i] ? held : 0)) & button[i];       // not the press that chose a line of the menu
        if (on && !pad[i]) { force[i] = keep.slow ? 8 : 190; lean[i][0] = lean[i][1] = 0; last_key = i; }
        if (!on && pad[i] && touch_ != i) force[i] = 0;
        if (!on && pad[i] && b_due && button[i] == KEY_B) { b_due = false; if (up & KEY_B) act(i); }     // not when it was taken from the finger
        pad[i] = on;
    }
}

static void hear(int i, unsigned e)
{
    static const uint8_t bottom[4] = {S_LIN_DOWN, S_TAC_DOWN, S_CLK_DOWN, S_CLK_DOWN}, above[4] = {S_LIN_UP, S_TAC_UP, S_CLK_UP, S_CLK_UP};
    const int k = kind(i);
    const float pan = (i - 1.5f) * .22f, v = fabsf(sw[i].v), base = 1 + (i - 1.5f) * .018f;
    if (e & SW_TOUCHED) snd(S_TOUCH, .5f, base, pan);
    if (e & SW_SNAPPED)
    {
        if (k == SW_CLICKY) snd(S_CLK_SNAP, 1, base, pan);
        if (k == SW_BAR) snd(S_BAR_SNAP, 1, base, pan);
        if (keep.music) { if (pad[i] && button[i] == KEY_B) b_due = true; else act(i); }
    }
    if (e & SW_RETURNED)
    {
        if (k == SW_CLICKY) snd(S_CLK_BACK, 1, base, pan);
        if (k == SW_BAR) snd(S_BAR_BACK, 1, base * 1.04f, pan);
    }
    if (e & SW_BOTTOM)
    {
        snd(bottom[k], clampf(.10f + v / 185, 0, 1), (k == SW_BAR ? .94f : 1) * base, pan);
        if (v > 150) tail_v += (i - 1.5f) * 6 + 9;
    }
    if ((e & SW_TOP) && ++strokes == 6 && toy_read) toy_read();
    if (e & SW_TOP) snd(above[k], clampf(.15f + v / 95, 0, 1), (k == SW_BAR ? .96f : 1) * base, pan);
}

static void step(void)
{
    body_step(&b);
    ticks++;
    for (int i = 0; i < 4; i++)
    {
        // A button knows no pressure: held in the slow way, it presses harder and harder.
        if (keep.slow && pad[i] && force[i] < 200) force[i] += 1.75f;
        if (sw[i].x <= 0 && force[i] <= 0) continue;        // at rest
        const unsigned e = sw_step(&sw[i], kind(i), force[i], DT);
        if (e) hear(i, e);
    }
    if ((ticks & 3) == 0)                                   // the way of the last key through its curve
    {
        const sw_t *s = &sw[last_key];
        const float f = force[last_key];
        const float now_ = s->x <= .01f && f <= 0 ? 0 : keep.slow && f > 0 && s->x < 4 ? clampf(f, 0, 98) : clampf(sw_force(kind(last_key), s->x, s->v >= 0), 0, 98);
        const spot_t p = {(uint8_t)(s->x * (WIDE / 4)), (uint8_t)(now_ * .5f)}, *was = &trail[(trail_n + TRAIL - 1) % TRAIL];
        if (p.x || p.y || was->x || was->y || trail[trail_n % TRAIL].x) trail[trail_n++ % TRAIL] = p;
    }
    // The ring swings behind and rings when it is shaken.
    const float a = -tail * 160 - tail_v * 5 + b.acc[0] * .9f - b.w[2] * 30 + b.w[0] * 18;
    tail_v += a * DT;
    tail += tail_v * DT;
    if (fabsf(tail) > 28)
    {
        tail = tail > 0 ? 28 : -28;
        if (fabsf(tail_v) > 60 && chain_wait <= 0) { snd(S_RING, clampf(fabsf(tail_v) / 420, .15f, 1), 1, .5f); chain_wait = 26; }
        tail_v *= -.4f;
    }
    if (chain_wait > 0) chain_wait--;
}

static uint16_t warm(float k)               // the lamp: a warm white
{
    const int v = (int)(clampf(k, 0, 1) * 31);
    return RGB15(v, v * 26 >> 5, v * 17 >> 5);
}

static void frame(void)
{
    if (wish >= 0)
    {
        // The other page takes this one's place at once: nothing of the toy is there any more after this,
        // unless the page does not open; then the keys stay in the hand.
        const int page = wish;
        wish = -1;
        toy_top();
        if (toy_card()) toy_go(page, NULL);
        else toy_no_card();
        if (away) return;
    }
    const tune_t *t = tune();
    const float want = keep.dark ? 0 : t->playing ? .22f + t->level * .55f + t->beat * .12f : .22f;
    glow += (want - glow) * (want > glow ? .35f : .10f);
    // Light from below: it colours the walls of the caps and shines through the signs a little.
    for (int i = 0; i < 4; i++)
    {
        const float k = keep.dark ? 0 : glow + flash[i] * .4f;
        flash[i] *= .9f;
        gx_word(keys_cap_lit[2 * i], 0x8000 | RGB15(11, 11, 11) | (uint32_t)warm(k * .30f) << 16);
        gx_word(keys_front_lit[i], 0x8000 | RGB15(11, 11, 11) | (uint32_t)warm(k * .30f) << 16);
        gx_word(keys_cap_lit[2 * i + 1], (uint32_t)warm(k * .55f) << 16);
        gx_word(keys_top_lit[i], 0x8000 | RGB15(6, 6, 6) | (uint32_t)warm(k * .12f) << 16);
        gx_word(keys_top_pal[i], KEYS_FACE_TPAL + (keep.music ? 32 : 0));
    }
    gx_word(keys_led_lit[0], (uint32_t)warm(glow * 1.2f) << 16);
    gx_word(keys_glow_ink[0], warm(.25f + glow * .75f));
    if (trail_n != trail_shown && (ticks & 7) < 5) toy_top();
}

static void draw(void)
{
    if (away) return;
    gx_begin(19.1f, 0, 0);
    const mt m = toy_mt(), s = mt_move(b.at[0], b.at[1] - 1.1f, -2.6f);
    gx_part(&s, &keys_part[KEYS_SHADOW]);
    gx_part(&m, &keys_part[KEYS_FRAME]);
    const mt t = mt_move(4.25f, 0, -.4f), r = mt_turn(2, tail), back = mt_move(-4.25f, 0, .4f), y = mt_turn(1, tail * .6f);
    mt q = mt_mul(&m, &t);
    q = mt_mul(&q, &r);
    q = mt_mul(&q, &y);
    q = mt_mul(&q, &back);
    gx_part(&q, &keys_part[KEYS_CHAIN]);
    const bool above = b.r.m[8] > 0;
    for (int i = 0; i < 4; i++)
    {
        if (glow > .03f && above)
        {
            q = mt_move(key_x(i), 0, .03f);
            q = mt_mul(&m, &q);
            gx_part(&q, &keys_part[KEYS_GLOW]);
        }
        // Off the middle the cap leans on its stem, most at the top of the stroke.
        const float loose = sw[i].x > .02f ? 3.2f - sw[i].x * .35f : 0;
        mt p = mt_move(key_x(i), 0, .62f + .40f - sw[i].x * .1f);
        const mt a = mt_turn(1, lean[i][0] * loose), c = mt_turn(0, -lean[i][1] * loose);
        p = mt_mul(&m, &p);
        p = mt_mul(&p, &a);
        p = mt_mul(&p, &c);
        gx_part(&p, &keys_part[KEYS_CAP0 + i]);
        gx_part(&p, &keys_part[KEYS_STEM0 + kind(i)]);
    }
}

static const char *kind_word(int k)
{
    static const char *const ko[SW_KINDS] = {"매끈한 것", "걸리는 것", "딸깍이는 것", "양쪽으로 딸깍"}, *const en[SW_KINDS] = {"linear", "tactile", "clicky", "click both ways"};
    return language_en ? en[k] : ko[k];
}

static void top(bool all)
{
    static uint8_t curve[2][WIDE / 2];       // of the kind that is shown, one point for two columns
    static int curve_of = -1;
    const int k = kind(last_key);
    if (k != curve_of)
    {
        curve_of = k;
        for (int d = 0; d < 2; d++)
            for (int x = 0; x < WIDE / 2; x++) curve[d][x] = (uint8_t)(clampf(sw_force(k, x * (8.f / WIDE), d == 0), 0, 98) * .5f);
    }
    const uint16_t grid = blend(T->panel, T->line, 170), faint = blend(T->panel, T->sub, 130), strong = T->text;
    if (area(0, LEFT_, TOP_, WIDE + 1, HIGH + 1, hi(trail_n * 8 + k, keep.slow | language_en << 1), all))
    {
        for (int i = 0; i <= 4; i++) rect(TOP, LEFT_ + i * WIDE / 4, TOP_, 1, HIGH + 1, grid);
        for (int f = 0; f < 100; f += 30) rect(TOP, LEFT_, TOP_ + HIGH - f / 2, WIDE + 1, 1, grid);
        for (int d = 1; d >= 0; d--)        // on the way back it is lighter
            for (int x = 0, was = curve[d][0]; x < WIDE / 2; x++)
            {
                const int v = curve[d][x], low = v < was ? v : was, up = v < was ? was : v;
                rect(TOP, LEFT_ + x * 2, TOP_ + HIGH - up, 2, up - low + 1, d ? faint : strong);
                was = v;
            }
        for (unsigned i = 0; i < TRAIL; i++)
        {
            const spot_t s = trail[(trail_n + i) % TRAIL];
            if (s.x) rect(TOP, LEFT_ + s.x - 1, TOP_ + HIGH - s.y - 1, 2, 2, T->accent);
        }
        const spot_t s = trail[(trail_n + TRAIL - 1) % TRAIL];
        ring2(LEFT_ + 3 + s.x * (WIDE - 6) / WIDE, TOP_ + HIGH - 3 - s.y * (HIGH - 6) / HIGH, 0, 3, T->accent);
        char t[64];
        snprintf(t, sizeof(t), "%s · %s", kind_word(k), keep.slow ? TX("천천히", "slowly") : TX("톡", "a tap"));
        label(TOP, LEFT_ + 4, TOP_ + 1, WIDE - 16, t, T->accent, RIGHT);
        trail_shown = trail_n;
    }
    row(1, 14, TOP_ - 2, 19, "gf", T->sub, LEFT);
    row(2, 14, TOP_ + HIGH - 37, 19, "60", T->sub, LEFT);
    row(3, 14, TOP_ + HIGH - 21, 19, "30", T->sub, LEFT);
    char t[48];
    const int d = (int)(sw[last_key].x * 10 + .5f);
    snprintf(t, sizeof(t), "%d.%d mm", d / 10, d % 10);
    row(4, 34, 169, 56, t, d ? T->text : T->sub, LEFT);
    // Where the contact closes, and what the key would do there.
    snprintf(t, sizeof(t), TX("%s mm에서 닿음", "closes at %s mm"), k == SW_BAR ? "1.5" : "2.0");
    static const char *const ko[4] = {"재생 · 멈춤", "앞 곡", "다음 곡", "메모 쓰기"}, *const en[4] = {"play, pause", "previous", "next", "write a note"};
    row(5, 94, 169, 140, keep.music ? language_en ? en[last_key] : ko[last_key] : t, sw[last_key].snapped ? T->accent : T->sub, RIGHT);
}

// ---------------------------------------------------------------------------
// START

static void picked(int i)
{
    if (i < 0) return;
    if (i < 5) { keep.mix = i; snd(S_TRAY, .5f, 1.2f, 0); }
    else { keep.slow = !keep.slow; snd(S_TOUCH, 1, 1, 0); }
    b.homing = true;
    toy_changed();
}

static int menu(const char *items[3])
{
    items[0] = keep.music ? TX("소리만 내기", "Only the clicks") : TX("노래 단추로", "Work the music");
    items[1] = keep.dark ? TX("불빛 켜기", "Light on") : TX("불빛 끄기", "Light off");
    items[2] = TX("글쇠 고르기", "Choose switches");
    return 3;
}

static void chosen(int i)
{
    if (i == 0) { keep.music = !keep.music; b.homing = true; snd(S_TRAY, .5f, 1.1f, 0); }
    else if (i == 1) keep.dark = !keep.dark;
    else
    {
        static const char *items[6];
        items[0] = TX("넷 다 다르게", "All different");
        for (int k = 0; k < SW_KINDS; k++) items[1 + k] = kind_word(k);
        items[5] = keep.slow ? TX("톡 누르기", "Press with a tap") : TX("천천히 누르기", "Press slowly");
        ask(TX("글쇠 고르기", "Choose switches"), items, 6, picked);
        return;
    }
    toy_changed();
}

static void taste(void) { snd(S_CLK_SNAP, 1, 1, 0); snd_in(4, S_CLK_DOWN, 1, 1, 0); snd_in(30, S_CLK_UP, .8f, 1, 0); }
static void leave(void) { away = true; }
static void forget(void) { memset(&keep, 0, sizeof(keep)); enter(); }

const toy_t toy_keys = {
    .id = "keys", .make = KEYS_MAKE, .ko = "글쇠 고리", .en = "Key ring",
    .tip_ko = {"글쇠|깊이마다 다른 소리", "Y X B A|왼쪽부터 네 글쇠", "B 꾹|내려놓기"},
    .tip_en = {"Keys|a sound at every depth", "Y X B A|the four, left to right", "Hold B|put it down"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep), .b_is_key = true};
