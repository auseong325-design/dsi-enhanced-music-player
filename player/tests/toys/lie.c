// The telephone whose screen lies down, by its own sources: the screen falls
// into one of its two catches whatever a thumb does, it cannot be shut lying,
// and the service costs and the plane flies through its real keys.
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "toy.h"
#include "../../toys.twl/gx.c"
#include "../../toys.twl/body.c"
#include "../../toys.twl/phys_lie.c"
#define go pocket_go
#define put pocket_put
#define clear pocket_clear
#include "../../pocket/core/pocket.c"
#undef go
#undef put
#undef clear
#undef UNIT
#include "../../pocket/games/plane.c"
#include "../../toys.twl/lie.c"

// The console and the player, as little of them as it takes
int sinLerp(int a) { return (int)lrint(sin(a * (6.283185307 / 32768)) * 4096); }
int cosLerp(int a) { return (int)lrint(cos(a * (6.283185307 / 32768)) * 4096); }
bool language_en;
pack_t pack;
const uint16_t *lie_pix;
unsigned lie_count;
static uint32_t lists_[1 << 16], now_ms;
static int saved;
static uint8_t file_[POCKET_SAVE];
static size_t file_n;
void gfx_dirty(int s, int x, int y, int w, int h) {}
void rect(int s, int x, int y, int w, int h, uint16_t c) {}
void clock_now(int *y, int *m, int *d, int *h, int *min, int *s) { *y = 2026; *m = 7; *d = 16; *h = 21; *min = 41; *s = now_ms / 1000 % 60; }
const theme_t *kit_theme(void) { static theme_t t; return &t; }
void row(int slot, int x, int y, int w, const char *text, uint16_t color, int align) {}
bool part(int slot, uint32_t key) { return false; }
void fill(int s, int x, int y, int w, int h, uint16_t c) {}
void panel(int s, int x, int y, int w, int h) {}
void rrect(int s, int x, int y, int w, int h, uint16_t c) {}
void ring2(int x, int y, int r0, int r1, uint16_t c) {}
void toast(const char *t) {}
float toy_random(void) { return .5f; }
uint16_t *utext_fb(int screen) { static uint16_t fb[256 * 256]; return fb; }
bool lie_lcd_open(const uint8_t *art) { return true; }
void lie_lcd_close(void) {}
bool lie_lcd_draw(const pocket_t *q, bool lying, int beat, bool all) { lie_count++; return false; }
void lie_lcd_shrink(bool lying) {}
bool lie_lcd_live(void) { return true; }
void snd_loop(int slot, int group, float loud, float pitch) {}
static const tune_t silent = {.title = "", .artist = ""};
const tune_t *tune(void) { return &silent; }
void tune_key(int what) {}
uint32_t toy_ms(void) { return now_ms; }
void toy_changed(void) {}
void toy_top(void) {}
void toy_read(void) {}
bool toy_card(void) { return true; }
const char *card(void) { return "./"; }
bool store_save(const char *path, const void *data, size_t n) { assert(n <= sizeof(file_)); memcpy(file_, data, file_n = n); saved++; return true; }
size_t store_load(const char *path, void *to, size_t room, bool text) { if (file_n) memcpy(to, file_, file_n < room ? file_n : room); return file_n; }
bool area(int slot, int x, int y, int w, int h, uint32_t key, bool all) { return false; }
void snd(int group, float loud, float pitch, float pan) { assert(loud >= 0 && loud <= 1.01f); }
int snd_take(int group, int take, float loud, float pitch, float pan) { return 0; }
void snd_in(int ticks, int group, float loud, float pitch, float pan) {}
void snd_tone(int slot, float hz, float loud) {}

static void picture(void)
{
    for (int i = 0; i < 4; i++) step();
    now_ms += 17;
    frame();
    draw();
}
static void rest(int n) { while (n--) picture(); }
static void key(unsigned k, int after) { keys(k, k, 0); picture(); keys(0, 0, k); rest(after); }
static float apart(const rot_t *r, const rot_t *s)
{
    float e[3];
    rot_home(r, s, e);
    return sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
}

// The cam by itself.
static void cam_alone(void)
{
    for (int from = 0; from <= 90; from++) for (int w = -1200; w <= 1200; w += 100)
    {
        roll_t s = {from, w, false, 0, 0};
        float most = 0;
        int n = 0;
        for (; !roll_rests(&s) && n < 480; n++)
        {
            const roll_hit_t h = roll_step(&s, DT);
            const float hard = h.up > h.lie ? h.up : h.lie;
            assert(s.a >= 0 && s.a <= ROLL_LIE && fabsf(s.w) < 1400);
            if (hard > 0) { assert(most == 0 || hard <= most * .5f + 26); most = hard; }     // every knock is weaker than the one before
        }
        assert(n < 300);                                    // at rest in about a second
    }
    // Two hundred turns by its button, stopped by a thumb anywhere on the way.
    roll_t s = {0, 0, false, 0, 0};
    for (int i = 0; i < 200; i++)
    {
        s.drive = s.a > ROLL_OVER ? -1 : 1;
        const bool stop = i % 3 == 0;
        for (int k = 0; k < 480 && (k == 0 || !roll_rests(&s)); k++)
        {
            if (stop && k == 5 + i % 40) { s.held = true; s.hand = s.a; }
            if (stop && k == 60 + i % 40) s.held = false;
            roll_step(&s, DT);
        }
        assert(roll_rests(&s));
    }
}

static void pull(float x0, float y0, float x1, float y1, int n)
{
    pen(PEN_ON, (int)lrintf(x0), (int)lrintf(y0));
    for (int i = 1; i <= n; i++) { picture(); pen(PEN_GO, (int)lrintf(x0 + (x1 - x0) * i / n) + rand() % 3 - 1, (int)lrintf(y0 + (y1 - y0) * i / n) + rand() % 3 - 1); }
    picture();
    pen(PEN_OFF, 0, 0);
    rest(60);
}

static void by_stylus(void)
{
    enter();
    set_view(TURN);
    rest(150);
    const rot_t before = b.r;
    int missed = 0;
    for (int i = 0; i < 200; i++)
    {
        const mt m = toy_mt(), a = lid_mt(&m);
        float cx, cy;
        gx_where(&a, 0, DIM_HEAD_Y, 0, &cx, &cy);
        const bool lies = roll.a > ROLL_OVER;
        const float d = lies ? way : i % 4 < 2 ? 1 : -1, y = cy - 22 + i % 23;     // back the way it came
        const int n = 5 + i % 25;
        if (i % 5) pull(cx - 24 * d, y, cx + 26 * d, y + i % 7 - 3, n);             // across its upper half
        else pull(cx - 20 * d, cy + 12, cx - 19 * d, cy - 30, n);                   // up along one side
        assert(roll_rests(&roll) && is_open());
        if ((roll.a > ROLL_OVER) == lies) { missed++; turn_to(!lies); rest(60); }
    }
    printf("%d of 200 strokes did not turn the screen\n", missed);
    assert(missed < 4);
    if (roll.a > 0) { turn_to(0); rest(60); }
    // Shut while the screen lies: it gets up by itself first.
    for (int i = 0; i < 200; i++)
    {
        turn_to(1);
        rest(i % 50);
        lid_push();
        rest(i % 70 + 1);
        lid_push();
        rest(90);
        if (!is_open()) { assert(roll.a == 0); lid_push(); rest(90); }
        assert(is_open() && roll_rests(&roll));
    }
    turn_to(0);
    rest(250);
    assert(apart(&before, &b.r) < 2e-3f);
    leave();
}

// The way of a day: in by mistake, out; the game bought and flown; all of it still there the next time.
static void a_day(void)
{
    file_n = 0;
    started = false;
    enter();
    const int32_t at_first = p.money;
    key(KEY_A, 20);
    assert(p.screen == PS_LINK);
    for (int i = 0; i < 6; i++) key(KEY_X, 4);
    rest(120);
    assert(p.screen == PS_IDLE && p.escape > 0 && p.money > at_first);
    key(KEY_A, 240);
    assert(p.screen == PS_HOME);
    key(KEY_A, 60);
    assert(p.screen == PS_OFFER);
    key(KEY_A, 400);
    assert(p.owned && p.screen == PS_GET);
    key(KEY_A, 120);
    assert(p.screen == PS_PLAY && p.lying && roll.a == ROLL_LIE && busy());
    for (int i = 0; i < 6; i++) key(i & 1 ? KEY_B : KEY_A, 30);     // either thumb
    assert(p.plane.flown > 0);
    if (p.plane.state == PLANE_FLIES)
    {
        now_ms += 900;                                      // a menu lay over it
        picture();
        assert(p.paused);
    }
    console_shut();
    key(KEY_X, 120);
    assert(p.screen == PS_IDLE && !busy());
    const int32_t money = p.money;
    leave();
    started = false;
    enter();
    assert(p.owned && p.money == money);
    leave();
}

// Anything at any time, as a child plays: it must stay a telephone.
static void child(int pictures)
{
    static const unsigned key_[] = {KEY_A, KEY_A, KEY_X, KEY_Y, KEY_B, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN};
    unsigned held = 0;
    int x = 128, y = 100, pen_ = 0;
    enter();
    for (int i = 0; i < pictures; i++)
    {
        const unsigned now = rand() % 9 ? held : rand() % 3 ? 0 : key_[rand() % 9];
        keys(now & ~held, now, held & ~now);
        held = now;
        if (!pen_ && rand() % 6 == 0) { pen_ = 1 + rand() % 60; pen(PEN_ON, x = rand() % 256, y = 23 + rand() % 169); }
        else if (pen_ && --pen_ == 0) pen(PEN_OFF, x, y);
        else if (pen_ && rand() % 2) { x = (int)clampf(x + rand() % 25 - 12, 0, 255); y = (int)clampf(y + rand() % 25 - 12, 23, 191); pen(PEN_GO, x, y); }
        if (rand() % 900 == 0) chosen(rand() % 2);
        if (rand() % 2000 == 0) console_shut();
        if (rand() % 6000 == 0) { leave(); enter(); held = pen_ = 0; }
        picture();
        top(false);
        assert(lid.a >= 0 && lid.a <= LID_OPEN && roll.a >= 0 && roll.a <= ROLL_LIE);
        assert(pocket_won(p.money) <= 30000);
        for (int k = 0; k < 9; k++) assert(fabsf(b.r.m[k]) < 1.001f);
    }
    if (pen_) pen(PEN_OFF, x, y);
    keys(0, 0, held);
    rest(400);
    assert(roll_rests(&roll) && (lid.a == 0 || lid.a == LID_OPEN));
    leave();
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    pack.list = lists_;
    cam_alone();
    by_stylus();
    a_day();
    for (int i = 0; i < 30; i++)
    {
        if (i % 5 == 4) for (size_t k = 0; k < sizeof(file_); k++) file_[k] = (uint8_t)rand();     // a card with nonsense on it
        if (i % 5 == 4) { file_n = 1 + rand() % sizeof(file_); started = false; }
        child(10000);
    }
    assert(saved > 0);
    puts("lie ok");
    return 0;
}
