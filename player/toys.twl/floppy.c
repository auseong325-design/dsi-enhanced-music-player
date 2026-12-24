// A 3.5-inch floppy disk. The shutter runs back on its spring, the hub on the back turns the magnetic sheet, a slider
// forbids writing. The song's name is written on the label, a note of the drawer can stick on it, and a drive that
// comes along reads it for a few seconds.
#include "toy.h"
#include "phys_floppy.h"
#include "gen/floppy.h"
#include "../arm9/source/studio/cards.h"

enum { INK_W = 128, INK_H = 64, LINE_W = 102, PICKS = 6 };
enum { IDLE, COMES, GOES_IN, READS, SPRINGS_OUT, LEAVES };             // the drive
enum { NONE, SHUTTER, HUB, SLIDER, LABEL, DRIVE };
#define FRONT_Y .55f                                                    // where the front of the drive stands
#define INSIDE (FRONT_Y + FLOPPY_H / 2 - .04f)

static body_t b;
static slide_t shut;
static film_t film;
static loose_t sheet, tin;
static head_t head;
static int hand;
static float grip, last_angle, turned, slider, rub;
static int clock_, pen_at, pen_x, pen_y;
static bool pen_far, y_held, drop;
static int state;
static float since, deck, disk_y, disk_v, press;                       // deck: 0 the disk alone, 1 with the drive
static int light;
static int wish;                                                        // 1 open the note, 2 a new one, 3 ask
static bool fresh_note;
static int gone_at;                     // when it asked for another page; that page may not come
static uint32_t sum_before;
static uint32_t song_id;
static uint16_t *ink;
static bool ink_new;
static char first_line[64];                                             // of the note that sticks on it
static struct { char note[48]; uint8_t safe, flipped, angle, zero; } keep;

static mt toy_mt(void)
{
    const mt m = body_mt(&b, 0, -.3f, 0);
    if (deck <= 0) return m;
    // First both are seen, then the drive with the disk in it.
    const float in = clampf((disk_y + 4.4f) / (INSIDE + 4.4f), 0, 1), mid = deck * (-.75f + in * 5.6f);
    const mt up = mt_move(0, -mid, 0);
    return mt_mul(&m, &up);
}
static bool from_back(void) { return b.r.m[8] < 0; }
static float right_edge(void) { return FLOPPY_SHUT_X - shut.x + tin.p[0]; }

static void home(bool flipped)
{
    keep.flipped = flipped;
    b.home = rot_rest(-23, flipped ? 186 : -6);
}

// ---- The note on its label

static bool note_there(void)
{
    char path[NOTE_PATH + 32];
    if (!toy_card()) return true;                       // nobody can look now
    full_path(keep.note, path, sizeof(path));
    if (!file_there(path)) return false;
    const int i = notes_find(keep.note);
    return i < 0 || !(notes_at(i)->flags & NOTE_TRASHED);
}

static bool good_name(const char *s)                    // of a file below Drawer/
{
    if (!*s || *s == '/' || *s == '.' || strstr(s, "..")) return false;
    for (; *s; s++) if ((uint8_t)*s < 32 || *s == ':' || *s == '\\') return false;
    return true;
}

static void read_first_line(void)
{
    *first_line = 0;
    if (!*keep.note) return;
    const int i = notes_find(keep.note);
    if (i >= 0) note_label(notes_at(i), first_line, sizeof(first_line));
    if (!*first_line) snprintf(first_line, sizeof(first_line), "%s", TX("메모", "Note"));
}

static void stick(const char *name)
{
    snprintf(keep.note, sizeof(keep.note), "%s", name ? name : "");
    read_first_line();
    song_id = 0;
    snd(S_PAPER, .9f, name ? 1 : 1.12f, 0);
    toy_changed();
    toy_top();
}

static uint32_t names_sum(void)
{
    uint32_t n = 0;
    for (int i = 0; i < notes_count(); i++) if (!(notes_at(i)->flags & NOTE_TRASHED)) n += notes_hash(notes_name(notes_at(i)));
    return n;
}

static bool can_stick(const note_rec_t *r)
{
    return !(r->flags & NOTE_TRASHED) && (r->kind == NOTE_TEXT || r->kind == NOTE_STICKY) && strlen(notes_name(r)) < sizeof(keep.note);
}

static void all_months(void) { while (!notes_ready() && notes_scan()) pump(); }

static int pick[PICKS], picks;
static char pick_text[PICKS][40];
static void picked(int i)
{
    if (i == 0) wish = 2;
    else if (i > 0 && i <= picks && pick[i - 1] < notes_count()) stick(notes_name(notes_at(pick[i - 1])));
}

static void ask_which(void)
{
    if (keep.safe) { toast(TX("쓰기 금지된 디스크예요", "The disk is write-protected")); return; }
    if (!toy_card()) { toy_no_card(); return; }
    all_months();
    static const char *items[PICKS + 1];
    items[0] = TX("새 메모 쓰기", "Write a new one");
    picks = 0;
    for (int i = 0; i < notes_count() && picks < PICKS; i++)
    {
        const note_rec_t *r = notes_at(i);
        if (!can_stick(r) || !strcmp(notes_name(r), keep.note) || !note_label(r, pick_text[picks], sizeof(pick_text[0]))) continue;
        pick[picks] = i;
        items[picks + 1] = pick_text[picks];
        picks++;
        pump();
    }
    ask(TX("라벨에 붙일 메모", "A note for the label"), items, picks + 1, picked);
}

static void about_note(int i)
{
    if (i == 0) wish = 1;
    else if (i == 1) ask_which();
    else if (i == 2)
    {
        if (keep.safe) toast(TX("쓰기 금지된 디스크예요", "The disk is write-protected"));
        else stick(NULL);
    }
}

static void ask_note(void)
{
    if (!*keep.note) { ask_which(); return; }
    static const char *items[3];
    items[0] = TX("메모 열기", "Open the note");
    items[1] = TX("다른 메모 붙이기", "Take another one");
    items[2] = TX("떼기", "Take it off");
    ask(first_line, items, 3, about_note);
}

static bool follow_wish(void)                            // true: the toy is gone
{
    const int w = wish;
    wish = 0;
    if ((w == 1 || w == 2) && !toy_card()) { toy_no_card(); return false; }
    if (w == 3) ask_note();
    if (w == 1)
    {
        const int i = notes_find(keep.note);
        if (!note_there()) { toast(TX("메모가 없어졌어요", "The note is gone")); stick(NULL); return false; }
        static char path[NOTE_PATH + 32];
        full_path(keep.note, path, sizeof(path));
        toy_go(kind_page(i < 0 ? NOTE_TEXT : notes_at(i)->kind), path);
        return true;
    }
    if (w == 2)
    {
        all_months();
        sum_before = names_sum();
        fresh_note = true;
        gone_at = clock_;
        toy_go(STUDIO_MEMO, NULL);
        return true;
    }
    return false;
}

// ---- In and out of the hand

static void enter(void)
{
    keep.note[sizeof(keep.note) - 1] = 0;
    if (!good_name(keep.note)) keep.note[0] = 0;
    keep.safe = keep.safe != 0;
    home(keep.flipped != 0);
    const rot_t h = b.home;
    body_set(&b, h);
    shut = (slide_t){0};
    film = (film_t){.a = keep.angle * (6.2831853f / 256)};
    sheet = tin = (loose_t){{0}, {0}};
    slider = keep.safe;
    hand = NONE;
    y_held = drop = pen_far = false;
    state = IDLE;
    deck = disk_y = disk_v = press = since = rub = turned = 0;
    clock_ = light = wish = 0;
    song_id = 0;
    ink = malloc(INK_W * INK_H * 2);
    ink_new = false;
    if (fresh_note)
    {
        // Whatever was written on the other page is the one name that was not there before.
        const uint32_t more = names_sum() - sum_before;
        fresh_note = false;
        for (int i = 0; more && i < notes_count(); i++)
            if (can_stick(notes_at(i)) && notes_hash(notes_name(notes_at(i))) == more) { stick(notes_name(notes_at(i))); break; }
    }
    else if (*keep.note && !note_there())
    {
        toast(TX("붙인 메모가 없어졌어요", "Its note is gone"));
        keep.note[0] = 0;
        toy_changed();
    }
    read_first_line();
    snd(S_DOWN, .55f, 1, 0);
}

static void leave(void)
{
    keep.angle = (uint8_t)(int)(film.a * (256 / 6.2831853f));
    toy_changed();
    free(ink);
    ink = NULL;
}

static void to_drive(void)
{
    if (state == IDLE)
    {
        hand = NONE;
        shut.held = false;
        home(false);
        b.home = rot_rest(-50, -13);                    // the front of the drive is to be seen, too
        b.homing = true;
        state = COMES;
        since = 0;
        disk_v = 0;
        snd(S_PAPER, .4f, .8f, 0);
    }
    else if (state == READS || state == GOES_IN)
    {
        state = SPRINGS_OUT;
        since = 0;
        light = 0;
        snd(S_EJECT, .95f, 1, .2f);
        body_nod(&b, 0, .8f);
    }
    toy_top();
}

static void flip(void)
{
    if (state != IDLE) return;
    home(!keep.flipped);
    b.homing = drop = true;
    snd(S_RUSTLE, .5f, 1, 0);
}

static void protect(bool on)
{
    if (keep.safe != on)
    {
        keep.safe = on;
        snd(S_TAB, .9f, on ? 1.05f : .95f, from_back() ? .3f : -.3f);
        body_nod(&b, 0, .5f);
        toy_changed();
    }
    toy_top();
}

// ---- Touch

static bool spot(int x, int y, float *lx, float *ly)
{
    const mt m = toy_mt();
    return gx_pick(&m, x, y, from_back() ? -FLOPPY_D / 2 : FLOPPY_D / 2, lx, ly);
}

static void pen(int what, int x, int y)
{
    float lx, ly;
    if (what == PEN_ON)
    {
        hand = NONE;
        pen_at = clock_;
        pen_x = x;
        pen_y = y;
        pen_far = false;
        turned = 0;
        const bool on = fabsf(b.r.m[8]) > .35f && spot(x, y, &lx, &ly);
        if (state != IDLE) { if (on && ly > FRONT_Y - 1) hand = DRIVE; }
        else if (on && fabsf(lx) < 4.8f && fabsf(ly) < 5.1f)
        {
            const float r = right_edge(), hx = lx, hy = ly - FLOPPY_HUB_Y, d2 = hx * hx + hy * hy;
            if (ly > 1.15f && lx < r + .35f && lx > r - FLOPPY_SHUT_W - .35f)
            {
                // Through the open window a finger reaches the sheet itself.
                const float in = lx - (r - FLOPPY_SHUT_W / 2);
                if (shut.x > .8f && fabsf(in) < .55f && ly < 4.2f) { hand = HUB; last_angle = atan2f(hy, hx); snd(S_RUSTLE, .3f, 1.2f, 0); }
                else
                {
                    hand = SHUTTER;
                    grip = lx + shut.x;
                    shut.held = true;
                    shut.hand = shut.x;
                    snd(S_TIN, .3f, 1, 0);
                    return;
                }
            }
            else if (from_back() && d2 < 2.4f) { hand = HUB; last_angle = atan2f(hy, hx); snd(S_TIN, .22f, .8f, 0); }
            else if (from_back() && fabsf(lx - FLOPPY_TAB_X) < .95f && fabsf(ly - FLOPPY_TAB_Y + .2f) < .95f) { hand = SLIDER; grip = ly + slider * .42f; }
            else if (!from_back() && ly < FLOPPY_LAB_Y && fabsf(lx) < 3.6f) hand = LABEL;
        }
        if (hand == HUB || hand == SLIDER) return;
        body_down(&b, x, y);
        return;
    }
    if (what == PEN_GO)
    {
        if (abs(x - pen_x) + abs(y - pen_y) > 5) pen_far = true;
        if (hand == SHUTTER)
        {
            if (spot(x, y, &lx, &ly)) shut.hand = clampf(grip - lx, 0, SLIDE_MAX);
        }
        else if (hand == HUB)
        {
            if (!spot(x, y, &lx, &ly)) return;
            ly -= FLOPPY_HUB_Y;
            if (lx * lx + ly * ly < .08f) return;       // over the middle the angle says nothing
            const float a = atan2f(ly, lx);
            float d = a - last_angle;
            if (d > 3.14159f) d -= 6.28319f;
            if (d < -3.14159f) d += 6.28319f;
            last_angle = a;
            turned += d;
        }
        else if (hand == SLIDER)
        {
            if (pen_far && spot(x, y, &lx, &ly))
            {
                slider = clampf((grip - ly) / .42f, 0, 1);
                if (slider > .8f) protect(true);
                else if (slider < .2f) protect(false);
            }
        }
        else body_move(&b, x, y);
        return;
    }
    const bool tapped = !pen_far && clock_ - pen_at < 85;
    if (hand == SLIDER) { if (!pen_far) protect(!keep.safe); }
    else if (hand == SHUTTER) shut.held = false;
    else if (hand != HUB)
    {
        body_up(&b);
        if (hand == DRIVE && tapped) to_drive();
        if (hand == LABEL && tapped) wish = *keep.note ? 1 : 3;
    }
    hand = NONE;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    if ((held & KEY_Y) && state == IDLE)
    {
        if (held & KEY_LEFT) turned += .09f;
        if (held & KEY_RIGHT) turned -= .09f;
        held &= ~(KEY_LEFT | KEY_RIGHT);
    }
    body_tilt(&b, held);
    if (down & KEY_A) flip();
    if (down & KEY_X) to_drive();
    if ((down & KEY_Y) && state == IDLE) { y_held = shut.held = true; shut.hand = shut.x; snd(S_TIN, .3f, 1, 0); }
    if ((up & KEY_Y) && y_held) { y_held = shut.held = false; }
}

// ---- 240 times a second

static void drive_step(void)
{
    since += DT;
    if (press > 0) press -= DT * 7;
    switch (state)
    {
    case COMES:
        deck += (1 - deck) * .035f;
        disk_y += (-4.4f - disk_y) * .035f;
        if (since > .75f) { state = GOES_IN; since = 0; disk_v = 0; }
        break;
    case GOES_IN:
        deck += (1 - deck) * .05f;
        disk_v += (26 - disk_v) * .03f;
        disk_y += disk_v * DT;
        if (disk_y >= INSIDE)
        {
            disk_y = INSIDE;
            snd(S_IN, .95f, 1, 0);
            body_nod(&b, 0, -1.1f);
            state = READS;
            since = 0;
            head_start(&head, (uint32_t)(toy_random() * 1e9f) | 1);
            toy_top();
        }
        break;
    case READS:
        if (since < .35f) break;
        light = 1;
        switch (head_step(&head, DT))
        {
        case HEAD_SEEK: snd_take(S_SEEK, head.far < 11 ? 0 : head.far < 18 ? 1 : head.far < 27 ? 2 : 3, .8f, 1, .05f); toy_top(); break;
        case HEAD_STEP: snd(S_STEP, .55f, 1, .05f); toy_top(); break;
        case HEAD_DONE: light = 0; if (since > .35f) to_drive(); break;
        default: break;
        }
        break;
    case SPRINGS_OUT:
        // The drive's own spring throws it out by two centimetres.
        if (since < .012f) press = 1;
        if (since > .03f)
        {
            disk_v += ((INSIDE - 2.2f - disk_y) * 1500 - disk_v * 34) * DT;
            disk_y += disk_v * DT;
        }
        if (since > .55f)
        {
            state = LEAVES;
            since = 0;
            // While it was in there the shutter stood open.
            shut.x = SLIDE_MAX - .25f;
            shut.held = false;
            home(false);
            b.homing = true;
            toy_top();
        }
        break;
    default:
        disk_y += (0 - disk_y) * .045f;
        if (disk_y < 2) deck += (0 - deck) * .035f;
        if (deck < .012f && fabsf(disk_y) < .02f) { state = IDLE; deck = disk_y = 0; snd(S_DOWN, .4f, 1, 0); toy_top(); }
        break;
    }
}

static void step(void)
{
    body_step(&b);
    clock_++;
    // The shutter: shaken hard along its way it opens by itself for a moment.
    if (y_held) shut.hand = clampf(shut.hand + 14 * DT, 0, SLIDE_MAX);
    if (state == IDLE || state == LEAVES)
    {
        const slide_hit_t hit = slide_step(&shut, -b.pull[0], DT);
        const float pan = from_back() ? -.15f : .15f;
        if (hit.shut > 9)
        {
            const float k = clampf(hit.shut / 150, 0, 1);
            if (k > .32f) { snd(S_SHUT, .35f + k * .65f, .97f + k * .04f, pan); body_nod(&b, 1, from_back() ? -k * .7f : k * .7f); }
            else snd(S_SHUT_SOFT, .3f + k * 2, 1, pan);
        }
        if (hit.open > 6) snd(S_STOP, clampf(.25f + hit.open * .012f, 0, 1), 1, -pan);
        rub += ((shut.held ? clampf(fabsf(shut.v) * .03f, 0, 1) : 0) - rub) * .08f;
    }
    // What lies loose in it: the sheet and its fleece, softly, and the tin of the shutter.
    if (clock_ & 1)
    {
        static const float room[3] = {.07f, .07f, .045f}, play[3] = {.018f, .016f, .006f};
        float hit = loose_step(&sheet, b.pull, room, .05f, 2 * DT);
        if (hit > 15 && state == IDLE) snd(S_RUSTLE, clampf((hit - 10) * .017f, .12f, 1), 1.05f, 0);
        if (!shut.held && b.jolt > .8f)
        {
            hit = loose_step(&tin, b.pull, play, .4f, 2 * DT);
            if (hit > 12) snd(S_TIN, clampf((hit - 9) * .018f, .06f, .8f), 1, from_back() ? -.2f : .2f);
        }
        const float by = clampf(turned, -.22f, .22f);
        turned -= by;
        film_step(&film, hand == HUB || by != 0, by, 2 * DT);
    }
    if (state != IDLE) drive_step();
    slider += ((hand == SLIDER && pen_far ? slider : keep.safe) - slider) * .15f;
}

// ---- Once a picture

static void write_label(void)
{
    const tune_t *t = tune();
    if (!ink) return;
    for (int i = 0; i < INK_W * INK_H; i++) ink[i] = i / INK_W % 17 == 16 ? RGB15(23, 24, 25) | 0x8000 : 0;
    const uint16_t blue = RGB15(3, 5, 15), red = RGB15(24, 5, 4);
    const char *title = t->valid ? t->title : TX("노래 모음", "Mix songs"), *under = t->valid ? t->artist : TX("MP3 세 곡", "3 MP3s, 128k");
    int y = 1;
    if (utext_width_font(FONT_16, title) <= LINE_W) { words(ink, INK_W, INK_H, 2, 0, LINE_W, title, FONT_16, blue, true); y = 18; }
    else
    {
        // Two lines of smaller letters, broken at a space if there is one.
        char line[160];
        snprintf(line, sizeof(line), "%s", title);
        int n = utext_fit(FONT_12, line, LINE_W);
        const char *rest = "";
        if (line[n])
        {
            int cut = n;
            while (cut > n / 2 && line[cut] != ' ') cut--;
            if (line[cut] != ' ') cut = n;
            rest = title + cut + (line[cut] == ' ');
            line[cut] = 0;
        }
        words(ink, INK_W, INK_H, 2, 4, LINE_W, line, FONT_12, blue, true);
        words(ink, INK_W, INK_H, 2, 21, LINE_W, rest, FONT_12, blue, true);
        y = *rest ? 35 : 18;
        pump();
    }
    const bool note = *keep.note;
    if (!note || y < 34) words(ink, INK_W, INK_H, 2, y + 3, LINE_W, under, FONT_12, t->valid ? blue : red, true);
    if (note)
    {
        // A small yellow sheet, stuck on a little askew.
        const int x0 = 50, y0 = 32, w = 54, h = 28;
        for (int v = 0; v < h; v++)
            for (int u = 0; u < w; u++)
            {
                const int yy = y0 + v + (u + 8) / 22;
                if (yy >= INK_H) continue;
                ink[yy * INK_W + x0 + u] = v == h - 1 || u == w - 1 ? RGB15(23, 20, 11) | 0x8000 : v < 5 ? RGB15(29, 26, 13) | 0x8000 : RGB15(31, 28, 16) | 0x8000;
            }
        char line[64];
        snprintf(line, sizeof(line), "%s", first_line);
        const int n = utext_fit(FONT_12, line, w - 6);
        const char *rest = first_line + n;
        while (*rest == ' ') rest++;
        line[n] = 0;
        words(ink, INK_W, INK_H, x0 + 3, y0 + 3, w - 4, line, FONT_12, RGB15(8, 7, 9), true);
        words(ink, INK_W, INK_H, x0 + 3, y0 + 15, w - 4, rest, FONT_12, RGB15(8, 7, 9), true);
    }
    ink_new = true;
}

static uint32_t shown;
static uint32_t look(void)                              // what the upper sheet shows
{
    return (uint32_t)(shut.x * 10 + .5f) | (uint32_t)keep.safe << 5 | (uint32_t)state << 6 | (uint32_t)light << 9 | (uint32_t)from_back() << 10 |
        (state == READS ? (uint32_t)head.track << 11 : 0) | (uint32_t)(((int)(film.a * 5.1f) & 31)) << 18;
}

static void frame(void)
{
    if (wish && follow_wish()) return;
    if (fresh_note && clock_ > gone_at + 60) fresh_note = false;         // the other page did not open
    const tune_t *t = tune();
    const uint32_t want = (t->valid ? t->id : 2) + (language_en ? 7 : 0);
    if (want != song_id) { song_id = want; write_label(); toy_top(); }
    snd_loop(0, S_SLIDE, rub > .04f ? rub : 0, .8f + rub * .4f);
    const float swirl = clampf(fabsf(film.w) * .06f, 0, 1);
    snd_loop(1, S_FLEECE, swirl > .03f ? swirl : 0, .75f + swirl * .4f);
    const bool motor = state == READS && since > .2f;
    snd_loop(2, S_MOTOR, motor ? clampf(since * 1.4f, 0, 1) * .8f : 0, 1);
    if (drop && !b.homing) { drop = false; snd(S_DOWN, .5f, 1, 0); }
    // The lamp goes on and off with the reading.
    const bool on = light && (head.wait > .06f || (clock_ >> 4 & 1));
    for (int i = 0; i < FLOPPY_LAMP_LIT_N; i++) gx_tint(floppy_lamp_lit[i], on ? RGB15(14, 31, 8) : RGB15(7, 10, 6));
    if (look() != shown) toy_top();
}

static void vblank(void)
{
    if (ink_new && ink && gx_live(FLOPPY_LABEL_AT, ink, INK_W * INK_H * 2)) ink_new = false;
}

static void draw(void)
{
    const float in = clampf((disk_y + 4.4f) / (INSIDE + 4.4f), 0, 1);
    gx_begin(26 + deck * (13 - in * 6.5f), 0, 0);
    const mt m = toy_mt();
    if (deck < .5f)
    {
        const mt s = mt_move(b.at[0] + .6f, b.at[1] - 1.6f, -3.4f);
        gx_part(&s, &floppy_part[FLOPPY_SHADOW]);
    }
    const mt out = mt_move(0, disk_y, 0), d = mt_mul(&m, &out);
    if (state != READS)
    {
        gx_part(&d, &floppy_part[FLOPPY_SHELL]);
        gx_part(&d, &floppy_part[FLOPPY_RIM]);
        const mt at = mt_move(sheet.p[0], FLOPPY_HUB_Y + sheet.p[1], sheet.p[2]), turn = mt_turn(2, film.a * 57.2958f);
        mt q = mt_mul(&d, &at);
        q = mt_mul(&q, &turn);
        if (from_back()) gx_part(&q, &floppy_part[FLOPPY_HUB]);
        if (from_back() || shut.x > .1f) gx_part(&q, &floppy_part[FLOPPY_DISK]);
        // Seen flat along its face everything that lies on it needs more room for the depth.
        const float up = from_back() ? 0 : deck * .05f;
        const mt side = mt_move(right_edge(), tin.p[1], tin.p[2] + up), top_ = mt_move(0, 0, up);
        q = mt_mul(&d, &side);
        gx_part(&q, &floppy_part[FLOPPY_SHUTTER]);
        const mt tab = mt_move(FLOPPY_TAB_X, FLOPPY_TAB_Y - slider * .42f, 0);
        q = mt_mul(&d, &tab);
        gx_part(&q, &floppy_part[FLOPPY_TAB]);
        if (!from_back())
        {
            q = mt_mul(&d, &top_);
            gx_part(&q, &floppy_part[FLOPPY_BAND]);
            gx_part(&q, &floppy_part[FLOPPY_INK]);
        }
    }
    if (deck > 0)
    {
        const float far = (1 - deck) * 15;
        const mt at = mt_move(0, FRONT_Y + far, -.28f), q = mt_mul(&m, &at);
        // The shadow stays on the table, however the drive is held.
        const mt low = mt_move(0, 4.6f, 0), c = mt_mul(&q, &low), s = mt_move(c.m[0][3] / 4096.f + .7f, c.m[1][3] / 4096.f - 1.5f, c.m[2][3] / 4096.f - 5);
        gx_part(&s, &floppy_part[FLOPPY_DARK]);
        gx_part(&q, &floppy_part[FLOPPY_DRIVE]);
        gx_part(&q, &floppy_part[FLOPPY_LED]);
        const mt b_ = mt_move(0, state == READS ? -.12f : press > 0 ? press * .25f : 0, 0), e = mt_mul(&q, &b_);
        gx_part(&e, &floppy_part[FLOPPY_EJECT]);
    }
}

// ---- The upper sheet

static void top(bool all)
{
    const tune_t *t = tune();
    shown = look();
    const uint16_t shell = blend(T->panel, T->accent, 120), dark = blend(T->panel, T->text, 200), paper = blend(T->panel, T->text, 40), tin_ = blend(T->panel, T->text, 110);
    if (area(0, 18, 119, 66, 64, shown & ~(3u << 9 | 127u << 11), all))
    {
        const int x = 24, y = 122;
        rect(TOP, x, y + 3, 54, 55, shell);
        rect(TOP, x, y, 51, 3, shell);
        rect(TOP, x + 7, y + 28, 40, 30, paper);
        rect(TOP, x + 7, y + 28, 40, 4, T->accent);
        for (int i = 0; i < 3; i++) rect(TOP, x + 11, y + 38 + i * 6, 32, 1, blend(paper, T->text, 90));
        // The shutter where it stands, and through its window the sheet as it is turned.
        const int s = x + 13 - (int)(shut.x * 6 + .5f);
        rect(TOP, x + 5, y, 36, 21, blend(shell, T->text, 60));
        rect(TOP, x + 24, y + 3, 6, 15, dark);
        const int spin = ((int)(film.a * 5.1f) & 31) >> 1;
        rect(TOP, x + 24, y + 3 + (spin < 14 ? spin : 14), 6, 1, tin_);
        rect(TOP, s, y, 11, 21, tin_);
        rect(TOP, s + 18, y, 10, 21, tin_);
        rect(TOP, s + 11, y, 7, 3, tin_);
        rect(TOP, s + 11, y + 18, 7, 3, tin_);
        rect(TOP, x + 2, y + 52, 3, 3, keep.safe ? T->panel : dark);
        rect(TOP, x + 49, y + 52, 3, 3, T->panel);
    }
    char s[96];
    if (state == READS) snprintf(s, sizeof(s), since < .4f ? TX("드라이브 회전 시작", "Spinning up") : TX("읽는 중 · 트랙 %d", "Reading, track %d"), head.track);
    else if (state == COMES || state == GOES_IN) snprintf(s, sizeof(s), "%s", TX("드라이브에 넣는 중", "Going in"));
    else if (state != IDLE) snprintf(s, sizeof(s), "%s", TX("꺼냄", "Out again"));
    else if (shut.x > .06f) snprintf(s, sizeof(s), TX("셔터 %d mm 열림", "Shutter %d mm open"), (int)(shut.x * 10 + .5f));
    else snprintf(s, sizeof(s), "%s", TX("셔터 닫힘", "Shutter shut"));
    row(1, 94, 121, 146, s, state == READS ? T->accent : T->text, LEFT);
    if (state == READS) snprintf(s, sizeof(s), "%s", TX("분당 300 회전", "300 turns a minute"));
    else snprintf(s, sizeof(s), "%s", keep.safe ? TX("읽기 전용", "Read only") : TX("쓰기 가능", "Can be written"));
    row(2, 94, 136, 146, s, keep.safe && state != READS ? T->accent : T->sub, LEFT);
    // How many disks of 1,457,664 bytes the song would take, by its bit rate.
    const uint32_t rate = t->valid && now()->np.info.kbps > 0 ? now()->np.info.kbps : 0;
    const uint32_t kb = (uint32_t)((uint64_t)t->len * rate / 8000);
    if (kb) { const int n = (int)((kb + 1457) / 1458); snprintf(s, sizeof(s), n == 1 ? TX("이 곡은 1장에 들어감", "This song fits on it") : TX("이 곡은 %d장 분량", "This song takes %d disks"), n); }
    else snprintf(s, sizeof(s), "%s", TX("1.44 MB · 앞뒤 80트랙씩", "1.44 MB, 2 × 80 tracks"));
    row(3, 94, 151, 146, s, T->sub, LEFT);
    if (*keep.note) snprintf(s, sizeof(s), TX("메모: %s", "Note: %s"), first_line);
    else *s = 0;
    row(4, 94, 166, 146, s, T->text, LEFT);
}

static int menu(const char *items[3])
{
    items[0] = *keep.note ? TX("메모 열기·떼기", "The note") : TX("메모 붙이기", "Stick a note on");
    items[1] = keep.safe ? TX("쓰기 허용", "Allow writing") : TX("쓰기 금지", "Forbid writing");
    items[2] = state == IDLE ? TX("드라이브에 넣기", "Into the drive") : TX("꺼내기", "Eject it");
    return 3;
}
static void chosen(int i)
{
    if (i == 0) ask_note();
    else if (i == 1) protect(!keep.safe);
    else to_drive();
}
static void taste(void) { snd(S_SHUT, .95f, 1, .2f); snd_in(60, S_TIN, .6f, 1, .2f); snd_in(100, S_RUSTLE, .7f, 1, 0); }
static void forget(void)
{
    leave();
    memset(&keep, 0, sizeof(keep));
    enter();
}

const toy_t toy_floppy = {
    .id = "floppy", .make = FLOPPY_MAKE, .ko = "플로피 디스크", .en = "Floppy disk",
    .tip_ko = {"셔터|옆으로 밀었다 놓으면 찰칵", "라벨|톡 하면 메모를 붙인다", "A·X·Y|뒤집기 · 드라이브 · 셔터"},
    .tip_en = {"Shutter|push it aside, let go", "Label|tap it for a note", "A X Y|flip, drive, shutter"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
