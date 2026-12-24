// A jewel case. Its lid opens on two stiff pins, the hub lets go of the disc with a crack, and the disc spins on a
// fingertip, slower and slower, until it is put back. In the open case it turns while the song plays: as fast as a real
// player would at this place of the disc, shown twelve times slower. The colours in it come from two lamps and a
// grating of 1.6 micrometres. The booklet is the cover of the song.
#include "toy.h"
#include "phys_cd.h"
#include "gen/cd.h"

enum { TURN_MS = 5000, SLOWER = 12, ART = 128, SMALL = 32 };
enum { SEATED, FREED, OUT };                            // the disc: on the hub, loose on it, in the hand
enum { NONE, LID, HUB, WIND, GRAB, SPIN, CASE };        // what the pen has
static body_t b;                                        // the case, or the disc while it is out
static rot_t rest;                                      // how the case lies meanwhile
static cover_t lid;
static top_t disc;
static loose_t slack;
static int seat, hand, clock_, pen_at, pen_x, pen_y, lead;     // lead: +1 the lid is opened by itself, -1 shut
static bool pen_far, hub_tapped, out_wanted, braked, drop, going_back;
static float out, lift, press, turned, grab_y, grab_off[2], last_angle, past[16], squeal;
static unsigned past_n;
static float run, rate, rpm;                            // of the turning disc in the case
static float shown;                                     // place in the song as the hand has it, ms
static bool linked, wound, seek_due;
static int wound_at;
static uint32_t song_id;
static uint16_t *art, *printed, *spines;
static uint8_t fresh;                                   // pictures to hand over: 1, 2 the halves of the cover, 4 printed, 8 spines, 16 small
static uint16_t *small;
static int cover_in;                                    // pictures until the next look for a cover, -1: it is there
static struct { uint8_t lid, seat, face, angle, used, over; } keep;     // face: 1 the shining side of the disc in the hand

static float open_part(void) { return lid.a * (1 / COVER_STOP); }

static mt case_mt(void)
{
    const float o = open_part(), k = out * out * (3 - 2 * out);
    if (seat != OUT) return body_mt(&b, o * 4.2f, .35f - o * .5f, -o * 1.5f);
    return mt_rot(&rest, o * 4.2f * (1 - k) - 9.6f * k, (.35f - o * .5f) * (1 - k) - 5.75f * k, -o * 1.5f * (1 - k) - 9 * k);
}

// The disc without its own turning. r: the same as numbers, for the light.
static mt disc_mt(rot_t *r)
{
    const mt c = case_mt(), h = mt_move(CD_CX, 0, CD_DISC_Z), hub = mt_mul(&c, &h);
    if (seat != OUT)
    {
        *r = b.r;
        const mt up = mt_move(slack.p[0], slack.p[1], lift + (seat == FREED ? slack.p[2] : 0));
        mt m = mt_mul(&hub, &up);
        if (seat == FREED && lift > .05f) { const mt lean = mt_turn(1, -3.2f); m = mt_mul(&m, &lean); }
        return m;
    }
    const float k = out * out * (3 - 2 * out), w[3] = {
        (b.r.m[0] * disc.x + b.r.m[1] * disc.y) * k, (b.r.m[3] * disc.x + b.r.m[4] * disc.y) * k, (b.r.m[6] * disc.x + b.r.m[7] * disc.y) * k};
    *r = b.r;
    rot_spin(r, w, 1);
    if (b.nod[0] != 0 || b.nod[1] != 0) rot_spin(r, b.nod, 1);
    const float x = hub.m[0][3] / 4096.f, y = hub.m[1][3] / 4096.f, z = hub.m[2][3] / 4096.f;
    // On its way it rises towards the eye first.
    return mt_rot(r, x + (1.9f + b.at[0] - x) * k, y + (.6f + b.at[1] - y) * k, z + (1.5f - z) * k + 14 * out * (1 - out));
}

static mt lid_mt(const mt *c, float angle)
{
    const mt p = mt_move(CD_PIVX, 0, CD_PIVZ), t = mt_turn(1, -angle), q = mt_mul(c, &p);
    return mt_mul(&q, &t);
}

static rot_t case_home(void) { return rot_rest(keep.over ? -20 : -25, keep.over ? 190 : -9); }

static void enter(void)
{
    if (!keep.used) memset(&keep, 0, sizeof(keep));
    keep.used = 1;
    keep.face &= 1;
    keep.over &= 1;
    if (keep.seat > OUT) keep.seat = SEATED;
    seat = keep.seat;
    lid = (cover_t){.a = keep.lid > (int)COVER_STOP ? COVER_STOP : keep.lid};
    disc = (top_t){.a = keep.angle * (6.2831853f / 256)};
    slack = (loose_t){{0}, {0}};
    if (seat == OUT) keep.over = 0;
    rest = case_home();
    body_set(&b, seat == OUT ? rot_rest(-16, keep.face ? 197 : 17) : rest);
    b.r = b.home;
    out = seat == OUT;
    out_wanted = seat == OUT;
    lift = seat == FREED ? .24f : 0;
    hand = NONE;
    lead = 0;
    clock_ = wound_at = 0;
    pen_far = hub_tapped = braked = drop = going_back = linked = wound = seek_due = false;
    press = turned = run = rate = rpm = squeal = 0;
    song_id = 0;
    fresh = 0;
    cover_in = 0;
    art = big_alloc((ART * ART + ART * 32 + ART * 16 + SMALL * SMALL) * 2);
    printed = art ? art + ART * ART : NULL;
    spines = art ? printed + ART * 32 : NULL;
    small = art ? spines + ART * 16 : NULL;
    snd(S_CASE, .55f, 1, 0);
}

static void leave(void)
{
    if (wound) { wound = false; tune_seek((uint32_t)shown); }
    keep.lid = (uint8_t)lid.a;
    keep.seat = seat;
    keep.face = seat == OUT && b.r.m[8] < 0;
    keep.angle = (uint8_t)(int)(disc.a * (256 / 6.2831853f));
    toy_changed();
    free(art);
    art = printed = spines = small = NULL;
}

// ---- What can be done with it

static void crack(void)
{
    seat = FREED;
    lift = .24f;
    slack = (loose_t){{0}, {0}};
    snd(S_CRACK, 1, 1, .15f);
    body_nod(&b, 0, .7f);
    toy_top();
}

static void sit(float loud)
{
    seat = SEATED;
    lift = 0;
    out = 0;
    out_wanted = false;
    disc.w = disc.nut = 0;
    slack = (loose_t){{0}, {0}};
    snd(S_SEAT, loud, 1, .15f);
    body_nod(&b, 0, .9f);
    toy_top();
}

static void take_out(void)
{
    if (seat == OUT) return;
    keep.over = 0;
    rest = b.r;
    seat = OUT;
    out = 0;
    out_wanted = true;
    going_back = false;
    b.home = rot_rest(-16, 197);                        // the shining side first
    b.homing = true;
    b.held = false;
    snd(S_TICK, .7f, 1, 0);
    toy_top();
}

static void put_back(void)
{
    if (seat != OUT || going_back) return;
    rest = b.home = case_home();                        // the printed side up, whatever is seen now
    b.homing = true;
    b.held = false;
    going_back = true;
    out_wanted = false;
    hand = NONE;
    if (lid.a < 70) lead = 1;
    toy_top();
}

static void out_or_in(void)
{
    if (seat == OUT) { put_back(); return; }
    if (keep.over) { keep.over = 0; b.home = case_home(); b.homing = true; }
    out_wanted = true;                                  // step() goes on: the lid, the crack, out
    if (lid.a < 70) lead = 1;
}

static void lid_button(void)
{
    if (keep.over) { keep.over = 0; b.home = case_home(); b.homing = true; }
    lead = lid.a > 60 || lead > 0 ? -1 : 1;
    if (lead < 0 && seat != OUT) out_wanted = false;
}

static void turn_over(void)
{
    if (seat == OUT)
    {
        b.home = rot_rest(-16, b.r.m[8] < 0 ? 17 : 197);
        snd(S_FLICK, .35f, .9f, 0);
    }
    else
    {
        keep.over = !keep.over;
        if (keep.over) lead = -1;
        b.home = case_home();
        drop = true;
        snd(S_TICK, .3f, .8f, 0);
    }
    b.homing = true;
}

// ---- Touch

static bool on_disc(int x, int y, float *r, float *a)
{
    rot_t n;
    const mt m = disc_mt(&n);
    float u, v;
    if (!gx_pick(&m, x, y, 0, &u, &v)) return false;
    *r = sqrtf(u * u + v * v);
    *a = atan2f(v, u);
    return true;
}

static void lid_follow(int x, int y, bool first)
{
    // Which angle of the lid lies under the pen: a step along the way its edge goes on the screen.
    const mt c = case_mt(), m0 = lid_mt(&c, lid.hand), m1 = lid_mt(&c, lid.hand + 4);
    float ax, ay, bx, by;
    gx_where(&m0, 13.6f, grab_y, .5f, &ax, &ay);
    if (first) { grab_off[0] = x - ax; grab_off[1] = y - ay; return; }
    gx_where(&m1, 13.6f, grab_y, .5f, &bx, &by);
    const float dx = bx - ax, dy = by - ay, n = dx * dx + dy * dy;
    if (n < .5f) return;
    lid.hand = clampf(lid.hand + clampf(((x - grab_off[0] - ax) * dx + (y - grab_off[1] - ay) * dy) / n * 4, -5, 5), 0, COVER_STOP);
}

static void hold_disc(int what, float a)
{
    hand = what;
    last_angle = a;
    turned = 0;
    memset(past, 0, sizeof(past));
}

static void pen(int what, int x, int y)
{
    float r, a, lx, ly;
    if (what == PEN_ON)
    {
        hand = NONE;
        pen_at = clock_;
        pen_x = x;
        pen_y = y;
        pen_far = false;
        const mt c = case_mt();
        if (seat == OUT)
        {
            if (out > .8f && on_disc(x, y, &r, &a) && r < 6.5f)
            {
                if (r > 2.2f)
                {
                    snd(S_TICK, clampf(.25f + fabsf(disc.w) * .012f, 0, .8f), 1, 0);
                    hold_disc(SPIN, a);
                    return;
                }
            }
            else if (gx_pick(&c, x, y, 0, &lx, &ly) && fabsf(lx) < 8 && fabsf(ly) < 7.4f) hand = CASE;
        }
        else
        {
            const mt l = lid_mt(&c, lid.a);
            const bool front = b.r.m[8] > .3f;
            if (lid.a < 2)
            {
                if (front && gx_pick(&c, x, y, CD_Z1, &lx, &ly) && lx > 2 && lx < 8 && fabsf(ly) < 7) { hand = LID; grab_y = ly; }
            }
            else if (gx_pick(&l, x, y, .5f, &lx, &ly) && lx > 1 && lx < 14.4f && fabsf(ly) < 6.8f) { hand = LID; grab_y = ly; }
            if (hand == LID)
            {
                lead = 0;
                lid.held = true;
                lid.hand = lid.a;
                lid_follow(x, y, true);
                return;
            }
            if (lid.a > 45 && front && on_disc(x, y, &r, &a) && r < 6.3f)
            {
                if (r < 1.8f) { hand = HUB; return; }
                if (seat == FREED) { hand = GRAB; snd(S_TICK, .4f, 1, .1f); return; }
                hold_disc(WIND, a);
                if (run > .3f) snd(S_TICK, .3f, 1.1f, .1f);
                return;
            }
        }
        body_down(&b, x, y);
        return;
    }
    if (what == PEN_GO)
    {
        if (abs(x - pen_x) + abs(y - pen_y) > 6) pen_far = true;
        if (hand == LID) { if (pen_far) lid_follow(x, y, false); }
        else if (hand == SPIN || hand == WIND)
        {
            if (!on_disc(x, y, &r, &a) || r < .6f) return;
            float d = a - last_angle;
            if (d > 3.14159f) d -= 6.28319f;
            if (d < -3.14159f) d += 6.28319f;
            last_angle = a;
            turned += d;
        }
        else if (hand == GRAB) { if (pen_far) { hand = NONE; take_out(); } }
        else if (hand != HUB) body_move(&b, x, y);
        return;
    }
    const bool tapped = !pen_far && clock_ - pen_at < 85;
    if (hand == LID)
    {
        lid.held = false;
        if (tapped) lid_button();
    }
    else if (hand == HUB) hub_tapped = tapped;
    else if (hand == SPIN)
    {
        // The lift is noticed late: it goes on as it went a little earlier.
        float w = 0;
        for (int i = 7; i < 15; i++) w += past[(past_n - i) & 15] / 8;
        const float fast = fabsf(w);
        if (fast > 2.5f) { top_push(&disc, w * 1.15f); snd(S_FLICK, clampf(fast * .03f, .15f, 1), .95f + fast * .002f, 0); }
        else disc.w = 0;
    }
    else if (hand == GRAB) { if (tapped) take_out(); }
    else if (hand != WIND)
    {
        body_up(&b);
        if (hand == CASE && tapped) put_back();
    }
    hand = NONE;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    braked = false;
    if (seat == OUT)
    {
        if (down & KEY_Y)
        {
            top_push(&disc, disc.w + (disc.w < 0 || (disc.w == 0 && b.r.m[8] > 0) ? -24 : 24));
            snd(S_FLICK, .8f, 1, 0);
        }
    }
    else if ((held & KEY_Y) && lid.a > 45)
    {
        braked = true;
        const float way = .10f;
        if (held & KEY_LEFT) turned += way;
        if (held & KEY_RIGHT) turned -= way;
        held &= ~(KEY_LEFT | KEY_RIGHT);
    }
    body_tilt(&b, held);
    if (down & KEY_A) { if (seat == OUT) turn_over(); else lid_button(); }
    if (down & KEY_X) out_or_in();
    (void)up;
}

// ---- 240 times a second

static void lid_steps(void)
{
    if (lead)
    {
        // By the button: a hand lifts it all the way, or brings it down until it falls by itself.
        lid.held = true;
        if (lid.hand <= 0 || fabsf(lid.hand - lid.a) > 12) lid.hand = lid.a;
        lid.hand += lead * 330 * DT;
        if (lid.a <= 0 && lead > 0 && lid.hand < 6) lid.hand = 6;
        if ((lead > 0 && lid.a >= COVER_STOP - .5f) || (lead < 0 && lid.a < 38)) { lead = 0; lid.held = false; }
    }
    const cover_hit_t hit = cover_step(&lid, DT);
    if (hit.loose) { snd(S_UNLATCH, .9f, 1, .4f); body_nod(&b, 1, -.6f); toy_top(); }
    if (hit.shut > 0)
    {
        const float k = clampf(hit.shut / 260, .2f, 1);
        snd(S_SHUT, .3f + k * .7f, .97f + k * .04f, .2f);
        if (seat == FREED) snd_in(3, S_RATTLE, k * .7f, 1, 0);
        body_nod(&b, 0, 1.3f * k);
        toy_top();
    }
    if (hit.stop > 0) { snd(S_STOP, clampf(.25f + hit.stop * .0016f, 0, 1), 1, -.5f); body_nod(&b, 1, -.4f); toy_top(); }
    squeal += (clampf(fabsf(lid.w) * .0035f, 0, 1) - squeal) * .06f;
}

static void wind_step(float by)
{
    const tune_t *t = tune();
    disc.a += by;
    if (!linked || by == 0) return;
    if (!wound) { shown = (float)t->ms; wound = true; toy_top(); }
    // The way it turns while it plays is forwards.
    shown = clampf(shown - by * (TURN_MS / 6.2831853f), 0, t->len > 1500 ? t->len - 1500 : 0);
    wound_at = clock_;
}

static void step(void)
{
    const tune_t *t = tune();
    body_step(&b);
    clock_++;
    lid_steps();
    const float by = clampf(turned, -.3f, .3f);
    turned -= by;
    if (seat == OUT)
    {
        if (hand == SPIN) past[past_n++ & 15] = by / DT;
        top_step(&disc, hand == SPIN, by, DT);
        if (out_wanted) out = out < 1 ? out + DT * 2.1f : 1;
        else if (lid.a > 60)
        {
            out = out > 0 ? out - DT * 1.9f : 0;
            if (disc.w != 0) top_push(&disc, disc.w * .985f);
            if (out <= 0)
            {
                b.r = rest;
                b.home = case_home();
                b.homing = true;
                b.w[0] = b.w[1] = b.w[2] = 0;
                going_back = false;
                sit(.95f);
            }
        }
        if (out > 1) out = 1;
        return;
    }
    // The button's way out: open, crack, out.
    if (out_wanted && !lead && lid.a > 70)
    {
        if (seat == SEATED) { press += DT * 5; if (press >= 1) { crack(); pen_at = clock_; } }
        else if (clock_ - pen_at > 60) { take_out(); return; }
    }
    if (hub_tapped || (hand == HUB && !pen_far))
    {
        press += DT * (hub_tapped ? 40 : 9);
        if (press >= 1)
        {
            hub_tapped = false;
            hand = NONE;
            if (seat == SEATED) crack(); else sit(1);
        }
    }
    else if (!out_wanted) press = press > .05f ? press * .95f : 0;
    if (seat == FREED)
    {
        const float room[3] = {.05f, .05f, lid.a < 20 ? .07f : .03f};
        if (clock_ & 1)
        {
            const float hit = loose_step(&slack, b.pull, room, .3f, 2 * DT);
            if (hit > 9) snd(S_RATTLE, clampf((hit - 7) * .02f, .08f, 1), 1, 0);
        }
    }
    // In the open case it turns with the song. A hand on it holds it, and winds.
    const bool runs = seat == SEATED && lid.a > 25 && linked && t->playing && hand != WIND && !braked && !wound;
    run += ((runs ? 1 : 0) - run) * (runs ? .006f : .03f);
    if (seat == SEATED)
    {
        if (hand == WIND || braked || by != 0) wind_step(by);
        disc.a -= rate * run * DT;
        if (fabsf(disc.a) > 6.2831853f) disc.a = fmodf(disc.a, 6.2831853f);
    }
    if (wound && clock_ - wound_at > (hand == WIND || braked ? 170 : 60)) seek_due = true;
}

// ---- Pictures that change

static void words_mid(uint16_t *px, int h, int y, int room, const char *text, uint16_t ink)
{
    const int w = utext_width_font(FONT_12, text);
    words(px, ART, h, 64 - (w < room ? w : room) / 2, y, room, text, FONT_12, ink, false);
}

static void plain_cover(const char *name, const char *by)
{
    // A sleeve of its own: a low sun over water, in the colours of the card in the back.
    const uint16_t night = RGB15(5, 8, 12) | 0x8000, coral = RGB15(28, 14, 10) | 0x8000, sand = RGB15(30, 29, 26) | 0x8000;
    for (int y = 0; y < ART; y++)
        for (int x = 0; x < ART; x++)
        {
            const int dx = x - 64, dy = y - 58, d = dx * dx + dy * dy;
            uint16_t c = night;
            if (y < 74) { if (d < 30 * 30) c = coral; }
            else if (y < 88) { if ((y & 3) < 2 && abs(dx + (y * 7 % 11 - 5)) < 34 - (y - 74) * 2) c = coral; }
            else c = sand;
            art[y * ART + x] = c;
        }
    words_mid(art + 88 * ART, 40, 6, 116, name, RGB15(5, 8, 12));
    words_mid(art + 88 * ART, 40, 21, 116, by, RGB15(14, 14, 14));
}

static void shrink(void)                                // the cover once more, for the last page
{
    for (int y = 0; y < SMALL; y++)
        for (int x = 0; x < SMALL; x++)
        {
            unsigned r = 0, g = 0, b_ = 0;
            for (int i = 0; i < 16; i++) { const uint16_t c = art[(y * 4 + (i >> 2)) * ART + x * 4 + (i & 3)]; r += c & 31; g += c >> 5 & 31; b_ += c >> 10 & 31; }
            small[y * SMALL + x] = 0x8000 | (b_ >> 4) << 10 | (g >> 4) << 5 | r >> 4;
        }
    fresh |= 19;
}

static void write_names(void)
{
    const tune_t *t = tune();
    if (!art) return;
    const char *name = t->valid ? t->title : TX("이름 없는 음반", "Untitled"), *by = t->valid ? t->artist : "";
    memset(printed, 0, ART * 32 * 2);
    words_mid(printed, 32, 1, 98, name, RGB15(5, 8, 12));
    words_mid(printed, 32, 16, 66, by, RGB15(9, 11, 14));
    for (int i = 0; i < ART * 16; i++) spines[i] = RGB15(30, 29, 26) | 0x8000;
    char line[160];
    snprintf(line, sizeof(line), *by ? "%s  %s" : "%s", name, by);
    words(spines, ART, 16, 4, 1, 120, line, FONT_12, RGB15(5, 8, 12), false);
    pump();
    plain_cover(name, by);
    fresh |= 12;
    shrink();
}

static uint32_t looks, looked;
static uint32_t look(void)
{
    return (uint32_t)seat | (uint32_t)(lid.a > 2) << 2 | (uint32_t)wound << 3 | (uint32_t)(int)(fabsf(disc.w) * 9.549f * .1f) << 4 | (uint32_t)(((int)(disc.a * 5.1f)) & 31) << 12 |
        (uint32_t)(int)(rpm * .5f) << 17 | (uint32_t)(run > .5f) << 27 | (uint32_t)going_back << 28 | (uint32_t)(wound ? (int)(shown / 1000) & 7 : 0) << 29;
}

static void frame(void)
{
    const tune_t *t = tune();
    linked = t->valid && t->len > 0 && !t->remote;
    const uint32_t want = (t->valid ? t->id : 2) + (language_en ? 7 : 0);
    if (want != song_id) { song_id = want; wound = false; write_names(); cover_in = 1; toy_top(); }     // first: a place wound to was in the song before
    if (seek_due)
    {
        seek_due = false;
        if (wound) { wound = false; tune_seek((uint32_t)shown); toy_top(); }
    }
    // Shrinking the cover takes a tenth of a second: not while something moves.
    const bool quiet = hand == NONE && !lead && !b.homing && fabsf(lid.w) < 3 && (seat != OUT || (out >= 1 && disc.w == 0));
    if (cover_in > 1) cover_in--;
    else if (cover_in == 1 && quiet)
    {
        if (art && t->valid && tune_cover(art, ART)) { cover_in = -1; pump(); shrink(); }
        else cover_in = 40;
    }
    // Its speed as a player reads it: the same length of track in every second.
    const float part = t->valid && t->len ? clampf((wound ? shown : (float)t->ms) / t->len, 0, 1) : 0;
    rpm = disc_rpm(disc_radius(part * DISC_END));
    rate = rpm * (6.2831853f / 60 / SLOWER);
    snd_loop(0, S_HINGE, squeal > .03f && lid.a > 0 ? squeal : 0, .8f + squeal * .5f);
    const float w = seat == OUT ? fabsf(disc.w) : 0;
    snd_loop(1, S_WHIRR, w > 3 ? clampf(w * .016f, 0, 1) : 0, clampf(w * .0196f, .3f, 1.7f));
    static float rubs, was;
    float d = fabsf(disc.a - was);
    was = disc.a;
    if (d > 3.14f) d = 0;
    rubs += ((hand == WIND || braked || (hand == SPIN && seat == OUT) ? clampf(d * 3.5f, 0, 1) : 0) - rubs) * .35f;
    snd_loop(2, S_RUB, rubs > .04f ? rubs : 0, .75f + rubs * .5f);
    if (drop && !b.homing) { drop = false; snd(S_CASE, .5f, 1, 0); }
    const uint32_t l = look();
    if (l != looked && looks++ % 5 == 0) toy_top();
}

static void vblank(void)
{
    if (!art || !fresh) return;
    const uint32_t half = ART * ART;
    if (fresh & 1) { if (gx_live(CD_COVER_AT, art, half)) fresh &= ~1; }
    else if (fresh & 2) { if (gx_live(CD_COVER_AT + half, art + half / 2, half)) fresh &= ~2; }
    else if (fresh & 4) { if (gx_live(CD_TITLE_AT, printed, ART * 32 * 2)) fresh &= ~4; }
    else if (fresh & 8) { if (gx_live(CD_SPINE_AT, spines, ART * 16 * 2)) fresh &= ~8; }
    else if (gx_live(CD_SMALL_AT, small, SMALL * SMALL * 2)) fresh &= ~16;
}

// ---- The disc and its light

enum { SEG = 28 };
static int16_t cs[SEG + 1], sn[SEG + 1];                // of its corners, 1 = 4096
#define FLAT(alpha, id) (3u << 6 | (uint32_t)(alpha) << 16 | (uint32_t)(id) << 24 | 1u << 13)      // no lamps: the colour comes with every corner

static inline void corner(int x, int y, int z, int u, int v, uint32_t rgb)
{
#ifndef MUSIC_UI_TEST
    GFX_COLOR = rgb;
    GFX_TEX_COORD = ((uint32_t)u & 0xFFFF) | (uint32_t)v << 16;
#else
    (void)u; (void)v; (void)rgb;
#endif
    vtxi(x, y, z);
}

typedef struct { float h, at; int glow; bool on; } lamp_t;   // the half vector in the plane of the disc: length and direction

// One face as a ring. The ring stands still, only its picture turns: so the light on it does not turn with it.
static void face(const mt *m, int side, bool fast, int alpha, const lamp_t lamp[2])
{
    const uint32_t tex = side ? (fast ? CD_DATA_FAST_TEX : CD_DATA_TEX) : fast ? CD_LABEL_FAST_TEX : CD_LABEL_TEX;
    const uint32_t pal = side ? (fast ? CD_DATA_FAST_TPAL : CD_DATA_TPAL) : fast ? CD_LABEL_FAST_TPAL : CD_LABEL_TPAL;
    const int r0 = (int)(CD_R_IN * 2048), r1 = (int)(CD_R_OUT * 2048), z = side ? -(int)(.06f * 2048) : (int)(.06f * 2048);
    const int half = fast ? 32 : 64, k = fast ? 1365 : 2731, base = side ? 21 : 26;    // k: 1/256 texels in a centimetre
    const int spin = (int)(disc.a * 5215.19f), a0 = (int)(lamp[0].at * 5215.19f), a1 = (int)(lamp[1].at * 5215.19f);
    const int t0 = (int)(CD_R_IN * k), t1 = (int)(CD_R_OUT * k);
    gx_image(m, FLAT(alpha, 21), 0x7FFF, 0, tex, pal);
    gx_strip(QUAD_STRIP);
    for (int i = 0; i <= SEG; i++)
    {
        const int at = i * 32768 / SEG, c = cosLerp(at - spin), s = sinLerp(at - spin), mir = side ? -1 : 1;
        // Two bright fans where the grooves mirror a lamp, fainter ones for the other.
        int p = cosLerp(at - a0), q = cosLerp(at - a1);
        p = p * p >> 12;
        q = q * q >> 12;
        int v = base + (lamp[0].on ? p * p >> 21 : 0) + (lamp[1].on ? q * q >> 23 : 0);
        if (v > 31) v = 31;
        const uint32_t rgb = v | v << 5 | (v < 31 ? v + 1 : 31) << 10;
        corner(cs[i] * r0 >> 12, sn[i] * r0 >> 12, z, half * 16 + (mir * c * t0 >> 16), half * 16 - (s * t0 >> 16), rgb);
        corner(cs[i] * r1 >> 12, sn[i] * r1 >> 12, z, half * 16 + (mir * c * t1 >> 16), half * 16 - (s * t1 >> 16), rgb);
    }
    gx_done();
}

// The colours: where the grooves lie square to the plane of lamp and eye, light comes back whose wave length is
// 1.6 micrometres times h, or a half, a third ... of it. Nearer to the eye h changes along the radius.
static void rainbow(const mt *m, int side, const lamp_t *l, float dist, int id)
{
    enum { FAN = 6 };
    if (!l->on) return;
    const float wide = clampf(.20f / (l->h + .02f), .13f, 1.15f), k = 1.6f / CD_S_MAX * 128 * 16;
    const int z = side ? -(int)(.115f * 2048) : (int)(.115f * 2048), r0 = (int)(CD_R_DATA * 2048), r1 = (int)(CD_R_OUT * 2048);
    gx_image(m, FLAT(l->glow, id), 0x7FFF, 0, CD_SPECTRUM_TEX | 1u << 16 | 1u << 18, CD_SPECTRUM_TPAL);
    for (int q = 1; q >= -1; q -= 2)
    {
        const int u0 = (int)((q * l->h - CD_R_DATA * dist) * k), u1 = (int)((q * l->h - CD_R_OUT * dist) * k);
        gx_strip(QUAD_STRIP);
        for (int i = 0; i <= FAN; i++)
        {
            const float t = i * (2.f / FAN) - 1;
            const int at = (int)((l->at + t * wide + (q < 0 ? 3.14159f : 0)) * 5215.19f), c = cosLerp(at), s = sinLerp(at), v = (int)(fabsf(t) * 15.5f * 16);
            corner(c * r0 >> 12, s * r0 >> 12, z, u0, v, 0x7FFF);
            corner(c * r1 >> 12, s * r1 >> 12, z, u1, v, 0x7FFF);
        }
        gx_done();
    }
}

static void draw_disc(float eye)
{
    rot_t r;
    const mt m = disc_mt(&r);
    float v[3] = {-m.m[0][3] / 4096.f, -m.m[1][3] / 4096.f, eye - m.m[2][3] / 4096.f};
    const float far = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; i++) v[i] /= far;
    const float up = v[0] * r.m[2] + v[1] * r.m[5] + v[2] * r.m[8];
    const int side = up < 0;
    static const float to[2][3] = {{.424f, .707f, .566f}, {-.867f, -.108f, .488f}};     // the two lamps of gx.c, seen from the disc
    lamp_t lamp[2];
    for (int k = 0; k < 2; k++)
    {
        float x = 0, y = 0, n = 0;
        for (int i = 0; i < 3; i++) { const float h = v[i] + to[k][i]; x += h * r.m[i * 3]; y += h * r.m[i * 3 + 1]; n += to[k][i] * r.m[i * 3 + 2]; }
        lamp[k].h = sqrtf(x * x + y * y);
        lamp[k].at = atan2f(y, x);
        const float falls = side ? -n : n;              // on this face at all
        lamp[k].on = falls > .04f;
        lamp[k].glow = (int)(clampf(falls * 3, 0, 1) * (k ? 15 : side ? 29 : 22)) + 1;
    }
    const float w = seat == OUT ? fabsf(disc.w) : 0;
    const int still = w < 12 ? 31 : (int)(31 - (w - 12) * 1.3f);
    gx_part(&m, &cd_part[CD_RIM]);
    if (still < 31) face(&m, side, true, 31, lamp);
    if (still > 0) face(&m, side, false, still, lamp);
    if (!side && still > 14)
    {
        const mt z = mt_turn(2, disc.a * 57.2958f), q = mt_mul(&m, &z);
        gx_part(&q, &cd_part[CD_TITLE]);
    }
    if (seat == OUT && out > .75f)
    {
        // The finger comes from behind, whichever side that is.
        const mt f = mt_move(m.m[0][3] / 4096.f, m.m[1][3] / 4096.f, m.m[2][3] / 4096.f - (1 - out) * 16), lean = mt_turn(0, 14), q = mt_mul(&f, &lean);
        gx_part(&q, &cd_part[CD_FINGER]);
    }
    gx_part(&m, &cd_part[CD_MIDDLE]);
    if (fabsf(up) > .05f) for (int k = 1; k >= 0; k--) rainbow(&m, side, &lamp[k], 1.5f / far, 24 + k);     // as from an eye nearer than this one
}

static void draw(void)
{
    if (!cs[0]) for (int i = 0; i <= SEG; i++) { cs[i] = cosLerp(i * 32768 / SEG); sn[i] = sinLerp(i * 32768 / SEG); }
    const float o = open_part(), k = out * out * (3 - 2 * out), eye = (34 + o * 4) * (1 - k) + 34 * k;
    gx_begin(eye, 0, 0);
    const mt c = case_mt();
    {
        const mt s = mt_move(c.m[0][3] / 4096.f + .7f, c.m[1][3] / 4096.f - 1.5f, c.m[2][3] / 4096.f - 3.6f);
        gx_part(&s, &cd_part[CD_SHADOW]);
    }
    if (k > .3f)
    {
        const mt s = mt_move(1.9f + b.at[0] + 1.6f, b.at[1] - 1.8f, -4.5f);
        gx_part(&s, &cd_part[CD_SHADOW2]);
    }
    gx_part(&c, &cd_part[CD_BASE]);
    const mt l = lid_mt(&c, lid.a);
    if (lid.a > 1.5f || seat == OUT)
    {
        const mt at = mt_move(CD_CX, 0, -press * .07f), give = mt_scale(1 - press * .06f, 1 - press * .06f, 1);
        mt h = mt_mul(&c, &at);
        h = mt_mul(&h, &give);
        gx_part(&h, &cd_part[CD_HUB]);
    }
    gx_part(&l, &cd_part[CD_BOOK]);
    if (lid.a > 1.5f) gx_part(&l, &cd_part[CD_PAGE]);
    const bool before = lid.a > 95 || seat == OUT;      // which of the two clear things is nearer
    if (before) gx_part(&l, &cd_part[CD_LID]);
    if (lid.a > 1.5f || seat == OUT) draw_disc(eye);
    if (!before) gx_part(&l, &cd_part[CD_LID]);
}

// ---- The upper sheet

static void clock_text(char *to, size_t size, float ms_)
{
    const unsigned s = (unsigned)(ms_ / 1000);
    snprintf(to, size, "%u:%02u", s / 60, s % 60);
}

static void top(bool all)
{
    const tune_t *t = tune();
    looked = look();
    const float part = t->valid && t->len ? clampf((wound ? shown : (float)t->ms) / t->len, 0, 1) : 0, at = disc_radius(part * DISC_END);
    const int read = (int)(at * 4.6f + .5f), turn = (int)(disc.a * 5.1f) & 31;
    if (area(0, 18, 119, 66, 64, (uint32_t)read | (uint32_t)turn << 8 | (uint32_t)seat << 16 | (uint32_t)(b.r.m[8] < 0) << 18, all))
    {
        const int x = 51, y = 151;
        const uint16_t metal = blend(T->panel, T->text, 70), dark = blend(T->panel, T->text, 150);
        ring2(x, y, 11, 28, metal);
        if (t->valid && seat == SEATED) ring2(x, y, read - 1, read + 1, T->accent);     // where it is read
        ring2(x, y, 6, 8, metal);
        const float c = cosf(disc.a), s = sinf(disc.a) * (seat == OUT && b.r.m[8] < 0 ? -1 : 1);
        line2(x + (int)(c * 13), y - (int)(s * 13), x + (int)(c * 26), y - (int)(s * 26), dark);
        line2(x - (int)(c * 23), y + (int)(s * 23), x - (int)(c * 26), y + (int)(s * 26), dark);
    }
    char s[96], from[12], to[12];
    const int spin = (int)(fabsf(disc.w) * 9.549f + .5f);
    if (wound)
    {
        clock_text(from, sizeof(from), t->ms);
        clock_text(to, sizeof(to), shown);
        snprintf(s, sizeof(s), "%s → %s", from, to);
    }
    else if (seat == OUT) snprintf(s, sizeof(s), spin ? TX("손끝에서 분당 %d 회전", "%d turns a minute") : going_back ? TX("케이스로", "Back into its case") : TX("손끝에 멈춰 있음", "Still on the finger"), spin);
    else if (seat == FREED) snprintf(s, sizeof(s), "%s", TX("허브에서 빠짐", "Off the hub"));
    else if (run > .5f) snprintf(s, sizeof(s), TX("분당 %d 회전", "%d turns a minute"), (int)(rpm + .5f));
    else snprintf(s, sizeof(s), "%s", lid.a > 2 ? TX("케이스 열림", "Case open") : TX("케이스 닫힘", "Case shut"));
    row(1, 94, 121, 146, s, wound ? T->accent : T->text, LEFT);
    if (seat == OUT) snprintf(s, sizeof(s), "%s", b.r.m[8] < 0 ? TX("읽는 면", "The side that is read") : TX("인쇄한 면", "The printed side"));
    else if (seat == FREED) snprintf(s, sizeof(s), "%s", TX("끌면 나온다", "Drag it out"));
    else if (wound) snprintf(s, sizeof(s), "%s", TX("한 바퀴 5초", "5 s to the turn"));
    else if (run > .5f) snprintf(s, sizeof(s), TX("보이는 건 %d배 느리게", "shown %d times slower"), SLOWER);
    else snprintf(s, sizeof(s), "%s", TX("지름 12 cm, 두께 1.2 mm", "12 cm wide, 1.2 mm thick"));
    row(2, 94, 136, 146, s, T->sub, LEFT);
    if (seat != SEATED || !t->valid) snprintf(s, sizeof(s), "%s", TX("홈 간격 1.6 µm", "Grooves 1.6 µm apart"));
    else snprintf(s, sizeof(s), TX("읽는 곳: 중심에서 %d.%d cm", "Read %d.%d cm from the middle"), (int)at, (int)(at * 10) % 10);
    row(3, 94, 151, 146, s, T->sub, LEFT);
}

static int menu(const char *items[3])
{
    items[0] = seat == OUT ? TX("디스크 뒤집기", "Turn the disc") : lid.a > 60 ? TX("뚜껑 닫기", "Shut the lid") : TX("뚜껑 열기", "Open the lid");
    items[1] = seat == OUT ? TX("케이스에 넣기", "Put the disc back") : TX("디스크 꺼내기", "Take the disc out");
    items[2] = seat == OUT ? TX("손끝에서 돌리기", "Spin it") : TX("케이스 뒤집기", "Turn the case over");
    return 3;
}
static void chosen(int i)
{
    if (i == 0) { if (seat == OUT) turn_over(); else lid_button(); }
    else if (i == 1) out_or_in();
    else if (seat == OUT) keys(KEY_Y, KEY_Y, 0);
    else turn_over();
}
static void taste(void) { snd(S_UNLATCH, .9f, 1, .3f); snd_in(70, S_CRACK, .9f, 1, 0); snd_in(150, S_SHUT, .9f, 1, .2f); }
static void forget(void)
{
    leave();
    memset(&keep, 0, sizeof(keep));
    enter();
}

const toy_t toy_cd = {
    .id = "cd", .make = CD_MAKE, .ko = "CD와 케이스", .en = "CD and its case",
    .tip_ko = {"뚜껑|오른쪽을 들어서 연다", "디스크|돌리면 감기, 가운데는 빼기", "A·X·Y|뚜껑 · 꺼내기 · 돌리기"},
    .tip_en = {"Lid|lift its right side", "Disc|turn to wind, its hub frees it", "A X Y|lid, disc, spin"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
