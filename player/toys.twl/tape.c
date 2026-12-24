// A sixty-minute cassette: real proportions, two loose hubs, one tape between
// them, and a pencil. The song that plays is on side A: the reels stand where
// it stands, and the pencil in a hub winds it, five seconds to the turn.
// Without a song it is a tape of its own.
#include "toy.h"
#include "gen/tape.h"

enum { TURN_MS = 5000, INK_W = 128, INK_H = 32 };
static body_t b;
static reel_t reel;
static loose_t hub[2];
static int hand = -1, pencil = 1;       // the hub under the pen, the hub the pencil sticks in (-1: put away)
static float last_angle, free_play, crank, hub_w[2], speed, sway[3], sag, play_speed, wobble;
static bool playing, drop;              // playing: without a song, for its hiss and the turning reels
static int engaged, clock_, slip_until, wound_at;
static float shown;                     // place in the song as the reels have it, ms
static bool linked, wound;              // wound: the pencil has moved it, the player follows when the hand rests
static uint32_t song_id, label_id;
static uint16_t *ink;                   // the handwriting of both sides
static uint8_t ink_new;
static struct { float on; uint8_t pencil, flipped, used; } keep;

static mt toy_mt(void) { return body_mt(&b, 0, -.35f, 0); }
static float hub_x(int h) { return h ? TAPE_HX : -TAPE_HX; }
static bool from_back(void) { return b.r.m[8] < 0; }
// Positive turns take tape up on either hub: the tape comes over from the other side of the shell.
static float sense(int h) { return h ? 1.f : -1.f; }

static void home(bool flipped)
{
    b.home = rot_rest(-24, flipped ? 166 : -14);
}

static void enter(void)
{
    body_set(&b, rot_id());
    home(keep.flipped);
    b.r = b.home;
    if (!keep.used) { keep.on = REEL_LENGTH * .62f; keep.pencil = 2; keep.used = 1; }
    if (!(keep.on >= 0 && keep.on <= REEL_LENGTH)) keep.on = REEL_LENGTH * .62f;
    if (keep.pencil > 2) keep.pencil = 2;
    pencil = (int)keep.pencil - 1;
    reel = (reel_t){{keep.on, REEL_LENGTH - keep.on}, {.3f, 1.1f}, 0};
    hub[0] = hub[1] = (loose_t){{0}, {0}};
    hand = -1;
    playing = linked = wound = drop = false;
    play_speed = speed = sag = wobble = 0;
    engaged = clock_ = slip_until = 0;
    song_id = label_id = 0;
    ink = malloc(2 * INK_W * INK_H * 2);
    ink_new = 0;
    snd(S_CASE_DOWN, .7f, 1, 0);
}

static void leave(void)
{
    if (wound) { wound = false; tune_seek((uint32_t)shown); }
    if (!linked) keep.on = reel.on[0];
    keep.pencil = pencil + 1;
    toy_changed();
    free(ink);
    ink = NULL;
}

static bool near_hub(int x, int y, int *h, float *a)
{
    mt m = toy_mt();
    float lx, ly;
    if (!gx_pick(&m, x, y, from_back() ? -.45f : .45f, &lx, &ly)) return false;
    const int q = hand >= 0 ? hand : lx > 0;
    const float dx = lx - hub_x(q), dy = ly - TAPE_HY;
    if (dx * dx + dy * dy < .06f) return false;         // over the middle the angle says nothing
    *h = q;
    *a = atan2f(dy, dx);
    return hand >= 0 || dx * dx + dy * dy < 2.4f;
}

static void pen(int what, int x, int y)
{
    int h;
    float a;
    if (what == PEN_ON)
    {
        if (fabsf(b.r.m[8]) > .35f && near_hub(x, y, &h, &a))
        {
            hand = h;
            last_angle = crank = a;
            free_play = 0;
            engaged = 0;
            if (pencil >= 0 && pencil != h) { pencil = h; snd(S_TOOTH, .9f, .9f, 0); snd_in(8, S_KNOCK_SOFT, .5f, 1.1f, 0); }
            else snd(S_TOOTH, .35f, 1.1f, 0);
            return;
        }
        body_down(&b, x, y);
    }
    else if (what == PEN_GO)
    {
        if (hand < 0) { body_move(&b, x, y); return; }
        if (!near_hub(x, y, &h, &a)) return;
        float d = a - last_angle;
        if (d > 3.14159f) d -= 6.28319f;
        if (d < -3.14159f) d += 6.28319f;
        last_angle = crank = a;
        free_play += d;
    }
    else { hand = -1; body_up(&b); }
}

static void flip(void)
{
    keep.flipped = !keep.flipped;
    home(keep.flipped);
    b.homing = drop = true;
    snd(S_BEAD, .3f, .7f, 0);
}

static void put_pencil(void)
{
    pencil = pencil < 0 ? (from_back() ? 0 : 1) : -1;
    if (pencil >= 0) { snd(S_TOOTH, 1, .85f, .3f); snd_in(10, S_KNOCK, .5f, 1.1f, .3f); }
    else snd(S_TOOTH, .6f, 1.2f, .3f);
}

static void press(void)                 // play and stop, with the clunk of the deck
{
    const bool on = linked ? !tune()->playing : !playing;
    snd(S_CLUNK, 1, on ? 1 : .92f, 0);
    if (linked) tune_key(TUNE_PAUSE);
    else playing = on;
    if (on && pencil >= 0) put_pencil();
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    (void)up;
    body_tilt(&b, held);
    if (down & KEY_A) flip();
    if (down & KEY_Y) put_pencil();
    if (down & KEY_X) press();
}

static void reels_as_song(void)
{
    const float room = REEL_LENGTH - reel.slack, part = tune()->len ? clampf(shown / tune()->len, 0, 1) : 0;
    reel.on[1] = room * part;
    reel.on[0] = room - reel.on[1];
}

static void step(void)
{
    const tune_t *t = tune();
    body_step(&b);
    clock_++;
    const bool runs = linked ? t->playing : playing;
    // The hubs fall about in their holes: 1 to 1.9 mm across, 1.3 mm along.
    static const float room[3] = {.072f, .072f, .062f};
    for (int h = 0; h < 2; h++)
    {
        const float tight = reel.slack > .5f ? 1.f : .72f, pull[3] = {b.pull[0] - b.w[1] * b.w[1] * hub_x(h) * .5f, b.pull[1], b.pull[2]};
        float hit = loose_step(&hub[h], pull, room, .28f, DT);
        if (h == hand || h == pencil || runs) hit *= .35f;
        if (hit > 7)
        {
            const float loud = clampf((hit - 5) * .021f * tight, 0, 1), heavy = reel.on[h] / REEL_LENGTH;
            snd(loud > .28f ? S_KNOCK : S_KNOCK_SOFT, loud > .28f ? loud : loud * 2.2f + .1f, 1.12f - heavy * .22f, hub_x(h) * (from_back() ? -.2f : .2f));
        }
    }
    // Rough handling pulls tape out of the shell.
    if (b.jolt > 5 && !runs && !(clock_ & 7) && reel.slack < 6)
    {
        const int h = clock_ >> 3 & 1;
        if (reel.on[h] > 1) { reel.on[h] -= .02f * b.jolt; reel.slack += .02f * b.jolt; reel.turn[h] -= .01f * b.jolt * sense(h); }
    }
    // The pencil: a corner has to meet a tooth first, and a hasty hand slips out.
    float moved = 0;
    if (hand >= 0 && clock_ > slip_until)
    {
        float d = clampf(free_play, -.11f, .11f);
        free_play -= d;
        const int dir = d > .0004f ? 1 : d < -.0004f ? -1 : 0;
        static float lash;
        if (dir && dir != engaged)
        {
            lash += fabsf(d);
            if (lash > (pencil == hand ? .16f : .04f))
            {
                engaged = dir;
                lash = 0;
                snd(S_TOOTH, clampf(.25f + fabsf(d) * 9, 0, 1), pencil == hand ? 1 : 1.25f, hub_x(hand) * .15f);
            }
            d = 0;
        }
        if (fabsf(d) > .098f && fabsf(free_play) > 1.2f)        // faster than about three turns a second
        {
            slip_until = clock_ + 30;
            free_play = 0;
            engaged = 0;
            wobble = 1;
            snd(S_SLIP, .9f, 1, hub_x(hand) * .15f);
        }
        else if (d != 0)
        {
            const int o = !hand;
            const float before = reel.on[o], mine = reel_radius(reel.on[hand]);
            moved = reel_wind(&reel, hand, d * sense(hand));
            if (moved == 0 && fabsf(d) > .01f && !(clock_ & 31)) snd(S_TOOTH, .5f, .8f, 0);
            if (linked && before > reel.on[o])
            {
                shown = clampf(shown + (before - reel.on[o]) / mine * (TURN_MS / 6.28319f) * (hand ? 1 : -1), 0, t->len > 1500 ? t->len - 1500 : 0);
                wound = true;
                wound_at = clock_;
            }
        }
        hub_w[hand] = d / DT;
    }
    else free_play = 0;
    if (linked)
    {
        if (wound && clock_ - wound_at > (hand >= 0 ? 160 : 60)) { wound = false; tune_seek((uint32_t)shown); wound_at = clock_; }
        // Until the player has got there, and never while the pencil winds, the reels wait.
        if (!wound && clock_ - wound_at > 90)
        {
            const float to = (float)t->ms - shown;
            if (fabsf(to) < 1200) shown += to * .05f;           // it runs
            else                                                // another song, or another place: the deck winds
            {
                const float go = clampf(to * .02f, -t->len * .004f - 60, t->len * .004f + 60);
                shown += go;
                const float a = clampf(go * .02f, -.3f, .3f);
                reel.turn[1] += a;
                reel.turn[0] -= a;
                moved = a * 1.6f;
            }
        }
        play_speed += ((runs && hand < 0 ? 1 : 0) - play_speed) * .02f;
        if (runs && reel.slack > 0) reel.slack = reel.slack > .02f ? reel.slack - .02f : 0;     // the deck takes the loop in
        const float cm = REEL_SPEED * DT * play_speed;
        reel.turn[1] += cm / reel_radius(reel.on[1]);
        reel.turn[0] -= cm / reel_radius(reel.on[0]);
        reels_as_song();
    }
    else if (playing || play_speed > .02f)
    {
        play_speed += ((playing ? 1 : 0) - play_speed) * (playing ? .018f : .05f);
        const float cm = REEL_SPEED * DT * play_speed, got = reel_wind(&reel, keep.flipped ? 0 : 1, cm / reel_radius(reel.on[!keep.flipped]));
        if (playing && got < cm * .5f) { playing = false; snd(S_CLUNK, 1, .95f, 0); }
    }
    for (int h = 0; h < 2; h++) if (fabsf(reel.turn[h]) > 6283) reel.turn[h] = fmodf(reel.turn[h], 6.2831853f);
    speed += (fabsf(moved) / DT - speed) * .06f;
    wobble *= .985f;
}

static void write_label(void)
{
    const tune_t *t = tune();
    if (!ink) return;
    uint16_t *back = ink + INK_W * INK_H;
    memset(ink, 0, 2 * INK_W * INK_H * 2);
    const uint16_t blue = RGB15(3, 5, 15), green = RGB15(5, 7, 6), red = RGB15(24, 5, 4);
    const bool ko = !language_en;
    const char *a1 = t->valid ? t->title : ko ? "여름밤 산책" : "Summer night walk", *a2 = t->valid ? t->artist : "'07. 8";
    const char *b1 = t->valid ? (*t->artist ? t->artist : t->title) : ko ? "막차를 놓치고" : "Missed the last bus", *b2 = t->valid ? "" : "'07. 9";
    char len[16] = "";
    if (t->valid && t->len) snprintf(len, sizeof(len), "%u:%02u", (unsigned)(t->len / 60000), (unsigned)(t->len / 1000 % 60));
    words(ink, INK_W, INK_H, 2, 0, 117, a1, FONT_12, blue, true);
    words(ink, INK_W, INK_H, 2, 12, 85, a2, FONT_12, t->valid ? blue : red, true);
    words(ink, INK_W, INK_H, 91, 12, 28, len, FONT_12, red, true);
    words(back, INK_W, INK_H, 2, 0, 117, b1, FONT_12, green, true);
    words(back, INK_W, INK_H, 2, 12, 117, b2, FONT_12, red, true);
    ink_new = 3;
}

static void frame(void)
{
    const tune_t *t = tune();
    const bool link = t->valid && t->len > 0;
    if (link != linked || (link && t->id != song_id))
    {
        if (link && !linked) shown = (float)t->ms;      // the first look at it: no winding
        linked = link;
        song_id = t->id;
        wound = playing = false;
        if (!link) reel.on[0] = REEL_LENGTH - reel.slack - reel.on[1];
    }
    const uint32_t want = (t->valid ? t->id : 2) + (language_en ? 7 : 0);
    if (want != label_id) { label_id = want; write_label(); toy_top(); }
    const bool runs = linked ? t->playing : playing;
    const float winding = clampf(speed * .035f, 0, 1);
    snd_loop(0, S_TAPE, winding > .05f ? winding : runs && !linked ? .28f : 0, winding > .05f ? .7f + clampf(speed * .012f, 0, .7f) : .8f);
    sag += (reel.slack * .34f - sag) * .2f;
    for (int i = 0; i < 3; i++) sway[i] += (clampf(b.pull[i] / 981, -1.5f, 1.5f) - sway[i]) * .14f;
    if (drop && !b.homing) { drop = false; snd(S_CASE_DOWN, .55f, 1, 0); }
}

static void vblank(void)
{
    if ((ink_new & 1) && gx_live(TAPE_TITLE_A_AT, ink, INK_W * INK_H * 2)) ink_new &= ~1;
    else if ((ink_new & 2) && gx_live(TAPE_TITLE_B_AT, ink + INK_W * INK_H, INK_W * INK_H * 2)) ink_new &= ~2;
}

static void wound_tape(const mt *m, int h, float spin)      // its two faces and the shiny edge of the layers
{
    enum { N = 20 };
    const float radius = reel_radius(reel.on[h]);
    if (radius < 1.1f) return;
    const int r = (int)(radius * 2048), x = (int)((hub_x(h) + hub[h].p[0]) * 2048), y = (int)((TAPE_HY + hub[h].p[1]) * 2048), z = (int)(hub[h].p[2] * 2048), thick = 389;
    const int turn = (int)(spin * 2 * 5215.19f), cs = cosLerp(turn) * 225 >> 12, sn = sinLerp(turn) * 225 >> 12;
    static int16_t c[N + 1], s[N + 1];
    if (!c[0]) for (int i = 0; i <= N; i++) { c[i] = cosLerp(i * 32768 / N); s[i] = sinLerp(i * 32768 / N); }
    gx_plain(m, SOLID, RGB15(11, 7, 5), RGB15(2, 1, 1));
    for (int f = 1; f >= -1; f -= 2)
    {
        gx_strip(QUAD_STRIP);
        for (int k = 0; k <= N; k++)
        {
            const int i = f > 0 ? k : N - k;                // streaks of light that turn with the reel
            nrmi(i & 1 ? cs : -sn, i & 1 ? sn : cs, f * 409);
            vtxi(x + (c[i] >> 1), y + (s[i] >> 1), z + f * thick);
            vtxi(x + (c[i] * r >> 12), y + (s[i] * r >> 12), z + f * thick);
        }
        gx_done();
    }
    gx_strip(QUAD_STRIP);
    for (int i = 0; i <= N; i++)
    {
        const int u = x + (c[i] * r >> 12), v = y + (s[i] * r >> 12);
        nrmi(c[i] * 511 >> 12, s[i] * 511 >> 12, 0);
        vtxi(u, v, z + thick);
        vtxi(u, v, z - thick);
    }
    gx_done();
}

static void loop_of_tape(const mt *m)
{
    if (sag < .05f) return;
    gx_plain(m, BOTH, RGB15(13, 8, 6), RGB15(2, 1, 1));
    // Seen from the front a tape is only an edge; hanging free it twists and shows its face.
    gx_strip(QUAD_STRIP);
    for (int i = 0; i <= 14; i++)
    {
        const float u = i / 14.f, d = sinf(u * 3.1416f), c = cosf(u * 3.1416f), t = d * (.9f + sinf(u * 9 + sag * .7f) * .5f), ct = cosf(t), st = sinf(t);
        const float x = -c * (.55f + .30f * sag * d) + sway[0] * sag * d * .9f;
        const float y = -TAPE_H / 2 + .1f - sag * d * (.72f + .28f * clampf(-sway[1], -.8f, 1)), z = sway[2] * sag * d * .6f;
        nrm(st * .6f * (i & 1 ? 1 : .4f), .35f, .75f * ct + .1f);
        vtx(x + st * .19f, y + st * .06f, z + ct * .19f);
        vtx(x - st * .19f, y - st * .06f, z - ct * .19f);
    }
    gx_done();
}

static void draw(void)
{
    gx_begin(26, 0, 0);
    const mt m = toy_mt(), s = mt_move(b.at[0] + .5f, b.at[1] - 1.9f, -3.4f);
    gx_part(&s, &tape_part[TAPE_SHADOW]);
    gx_part(&m, &tape_part[TAPE_SHELL]);
    gx_part(&m, &tape_part[from_back() ? TAPE_INK_B : TAPE_INK_A]);
    for (int h = 0; h < 2; h++)
    {
        const mt t = mt_move(hub_x(h) + hub[h].p[0], TAPE_HY + hub[h].p[1], hub[h].p[2]), z = mt_turn(2, reel.turn[h] * sense(h) * 57.2958f);
        mt q = mt_mul(&t, &z);
        q = mt_mul(&m, &q);
        gx_part(&q, &tape_part[TAPE_HUB]);
        wound_tape(&m, h, reel.turn[h] * sense(h));
    }
    loop_of_tape(&m);
    if (pencil >= 0)
    {
        // Held a little askew, or it would not grip.
        const int h = pencil;
        const float lean = hand == h ? 13 + wobble * 12 : 9, back = from_back() ? 180 : 0, turn = reel.turn[h] * sense(h) * 57.2958f, c = hand == h ? crank * 57.2958f : 40;
        mt q = mt_move(hub_x(h), TAPE_HY, 0), l = mt_turn(1, lean);
        const mt a = mt_turn(2, c), z = mt_turn(2, turn - c), x = mt_turn(0, 90 + back), d = mt_move(0, .35f, 0);
        if (back) { l.m[0][2] = -l.m[0][2]; l.m[2][0] = -l.m[2][0]; }
        q = mt_mul(&m, &q);
        q = mt_mul(&q, &a);
        q = mt_mul(&q, &l);
        q = mt_mul(&q, &z);
        q = mt_mul(&q, &x);
        q = mt_mul(&q, &d);
        gx_part(&q, &tape_part[TAPE_PENCIL]);
    }
    gx_part(&m, &tape_part[TAPE_PANE]);
}

static void clock_text(char *out, size_t size, float ms)
{
    const unsigned s = (unsigned)(ms / 1000);
    snprintf(out, size, "%u:%02u", s / 60, s % 60);
}

static void top(bool all)
{
    const tune_t *t = tune();
    const uint16_t brown = blend(T->panel, RGB15(13, 7, 4), 215), rim = blend(T->panel, T->text, 200), hole = T->panel;
    const int left = from_back() ? 1 : 0;
    uint32_t key = left;
    for (int h = 0; h < 2; h++) key = key * 97 + (int)(reel_radius(reel.on[h]) * 11.2f + .5f) * 24 + ((int)(reel.turn[h] * 3.8197f) & 3);
    if (area(0, 18, 122, 104, 56, key, all))
        for (int i = 0; i < 2; i++)
        {
            const int h = i ? !left : left, x = 45 + i * 50;
            const float a = reel.turn[h] * sense(h) * (left ? -1 : 1);
            ring2(x, 150, 12, (int)(reel_radius(reel.on[h]) * 11.2f + .5f), brown);
            ring2(x, 150, 6, 12, rim);
            for (int k = 0; k < 6; k++)
            {
                const float c = cosf(a + k * 1.0472f), s = sinf(a + k * 1.0472f);
                line2(x + (int)(c * 6.4f), 150 - (int)(s * 6.4f), x + (int)(c * 3.6f), 150 - (int)(s * 3.6f), rim);
            }
            ring2(x, 150, 0, 2, hole);
        }
    char s[64], from[12], to[12];
    if (linked)
    {
        clock_text(from, sizeof(from), t->ms);
        clock_text(to, sizeof(to), shown);
        if (wound) snprintf(s, sizeof(s), "%s → %s", from, to);
        else
        {
            clock_text(to, sizeof(to), t->len > t->ms ? t->len - t->ms : 0);
            snprintf(s, sizeof(s), TX("남은 시간 %s", "%s left"), to);
        }
    }
    else snprintf(s, sizeof(s), TX("남은 시간 %d:%02d", "%d:%02d left"), (int)(reel.on[left] / REEL_SPEED) / 60, (int)(reel.on[left] / REEL_SPEED) % 60);
    row(1, 132, 122, 108, s, wound ? T->accent : T->text, LEFT);
    const int h = hand >= 0 ? hand : !left;
    const float turn = 6.2832f * reel_radius(reel.on[h]) / REEL_SPEED;
    if (linked) snprintf(s, sizeof(s), TX("연필 한 바퀴 5초", "5 s to the turn"));
    else snprintf(s, sizeof(s), TX("한 바퀴 %d.%d초", "%d.%d s to the turn"), (int)turn, (int)(turn * 10) % 10);
    row(2, 132, 137, 108, s, T->sub, LEFT);
    if (reel.slack > .6f) snprintf(s, sizeof(s), TX("늘어진 테이프 %d cm", "%d cm hang out"), (int)(reel.slack + .5f));
    else snprintf(s, sizeof(s), "%s", (linked ? t->playing : playing) ? TX("초속 4.76 cm", "4.76 cm a second") : speed > 1 ? TX("감는 중", "winding") : TX("팽팽해요", "taut"));
    row(3, 132, 152, 108, s, reel.slack > .6f ? T->accent : T->sub, LEFT);
    row(4, 132, 167, 108, reel.slack > SLACK_MAX - .2f ? TX("거꾸로 돌려 감기", "wind it the other way") : hand >= 0 && reel.on[!hand] < 1 ? TX("테이프 끝", "end of the tape") : "", T->accent, LEFT);
}

static char line[3][32];
static int menu(const char *items[3])
{
    snprintf(line[0], sizeof(line[0]), "%s", pencil >= 0 ? TX("연필 빼기", "Take the pencil out") : TX("연필 꽂기", "Put the pencil in"));
    snprintf(line[1], sizeof(line[1]), "%s", TX("뒤집기", "Turn it over"));
    items[0] = line[0];
    items[1] = line[1];
    return 2;
}
static void chosen(int i) { if (i) flip(); else put_pencil(); }
static void taste(void) { snd(S_KNOCK, .9f, 1, -.3f); snd_in(40, S_KNOCK, .7f, 1.1f, .3f); }
static void forget(void)
{
    keep.used = keep.flipped = 0;
    leave();
    keep.used = 0;
    enter();
}

const toy_t toy_tape = {
    .id = "tape", .make = TAPE_MAKE, .ko = "카세트테이프", .en = "Cassette",
    .tip_ko = {"구멍|빙글빙글 돌리면 감긴다", "흔들기|릴이 달그락, 테이프가 빠진다", "A·Y·X|뒤집기 · 연필 · 틀기"},
    .tip_en = {"Hub|turn it round and round", "Shake|the hubs rattle", "A Y X|flip, pencil, play"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
