// The key ring: what its keys do to the player, with and without the card.
#include <assert.h>
#include "toy.h"
#include "../../toys.twl/gx.c"
#include "../../toys.twl/body.c"
#define find keys_find
#include "../../toys.twl/keys.c"
#undef find

int sinLerp(int a) { return (int)lrint(sin(a * (6.283185307 / 32768)) * 4096); }
int cosLerp(int a) { return (int)lrint(cos(a * (6.283185307 / 32768)) * 4096); }
bool language_en;
pack_t pack;
static uint32_t lists_[1 << 16];
static enum { OPENS, NO_CARD, REFUSES } card_;
static int went, notices, media[3];
static tune_t now_ = {.valid = true, .playing = true, .title = "", .artist = "", .id = 1};
const tune_t *tune(void) { return &now_; }
void tune_key(int what) { media[what]++; }
bool toy_card(void) { return card_ != NO_CARD; }
void toy_no_card(void) { notices++; }
void toy_go(int page, const char *arg)
{
    assert(card_ != NO_CARD && page == STUDIO_STICKY && !arg);
    went++;
    if (card_ == OPENS) { toy_keys.leave(); gx_close(); }       // the page takes the toy away at once
}

const theme_t *kit_theme(void) { static theme_t t; return &t; }
bool area(int slot, int x, int y, int w, int h, uint32_t key, bool all) { return true; }
void row(int slot, int x, int y, int w, const char *text, uint16_t color, int align) {}
void rect(int s, int x, int y, int w, int h, uint16_t c) {}
void ring2(int cx, int cy, int r0, int r1, uint16_t c) {}
void toy_changed(void) {}
void toy_top(void) {}
void snd(int group, float loud, float pitch, float pan) {}
void snd_in(int ticks, int group, float loud, float pitch, float pan) {}
uint32_t hi(uint32_t h, uint32_t v) { return h * 31 + v; }
void label(int s, int x, int y, int w, const char *t, uint16_t c, int align) {}
void ask(const char *title, const char *const *items, int count, answer_t done) {}

static void picture(void)
{
    for (int i = 0; i < 4; i++) step();
    frame();
    draw();
}
static void push(unsigned k) { keys(k, k, 0); for (int i = 0; i < 20; i++) { keys(0, k, 0); picture(); } keys(0, 0, k); for (int i = 0; i < 30; i++) { keys(0, 0, 0); picture(); } }
static void take(int how, bool music)
{
    card_ = how;
    went = notices = media[0] = media[1] = media[2] = 0;
    forget();
    keep.music = music;
    list_ram = lists_;
}

int main(void)
{
    static const unsigned all[4] = {KEY_Y, KEY_X, KEY_B, KEY_A};
    for (int how = OPENS; how <= REFUSES; how++)
    {
        take(how, false);
        for (int i = 0; i < 4; i++) push(all[i]);
        assert(!went && !notices && !media[TUNE_PAUSE] && !media[TUNE_NEXT] && !media[TUNE_PREV]);
        take(how, true);
        for (int i = 0; i < 3; i++) push(all[i]);
        assert(media[TUNE_PAUSE] == 1 && media[TUNE_NEXT] == 1 && media[TUNE_PREV] == 1 && !went && !notices);
        if (how == OPENS) { push(KEY_A); assert(went == 1 && !notices && away); continue; }
        for (int i = 1; i <= 3; i++)                            // still in the hand, and every press is answered
        {
            push(KEY_A);
            assert(!away && (how == NO_CARD ? notices == i && !went : went == i && !notices));
        }
        push(KEY_Y);
        assert(media[TUNE_PAUSE] == 2);
    }
    // Anything at any time.
    srand(3);
    take(NO_CARD, true);
    unsigned held = 0;
    for (int i = 0, x = 128, y = 100, on = 0; i < 200000; i++)
    {
        const unsigned now = rand() % 7 ? held : rand() % 3 ? 0 : all[rand() % 4];
        keys(now & ~held, now, held & ~now);
        held = now;
        if (!on && rand() % 6 == 0) { on = 1 + rand() % 40; pen(PEN_ON, x = rand() % 256, y = 23 + rand() % 169); }
        else if (on && --on == 0) pen(PEN_OFF, x, y);
        else if (on) { x = (int)clampf(x + rand() % 25 - 12, 0, 255); y = (int)clampf(y + rand() % 25 - 12, 23, 191); pen(PEN_GO, x, y); }
        picture();
        top(false);
        assert(!away && !went);
        for (int k = 0; k < 9; k++) assert(isfinite(b.r.m[k]) && fabsf(b.r.m[k]) < 1.001f);
    }
    puts("keys ok");
    return 0;
}
