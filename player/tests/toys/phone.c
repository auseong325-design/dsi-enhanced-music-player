// The folding telephone in the hand, by its own sources: folded and unfolded
// with the stylus at any speed and with the button, it lies as it lay before.
#include <assert.h>
#include "phone.h"
#include "../../toys.twl/gx.c"
#include "../../toys.twl/body.c"
#define back text_back
#define put text_put
#define find text_find
#include "../../toys.twl/phone_text.c"
#undef back
#undef put
#undef find
#include "../../toys.twl/phone_strap.c"
#include "../../arm9/source/typing.c"
#include "../../toys.twl/phone.c"

// The console and the player, as little of them as it takes
int sinLerp(int a) { return (int)lrint(sin(a * (6.283185307 / 32768)) * 4096); }
int cosLerp(int a) { return (int)lrint(cos(a * (6.283185307 / 32768)) * 4096); }
bool language_en;
pack_t pack;
const uint16_t *lcd_pix, *lcd_out;
unsigned lcd_count;
static uint32_t lists_[1 << 16], now_ms;
void gfx_dirty(int s, int x, int y, int w, int h) {}
void rect(int s, int x, int y, int w, int h, uint16_t c) {}
void clock_now(int *y, int *m, int *d, int *h, int *min, int *s) { *y = 2026; *m = *d = 1; *h = *min = 0; *s = now_ms / 1000 % 60; }
const theme_t *kit_theme(void) { static theme_t t; return &t; }
void row(int slot, int x, int y, int w, const char *text, uint16_t color, int align) {}
float toy_random(void) { return .5f; }
uint16_t *utext_fb(int screen) { static uint16_t fb[256 * 256]; return fb; }
void lcd_draw(void) {}
bool lcd_roll(void) { return false; }
void lcd_shrink(void) {}
void snd_loop(int slot, int group, float loud, float pitch) {}
static const tune_t silent = {.title = "", .artist = ""};
const tune_t *tune(void) { return &silent; }
void tune_key(int what) {}
uint32_t toy_ms(void) { return now_ms; }
void toy_changed(void) {}
void toy_top(void) {}
bool area(int slot, int x, int y, int w, int h, uint32_t key, bool all) { return false; }
bool lcd_open(void) { return true; }
void lcd_close(void) {}
bool lcd_live(void) { return true; }
void snd(int group, float loud, float pitch, float pan) {}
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
static void where(float angle, float *x, float *y)      // the free end of the lid on the lower screen, with the eye as it is
{
    const mt m = toy_mt();
    float ey, ez;
    lid_end(angle, &ey, &ez);
    gx_where(&m, 0, ey, ez, x, y);
}
static float apart(const rot_t *r, const rot_t *s)
{
    float e[3];
    rot_home(r, s, e);
    return sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
}
// From here to there in n pictures, a little unsteady, then off. true: the lid went over.
static bool pull(float x0, float y0, float x1, float y1, int n, int hold)
{
    const bool was = is_open();
    pen(PEN_ON, (int)lrintf(x0), (int)lrintf(y0));
    if (!lid_hand) printf("  missed the lid at %.0f %.0f, angle %.0f\n", x0, y0, lid.a);
    for (int i = 1; i <= n + hold; i++)
    {
        const float k = i < n ? (float)i / n : 1;
        picture();
        pen(PEN_GO, (int)clampf(lrintf(x0 + (x1 - x0) * k) + rand() % 3 - 1, 0, 255), (int)clampf(lrintf(y0 + (y1 - y0) * k) + rand() % 3 - 1, 23, 191));
    }
    picture();
    pen(PEN_OFF, 0, 0);
    rest(40);
    return is_open() != was;
}

static int trial(float over, float up, int pictures, int hold)
{
    phone_keep.whip = hold > 0;                                 // with the antenna in and out
    float at[2][2];
    int bad = 0;
    enter();
    set_view(TURN);
    rest(150);
    if (over != 0 || up != 0)                                   // the hand turns it and holds it still
    {
        pen(PEN_ON, 20, 100);
        assert(!lid_hand);
        for (int i = 1; i <= 40; i++) { pen(PEN_GO, 20 + (int)(over * i / 40), 100 + (int)(up * i / 40)); picture(); }
        rest(20);
        pen(PEN_OFF, 0, 0);
        rest(200);
    }
    const rot_t before = b.r;
    where(LID_OPEN, &at[1][0], &at[1][1]);
    keys(KEY_A, KEY_A, 0); keys(0, 0, KEY_A); rest(100);
    assert(!is_open());
    where(0, &at[0][0], &at[0][1]);
    for (int i = 0; i < 2; i++) at[i][1] = clampf(at[i][1], 26, 188);
    for (int i = 0; i < 60; i++)
    {
        const int o = is_open();
        if (!pull(at[o][0], at[o][1], at[!o][0], at[!o][1], pictures, hold)) { bad++; keys(KEY_A, KEY_A, 0); keys(0, 0, KEY_A); rest(60); }
    }
    rest(200);
    const float off = apart(&before, &b.r);
    if (bad) printf("turned %4.0f %4.0f, %2d pictures, held %d: %2d of 60 did not follow, %.5f radians off\n", over, up, pictures, hold, bad, off);
    assert(off < 1e-3f);
    leave();
    return bad;
}

// Anything at any time, as a child plays: it must stay a telephone.
static void play(int pictures)
{
    static const unsigned key[] = {KEY_A, KEY_X, KEY_Y, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN};
    unsigned held = 0;
    int x = 128, y = 100, pen_ = 0;
    enter();
    for (int i = 0; i < pictures; i++)
    {
        const unsigned now = rand() % 9 ? held : rand() % 3 ? 0 : key[rand() % 7];
        keys(now & ~held, now, held & ~now);
        held = now;
        if (!pen_ && rand() % 6 == 0) { pen_ = 1 + rand() % 60; pen(PEN_ON, x = rand() % 256, y = 23 + rand() % 169); }
        else if (pen_ && --pen_ == 0) pen(PEN_OFF, x, y);
        else if (pen_ && rand() % 2) { x = (int)clampf(x + rand() % 25 - 12, 0, 255); y = (int)clampf(y + rand() % 25 - 12, 23, 191); pen(PEN_GO, x, y); }
        if (rand() % 900 == 0) chosen(rand() % 3);
        if (rand() % 2000 == 0) toy_phone.dark();               // the console is shut
        picture();
        top(false);
        assert(lid.a >= 0 && lid.a <= LID_OPEN && phone_keep.notes <= NOTES && phone.whip >= 0 && phone.whip <= 3.3f);
        assert(strlen(phone.number) < sizeof(phone.number) && strlen(phone_keep.redial) < sizeof(phone_keep.redial));
        for (int k = 0; k < 9; k++) assert(fabsf(b.r.m[k]) < 1.001f);
    }
    leave();
    memset(&phone_keep, rand(), sizeof(phone_keep));            // a card with nonsense on it
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    pack.list = lists_;
    int bad = 0;
    // The button, a thousand times, shut and opened again at any moment.
    enter();
    set_view(TURN);
    rest(150);
    const rot_t before = b.r;
    for (int i = 0; i < 2000; i++) { keys(KEY_A, KEY_A, 0); keys(0, 0, KEY_A); rest(1 + rand() % 60); }
    rest(200);
    assert(apart(&before, &b.r) < 1e-3f);
    leave();
    static const float turned[][2] = {{0, 0}, {40, -16}, {-50, 10}, {60, 20}, {-20, -30}};
    for (int t = 0; t < 5; t++)
        for (int n = 4; n <= 32; n *= 2) for (int hold = 0; hold <= 2; hold += 2) bad += trial(turned[t][0], turned[t][1], n, hold);
    if (bad) printf("%d pulls did not follow\n", bad);
    assert(bad == 0);
    // Shutting the console ends a call; opening it takes the one that rings.
    enter();
    phone.state = TALK;
    toy_phone.dark();
    assert(phone.state == IDLE && under < 0);
    rest(120);
    assert(is_open() && phone.state == IDLE);
    incoming();
    assert(phone.state == RINGING);
    toy_phone.dark();
    assert(phone.state == RINGING);
    rest(120);
    assert(is_open() && phone.state == TALK);
    leave();
    for (int i = 0; i < 40; i++) play(10000);
    puts("phone ok");
    return 0;
}
