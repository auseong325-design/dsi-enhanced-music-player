// The capsule machine of a stationery shop. One full turn of the handle, tooth
// by tooth, and a capsule falls; twisted open, it holds something from the
// drawer itself (a sticker, an old note, a cover) or one of a few small things.
// The coin is always there, and nothing is counted.
#include <malloc.h>
#include "toy.h"
#include "phys_capsule.h"
#include "gen/capsule.h"
#include "../arm9/source/cover_cache.h"
#include "../arm9/source/storage.h"
#include "../arm9/source/studio/cards.h"
#define pack_t studio_pack_t             // another type of that name, for PNG files
#include "../arm9/source/studio/files.h"
#undef pack_t
#include "../arm9/source/studio/stamp.h"

enum { READY, DROP, TRAY, ROLL, FRONT, LIFT, HAND, OPEN, BACK };
enum { IN_STICKER, IN_NOTE, IN_COVER, IN_STAMP, IN_THING, KINDS };
enum { MARBLE, RING, STAR, CAR, RUBBER, STONES, TOP_, SLAP, THINGS };
enum { TEETH = 12, ART = 128, SMALL = 64, COLORS = 6, TAKES_AT = 9, BUILT_IN = 24 };   // BUILT_IN: stickers of the drawer, see stamp.h
#define TURN 6.2831853f
#define TOOTH (TURN / TEETH)
#define SIZE (1 / 17.5f)                // units to a dot of a picture in the hand: a little more than one dot of the display

static const char *const thing_ko[THINGS] = {"유리구슬", "보석 반지", "종이별", "꼬마 자동차", "탱탱볼", "공기 다섯 알", "팽이", "끈끈이 손"};
static const char *const thing_en[THINGS] = {"Glass marble", "Jewel ring", "Paper star", "Tiny car", "Bouncy ball", "Five gonggi stones", "Spinning top", "Sticky hand"};
static const char *const play_ko[THINGS] = {"톡 치면 통 하고 돌아요", "톡 치면 빙그르르 돌아요", "톡 치면 폴짝 뛰어요", "톡 치면 뒤로 갔다 달려요", "톡 치면 튀어 올라요", "톡 치면 던졌다 받아요", "톡 치면 돌아요", "톡 치면 늘어났다 철썩"};
static const char *const play_en[THINGS] = {"Tap it: it hops and rolls", "Tap it: it twirls", "Tap it: it hops", "Tap it: back, and off", "Tap it: up it goes", "Tap to throw and catch", "Tap it to spin", "Tap it: slap!"};
static const uint8_t thing_part[THINGS] = {CAPSULE_MARBLE, CAPSULE_RING, CAPSULE_STAR, CAPSULE_CAR, CAPSULE_RUBBER, CAPSULE_STONE, CAPSULE_TOP, CAPSULE_HAND};
static const uint8_t small_part[THINGS] = {CAPSULE_S_MARBLE, CAPSULE_S_RING, CAPSULE_S_STAR, CAPSULE_S_CAR, CAPSULE_S_RUBBER, CAPSULE_S_STONE, CAPSULE_S_TOP, CAPSULE_S_HAND};

typedef struct {
    uint8_t kind, thing, w, h, page, color;     // w, h: its picture; page: where a note opens
    uint16_t wide;                              // of the picture in the hand, 1/256 unit
    char name[64], more[48], path[NOTE_PATH + 32];
} prize_t;
typedef struct { char magic[4]; prize_t p; uint16_t px[SMALL * SMALL]; } record_t;

static body_t b, c;                     // the machine, and what is held in the hand
static caps_t caps;
static loose_t coins, boxed;
static int state, t, clock_, quiet_until;
static bool crank_held, drive, a_held, by_itself, coin_in, sinking, twist_held, opened, turning_b, turning_c, drawn;
static float crank, want, crank_angle, crank_was, crank_w, coin_a;
static bool pawl_said;
static float flap, flap_w;
static float twist, lead, slipped, stick;
static float away, near_, spread;       // the machine out of sight, the hand's view, the open halves
static float fold[2], curl, curl_w;
static int unfolded;
static int play_t;                      // since the content was touched, -1 = at rest
static float hop, hop_v, spin, spin_w, run;
static int touch_x, touch_y; static bool touch_moved;
static int taken, ball_color, stand_at; // stand_at: when it tips back onto its foot
static bool tipped;
static uint8_t color_of[CAPS];
static uint16_t color[COLORS];
static uint32_t song_id;
static prize_t got, last;               // in the capsule; beside the machine
static bool has_last, has_got, last_new, stamps_on;
static uint8_t bag;                     // kinds that came out since all of them did
static uint16_t *art, *small, *px;      // pictures as the 3D circuit takes them; one while it is made
static uint8_t art_new, small_new;
static struct { uint8_t version, out, color, last; } keep;

#define FRONT_AT_X -5.f
#define FRONT_AT_Y -3.7f
#define FRONT_AT_Z 3.2f
#define LAST_X 5.05f
#define LAST_Y -4.05f
#define LAST_Z 2.2f

static mt box_mt(void) { return body_mt(&b, 0, .28f - away * 13, 0); }
static mt hand_mt(void) { return body_mt(&c, 0, -.15f, 4); }
static float ease(float u) { u = clampf(u, 0, 1); return u * u * (3 - 2 * u); }
static const char *prize_name(const prize_t *p)
{
    if (p->kind == IN_THING) return TX(thing_ko[p->thing], thing_en[p->thing]);
    if (p->kind == IN_STICKER) return TX("내가 만든 스티커", "A sticker of yours");
    if (p->kind == IN_STAMP) return TX("서랍의 스티커", "A sticker from the drawer");
    if (p->kind == IN_COVER) return TX("앨범 그림 카드", "A card with a cover");
    return TX("접어 둔 쪽지", "A folded note");
}

// ---- What is inside

static uint16_t *at(uint16_t *p, int w, int x, int y) { return p + y * w + x; }

static void on_card(const uint16_t *s, int w, int h, int edge, bool paint)      // a picture on its backing: px, got.w x got.h
{
    const int W = w + 2 * edge, H = h + 2 * edge;
    const uint16_t paper = RGB15(31, 30, 28) | 0x8000, cut = RGB15(24, 25, 25) | 0x8000;
    for (int i = 0; i < W * H; i++) px[i] = paper;
    if (paint)                                          // the line of the knife, two dots around the picture
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (s[y * w + x] & 0x8000)
                    for (int k = 0; k < 4; k++)
                    {
                        static const int8_t d[4][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}};
                        *at(px, W, x + edge + d[k][0], y + edge + d[k][1]) = cut;
                    }
    if (paint)
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (s[y * w + x] & 0x8000)
                    for (int v = -1; v <= 1; v++) for (int u = -1; u <= 1; u++) *at(px, W, x + edge + u, y + edge + v) = RGB15(31, 31, 31) | 0x8000;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (s[y * w + x] & 0x8000) *at(px, W, x + edge, y + edge) = s[y * w + x];
    for (int x = 0; x < W; x++) *at(px, W, x, 0) = *at(px, W, x, H - 1) = cut;
    for (int y = 0; y < H; y++) *at(px, W, 0, y) = *at(px, W, W - 1, y) = cut;
    got.w = W;
    got.h = H;
}

static bool put_stamp(int stamp)
{
    stamp_t s;
    if (!stamps_get(stamp, &s, true) || s.w < 1 || s.h < 1 || s.w > STAMP_SIZE || s.h > STAMP_SIZE) return false;
    on_card(s.px, s.w, s.h, 7, true);
    return true;
}

static bool usable(const note_rec_t *r, bool song)
{
    return r && !(r->flags & NOTE_TRASHED) && (song ? r->song != 0 : r->kind == NOTE_TEXT || r->kind == NOTE_STICKY);
}

static int some_note(bool song)         // any of them, each as likely
{
    int n = 0, best = -1;
    for (int i = 0; i < notes_count(); i++) if (usable(notes_at(i), song) && toy_random() * ++n < 1) best = i;
    return best;
}

static bool put_note(void)
{
    const int i = some_note(false);
    if (i < 0) return false;
    const note_rec_t r = *notes_at(i);
    static char path[NOTE_PATH + 32];
    notes_path(&r, path, sizeof(path));
    snprintf(got.path, sizeof(got.path), "%s", notes_name(&r));     // below Drawer/: the card may sit in another slot next time
    pump();
    if (!sticky_read(path, r.color, px)) return false;
    pump();
    for (int k = 0; k < STICKY_W * STICKY_H; k++) if (!(px[k] & 0x8000)) px[k] = RGB15(31, 30, 26) | 0x8000;
    note_label(&r, got.name, sizeof(got.name));
    date_text(r.date, true, got.more, sizeof(got.more));
    got.w = STICKY_W;
    got.h = STICKY_H;
    got.page = kind_page(r.kind);
    return true;
}

static bool put_cover(void)
{
    enum { EDGE = 4, SIDE = 80 };
    bool ok = false;
    uint16_t *own = memalign(32, COVER_BOX * COVER_BOX * 2), *cut = malloc(SIDE * SIDE * 2);
    if (own && cut)
    {
        // A song that a note remembers; otherwise the one that plays.
        const int i = toy_card() && (toy_random() < .7f || !tune()->valid) ? some_note(true) : -1;
        static note_t n;
        static track_info_t info;
        if (i >= 0 && notes_info(notes_name(notes_at(i)), &n) && *n.song && (n.pin == PIN_NONE || n.pin == PIN_SONG || n.pin == PIN_COVER))
        {
            static char path[300];
            snprintf(path, sizeof(path), "%s%s", card(), n.song);
            pump();
            if (decoder_supported(path) && file_there(path) && decoder_probe(path, &info) && cover_load(path, &info, own, COVER_BOX, RGB15(28, 27, 25) | 0x8000))
            {
                shrink(own, COVER_BOX, COVER_BOX, cut, SIDE, SIDE, RGB15(28, 27, 25) | 0x8000);
                clip_line(got.name, sizeof(got.name), *n.title ? n.title : "");
                clip_line(got.more, sizeof(got.more), n.artist);
                ok = true;
            }
            pump();
        }
        if (!ok && tune_cover(cut, SIDE))
        {
            clip_line(got.name, sizeof(got.name), tune()->title);
            clip_line(got.more, sizeof(got.more), tune()->artist);
            ok = true;
        }
        if (ok)
        {
            for (int k = 0; k < SIDE * SIDE; k++) cut[k] |= 0x8000;
            on_card(cut, SIDE, SIDE, EDGE, false);
        }
    }
    free(own);
    free(cut);
    return ok;
}

static void show_art(const uint16_t *s, int w, int h)
{
    if (!art) return;
    memset(art, 0, ART * ART * 2);
    for (int y = 0; y < h && y < ART; y++) memcpy(art + y * ART, s + y * w, (w < ART ? w : ART) * 2);
    art_new = 3;
}

static int new_thing(void)              // all of them come out before one comes again, and never the last one at once
{
    static uint8_t seen;
    const int before = has_last && last.kind == IN_THING ? last.thing : -1;
    if (seen == (1 << THINGS) - 1) seen = 0;
    int i = (int)(toy_random() * THINGS) % THINGS;
    while (seen >> i & 1) i = (i + 1) % THINGS;
    if (i == before && seen != (((1 << THINGS) - 1) & ~(1 << i))) do i = (i + 1) % THINGS; while (seen >> i & 1);
    seen |= 1 << i;
    return i;
}

static void choose(void)                // fills got and its picture; may read the card
{
    has_got = true;
    const bool card_ = toy_card();                      // without it: the drawer's own stickers, the cover on the screen, the little things
    if (card_ && !stamps_on) { stamps_on = stamps_open(); pump(); }
    for (int i = 0; card_ && i < 4 && !notes_ready() && notes_count() < 60; i++) { notes_scan(); pump(); }
    for (int turn = 0; turn < 12; turn++)
    {
        memset(&got, 0, sizeof(got));
        got.color = ball_color;
        if ((bag & 31) == 31) bag = 0;
        got.kind = toy_random() * KINDS;
        if (got.kind >= KINDS || bag >> got.kind & 1) continue;
        bool ok = px != NULL;
        if (got.kind == IN_THING)
        {
            got.thing = new_thing();
            ok = true;
        }
        else if (ok && got.kind == IN_STICKER)
        {
            const int own = stamps_count() - BUILT_IN;
            ok = card_ && stamps_on && own > 0 && stamps_own(stamps_at((int)(toy_random() * own) % own)) && put_stamp(stamps_at((int)(toy_random() * own) % own));
        }
        else if (ok && got.kind == IN_STAMP) ok = put_stamp((int)(toy_random() * BUILT_IN) % BUILT_IN);
        else if (ok && got.kind == IN_NOTE) ok = card_ && put_note();
        else if (ok) ok = put_cover();
        // One little thing more often than its share: they are what is always there.
        if (got.kind != IN_THING || toy_random() < .5f) bag |= 1 << got.kind;
        if (!ok) continue;
        if (got.kind != IN_THING) { got.wide = got.w * SIZE * 256 * (got.w <= 52 && got.h <= 52 ? 2 : 1); show_art(px, got.w, got.h); }
        return;
    }
    memset(&got, 0, sizeof(got));
    got.kind = IN_THING;
    got.color = ball_color;
    got.thing = new_thing();
}

static const char *record_path(void)
{
    static char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/drawer/capsule.dat", card());
    return path;
}

static bool sound_prize(prize_t *p)     // from the card: nothing in it is trusted
{
    p->name[sizeof(p->name) - 1] = p->more[sizeof(p->more) - 1] = p->path[sizeof(p->path) - 1] = 0;
    if (p->color >= COLORS) p->color = 0;
    if (p->page >= STUDIO_PAGES || !*p->path) { p->page = 0; p->path[0] = 0; }
    if (p->kind >= KINDS || p->thing >= THINGS) return false;
    return p->kind == IN_THING || (p->w >= 8 && p->h >= 8 && p->w <= SMALL && p->h <= SMALL && p->wide >= 256 && p->wide < 8 * 256);
}

static void record_load(void)
{
    // Lent to the PC: what lay there is still known, but not its picture.
    if (!toy_card()) { has_last = has_last && last.kind == IN_THING; return; }
    record_t *r = malloc(sizeof(*r));
    has_last = r && store_load(record_path(), r, sizeof(*r), false) == sizeof(*r) && !memcmp(r->magic, "CAP1", 4) && sound_prize(&r->p);
    if (has_last)
    {
        last = r->p;
        if (small) memcpy(small, r->px, sizeof(r->px));
        small_new = 1;
    }
    free(r);
}

static void record_save(void)
{
    if (!last_new || !has_last || !toy_card()) return;
    record_t *r = calloc(1, sizeof(*r));
    if (r)
    {
        memcpy(r->magic, "CAP1", 4);
        r->p = last;
        if (small) memcpy(r->px, small, sizeof(r->px));
        if (!store_save(record_path(), r, sizeof(*r))) toast(TX("저장하지 못했어요", "Could not save"));
        free(r);
    }
    last_new = false;
}

static void lay_down(void)              // what was in the capsule now lies beside the machine
{
    if (!has_got) return;
    if (drawn && got.kind != IN_THING && px && small && art)
    {
        // The larger side becomes 56 dots.
        const int m = got.w > got.h ? got.w : got.h, w = m > 56 ? got.w * 56 / m : got.w, h = m > 56 ? got.h * 56 / m : got.h;
        uint16_t *s = malloc(w * h * 2), *full = malloc(got.w * got.h * 2);
        if (s && full)
        {
            for (int y = 0; y < got.h; y++) memcpy(full + y * got.w, art + y * ART, got.w * 2);
            shrink(full, got.w, got.h, s, w, h, RGB15(31, 30, 28) | 0x8000);
            memset(small, 0, SMALL * SMALL * 2);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) small[y * SMALL + x] = s[y * w + x] | 0x8000;
            got.w = w;
            got.h = h;
            small_new = 1;
        }
        free(s);
        free(full);
    }
    if (drawn) { last = got; has_last = last_new = true; }
    has_got = false;
}

// The place of a material's colour in the lists: a word or two before NAME_LIT, which is the one of its shine.
static uint32_t ball_at, cup_at[CAPSULE_CUP_LIT_N], stone_at[2];
static uint32_t color_at(uint32_t lit, uint32_t word) { return pack.list[lit - 1] == word ? lit - 1 : lit - 2; }

// ---- Opening and leaving

static void home(void)                  // it stands: its edges are upright, unlike what lies in the hand
{
    const rot_t x = rot_axis(0, 15), y = rot_axis(1, -12);
    b.home = rot_mul(&x, &y);
}

static void hand_home(bool flat) { c.home = flat ? rot_rest(9, 8) : rot_rest(20, 17); }

static void colors(void)                // of the song's cover: the liveliest dot of 64, as plastic has it
{
    memcpy(color, capsule_color, sizeof(color));
    uint16_t s[64];
    if (!tune_cover(s, 8)) return;
    int best = -1, pick = 0;
    for (int i = 0; i < 64; i++)
    {
        const int r = s[i] & 31, g = s[i] >> 5 & 31, u = s[i] >> 10 & 31, hi = r > g ? (r > u ? r : u) : g > u ? g : u, lo = r < g ? (r < u ? r : u) : g < u ? g : u;
        const int k = (hi - lo) * 3 + hi;
        if (k > best) { best = k; pick = i; }
    }
    int v[3] = {s[pick] & 31, s[pick] >> 5 & 31, s[pick] >> 10 & 31}, hi = 1;
    for (int i = 0; i < 3; i++) if (v[i] > hi) hi = v[i];
    for (int i = 0; i < 3; i++) { v[i] = v[i] * 28 / hi; if (v[i] < 7) v[i] = 7; }
    color[0] = RGB15(v[0], v[1], v[2]);
}

static void felt(int32_t pull[3]) { for (int i = 0; i < 3; i++) pull[i] = (int32_t)clampf(b.pull[i] * .2844f, -1300, 1300); }

static void enter(void)
{
    body_set(&b, rot_id());
    body_set(&c, rot_id());
    home();
    hand_home(false);
    b.r = b.home;
    c.r = c.home;
    caps.seed = (uint32_t)(toy_random() * 1e6f) + 1;
    caps_reset(&caps, CAPSULE_ROOM_X, CAPSULE_ROOM_Y, CAPSULE_ROOM_Z);
    int32_t down[3];
    cap_hit_t hit;
    body_step(&b);
    felt(down);
    for (int i = 0; i < 300 && !caps.asleep; i++) { caps_step(&caps, down, 0, &hit); if (!(i & 15)) pump(); }     // until all lie still
    for (int i = 0; i < CAPS; i++) color_of[i] = i % 3 ? 1 + (i * 7 + i / 3) % (COLORS - 1) : 0;
    coins = boxed = (loose_t){{0}, {0}};
    crank_held = drive = a_held = by_itself = coin_in = sinking = twist_held = opened = turning_b = turning_c = pawl_said = drawn = false;
    crank = want = crank_w = coin_a = flap = flap_w = twist = lead = slipped = away = near_ = spread = curl_w = hop = hop_v = spin = spin_w = run = 0;
    stick = .1f;
    curl = .5f;
    t = clock_ = quiet_until = unfolded = stand_at = 0;
    tipped = false;
    play_t = taken = -1;
    has_got = last_new = false;
    if (keep.version != 1) keep = (typeof(keep)){.version = 1};
    ball_color = keep.color < COLORS ? keep.color : 0;
    state = keep.out == 1 ? FRONT : READY;              // one that was left closed still lies there
    art = memalign(32, ART * ART * 2);
    small = memalign(32, SMALL * SMALL * 2);
    px = malloc(COVER_BOX * COVER_BOX * 2);
    if (art) memset(art, 0, ART * ART * 2);
    if (small) memset(small, 0, SMALL * SMALL * 2);
    art_new = 0;
    small_new = 1;
    ball_at = color_at(capsule_ball_lit[0], CAPSULE_BALL_WORD);
    for (int i = 0; i < CAPSULE_CUP_LIT_N; i++) cup_at[i] = color_at(capsule_cup_lit[i], i ? CAPSULE_CUP_IN_WORD : CAPSULE_CUP_WORD);
    stone_at[0] = color_at(capsule_stone_lit[0], CAPSULE_STONE_WORD);
    stone_at[1] = color_at(capsule_s_stone_lit[0], CAPSULE_STONE_WORD);
    record_load();
    colors();
    song_id = tune()->id;
    if (state == FRONT) { taken = 0; caps.is[0] = CAP_OUT; }
    snd(S_CLUNK, .35f, .8f, 0);
}

static void leave(void)
{
    if (state == OPEN && has_got) lay_down();           // it has been seen: it is his
    keep.out = state >= DROP && state <= HAND;
    keep.color = ball_color;
    record_save();
    toy_changed();
    stamps_free();
    stamps_on = false;
    free(art);
    free(small);
    free(px);
    art = small = px = NULL;
}

// ---- What the hand does

static void go_to(int s) { state = s; t = 0; }

static void take_out(void)              // through the flap
{
    if (state != TRAY) return;
    b.homing = true;
    b.held = false;
    flap_w += 15;
    snd(S_FLAP, .8f, .95f, -.4f);
    go_to(ROLL);
}

static void pick_up(void)
{
    if (state != FRONT) return;
    twist = lead = slipped = spread = near_ = 0;
    opened = false;
    drawn = true;
    hand_home(false);
    c.r = c.home;
    c.w[0] = c.w[1] = c.w[2] = 0;
    snd(S_BALL_SOFT, .6f, .8f, -.3f);
    go_to(LIFT);
}

static void reset_play(void)
{
    fold[0] = fold[1] = 2.98f;
    unfolded = 0;
    curl = .62f;
    curl_w = hop = hop_v = spin = spin_w = run = 0;
    play_t = -1;
}

static void pop(void)
{
    opened = true;
    reset_play();
    hand_home(got.kind != IN_THING);
    c.homing = true;
    snd(S_POP, 1, 1, 0);
    snd_in(100, S_BALL, .5f, .8f, .6f);
    snd_in(116, S_BALL, .35f, .85f, -.6f);
    snd_in(134, S_BALL_SOFT, .5f, .9f, .6f);
    if (got.kind != IN_THING) snd_in(40, S_PAPER, .6f, 1, 0);
    go_to(OPEN);
}

static void put_back(void)
{
    if (state != OPEN) return;
    lay_down();
    b.r = b.home;
    b.w[0] = b.w[1] = b.w[2] = 0;
    snd(last.kind == IN_THING ? S_BITS : S_PAPER, .5f, .9f, .4f);
    go_to(BACK);
}

static void look(void)                  // at what lies beside the machine
{
    if (state != READY || !has_last || crank > .1f) return;
    got = last;
    has_got = true;
    toy_read();
    drawn = false;
    if (got.kind != IN_THING && small && art)
    {
        memset(art, 0, ART * ART * 2);
        for (int y = 0; y < SMALL; y++) memcpy(art + y * ART, small + y * SMALL, SMALL * 2);
        art_new = 3;
    }
    reset_play();
    unfolded = 0;
    opened = false;
    near_ = spread = 0;
    hand_home(got.kind != IN_THING);
    c.r = c.home;
    c.w[0] = c.w[1] = c.w[2] = 0;
    go_to(OPEN);
}

static void read_note(void)
{
    if (state != OPEN || got.kind != IN_NOTE || !*got.path) return;
    if (!toy_card()) { toy_no_card(); return; }
    static char path[sizeof(got.path) + 32];
    full_path(got.path, path, sizeof(path));
    // The record may be damaged: only a note of the drawer is opened.
    if (strstr(got.path, "..") || !file_there(path)) { toast(TX("쪽지가 이제 없어요", "The note is gone")); return; }
    toy_go(got.page, path);
}

static void touch_it(void)              // a tap on what was inside
{
    if (state != OPEN || near_ < .6f) return;
    if (got.kind == IN_NOTE)
    {
        if (unfolded < 2) { unfolded++; snd(S_PAPER, .9f, 1, 0); snd_in(26, S_PAPER, .5f, 1.1f, 0); }
        else read_note();
        return;
    }
    if (got.kind != IN_THING) { curl_w -= 9; snd(S_PAPER, .7f, 1.1f, 0); return; }
    play_t = 0;
    switch (got.thing)
    {
    case MARBLE: spin_w += 5; hop_v = 9; snd(S_GLASS, .55f, 1.05f, 0); break;
    case RING: spin_w += 22; hop_v = 11; snd(S_BITS, .5f, 1.2f, 0); break;
    case STAR: hop_v = 13; spin_w += 5; snd(S_PAPER, .35f, 1.2f, 0); break;
    case CAR: for (int i = 0; i < 4; i++) snd_in(1 + i * 21, S_ZIP, .75f, 1 + i * .05f, 0); break;
    case RUBBER: hop_v = 24; spin_w += 3; snd(S_RUBBER, .8f, 1, 0); break;
    case STONES: hop_v = 1; snd(S_BITS, .7f, 1, 0); snd_in(5, S_BITS, .5f, 1.1f, .1f); break;
    case TOP_: spin_w = 42; snd(S_BITS, .5f, .8f, 0); break;
    default: snd(S_PAPER, .2f, .8f, 0); break;
    }
}

static void bump(void)                  // a slap on the side, as everyone did
{
    if (state <= FRONT)
    {
        body_nod(&b, 2, toy_random() < .5f ? 2.4f : -2.4f);
        body_nod(&b, 0, -1.6f);
        snd(S_CLUNK, .55f, .75f, 0);
        caps.asleep = false;
        caps.calm = caps.alone = 0;
        for (int i = 0; i < CAPS; i++) for (int k = 0; k < 3; k++) caps.v[i][k] += (int32_t)((toy_random() - (k == 1 ? .1f : .5f)) * (k == 1 ? 1500 : 900));
        flap_w += 5;
        snd_in(14, S_COIN, .16f, .9f, .2f);
    }
    else if (state == HAND) { body_nod(&c, 2, toy_random() < .5f ? 3.f : -3.f); snd(has_got && got.kind != IN_THING ? S_BALL_SOFT : S_BITS, .7f, .8f, 0); }
    else touch_it();
}

static void next(void)
{
    if (state == TRAY) take_out();
    else if (state == FRONT) pick_up();
    else if (state == OPEN && near_ > .8f) put_back();
}

static bool crank_at(int x, int y, float *a, bool any)
{
    const mt m = box_mt();
    float lx, ly;
    if (b.r.m[8] < .35f || !gx_pick(&m, x, y, CAPSULE_D / 2 + .35f, &lx, &ly)) return false;
    lx -= CAPSULE_CX;
    ly -= CAPSULE_CY;
    const float r = lx * lx + ly * ly;
    if (r < .05f || (!any && r > 1.6f)) return false;
    *a = atan2f(ly, lx);
    return true;
}

static bool within(int x, int y, float px_, float py_, float r) { return (x - px_) * (x - px_) + (y - py_) * (y - py_) < r * r; }

static void pen(int what, int x, int y)
{
    float sx, sy, a;
    if (what == PEN_ON)
    {
        touch_x = x;
        touch_y = y;
        touch_moved = turning_b = turning_c = false;
        if (state <= FRONT)
        {
            const mt one = mt_one;
            gx_where(&one, FRONT_AT_X, FRONT_AT_Y, FRONT_AT_Z, &sx, &sy);
            if (state == FRONT && within(x, y, sx, sy, 22)) { pick_up(); return; }
            gx_where(&one, LAST_X, LAST_Y, LAST_Z, &sx, &sy);
            if (has_last && state == READY && within(x, y, sx, sy, 20)) { look(); return; }
            if (crank_at(x, y, &a, false))
            {
                crank_held = true;
                drive = by_itself = false;
                crank_angle = a;
                want = 0;
                if (state == READY) snd(S_PAWL, .18f, 1.3f, .2f);
                return;
            }
            const mt m = box_mt();
            float lx, ly;
            if (b.r.m[8] > .35f && gx_pick(&m, x, y, CAPSULE_D / 2, &lx, &ly) && fabsf(lx - CAPSULE_OX) < 1.2f && fabsf(ly - CAPSULE_OY) < 1.f)
            {
                if (state == TRAY) take_out();
                else { flap_w += 7; snd(S_FLAP, .35f, 1.1f, -.3f); }
                return;
            }
            turning_b = true;
            body_down(&b, x, y);
        }
        else if (state == HAND || state == LIFT)
        {
            const mt m = hand_mt();
            gx_where(&m, 0, 0, 0, &sx, &sy);
            if (within(x, y, sx, sy, 56)) twist_held = true;
            else { turning_c = true; body_down(&c, x, y); }
        }
        else if (state == OPEN) { turning_c = true; body_down(&c, x, y); }
        return;
    }
    if (abs(x - touch_x) + abs(y - touch_y) > 6) touch_moved = true;
    if (what == PEN_GO)
    {
        if (crank_held)
        {
            if (!crank_at(x, y, &a, true)) return;
            float d = crank_angle - a;                  // with the clock is forward
            if (d > 3.14159f) d -= TURN;
            if (d < -3.14159f) d += TURN;
            crank_angle = a;
            want = clampf(want + d, -.4f, 1.6f);
        }
        else if (twist_held)
        {
            // The upper half goes with the stylus, or the lower one the other way.
            const mt m = hand_mt();
            gx_where(&m, 0, 0, 0, &sx, &sy);
            static int was;
            if (!touch_moved || x < 0) was = x;
            lead += (x - was) * (touch_y < sy + 8 ? .015f : -.015f);
            was = x;
        }
        else if (turning_b) body_move(&b, x, y);
        else if (turning_c) body_move(&c, x, y);
        return;
    }
    crank_held = twist_held = false;
    lead = 0;
    if (turning_b) { body_up(&b); stand_at = clock_ + 190; }
    if (turning_c)
    {
        body_up(&c);
        if (state == OPEN && !touch_moved)
        {
            const mt m = hand_mt();
            gx_where(&m, 0, 0, 0, &sx, &sy);
            if (within(touch_x, touch_y, sx, sy, 62)) touch_it();
            else next();
        }
    }
    turning_b = turning_c = false;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    (void)up;
    body_tilt(state <= FRONT ? &b : &c, held);
    if (state <= FRONT && (held & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN))) stand_at = clock_ + 260;
    if (down & KEY_A)
    {
        if (state == READY) drive = true;
        else next();
    }
    a_held = held & KEY_A;                              // held it turns on, tapped it goes one tooth
    if (state == HAND && !twist_held) lead = held & KEY_A ? .3f : 0;
    if (down & KEY_X) bump();
    if (down & KEY_Y) { if (state == OPEN) read_note(); else look(); }
}

// ---- 240 times a second

static void turn_crank(void)
{
    static bool still;                                  // nobody turns it and it lies on its tooth: nothing to work out
    if (drive) want = .3f;
    if (crank_held || drive || crank != crank_was) still = false;
    else if (still) return;
    if (state != READY)                                 // no coin, no turn: it gives a little and stops
    {
        const float to = crank_held || drive ? clampf(want, -.1f, .1f) : 0;
        if (fabsf(want) > .5f && clock_ > quiet_until) { snd(S_PAWL, .6f, .9f, .2f); quiet_until = clock_ + 90; }
        if (crank_held) want *= .96f; else want = 0;
        crank += (to - crank) * .2f;
        if (to == 0 && fabsf(crank) < 1e-4f) { crank = 0; still = true; }
        drive = false;
        return;
    }
    const float was = crank;
    const int tooth = (int)(crank * (1 / TOOTH) + 1e-3f);
    if (!crank_held && !drive) want = 0;
    // The spring of the pawl: hard before a tooth, a jump after it.
    const float part = crank * (1 / TOOTH) - tooth, limit = part > .72f ? .017f : .036f;
    const float d = clampf(want, -.03f, drive ? limit * .82f : limit);
    crank += d;
    want -= d;
    if (d < 0 || (!crank_held && !drive))
    {
        const float stop = tooth * TOOTH;               // it falls back onto the last tooth
        if (!crank_held && !drive) crank -= .012f;
        if (crank < stop)
        {
            if (!pawl_said && was - stop > .02f) { snd(S_PAWL, clampf(.25f + (was - stop) * 1.6f, 0, .8f), 1, .2f); pawl_said = true; }
            crank = stop;
            if (crank_held) want = 0;
        }
    }
    const int now_ = (int)(crank * (1 / TOOTH) + 1e-3f);
    if (now_ > tooth)
    {
        pawl_said = false;
        if (!a_held && !by_itself) drive = false;
        snd(S_TOOTH, clampf(.45f + crank_w * .06f, 0, 1), .96f + (now_ & 1) * .05f + now_ * .004f, .22f);
        body_nod(&b, 2, -.12f);
        if (now_ == 1 && !coin_in) coin_in = true;
        if (now_ == 3) snd(S_COIN, .85f, 1, .25f);      // it falls into the box behind the plate
        if (now_ == TAKES_AT && taken < 0)
        {
            // Rather one in the colour of the song, if it lies on the plate.
            int k = -1;
            for (int i = 0; i < CAPS; i++) if (!color_of[i] && caps.is[i] == CAP_IN && caps.p[i][1] < CAP_R + CAP_R / 3) k = i;
            taken = k >= 0 ? k : caps_lowest(&caps, -1);
            if (taken >= 0) { caps.is[taken] = CAP_SINKS; ball_color = color_of[taken]; }
            sinking = true;
        }
    }
    else if (d > 0 && part > .3f) pawl_said = false;
    crank_w += (d * 240 - crank_w) * .05f;
    if (!crank_held && !drive && crank == was && fabsf(crank_w) < .02f) { crank_w = 0; still = true; }
    if (crank >= TURN - 1e-3f)
    {
        crank = want = crank_w = 0;
        drive = by_itself = crank_held = sinking = coin_in = false;
        coin_a = -1;                                    // the slot stays empty until this capsule is gone
        snd(S_CLUNK, 1, 1, .2f);
        body_nod(&b, 0, 1.1f);
        // Down the chute: it rolls, knocks and lies against the flap.
        float at_ = 26;
        for (int i = 0; i < 6; i++) { snd_in((int)at_, i < 4 ? S_BALL : S_BALL_SOFT, .85f - i * .1f, .8f + toy_random() * .2f, -.1f - i * .06f); at_ += 9 + toy_random() * 17; }
        go_to(DROP);
        toy_read();
        toy_top();
    }
}

static void move_flap(void)
{
    if (flap == 0 && flap_w == 0 && b.pull[2] < 60) return;
    const float s = flap - flap * flap * flap / 6, q = 1 - flap * flap / 2;
    flap_w += ((b.pull[1] * s + b.pull[2] * q) / 3.6f - flap_w * 3.5f) * DT;
    flap += flap_w * DT;
    if (flap < 0)
    {
        if (flap_w < -1.2f) snd(S_FLAP, clampf(-flap_w * .07f, .08f, .8f), 1, -.35f);
        flap = 0;
        flap_w = flap_w < -1.2f ? -flap_w * .38f : 0;
    }
    if (flap > 1.35f) { flap = 1.35f; if (flap_w > 0) flap_w *= -.3f; }
}

static void twist_step(void)
{
    if (fabsf(lead) > stick)
    {
        const float d = clampf(lead * .16f, -.022f, .022f);
        twist += d;
        if (twist_held) lead -= d;
        slipped += fabsf(d);
        if (slipped > .10f)
        {
            slipped = 0;
            stick = .05f + toy_random() * .16f;         // it sticks again, and lets go
            snd(S_CREAK, clampf(.35f + fabsf(d) * 26, 0, 1), .9f + fabsf(twist) * .2f, 0);
        }
        if (fabsf(twist) > 1.2f && has_got) pop();
    }
    lead = clampf(lead, -.6f, .6f);
}

static void play_step(void)             // the little thing, after a touch
{
    curl_w += ((.10f - curl) * 160 - curl_w * 9) * DT;
    curl += curl_w * DT;
    for (int i = 0; i < 2; i++) { const float to = unfolded > i ? .16f : 2.98f; fold[1 - i] += (to - fold[1 - i]) * .035f; }
    spin += spin_w * DT;
    if (spin > 628) spin -= 628.31853f;
    if (got.kind != IN_THING) return;
    if (got.thing == TOP_)
    {
        spin_w *= 1 - DT * .42f;
        if (play_t >= 0 && spin_w < 2.2f) { play_t = -1; spin_w = 0; snd(S_BITS, .6f, .75f, 0); snd_in(22, S_BITS, .35f, .8f, 0); }
        return;
    }
    if (play_t < 0) return;
    play_t++;
    if (got.thing == CAR)
    {
        // Pulled back over its spring, let go, against a finger, and home again.
        if (play_t < 90) run = -1.5f * ease(play_t / 90.f);
        else if (play_t < 190) run = -1.5f + 4.6f * (1 - powf(1 - (play_t - 90) / 100.f, 3));
        else run = 3.1f * (1 - ease((play_t - 190) / 170.f));
        if (play_t == 92) snd(S_ZIP, .6f, 1.5f, 0);
        if (play_t == 112 || play_t == 134) snd(S_ZIP, .4f, 1.35f, .3f);
        if (play_t == 186) snd(S_BALL_SOFT, .8f, 1.1f, .5f);
        if (play_t > 360) { play_t = -1; run = 0; }
        return;
    }
    if (got.thing == STONES || got.thing == SLAP)
    {
        if (got.thing == SLAP && play_t == 62) { snd(S_RUBBER, 1, 1.35f, 0); snd(S_PAPER, .5f, .7f, 0); }
        if (got.thing == STONES && (play_t == 118 || play_t == 124 || play_t == 133 || play_t == 139 || play_t == 151 || play_t == 166)) snd(play_t < 150 ? S_BITS : S_BITS, .9f - (play_t - 118) * .012f, .95f + toy_random() * .2f, (toy_random() - .5f) * .6f);
        if (play_t > 260) play_t = -1;
        return;
    }
    // The rest hops: a height, gravity, and what it is made of.
    static const float back[THINGS] = {.42f, .3f, .0f, 0, .80f, 0, 0, 0}, weight[THINGS] = {110, 90, 16, 0, 120, 0, 0, 0};
    hop_v -= weight[got.thing] * DT;
    if (got.thing == STAR && hop_v < -2.6f) hop_v = -2.6f;      // paper sinks slowly
    hop += hop_v * DT;
    if (hop < 0)
    {
        const float hit = -hop_v;
        hop = 0;
        hop_v = hit * back[got.thing];
        if (got.thing != STAR) snd(got.thing == MARBLE ? S_GLASS : got.thing == RUBBER ? S_RUBBER : S_BITS, clampf(hit * .045f, .06f, 1), got.thing == RUBBER ? 1 + (24 - hit) * .008f : 1, 0);
        else snd(S_PAPER, .12f, 1.3f, 0);
        if (hop_v < 1.6f) { hop_v = 0; play_t = -1; }
    }
    spin_w *= 1 - DT * (got.thing == RING ? .8f : 1.4f);
}

static void step(void)
{
    clock_++;
    t++;
    const bool machine = state <= FRONT || state == BACK;
    if (machine)
    {
        body_step(&b);
        // Let go, it tips back onto its foot.
        if (clock_ == stand_at && !b.held)
        {
            float e[3];
            rot_home(&b.r, &b.home, e);
            tipped = fabsf(e[0]) + fabsf(e[1]) + fabsf(e[2]) > .25f;
            b.homing = true;
        }
        if (tipped && !b.homing)
        {
            tipped = false;
            if (!b.held) { snd(S_CLUNK, .5f, .72f, 0); snd_in(10, S_COIN, .14f, .9f, .2f); body_nod(&b, 0, .8f); flap_w += 2; }
        }
        turn_crank();
        move_flap();
        if (!(clock_ & 3))
        {
            int32_t pull[3];
            felt(pull);
            cap_hit_t hit;
            const int wheel = (int)((crank - crank_was) * -1500);
            if (caps_step(&caps, pull, wheel > 300 || wheel < -300 ? 0 : wheel, &hit) && hit.hard && clock_ > quiet_until)
            {
                const float loud = (hit.hard - 280) * .00065f, side = hit.x * (.4f / 8000);
                snd(loud > .3f ? S_BALL : S_BALL_SOFT, clampf(loud > .3f ? loud : loud * 2 + .12f, 0, 1), 1.04f - loud * .1f, side);
                quiet_until = clock_ + (loud > .3f ? 7 : 11);
            }
            crank_was = crank;
            if (b.jolt > .25f || coins.v[0] != 0)       // the coins of the others, in their box
            {
                static const float room[3] = {.5f, .25f, .5f};
                const float k = loose_step(&coins, b.pull, room, .25f, 4 * DT);
                if (k > 45) snd(S_COIN, clampf((k - 40) * .003f, .05f, .4f), .9f, .2f);
            }
        }
        if (state == TRAY && b.jolt > .5f && !(clock_ & 1))
        {
            static const float room[3] = {.7f, .1f, .6f};
            const float k = loose_step(&boxed, b.pull, room, .3f, 2 * DT);
            if (k > 30) { snd(S_BALL_SOFT, clampf(k * .006f, 0, 1), .85f, -.35f); if (boxed.v[2] < 0) flap_w += k * .03f; }
        }
    }
    else body_step(&c);
    // One after the other, or both would be drawn whole at once: the machine goes, then the thing comes nearer.
    if (state >= LIFT && state != BACK)
    {
        if (away < 1) { away += (1.02f - away) * .034f; if (away > 1) away = 1; }
        if (away > .55f && near_ < .9995f) near_ += (1 - near_) * .036f;
    }
    else
    {
        near_ = near_ > 5e-4f ? near_ - near_ * .036f : 0;
        if (near_ < .35f) away = away > 5e-4f ? away - away * .034f : 0;
    }
    if (state == HAND) twist_step();
    if (state == OPEN)
    {
        if (opened && spread < 1) spread = spread + DT * 1.8f > 1 ? 1 : spread + DT * 1.8f;
        play_step();
    }
    switch (state)
    {
    case DROP: if (t == 128) { flap_w += 3.2f; go_to(TRAY); } break;
    case ROLL:
        if (t == 74) snd(S_BALL, .55f, .85f, -.6f);
        if (t == 100) snd(S_BALL_SOFT, .8f, .9f, -.6f);
        if (t >= 150 && has_got) go_to(FRONT);
        break;
    case LIFT: if (t > 128) go_to(HAND); break;
    case BACK:
        if (t == 84 && drawn && taken >= 0) { color_of[taken] = toy_random() < .34f ? 0 : 1 + (int)(toy_random() * (COLORS - 1)) % (COLORS - 1); caps_put(&caps, taken); taken = -1; }
        if (t > 150) { coin_a = 0; go_to(READY); toy_top(); }
        break;
    default: break;
    }
}

static void frame(void)
{
    if (tune()->id != song_id) { song_id = tune()->id; colors(); }
    // The capsule lies still behind the flap: now there is time to read a file.
    if (!has_got && ((state == TRAY && t > 20 && player_ready()) || (state >= ROLL && state <= HAND))) { choose(); drawn = true; }
}

static void vblank(void)
{
    if (!art || !small) return;
    if ((art_new & 1) && gx_live(CAPSULE_ART_AT, art, ART * ART)) art_new &= ~1;
    else if ((art_new & 2) && gx_live(CAPSULE_ART_AT + ART * ART, art + ART * ART / 2, ART * ART)) art_new &= ~2;
    else if (small_new && gx_live(CAPSULE_SMALL_AT, small, SMALL * SMALL * 2)) small_new = 0;
}

// ---- The picture

static mt ball_mt(const mt *box, int i)
{
    mt m;
    for (int r = 0; r < 3; r++)
    {
        for (int k = 0; k < 3; k++) m.m[r][k] = caps.r[i][r * 3 + k] >> 2;
        m.m[r][3] = caps.p[i][r];
    }
    m.m[1][3] += (int32_t)(CAPSULE_FLOOR * 4096);
    return mt_mul(box, &m);
}

static mt then(const mt *a, mt m) { return mt_mul(a, &m); }

static void piece(const mt *m, int i) { gx_part(m, &capsule_part[i]); }

static void tint(uint32_t at, uint16_t rgb)     // between two drawings of one part: the 3D circuit reads the memory itself
{
    gx_tint(at, rgb);
    DC_FlushRange(pack.list + at, 4);
}

static void shade_at(float x, float y, float z, float w, float h, float tilt)
{
    mt m = mt_move(x, y, z);
    m = then(&m, mt_turn(0, tilt));
    m = then(&m, mt_scale(w, h, 1));
    piece(&m, CAPSULE_SHADOW);
}

static void draw_card(const mt *m, const prize_t *p, bool in_hand, float bend)  // a stiff picture that remembers the round capsule
{
    const float w = p->wide / 256.f, h = w * p->h / p->w, k = bend * 2 / w;     // k: bend to one unit
    float x[9], z[9], s[9], q[9];
    for (int i = 0; i <= 8; i++)
    {
        const float u = (i / 8.f - .5f) * w, a = u * k;
        s[i] = sinf(a);
        q[i] = cosf(a);
        x[i] = fabsf(k) < .01f ? u : s[i] / k;
        z[i] = fabsf(k) < .01f ? 0 : (1 - q[i]) / k;
    }
    gx_image(m, SOLID, RGB15(31, 31, 31), RGB15(4, 4, 4), in_hand ? CAPSULE_ART_TEX : CAPSULE_SMALL_TEX, 0);
    gx_strip(QUAD_STRIP);
    for (int i = 0; i <= 8; i++)
    {
        nrm(-s[i], 0, q[i]);
        texel(i * p->w / 8.f, 0);
        vtx(x[i], h / 2, z[i]);
        texel(i * p->w / 8.f, p->h);
        vtx(x[i], -h / 2, z[i]);
    }
    gx_done();
    gx_plain(m, SOLID, RGB15(28, 27, 23), RGB15(2, 2, 2));
    gx_strip(QUAD_STRIP);
    for (int i = 8; i >= 0; i--)
    {
        nrm(s[i], 0, -q[i]);
        vtx(x[i], h / 2, z[i] - .03f);
        vtx(x[i], -h / 2, z[i] - .03f);
    }
    gx_done();
}

static void draw_note(const mt *m, const prize_t *p, bool in_hand, float f0, float f1)  // folded twice, the writing inside
{
    const float w = p->wide / 256.f, h = w * p->h / p->w, c0 = cosf(f0), s0 = sinf(f0), c1 = cosf(f1), s1 = sinf(f1);
    const float sx = w / 4 * (1 - (c0 + 1) / 2), sy = h / 4 * (1 - (c1 + 1) / 2);       // what is there stays in the middle
    for (int side = 0; side < 2; side++)
    {
        if (side) gx_plain(m, SOLID, RGB15(28, 27, 22), RGB15(2, 2, 2));
        else gx_image(m, SOLID, RGB15(31, 31, 31), RGB15(4, 4, 4), in_hand ? CAPSULE_ART_TEX : CAPSULE_SMALL_TEX, 0);
        gx_strip(QUADS);
        for (int q = 0; q < 4; q++)
        {
            const int right = q & 1, up = q >> 1;
            // the panel's front looks along: (0, 0, 1), turned by its folds
            float n[3] = {right ? -s0 : 0, 0, right ? c0 : 1};
            if (up) { const float z = n[2]; n[1] = -s1 * z; n[2] = c1 * z; }
            const float g = side ? -1 : 1;
            nrm(n[0] * g, n[1] * g, n[2] * g);
            for (int k = 0; k < 4; k++)
            {
                static const uint8_t cx[4] = {0, 1, 1, 0}, cy[4] = {0, 0, 1, 1};
                const int e = side ? 3 - k : k;
                float x = (right + cx[e] - 1) * w / 2, y = (up + cy[e] - 1) * h / 2, z = 0;
                texel((x / w + .5f) * p->w, (.5f - y / h) * p->h);
                if (right) { z = x * s0; x *= c0; }
                if (up) { const float yy = y * c1 - z * s1; z = y * s1 + z * c1; y = yy; }
                vtx(x + sx, y + sy, z - (side ? .02f : 0));
            }
        }
        gx_done();
    }
}

static void draw_thing(const mt *m, int thing, bool small_one, bool playing)
{
    const uint8_t *set = small_one ? small_part : thing_part;
    const float k = small_one ? .36f : 1, u = playing ? play_t / 240.f : -1;
    mt q = *m;
    static const uint16_t five[5] = {RGB15(30, 22, 7), RGB15(11, 23, 15), RGB15(28, 11, 14), RGB15(12, 19, 28), RGB15(29, 16, 8)};
    if (playing && (thing == MARBLE || thing == RING || thing == STAR || thing == RUBBER))
    {
        q = then(&q, mt_move(0, hop * .16f, 0));
        q = then(&q, mt_turn(thing == RING || thing == STAR ? 1 : 0, spin * 57.2958f));
    }
    if (thing == CAR)
    {
        q = then(&q, mt_move((playing ? run : 0) * k, 0, 0));
        piece(&q, set[CAR]);
        for (int i = 0; i < 2; i++)
        {
            mt a = then(&q, mt_move((i ? 1.12f : -1.1f) * k, -.48f * k, 0));
            a = then(&a, mt_turn(2, playing ? -run * 143 : 0));
            piece(&a, small_one ? CAPSULE_S_WHEELS : CAPSULE_WHEELS);
        }
        return;
    }
    if (thing == STONES)
    {
        static const float lie[5][3] = {{-1.25f, -.2f, 0}, {-.35f, .55f, 40}, {.7f, .35f, 15}, {1.3f, -.45f, 70}, {.05f, -.75f, 25}};
        for (int i = 0; i < 5; i++)
        {
            const float v = u >= 0 ? clampf((u - i * .03f) / .5f, 0, 1) : 1, up = u >= 0 ? v * (1 - v) * 8.8f : 0;
            mt a = then(&q, mt_move(lie[i][0] * k * (1 - up * .22f), (lie[i][1] + up) * k, (i & 1 ? .2f : -.2f) * k));
            a = then(&a, mt_turn(2, lie[i][2] + up * 120));
            a = then(&a, mt_turn(0, 65 + up * 210));
            tint(stone_at[small_one], five[i]);
            piece(&a, set[STONES]);
        }
        return;
    }
    if (thing == TOP_)
    {
        // It sleeps while it is fast, then its axis begins to go round.
        const float w = playing && play_t >= 0 ? clampf((12 - spin_w) * .035f, .02f, .42f) : .42f, a = playing && play_t >= 0 ? clock_ * .028f : .9f;
        q = then(&q, mt_turn(2, cosf(a) * w * 57));
        q = then(&q, mt_turn(0, sinf(a) * w * 57));
        q = then(&q, mt_turn(1, playing ? spin * 57.2958f : 0));
    }
    if (thing == SLAP)
    {
        // Thrown and caught by its own band: long, short, and it trembles.
        float y = 1, x = 1;
        if (u >= 0) { y = u < .26f ? 1 + sinf(u / .26f * 1.5708f) * .95f : 1 + .95f * cosf((u - .26f) * 34) * expf(-(u - .26f) * 7); x = 1 / sqrtf(y > .3f ? y : .3f); }
        q = then(&q, mt_move(0, -.9f * k, 0));
        q = then(&q, mt_scale(x, y, 1));
        gx_plain(&q, BOTH, RGB15(12, 25, 12), RGB15(3, 6, 3));
        gx_strip(QUAD_STRIP);
        nrm(0, 0, 1);
        for (int i = 0; i <= 5; i++) { const float d = i / 5.f, bow = sinf(d * 5 + 1) * .16f * d; vtx((-.12f + bow) * k, -d * 1.7f * k, 0); vtx((.12f + bow) * k, -d * 1.7f * k, 0); }
        gx_done();
        piece(&q, set[SLAP]);
        return;
    }
    piece(&q, set[thing]);
}

static void draw_prize(const mt *m, const prize_t *p, bool in_hand)
{
    if (p->kind == IN_THING) draw_thing(m, p->thing, !in_hand, in_hand);
    else if (p->kind == IN_NOTE) draw_note(m, p, in_hand, in_hand ? fold[0] : 2.98f, in_hand ? fold[1] : 2.98f);
    else draw_card(m, p, in_hand, in_hand ? curl : .3f);
}

static __attribute__((noinline)) void draw_machine(void)
{
    const mt m = box_mt();
    shade_at(b.at[0] + .5f, -4.62f - away * 13, -.4f, 11.5f, 9.5f, -76);
    piece(&m, CAPSULE_BOX);
    piece(&m, CAPSULE_CARD);
    piece(&m, CAPSULE_CHUTE);
    mt q = then(&m, mt_move(0, CAPSULE_FLOOR + .02f, 0));
    q = then(&q, mt_turn(1, -crank * 57.2958f / 3));
    piece(&q, CAPSULE_ROTOR);
    for (int k = 0; k < COLORS; k++)
    {
        bool set = false;
        for (int i = 0; i < CAPS; i++)
            if (color_of[i] == k && caps.is[i] != CAP_OUT)
            {
                if (!set) { tint(ball_at, color[k]); set = true; }
                q = ball_mt(&m, i);
                piece(&q, CAPSULE_BALL);
            }
    }
    piece(&m, CAPSULE_COVER);
    q = mt_move(CAPSULE_CX, CAPSULE_CY, CAPSULE_D / 2);
    q = mt_mul(&m, &q);
    const mt z = mt_turn(2, -crank * 57.2958f);
    q = mt_mul(&q, &z);
    if (coin_a == 0 && crank < 2.f) { const mt o = then(&q, mt_move(0, .60f, .075f)); piece(&o, CAPSULE_COIN); }
    piece(&q, CAPSULE_CRANK);
    if (state == DROP || state == TRAY || state == ROLL || state == FRONT)
    {
        tint(ball_at, color[ball_color]);
        if (state == DROP ? t > 96 : state == TRAY || (state == ROLL && t < 26))
        {
            const float in = state == DROP ? 1 - (t - 96) / 32.f : 0;
            q = then(&m, mt_move(CAPSULE_OX + boxed.p[0] * .25f, CAPSULE_OY - .07f + in * .3f, 1.55f - in * 1.2f + boxed.p[2] * .25f));
            q = then(&q, mt_turn(2, 108 + boxed.p[0] * 60));
            q = then(&q, mt_turn(0, 20 - in * 220));
            piece(&q, CAPSULE_BALL);
        }
        else if (state == ROLL || state == FRONT)
        {
            const float u = state == FRONT ? 1 : clampf((t - 26) / 100.f, 0, 1), s = u * (2 - u), y = u < .5f ? 1 - 4 * u * u : fabsf(sinf((u - .5f) * 12.566f)) * .16f * (1 - u);
            const float x0 = CAPSULE_OX - 1.f;
            const float px_ = x0 + (FRONT_AT_X - x0) * s, py_ = FRONT_AT_Y + y * 1.0f, pz = 2.6f + (FRONT_AT_Z - 2.6f) * s;
            shade_at(px_ + .15f, FRONT_AT_Y - .52f, pz - .3f, 2.3f, 2.0f, -70);
            q = mt_move(px_, py_, pz);
            q = then(&q, mt_turn(2, 200 * (1 - s) + 118));
            q = then(&q, mt_turn(0, 24));
            piece(&q, CAPSULE_BALL);
        }
    }
    q = then(&m, mt_move(CAPSULE_OX, CAPSULE_OY + CAPSULE_OH / 2, CAPSULE_D / 2 + .05f));
    q = then(&q, mt_turn(0, -flap * 57.2958f));
    piece(&q, CAPSULE_FLAP);
    piece(&m, CAPSULE_GLASS);
}

static __attribute__((noinline)) void draw_last(float shown)
{
    if (!has_last || shown <= .02f) return;
    prize_t p = last;
    const bool thing = p.kind == IN_THING;
    const float y = LAST_Y - (1 - shown) * 3;
    shade_at(LAST_X + .1f, y - (thing ? .5f : .15f), LAST_Z - .5f, thing ? 2.4f : 2.7f, thing ? 1.7f : 2.2f, -62);
    mt m = mt_move(LAST_X, y, LAST_Z);
    if (thing && p.thing != STAR && p.thing != SLAP && p.thing != RING) m = then(&m, mt_turn(0, 22));
    else m = then(&m, mt_turn(0, -52));
    m = then(&m, mt_turn(thing && p.thing == CAR ? 1 : 2, thing && p.thing == CAR ? -34 : -11));
    if (!thing) p.wide = p.wide * 2 / 5;                // small, but still to be recognized
    draw_prize(&m, &p, false);
}

static __attribute__((noinline)) void draw_closed(const mt *m)     // the capsule in the hand
{
    if (has_got)
    {
        mt in = then(m, mt_move(0, .35f, 0));
        in = then(&in, mt_turn(0, 14));
        in = then(&in, mt_scale(.6f, .6f, .6f));
        if (got.kind == IN_THING) draw_thing(&in, got.thing, false, false);
        else draw_prize(&in, &got, true);
    }
    for (int i = 0; i < CAPSULE_CUP_LIT_N; i++) tint(cup_at[i], color[ball_color]);
    piece(m, CAPSULE_CUP);
    const mt l = then(m, mt_turn(1, (twist + lead * .35f) * 57.2958f));
    piece(&l, CAPSULE_LID_IN);
    piece(&l, CAPSULE_LID);
}

static __attribute__((noinline)) void draw_halves(void)     // they fly apart and lie down behind it
{
    const float u = ease(spread * 1.15f), arc = sinf(clampf(spread * 1.15f, 0, 1) * 3.1416f);
    for (int i = 0; i < CAPSULE_CUP_LIT_N; i++) tint(cup_at[i], color[ball_color]);
    mt q = mt_move(-6.4f * u, -.15f - 4.1f * u + arc * .3f, 4 - 11 * u);
    q = then(&q, mt_turn(2, 34 * u));
    q = then(&q, mt_turn(0, 14 + 24 * u));
    piece(&q, CAPSULE_CUP);
    q = mt_move(6.6f * u, -.15f - 3.9f * u + arc * 2.6f, 4 - 11 * u);
    q = then(&q, mt_turn(2, -150 * u));
    q = then(&q, mt_turn(0, 20 + 14 * u));
    piece(&q, CAPSULE_LID_IN);
    piece(&q, CAPSULE_LID);
}

static void draw(void)
{
    gx_begin(26, 0, 0);
    if (away < .96f) draw_machine();
    const float seen = 1 - ease(away * 1.6f);
    if (state != OPEN || opened) draw_last(state == BACK ? (t > 88 ? 1 : 0) : seen);
    if (state < LIFT || (state == BACK && t > 88)) return;
    const float e = ease(near_ * 1.08f);
    // From where it lay to the middle, and nearer.
    const bool from_front = state == LIFT || state == HAND;
    const float x0 = from_front ? FRONT_AT_X : LAST_X, y0 = from_front ? FRONT_AT_Y : LAST_Y, z0 = from_front ? FRONT_AT_Z : LAST_Z;
    mt m = body_mt(&c, x0 * (1 - e), y0 * (1 - e) - .15f * e, z0 + (4 - z0) * e);
    const float k = from_front ? .23f + .77f * e : .36f + .64f * e;
    float sw = 8.4f, sh = 6.8f;
    if (state == OPEN && got.kind != IN_THING) { sw = got.wide / 256.f * 1.55f; sh = sw * got.h / got.w * .95f; }
    else if (state == OPEN) sw = 5.6f, sh = 4.2f;
    if (state != BACK) shade_at(c.at[0] + .5f, c.at[1] - 1.5f * e - 4.1f * (1 - e), -2.6f * e, sw * k, sh * k, -30);
    if (e < .995f) m = then(&m, mt_scale(k, k, k));
    if (state == LIFT && e < .12f)                      // still small: as it lay there
    {
        tint(ball_at, color[ball_color]);
        m = then(&m, mt_scale(CAPSULE_BIG, CAPSULE_BIG, CAPSULE_BIG));
        piece(&m, CAPSULE_BALL);
        return;
    }
    if (state == LIFT || state == HAND)
    {
        draw_closed(&m);
        return;
    }
    if (opened && state == OPEN)
    {
        const float s = spread;
        draw_halves();
        if (s < .12f) return;
        const float g = clampf(.6f + (s - .12f) * 1.6f, .6f, 1);
        if (g < 1) m = then(&m, mt_scale(g, g, g));
    }
    if (state == OPEN) draw_prize(&m, &got, true);
    else { static prize_t p; p = last; p.wide = p.wide * (state == BACK ? .4f + .6f * e : 1); m = body_mt(&c, x0 * (1 - e), y0 * (1 - e), z0 + (4 - z0) * e); if (p.kind != IN_THING || e < .5f) draw_prize(&m, &p, false); else { m = then(&m, mt_scale(k, k, k)); draw_thing(&m, p.thing, false, true); } }
}

// ---- The upper sheet

static void half(int cx, int cy, int r, bool up, uint16_t ink)
{
    for (int y = 0; y <= r; y++)
    {
        int w = 0;
        while (w * w + y * y < r * r) w++;
        line2(cx - w, up ? cy - y : cy + y, cx + w, up ? cy - y : cy + y, ink);
    }
}

static void top(bool all)
{
    const uint16_t dim = blend(T->panel, T->text, 70);
    const int teeth = state == READY ? (int)(crank / TOOTH + 1e-3f) : state < LIFT || state == BACK ? TEETH : (int)clampf(fabsf(twist) / 1.2f * TEETH, 0, TEETH);
    const bool closed = state >= DROP && state <= HAND;
    if (area(0, 22, 121, 58, 58, (state == OPEN ? 99 : teeth) * 8 + closed * 4 + (state == READY) * 2 + ball_color * 1024 + (uint32_t)color[ball_color] * 65536, all))
    {
        for (int i = 0; i < TEETH; i++)
        {
            const float a = (i + .5f) * TOOTH, s = sinf(a), q = cosf(a);
            const uint16_t ink = i < teeth || state == OPEN ? T->accent : dim;
            for (int k = -1; k <= 1; k++) line2(51 + (int)(s * 22 + q * k), 150 - (int)(q * 22 - s * k), 51 + (int)(s * 27 + q * k), 150 - (int)(q * 27 - s * k), ink);
        }
        if (closed || state == OPEN)
        {
            const int gap = state == OPEN ? 4 : 0;
            half(51, 149 - gap, 12, true, blend(T->panel, T->text, 40));
            half(51, 151 + gap, 12, false, color[ball_color] | 0x8000);
        }
        else { ring2(51, 150, 9, 11, dim); label(TOP, 40, 144, 22, "100", T->sub, CENTER); }
    }
    char s[96] = "", u[96] = "", v[80] = "", w[64] = "";
    uint16_t ink = T->text;
    switch (state)
    {
    case READY:
        if (teeth) snprintf(s, sizeof(s), TX("드르륵, %d칸 남았어요", "Click, %d teeth to go"), TEETH - teeth);
        else snprintf(s, sizeof(s), "%s", TX("손잡이를 한 바퀴 돌려요", "One full turn of the handle"));
        snprintf(u, sizeof(u), "%s", teeth ? teeth >= TAKES_AT ? TX("캡슐이 구멍에 들어갔어요", "One lies in the hole") : teeth > 2 ? TX("동전이 떨어졌어요", "The coin has dropped") : "" : TX("동전은 서랍이 내요", "The drawer pays the coin"));
        if (has_last) snprintf(v, sizeof(v), TX("지난번: %s", "Last: %s"), prize_name(&last));
        break;
    case DROP: snprintf(s, sizeof(s), "%s", TX("또르르, 떨어지는 중", "Rolling down")); break;
    case TRAY: snprintf(s, sizeof(s), "%s", TX("뚜껑 뒤에 캡슐이 있어요", "It lies behind the flap")); break;
    case ROLL: case FRONT: case LIFT: snprintf(s, sizeof(s), "%s", TX("캡슐이 나왔어요", "The capsule is out")); break;
    case HAND: snprintf(s, sizeof(s), "%s", TX("뚜껑을 옆으로 비틀어요", "Twist the lid")); snprintf(u, sizeof(u), "%s", fabsf(twist) > .1f ? TX("삐걱, 조금씩 열려요", "Creaking, it gives way") : TX("흔들면 소리가 나요", "Something rattles")); break;
    case OPEN:
        ink = T->accent;
        snprintf(s, sizeof(s), "%s", prize_name(&got));
        snprintf(u, sizeof(u), "%s", got.kind == IN_THING ? TX(play_ko[got.thing], play_en[got.thing]) : got.name);
        snprintf(v, sizeof(v), "%s", got.more);
        if (got.kind == IN_NOTE) snprintf(w, sizeof(w), "%s", unfolded < 2 ? TX("톡 치면 펴져요", "Tap to unfold") : TX("한 번 더: 서랍에서 열기", "Once more: open it"));
        break;
    default: if (has_last) snprintf(s, sizeof(s), "%s", TX("기계 옆에 두었어요", "Laid beside the machine")); break;
    }
    row(1, 90, 122, 150, s, ink, LEFT);
    row(2, 90, 137, 150, u, state == OPEN ? T->text : T->sub, LEFT);
    row(3, 90, 152, 150, v, T->sub, LEFT);
    row(4, 90, 167, 150, w, T->sub, LEFT);
}

static int menu(const char *items[3])
{
    items[0] = state == READY ? TX("손잡이 돌리기", "Turn the handle") : state == TRAY ? TX("캡슐 꺼내기", "Take the capsule out") : state == HAND ? TX("뚜껑 열기", "Open the capsule") :
        state == OPEN ? TX("내려놓고 다시 뽑기", "Put it down, next one") : TX("캡슐 집기", "Pick it up");
    items[1] = state <= FRONT ? TX("기계 톡 치기", "Slap the machine") : TX("톡 건드리기", "Touch it");
    if (state == OPEN && got.kind == IN_NOTE && *got.path) { items[2] = TX("서랍에서 열기", "Open it in the drawer"); return 3; }
    if (state == READY && has_last) { items[2] = TX("지난 것 보기", "Look at the last one"); return 3; }
    return 2;
}
static void chosen(int i)
{
    if (i == 1) bump();
    else if (i == 2) { if (state == OPEN) read_note(); else look(); }
    else if (state == READY) drive = by_itself = true;
    else if (state == HAND) { if (!has_got) return; twist = 1.21f; pop(); }
    else next();
}
static void taste(void) { snd(S_TOOTH, .9f, 1, 0); snd_in(24, S_TOOTH, .9f, 1.05f, 0); snd_in(60, S_BALL, .9f, 1, 0); }
static void forget(void)
{
    has_last = last_new = has_got = false;
    bag = 0;
    if (toy_card() && !store_remove(record_path())) toast(TX("저장하지 못했어요", "Could not save"));
    state = READY;
    leave();
    keep = (typeof(keep)){0};
    enter();
}

const toy_t toy_capsule = {
    .id = "capsule", .make = CAPSULE_MAKE, .ko = "캡슐 뽑기", .en = "Capsule machine",
    .tip_ko = {"손잡이|한 바퀴 돌리면 나온다", "캡슐|뚜껑을 옆으로 비튼다", "A·X·Y|다음 · 톡 치기 · 지난 것"},
    .tip_en = {"Handle|one full turn", "Capsule|twist the lid open", "A X Y|next, slap it, last one"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
