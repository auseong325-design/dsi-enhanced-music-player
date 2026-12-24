// A paper pinwheel on a stick. The wind comes from the hand that waves it, a
// finger, the mouth (the microphone listens while the toy is out, and nothing
// is kept) and, a little, from the loud places of the song. How it turns: phys_pinwheel.c.
// The vanes are drawn here: paper bends along one curve, which comes ready
// from the maker as folded and as pressed together by speed.
#include "toy.h"
#include "phys_pinwheel.h"
#include "gen/pinwheel.h"

// From studio/voice.h, which cannot stand beside phys.h: both know a reel_t.
bool mic_start(int gain);
int mic_read(int16_t *out, int max);
bool mic_dead(void);
void mic_stop(void);

enum { ROWS = 2, TRACE = 50, R1 = (int)(PINWHEEL_R * 2048) };
static body_t b;
static wheel_t wheel;
static blow_t ear;
static loose_t axle;                    // the wheel has 3 mm of play along its pin
static bool hand, listens, wanted;       // wanted: not switched off in the menu
static float wind, wave, fan, breeze, gone, per, view, flex, phase;
static int clock_, last_flap;
static enum { EAR_OPEN, EAR_LENT, EAR_NO_ROOM, EAR_DEAF } ear_is;
static int again, tries;                // pictures until the microphone is tried (again)
static uint8_t trace[TRACE], trace_at;  // how fast it was, 0..36, five times a second
static struct { float best; uint32_t turns; uint8_t used, paper, straw, keen; } keep;       // keen: blow_t

static const struct { uint32_t tex[4], pal[4], blur, blur_pal; const char *ko, *en; } paper[PINWHEEL_PAPERS] = {
    {{PINWHEEL_FOUR0_TEX, PINWHEEL_FOUR1_TEX, PINWHEEL_FOUR2_TEX, PINWHEEL_FOUR3_TEX}, {PINWHEEL_FOUR0_TPAL, PINWHEEL_FOUR1_TPAL, PINWHEEL_FOUR2_TPAL, PINWHEEL_FOUR3_TPAL},
     PINWHEEL_FOUR_BLUR_TEX, PINWHEEL_FOUR_BLUR_TPAL, "네 가지 색", "four colours"},
#define ONE(N, ko, en) {{PINWHEEL_##N##0_TEX, PINWHEEL_##N##0_TEX, PINWHEEL_##N##0_TEX, PINWHEEL_##N##0_TEX}, {PINWHEEL_##N##0_TPAL, PINWHEEL_##N##0_TPAL, PINWHEEL_##N##0_TPAL, PINWHEEL_##N##0_TPAL}, \
     PINWHEEL_##N##_BLUR_TEX, PINWHEEL_##N##_BLUR_TPAL, ko, en}
    ONE(DOTS, "물방울무늬", "dots"), ONE(LINES, "줄무늬", "stripes"), ONE(CHECK, "체크무늬", "check")};

static mt toy_mt(void) { return body_mt(&b, 0, .55f, 0); }

static void home(void)
{
    const rot_t rest = rot_rest(-13, -24), lean = rot_axis(2, 8);
    b.home = rot_mul(&rest, &lean);
}

static void ear_shut(int why, int pictures)
{
    if (listens) mic_stop();
    if (listens || ear_is != why) toy_top();
    listens = false;
    ear_is = why;
    again = pictures;
    ear.wind = ear.loud = 0;
}

// How loud it is there: 3 dB a bar.
static int ear_bars(void)
{
    int n = 0;
    for (float v = 90; listens && n < 14 && ear.loud > v; v *= 1.4142f) n++;
    return n;
}

// Once for every picture. The microphone is never given up for long: no matter
// what stopped it, it is opened again.
static void ear_step(void)
{
    if (!wanted) return;
    if (!toy_mic()) { ear_shut(EAR_LENT, 30); return; }
    if (!listens)
    {
        if (again > 0) { again--; return; }
        if (!mic_start(BLOW_GAIN)) { ear_shut(EAR_NO_ROOM, 240); return; }
        ear = (blow_t){.keen = keep.keen};
        listens = true;
        if (ear_is != EAR_DEAF) ear_is = EAR_OPEN;      // that is to be heard first
        toy_top();
        return;
    }
    static int16_t pcm[256];
    int n;
    for (int i = 0; i < 10 && (n = mic_read(pcm, 256)) > 0; i++) blow_feed(&ear, pcm, n);
    if (mic_dead()) ear_shut(EAR_DEAF, 120 << (tries < 5 ? tries++ : 5));
    else if (ear.heard > 1 && ear_is != EAR_OPEN) { ear_is = EAR_OPEN; tries = 0; toy_top(); }
    static int turn, was;
    if (++turn >= 5)
    {
        const int now = ear_bars() + (ear.on ? 32 : 0);
        turn = 0;
        if (now != was) { was = now; toy_top(); }
    }
}

static void enter(void)
{
    body_set(&b, rot_id());
    home();
    b.r = b.home;
    if (keep.paper >= PINWHEEL_PAPERS) keep.paper = 0;
    keep.straw = keep.straw == 1;
    if (keep.keen > 2) keep.keen = 0;
    if (!(keep.best >= 0 && keep.best < 30)) keep.best = 0;
    wheel = (wheel_t){.a = .4f, .w = 7};            // it has just been carried here
    axle = (loose_t){{0}, {0}};
    hand = listens = false;
    wanted = true;
    ear = (blow_t){0};
    ear_is = EAR_OPEN;
    again = 12;                                     // the picture first
    tries = 0;
    wind = wave = fan = breeze = gone = per = flex = phase = 0;
    view = wheel.a;
    clock_ = last_flap = 0;
    memset(trace, 0, sizeof(trace));
    snd(S_PAPER, .7f, 1, 0);
}

static void leave(void)
{
    ear_shut(EAR_OPEN, 0);
    toy_changed();
}

static bool on_wheel(int x, int y, float *a, float *r)
{
    const mt m = toy_mt();
    float lx, ly;
    if (fabsf(b.r.m[8]) < .3f || !gx_pick(&m, x, y, .5f, &lx, &ly)) return false;
    *r = lx * lx + ly * ly;
    *a = -atan2f(ly, lx);
    return true;
}

static void let_go(void)
{
    if (!hand) return;
    const bool led = wheel.caught;
    hand = false;
    wheel_lift(&wheel);
    if (led && fabsf(wheel.w) > 6) snd(S_SLAP, clampf(fabsf(wheel.w) * .014f, .1f, .8f), 1.15f, .1f);
}

static void pen(int what, int x, int y)
{
    float a, r;
    if (what == PEN_ON)
    {
        const mt m = toy_mt();
        float px, py;
        gx_where(&m, 0, 0, 1.1f, &px, &py);
        if ((px - x) * (px - x) + (py - y) * (py - y) < 60)         // the bead: seen from the front again
        {
            b.homing = true;
            snd(S_TICK, .5f, .9f, 0);
        }
        else if (on_wheel(x, y, &a, &r) && r < 36)
        {
            hand = true;
            wheel_touch(&wheel, a);
            if (fabsf(wheel.w) < 3) snd(S_PAPER, .3f, 1.2f, 0);
        }
        else body_down(&b, x, y);
    }
    else if (what == PEN_GO)
    {
        if (!hand) { body_move(&b, x, y); return; }
        if (!on_wheel(x, y, &a, &r) || r > 58) let_go();    // off its edge: flicked
        else if (r > .3f) wheel_drag(&wheel, a);
    }
    else { let_go(); body_up(&b); }
}

static void flick(void)
{
    let_go();
    wheel.w = clampf(wheel.w + 17 + 4 * toy_random(), -60, 75);
    body_nod(&b, 1, -.5f);
    snd(S_SLAP, .7f, 1, .1f);
}

static void next_paper(void)
{
    keep.paper = (keep.paper + 1) % PINWHEEL_PAPERS;
    snd(S_PAPER, .9f, 1, 0);
    toy_changed();
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    (void)up;
    const unsigned cross = held & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN);
    body_tilt(&b, held);
    fan += ((cross ? 1.3f : 0) - fan) * .08f;           // the arm that turns it also carries it through the air
    if (down & (KEY_A | KEY_X)) flick();
    if (down & KEY_Y) next_paper();
}

static void step(void)
{
    body_step(&b);
    clock_++;
    const float *m = b.r.m;
    if (!(clock_ & 3))
    {
        // It goes through the air at the end of its stick: 14 cm from the hand. b.v is in cm/s.
        const float go = (b.v[0] * m[2] + b.v[1] * m[5]) * .014f + (b.w[0] * m[0] + b.w[1] * m[3] + b.w[2] * m[6]) * .15f;
        const tune_t *t = tune();
        const float want = t->playing ? clampf((t->level - .22f) * 1.15f, 0, .62f) + clampf(t->level - .3f, 0, .5f) * t->beat * .6f : 0;
        breeze += (want - breeze) * (want > breeze ? .05f : .02f);
        wave += (go + b.jolt * .07f - wave) * .22f;
        // The mouth is in front of the console, however the wheel is held.
        const float face = m[8] < 0 ? (m[8] < -.6f ? m[8] : -.6f) : m[8] > .6f ? m[8] : .6f;
        wind = clampf(wave + fan + ear.wind * face + breeze * m[8], -5, 5);
    }
    const float before = wheel.w;
    const wheel_hit_t hit = wheel_step(&wheel, wind, b.pull[0] * .00102f, -b.pull[1] * .00102f, DT);
    const float w = fabsf(wheel.w);
    gone += wheel.w * DT;
    if (hit.turned && keep.turns < 99999999) keep.turns++;
    // Every vane beats the air at the stick; from 30 a second on they run together.
    if (hit.stick && w > 1.6f && clock_ - last_flap >= 8)
    {
        last_flap = clock_;
        snd(S_FLAP, clampf(.05f + w * .013f, 0, .5f) * (w > 40 ? .5f : 1), .92f + clampf(w * .006f, 0, .4f), .08f);
    }
    if (hit.slap > 0) snd(S_SLAP, clampf(.12f + hit.slap * .022f, 0, 1), 1, .1f);
    // Along its pin it falls from the stick against the bead and back.
    static const float room[3] = {.012f, .012f, .13f};
    const float pull[3] = {0, 0, b.pull[2] - wind * 700};
    const float knock = loose_step(&axle, pull, room, .25f, DT);
    static int last_tick;
    if (knock > 5 && (unsigned)(clock_ - last_tick) > 24)
    {
        last_tick = clock_;
        snd(S_TICK, clampf((knock - 3) * .03f, .04f, .7f), 1, 0);
    }
    else if (before * wheel.w < 0 && !hand) snd(S_TICK, .1f, .9f, 0);          // it swings back
}

static void frame(void)
{
    ear_step();
    // What the display can show: a wheel of four vanes that goes further than an eighth of a turn from one
    // picture to the next would seem to stand or to turn back. Drawn, it never goes further than .28 radians.
    const float d = clampf(gone, -.28f, .28f);
    per += (fabsf(gone) - per) * .35f;
    gone = 0;
    view += d;
    float off = wheel.a - view;
    while (off > 3.14159f) off -= 6.28319f;
    while (off < -3.14159f) off += 6.28319f;
    if (per < .2f) view += off * (per < .02f && fabsf(off) < .02f ? 1 : .25f);
    if (view > 6.28319f) view -= 6.28319f;
    if (view < 0) view += 6.28319f;
    flex += (clampf(per * 1.5f + fabsf(wind) * .10f, 0, 1.1f) - flex) * .2f;
    phase += .3f + clampf(per * 2, 0, .9f);
    if (phase > 6.28319f) phase -= 6.28319f;
    const float w = fabsf(wheel.w), whirr = clampf((w - 26) * .025f, 0, .85f), air = clampf((ear.wind - .3f) * .16f + (fabsf(wave) - .5f) * .3f, 0, .75f);
    snd_loop(0, S_WHIRR, whirr, clampf(w * .021f, .6f, 1.7f));      // 30 flaps a second at w = 47
    snd_loop(1, S_WHOOSH, air, .85f + air * .4f);
    static int slow;
    if (w > keep.best * 6.2832f) keep.best = w / 6.2832f;
    if (++slow >= 12)
    {
        slow = 0;
        trace_at = (trace_at + 1) % TRACE;
        trace[trace_at] = (uint8_t)clampf(w * .8f, 0, 36);
    }
}

// ---- Drawing
static int16_t bent[PINWHEEL_POINTS][4];        // x, z, normal, now

static inline void dot(int u, int v)            // a place in a picture, 1/16 of its dots
{
#ifndef MUSIC_UI_TEST
    GFX_TEX_COORD = (uint32_t)u | (uint32_t)v << 16;
#else
    (void)u; (void)v;
#endif
}

// One vane. by: which of its points (2 = every second one). flap: how far its free corner stands up, 1/2048 cm.
static void vane(const mt *m, int k, uint32_t attr, int by, int flap, bool front)
{
    for (int pass = 0; pass < 2; pass++)
    {
        const bool print = pass ? front : !front;       // nearest first: translucent paper covers what comes later
        const int sg = print ? 1 : -1, z0 = print ? 0 : -6;
        if (!pass) gx_image(m, attr, 0x7FFF, 0, paper[keep.paper].tex[k], paper[keep.paper].pal[k]);
        for (int r = 0; r < ROWS; r++)
        {
            gx_strip(QUAD_STRIP);
            for (int j = 0; j < PINWHEEL_POINTS; j += by)
            {
                const int i = front ? PINWHEEL_POINTS - 1 - j : j, u = pinwheel_rest[i].at[0], x = bent[i][0], z = bent[i][1] + z0, long_ = R1 - u;
                nrmi(bent[i][2] * sg, 0, bent[i][3] * sg);
                // Going outwards the printed side needs its far row first.
                for (int e = 0; e < 2; e++)
                {
                    const int t = r + (e ^ (print != front)), v = t == 0 ? 0 : t == ROWS ? long_ : long_ * 9 >> 4;
                    const int tu = u * 181 >> 11, tv = v * 181 >> 11;       // 11.3 dots a centimetre, in sixteenths
                    if (print) dot(16 + tu, 16 + tv);
                    else dot(992 - tu, 992 - tv);
                    vtxi(x, v, z + ((v >> 6) * (v >> 6) * flap >> 15));
                }
            }
            gx_done();
        }
    }
}

static void wheel_at(const mt *toy, float a, uint32_t attr, int by, bool front)
{
    const int amp = (int)(clampf(fabsf(wind) * 55 + per * 420, 0, 330));
    for (int k = 0; k < 4; k++)
    {
        const mt t = mt_turn(2, 90 * k - a * 57.29578f), m = mt_mul(toy, &t);
        const int flap = amp ? (sinLerp((int)(phase * 5215.19f) + k * 11000) * amp >> 12) : 0;
        vane(&m, k, attr, by, flap, front);
    }
}

static void blur_disc(const mt *m, int alpha)
{
    enum { N = 16 };
    gx_image(m, GLASSY(alpha, 58), 0x7FFF, RGB15(5, 5, 5), paper[keep.paper].blur, paper[keep.paper].blur_pal);
    gx_strip(QUAD_STRIP);
    nrmi(0, 60, b.r.m[8] < 0 ? -505 : 505);
    for (int i = 0; i <= N; i++)
    {
        const int c = cosLerp(i * 32768 / N), s = sinLerp(i * 32768 / N);
        texel(0, 4);
        vtxi(0, 0, 1700);
        texel(31.5f, 4);
        vtxi(c * R1 >> 12, s * R1 >> 12, 420);
    }
    gx_done();
}

static void draw(void)
{
    gx_begin(33, 0, 0);
    const mt toy = toy_mt(), floor = mt_move(b.at[0] + 1.1f, b.at[1] - 1.0f, -4.6f), lean = mt_turn(2, 8), low = mt_move(0, -8.5f, 0);
    mt q = mt_mul(&floor, &lean);
    gx_part(&floor, &pinwheel_part[PINWHEEL_SHADOW]);
    q = mt_mul(&q, &low);
    gx_part(&q, &pinwheel_part[PINWHEEL_SHADOW_STICK]);
    gx_part(&toy, &pinwheel_part[keep.straw ? PINWHEEL_STRAW : PINWHEEL_WOOD]);
    gx_part(&toy, &pinwheel_part[PINWHEEL_PIN]);
    gx_part(&toy, &pinwheel_part[PINWHEEL_SPACER]);

    const int f = (int)(flex * 256);
    for (int i = 0; i < PINWHEEL_POINTS; i++)
        for (int k = 0; k < 4; k++) bent[i][k] = pinwheel_rest[i].at[k + 1] + ((pinwheel_full[i].at[k + 1] - pinwheel_rest[i].at[k + 1]) * f >> 8);
    const bool front = b.r.m[8] >= 0;
    const mt slid = mt_move(axle.p[0], axle.p[1], axle.p[2]), on = mt_mul(&toy, &slid);
    // Slow: one sharp wheel. Faster: it fades into its own disc, with a few faint copies spread over the way
    // it made during the picture, as the eye sees it.
    const float soft = clampf((per - .11f) * 2.4f, 0, 1);
    if (soft <= 0) { wheel_at(&on, view, SOLID, 1, front); return; }
    const uint32_t part = 3u | 2u << 6 | 1u << 13;
    const float way = clampf(per, 0, 1.18f) * (wheel.w < 0 ? -1 : 1);
    blur_disc(&on, (int)clampf(5 + soft * 60, 5, 31));
    for (int i = 0; i < 4; i++)
    {
        const int alpha = (int)((i ? 7 - i : 25) * (1 - soft) + 6.5f);
        wheel_at(&on, view - way * i / 4, part | (uint32_t)alpha << 16 | (uint32_t)(59 + i) << 24, i ? 2 : 1, front);
    }
}

// ---- The upper sheet
static void top(bool all)
{
    char s[64];
    if (area(0, 16, 122, 104, 41, (uint32_t)trace_at + 1, all))
    {
        line2(16, 161, 119, 161, blend(T->panel, T->text, 90));
        for (int i = 0; i < TRACE; i++)
        {
            const int h = trace[(trace_at + 1 + i) % TRACE], x = 18 + i * 2;
            if (h) line2(x, 160, x, 160 - h, i == TRACE - 1 ? T->accent : blend(T->panel, T->accent, 90 + i * 3));
        }
    }
    const int now = (int)(fabsf(wheel.w) * 1.59155f), air = (int)(fabsf(wind) * 10 + .5f), best = (int)(keep.best * 10);
    snprintf(s, sizeof(s), TX("초당 %d.%d바퀴", "%d.%d turns a second"), now / 10, now % 10);
    row(1, 132, 122, 108, s, T->text, LEFT);
    snprintf(s, sizeof(s), TX("바람 초속 %d.%d m", "wind %d.%d m/s"), air / 10, air % 10);
    row(2, 132, 137, 108, s, T->sub, LEFT);
    snprintf(s, sizeof(s), TX("최고 초당 %d.%d바퀴", "best %d.%d a second"), best / 10, best % 10);
    row(3, 132, 152, 108, s, T->sub, LEFT);
    const char *say = !wanted ? TX("마이크를 껐어요", "Microphone off") :
        ear_is == EAR_LENT ? TX("PC 소리를 듣는 동안은 못 불어요", "Not while the PC plays") :
        ear_is == EAR_NO_ROOM ? TX("마이크를 쓸 메모리가 모자라요", "No memory for the microphone") :
        ear_is == EAR_DEAF ? TX("마이크 소리가 오지 않아요", "No sound from the microphone") :
        TX("마이크에 후 불어 보세요", "Blow at the microphone");
    row(4, 16, 168, 172, say, T->sub, LEFT);
    // In the accent's colour while it is taken for wind.
    const int bars = ear_bars();
    if (area(5, 192, 169, 48, 9, (uint32_t)(1 + bars + (ear.on ? 32 : 0) + (listens ? 64 : 0)), all) && listens)
        for (int i = 0; i < 14; i++)
        {
            const int h = i < bars ? 8 : 1;
            for (int k = 0; k < 2; k++) line2(192 + i * 3 + k, 177, 192 + i * 3 + k, 178 - h, i >= bars ? blend(T->panel, T->text, 90) : ear.on ? T->accent : T->sub);
        }
}

static char line[3][40];
static int menu(const char *items[3])
{
    static const char *const ko[] = {"마이크: 보통", "마이크: 민감하게", "마이크: 둔하게"}, *const en[] = {"Microphone: normal", "Microphone: keen", "Microphone: dull"};
    snprintf(line[0], sizeof(line[0]), "%s", !wanted ? TX("마이크: 끔", "Microphone: off") : (language_en ? en : ko)[keep.keen]);
    snprintf(line[1], sizeof(line[1]), TX("종이: %s", "Paper: %s"), language_en ? paper[keep.paper].en : paper[keep.paper].ko);
    snprintf(line[2], sizeof(line[2]), "%s", keep.straw ? TX("대: 빨대", "Stick: straw") : TX("대: 나무", "Stick: wood"));
    for (int i = 0; i < 3; i++) items[i] = line[i];
    return 3;
}
static void chosen(int i)
{
    if (i == 0)         // normal, keen, dull, off; the next time it is taken out it listens again
    {
        if (!wanted) { wanted = true; again = tries = 0; keep.keen = 0; }
        else if (keep.keen < 2) keep.keen++;
        else { ear_shut(EAR_OPEN, 0); wanted = false; keep.keen = 0; }
        ear.keen = keep.keen;
        toy_top();
        toy_changed();
    }
    else if (i == 1) next_paper();
    else { keep.straw ^= 1; snd(S_TICK, .7f, .8f, 0); toy_changed(); }
}
static void taste(void) { snd(S_SLAP, .8f, 1, 0); for (int i = 1; i < 6; i++) snd_in(20 + i * 18, S_FLAP, .4f, 1, .1f); }
static void forget(void)
{
    ear_shut(EAR_OPEN, 0);
    memset(&keep, 0, sizeof(keep));
    toy_changed();
    enter();
}

static void dark(void) { ear_shut(EAR_OPEN, 6); }       // nobody blows on a shut lid; it listens again afterwards

const toy_t toy_pinwheel = {
    .id = "pinwheel", .make = PINWHEEL_MAKE, .ko = "바람개비", .en = "Pinwheel",
    .tip_ko = {"불기|마이크에 후 불면 돈다", "날개|튕기거나 흔들어도 돈다", "X·Y|튕기기 · 종이"},
    .tip_en = {"Blow|at the microphone", "Vanes|flick them or wave it", "X Y|flick, paper"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .dark = dark, .save = &keep, .save_size = sizeof(keep)};
