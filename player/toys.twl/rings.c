// The water game: two soft buttons press water through nozzles, eight thin
// rings tumble up and sink, and some of them stay on the three pegs. The
// water, the rings, the air under the lid and the bubbles: phys_rings.c.
// Rings and bubbles are drawn here, the case comes from the maker.
#include "toy.h"
#include "phys_rings.h"
#include "gen/rings.h"

_Static_assert(sizeof(rings_tube) == RINGS_SIDES * (RINGS_SEGS + 1) * 2 * 3 * 4, "table");

enum { NONE = -1, RIM = 2, SHAKE = 170, HALF = 140, OVER = 2 * HALF + SHAKE };
#define FAR_ 26.6f                      // from the eye to the toy
static body_t b;
static tank_t *tank;                    // 5 KB
static int finger;                      // on a button (0, 1), holding the case by its rim (2), or NONE
static float force, key_force[2], press[2], strong;     // 0..1
static float roll, angle;               // how far the hand still has to turn it in its own plane
static bool down_[2], rolled;
static int shake, over, wait_slosh, wait_tick, clock_, last_wall;
static float beat, jet;
static struct { int8_t ring[RINGS_N][4]; uint8_t used, still, zero[2]; } keep;      // x, y, z, peg; still: no bubbles for the song

static mt toy_mt(void) { return body_mt(&b, 0, .12f, 0); }

static void store(void)
{
    for (int i = 0; i < RINGS_N; i++)
    {
        const ring_t *r = &tank->ring[i];
        keep.ring[i][0] = (int8_t)(r->p[0] / 1638);         // 1/40 cm
        keep.ring[i][1] = (int8_t)(r->p[1] / 3277);         // 1/20
        keep.ring[i][2] = (int8_t)(r->p[2] / 655);
        keep.ring[i][3] = r->peg;
    }
    keep.used = 1;
    toy_changed();
}

static void enter(void)
{
    // Turned a little further than rot_rest does it: the label lies below the middle, and its lines along the rows of the screen.
    const rot_t rest = rot_rest(-15, -10), level = rot_axis(2, .9f);
    body_set(&b, rot_mul(&rest, &level));
    finger = NONE;
    force = strong = roll = angle = beat = jet = 0;
    for (int k = 0; k < 2; k++) { key_force[k] = press[k] = 0; down_[k] = false; }
    rolled = false;
    shake = over = wait_slosh = wait_tick = clock_ = last_wall = 0;
    keep.still = keep.still == 1;
    tank = malloc(sizeof(*tank));
    if (!tank) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    tank_reset(tank, (uint32_t)(toy_random() * 65535) + 1);
    if (keep.used != 1) return;
    for (int i = 0; i < RINGS_N; i++)
    {
        const int8_t *k = keep.ring[i];
        if (k[3] >= 0 && k[3] < PEGS_N) { tank_hang(tank, i, k[3]); continue; }
        ring_t *r = &tank->ring[i];
        r->p[0] = clampf(k[0] * .025f, -2.4f, 2.4f) * 65536;
        r->p[1] = clampf(k[1] * .05f, .15f, 5.5f) * 65536;
        r->p[2] = clampf(k[2] * .01f, -.6f, .6f) * 65536;
    }
}

static void leave(void)
{
    if (!tank) return;
    store();
    free(tank);
    tank = NULL;
}

// ---- The hand
static float on_button(int k, int x, int y)     // 1 in its middle, 0 beside it
{
    const mt m = toy_mt();
    float u, v;
    if (b.r.m[8] < .25f || !gx_pick(&m, x, y, RINGS_FACE + .5f, &u, &v)) return 0;
    u -= k ? RINGS_BX : -RINGS_BX;
    v -= RINGS_BY;
    const float r = u * u + v * v;
    return r > 1.9f ? 0 : clampf(1.12f - r * .62f, .3f, 1);
}

static float hand_angle(int x, int y)
{
    const mt m = toy_mt();
    float cx, cy;
    gx_where(&m, 0, 0, 0, &cx, &cy);
    return atan2f(cy - y, x - cx);
}

static void pen(int what, int x, int y)
{
    if (what == PEN_ON)
    {
        for (int k = 0; k < 2; k++)
        {
            const float f = on_button(k, x, y);
            if (f > 0) { finger = k; force = f; return; }
        }
        const mt m = toy_mt();
        float u, v;
        body_down(&b, x, y);
        finger = NONE;
        if (b.r.m[8] < .25f || !gx_pick(&m, x, y, RINGS_FACE, &u, &v) || fabsf(u) > 4.1f || fabsf(v) > 5.2f) return;
        if (fabsf(u) < 1.25f && v < -1.65f && v > -4.5f) { b.held = false; b.homing = true; return; }     // its label: upright, seen from the front
        if (fabsf(u) > 2.95f || v > 4.4f || v < RINGS_DY) { finger = RIM; angle = hand_angle(x, y); roll = 0; }
    }
    else if (what == PEN_GO)
    {
        if (finger == 0 || finger == 1) force = on_button(finger, x, y);
        else if (finger == RIM)
        {
            const float a = hand_angle(x, y);
            float d = a - angle;
            if (d > 3.14159f) d -= 6.28319f;
            if (d < -3.14159f) d += 6.28319f;
            roll = clampf(roll + d, -1, 1);
            angle = a;
            // It is shaken as any other, but does not turn away from the eye.
            b.to[0] = clampf(b.to[0] + (x - b.px) * .022f, -1.5f, 1.5f);
            b.to[1] = clampf(b.to[1] - (y - b.py) * .022f, -1.2f, 1.2f);
            b.px = x;
            b.py = y;
        }
        else body_move(&b, x, y);
    }
    else
    {
        if (finger == RIM) b.w[2] = clampf(b.w[2], -7, 7);
        finger = NONE;
        force = 0;
        body_up(&b);
    }
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    (void)up;
    key_force[0] = held & KEY_Y ? clampf(key_force[0] + .16f, .45f, 1) : 0;     // a button is pressed harder the longer it is held
    key_force[1] = held & KEY_A ? clampf(key_force[1] + .16f, .45f, 1) : 0;
    if (down & KEY_X) shake = SHAKE;
    body_tilt(&b, held & (KEY_UP | KEY_DOWN));
    if (down & (KEY_A | KEY_Y | KEY_X) && b.r.m[8] < .5f) b.homing = true;      // to be seen while it is played with
    // The cross leans it; let go, it comes upright again.
    const int side = (held & KEY_LEFT ? 1 : 0) - (held & KEY_RIGHT ? 1 : 0);
    if (side) { b.homing = false; b.w[2] = clampf(b.w[2] + side * .16f, -2.2f, 2.2f); rolled = true; }
    else if (held & (KEY_UP | KEY_DOWN)) rolled = true;
    else if (rolled) { rolled = false; b.homing = true; }
}

// ---- 240 times a second
static void heard(const tank_hit_t *h)
{
    const float hard = h->hard / 65536.f, pan = h->pan * .008f;
    if (h->what == HIT_ON) { snd(S_ON, clampf(.35f + hard * .05f, 0, .9f), 1, pan); toy_top(); return; }
    if (h->what == HIT_OFF) { snd(S_PEG, .4f, 1.1f, pan); toy_top(); return; }
    if (h->what == HIT_POP) { snd(S_BUBBLE, clampf(h->which * .009f, .03f, .2f), 1.5f - h->which * .03f, pan); return; }
    if (hard < .9f || clock_ - last_wall < 5) return;
    last_wall = clock_;
    const float loud = clampf(hard * .075f, .05f, .85f);
    snd(h->what == HIT_PEG ? S_PEG : h->what == HIT_RING ? S_RING : S_WALL, loud, (h->what == HIT_FLOOR ? .86f : 1) + clampf(hard * .008f, 0, .12f), pan);
}

static void step(void)
{
    if (shake)
    {
        // As a hand does it to free the rings: five times to and fro.
        shake--;
        const int a = (SHAKE - shake) * 960 & 32767;
        b.to[0] = shake ? sinLerp(a) * (1.35f / 4096) : 0;
        b.to[1] = shake ? cosLerp(a * 2 & 32767) * (.5f / 4096) : 0;
    }
    if (over) roll = 0;                                 // a hand on the rim does not stop it half way
    if (over)
    {
        // Half a turn, shaken upside down, and the other half: shaking alone leaves the rings on their pegs.
        over--;
        b.homing = !over;
        if (over == HALF + SHAKE) shake = SHAKE;
        b.w[2] = over > HALF + SHAKE || (over && over < HALF) ? 3.1416f / (HALF * DT) : 0;
    }
    if (finger == RIM && !over)
    {
        b.w[2] = clampf(roll * 34, -14, 14);
        roll -= b.w[2] * (.9f * DT);
    }
    body_step(&b);
    clock_++;
    if (!tank) return;
    // It is held upright as one plays with it, not flat on the desk: another gravity for what is in it.
    const float *m = b.r.m, gy = 912 - 905, gz = 353 + 290;
    static fx pull[3], spin;
    fx hand[2];
    if (clock_ & 1)
    {
        for (int c = 0; c < 3; c++) pull[c] = (int)(b.pull[c] + m[3 + c] * gy + m[6 + c] * gz) * 65536;
        spin = (fx)(clampf(b.w[0] * m[2] + b.w[1] * m[5] + b.w[2] * m[8], -20, 20) * 65536);
    }
    for (int k = 0; k < 2; k++)
    {
        const float want = finger == k ? force : 0;
        press[k] = want > key_force[k] ? want : key_force[k];
        const bool on = press[k] > 0;
        if (on != down_[k])
        {
            const float deep = tank->pump[k].x / 65536.f, pan = k ? .35f : -.35f;
            down_[k] = on;
            if (on) { snd(S_PRESS, clampf(.25f + press[k] * .75f - deep, .1f, 1), .92f + press[k] * .16f, pan); body_nod(&b, 1, k ? .28f : -.28f); strong = press[k]; }
            else if (deep > .03f) snd(S_SUCK, clampf(deep * 2.6f, .15f, .9f), 1.12f - deep * .5f, pan);
        }
        if (on && press[k] > strong) strong = press[k];
        hand[k] = (fx)(press[k] * 65536);
        // The first water brings air from the bellows along.
        const fx out = tank->pump[k].jet;
        if (out > FX(.25) && !(clock_ & 3) && toy_random() * 65536 < (out >> 3))
            tank_bubble(tank, FX(k ? 2 : -2) + (fx)((toy_random() - .5f) * 9000), FX(.25), 4 + (int)(toy_random() * toy_random() * 13));
    }
    tank_step(tank, pull, spin, (fx)(b.jolt * 65536), hand);
    for (int i = 0; i < tank->hits; i++) heard(&tank->hit[i]);
    if (wait_slosh) wait_slosh--;
    else if (b.jolt > 1.3f)
    {
        snd(S_SLOSH, clampf(b.jolt * .13f, .15f, 1), .88f + clampf(b.jolt * .02f, 0, .2f), clampf(b.v[0] * .02f, -.5f, .5f));
        wait_slosh = 58;
    }
}

static void frame(void)
{
    if (!tank) return;
    const float a = tank->pump[0].jet / 65536.f, c = tank->pump[1].jet / 65536.f, now = (a > 0 ? a : 0) + (c > 0 ? c : 0);
    jet += (now - jet) * .5f;
    snd_loop(0, S_JET, clampf(jet * .38f, 0, .8f), .82f + clampf(jet * .1f, 0, .4f));
    const tune_t *t = tune();
    if (t->playing && t->beat > beat + .25f && !keep.still)
    {
        // One small bubble on the beat, two or three where the song is loud.
        const int n = t->level > .62f ? 3 : t->level > .38f ? 2 : 1;
        for (int i = 0; i < n; i++) tank_bubble(tank, (fx)((toy_random() - .5f) * 5.4f * 65536), FX(.12), 6 + (int)(t->level * 9) + (int)(toy_random() * 4));
    }
    beat = t->beat;
}

// ---- Drawing
static inline void raw_spec(uint32_t v)
{
#ifndef MUSIC_UI_TEST
    GFX_SPECULAR_EMISSION = v;
#else
    (void)v;
#endif
}

static mt ring_mt(const ring_t *r)
{
    // Any two directions across n (Duff et al. 2017); the ring is round, so it does not matter which.
    const int x = r->n[0] >> 4, y = r->n[1] >> 4, z = r->n[2] >> 4, sg = z < 0 ? -1 : 1, k = -(1 << 24) / (sg * 4096 + z), xy = (x * y >> 12) * k >> 12;
    mt o = {{{4096 + sg * ((x * x >> 12) * k >> 12), xy, x, r->p[0] >> 4}, {sg * xy, sg * 4096 + ((y * y >> 12) * k >> 12), y, r->p[1] >> 4}, {-sg * x, -y, z, r->p[2] >> 4}}};
    return o;
}

static void draw_rings(const mt *in)
{
    for (int i = 0; i < RINGS_N; i++)
    {
        const mt at = ring_mt(&tank->ring[i]), m = mt_mul(in, &at);
        gx_plain(&m, SOLID, rings_color[i], 0);
        raw_spec(RGB15(13, 13, 13) | 0x8000);
#ifndef MUSIC_UI_TEST
        const uint32_t *v = rings_tube;
        for (int j = 0; j < RINGS_SIDES; j++)
        {
            gx_strip(QUAD_STRIP);
            for (int k = 0; k < (RINGS_SEGS + 1) * 2; k++, v += 3) { GFX_NORMAL = v[0]; GFX_VERTEX16 = v[1]; GFX_VERTEX16 = v[2]; }
            gx_done();
        }
#endif
    }
}

static void draw_bubbles(const mt *in)
{
    gx_plain(in, GLASSY(15, 41), RGB15(29, 31, 31), RGB15(9, 12, 13));
    for (int i = 0; i < BUBBLES_N; i++)
    {
        const bubble_t *q = &tank->bubble[i];
        if (!q->size) continue;
        // Larger ones are flat and wobble.
        const int x = q->p[0] >> 5, y = q->p[1] >> 5, z = q->p[2] >> 5, r = q->size * 20 + 40, w = q->size > 9 ? (q->phase >> 5 & 63) - 32 : 0, h = r - (q->size > 9 ? r >> 3 : 0) - (w * r >> 9), g = r + (w * r >> 9), e = h * 7 >> 4, n = g * 7 >> 3;
        gx_strip(QUAD_STRIP);
        nrmi(-180, 330, 340);
        vtxi(x - n, y + e, z); vtxi(x - n, y - e, z);
        vtxi(x, y + h, z); vtxi(x, y - h, z);
        vtxi(x + n, y + e, z); vtxi(x + n, y - e, z);
        gx_done();
    }
}

// What is printed lies .1 mm above the case. Corners go to whole dots of the screen, so on a leaning case that is not
// enough: drawn 6/1000 smaller around the eye it looks the same and is 1.5 mm nearer.
static mt nearer(const mt *toy)
{
    mt o = *toy;
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) o.m[r][c] -= (o.m[r][c] * 3 + 256) >> 9;
    o.m[2][3] += (int)(FAR_ * 4096 * 3 / 512);
    return o;
}

static void draw_back(const mt *toy)
{
    const mt print = nearer(toy);
    gx_part(toy, &rings_part[RINGS_BACK]);
    gx_part(&print, &rings_part[language_en ? RINGS_FILL_EN : RINGS_FILL_KO]);
}

static void draw(void)
{
    gx_begin(FAR_, 0, 0);
    const mt toy = toy_mt(), floor = mt_move(b.at[0] + .9f, b.at[1] - .6f, -3.2f);
    gx_part(&floor, &rings_part[RINGS_SHADOW]);
    gx_part(&toy, &rings_part[RINGS_WALL]);
    if (b.r.m[8] < -.05f) { draw_back(&toy); return; }
    gx_part(&toy, &rings_part[RINGS_FRONT]);
    gx_part(&toy, &rings_part[RINGS_TANK]);
    gx_part(&toy, &rings_part[RINGS_COLLARS]);
    const mt print = nearer(&toy);
    gx_part(&print, &rings_part[RINGS_PRINT]);
    gx_part(&print, &rings_part[language_en ? RINGS_LABEL_EN : RINGS_LABEL_KO]);
    if (b.r.m[8] < .12f) draw_back(&toy);
    for (int k = 0; k < 2; k++)
    {
        const mt at = mt_move(k ? RINGS_BX : -RINGS_BX, RINGS_BY, RINGS_FACE - (tank ? tank->pump[k].x / 65536.f : 0)), m = mt_mul(&toy, &at);
        gx_part(&m, &rings_part[RINGS_BUTTON]);
    }
    if (!tank) return;
    const mt move = mt_move(0, RINGS_DY, RINGS_DZ), in = mt_mul(&toy, &move);
    draw_rings(&in);
    draw_bubbles(&in);
    // The air lies flat against whatever is above it.
    const float ux = -tank->calm[0], uy = -tank->calm[1], n = 1 / sqrtf(ux * ux + uy * uy + 1), c = uy * n, s = ux * n, cs = fabsf(c * s);
    mt air = mt_one;
    air.m[0][0] = air.m[1][1] = (int)(c * 4096);
    air.m[0][1] = (int)(s * 4096);
    air.m[1][0] = -air.m[0][1];
    air.m[0][3] = (int)(tank->air[0] / 16.f * (1 + .3f * s * s * s * s));
    air.m[1][3] = (tank->air[1] >> 4) + (int)((tank->air[1] > FX(3) ? -1.05f : 1.05f) * cs * 4096);
    air = mt_mul(&in, &air);
    gx_part(&air, &rings_part[RINGS_AIR]);
    gx_part(&toy, &rings_part[RINGS_PANE]);
    gx_part(&toy, &rings_part[RINGS_SHEEN]);
}

// ---- The upper sheet
static void top(bool all)
{
    if (!tank) return;
    char s[64];
    int on[PEGS_N], sum = 0, afloat = 0;
    uint32_t key = 1;
    for (int k = 0; k < PEGS_N; k++) { on[k] = tank_hanging(tank, k); sum += on[k]; key = key * 9 + on[k]; }
    for (int i = 0; i < RINGS_N; i++) afloat += tank->ring[i].peg < 0 && !tank->ring[i].rest;
    if (area(0, 16, 120, 76, 60, key, all))
    {
        // The three pegs and what hangs on them; the others lie in front.
        static const uint8_t high[PEGS_N] = {30, 44, 30};
        const uint16_t dim = blend(T->panel, T->text, 90);
        line2(18, 172, 90, 172, dim);
        for (int k = 0; k < PEGS_N; k++)
        {
            const int x = 30 + k * 24;
            line2(x, 171, x, 171 - high[k], dim);
            line2(x + 1, 171, x + 1, 171 - high[k], dim);
            for (int i = 0; i < on[k]; i++) for (int e = 0; e < 3; e++) line2(x - 7 + (e != 1), 169 - i * 5 - e, x + 8 - (e != 1), 169 - i * 5 - e, T->accent);
        }
        for (int i = sum; i < RINGS_N; i++) { const int x = 19 + (i - sum) * 9; line2(x, 176, x + 6, 176, T->sub); line2(x, 177, x + 6, 177, T->sub); }
    }
    const int water = (int)(tank_swirl(tank) / 65536.f + .5f);
    snprintf(s, sizeof(s), language_en ? "%d on the pegs" : "막대에 걸린 고리 %d개", sum);
    row(1, 104, 122, 136, s, T->text, LEFT);
    if (afloat) snprintf(s, sizeof(s), language_en ? "%d on their way down" : "가라앉는 고리 %d개", afloat);
    else snprintf(s, sizeof(s), "%s", TX("나머지는 바닥에 있어요", "the others lie still"));
    row(2, 104, 137, 136, sum == RINGS_N ? TX("모두 걸렸어요", "that is all of them") : s, T->sub, LEFT);
    if (water) snprintf(s, sizeof(s), TX("물살 초속 %d cm", "water %d cm/s"), water);
    else snprintf(s, sizeof(s), "%s", TX("물이 잔잔해요", "the water is still"));
    row(3, 104, 152, 136, s, T->sub, LEFT);
    snprintf(s, sizeof(s), TX("누른 세기 %d%%", "pressed %d%%"), (int)(strong * 100 + .5f));
    row(4, 104, 167, 136, s, T->sub, LEFT);
}

static char line[2][44];
static int menu(const char *items[3])
{
    snprintf(line[0], sizeof(line[0]), "%s", TX("뒤집어서 고리 털기", "Turn over, rings off"));
    snprintf(line[1], sizeof(line[1]), "%s", keep.still ? TX("박자 물방울: 끔", "Beat bubbles: off") : TX("박자 물방울: 켬", "Beat bubbles: on"));
    for (int i = 0; i < 2; i++) items[i] = line[i];
    return 2;
}
static void chosen(int i)
{
    if (i == 0) over = OVER;
    else { keep.still ^= 1; toy_changed(); }
}
static void taste(void) { snd(S_PRESS, .8f, 1, -.2f); for (int i = 0; i < 5; i++) snd_in(14 + i * 15, S_BUBBLE, .4f, 1, -.2f); snd_in(70, S_ON, .6f, 1, .2f); }
static void forget(void)
{
    memset(&keep, 0, sizeof(keep));
    free(tank);
    tank = NULL;
    enter();
    toy_changed();
}

const toy_t toy_rings = {
    .id = "rings", .make = RINGS_MAKE, .ko = "물 고리 놀이", .en = "Water rings",
    .tip_ko = {"단추|세게, 길게 누르기", "테두리|잡고 옆으로 기울이기", "Y·A·X|두 단추 · 흔들기"},
    .tip_en = {"Buttons|press hard or long", "Rim|hold it to lean it", "Y A X|two buttons, shake"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
