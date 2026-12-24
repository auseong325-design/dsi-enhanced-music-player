// The pocket telephone alone: nothing of the player, nothing of a console.
// test_pocket            the rules
// test_pocket look DIR   every screen as a list of strokes, for pocket/make/look.py
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pocket/core/pocket.h"
#include "../pocket/skin/small.h"
#ifndef NO_LOOK
#include "../pocket/gen/art.h"
#include "../pocket/gen/text.h"
#endif

#ifndef SAME
#define SAME 0xA512190Cu
#endif
static uint32_t dice = 1;
static unsigned any(unsigned n) { dice = dice * 1103515245u + 12345u; return (dice >> 12) % n; }
static void hit(pocket_t *p, int key) { pocket_key(p, key, true); pocket_key(p, key, false); }
static void turn(pocket_t *p) { if (p->pose >= 0) pocket_body(p, p->open, p->pose); }       // a shell that turns at once
static void run(pocket_t *p, int steps) { while (steps-- > 0) { turn(p); pocket_step(p); assert(p->money <= POCKET_CAP * 2); } }
static void start(pocket_t *p) { pocket_new(p); pocket_clock(p, 2026, 7, 16, 4, 21, 41); }

static uint32_t sum(uint32_t h, uint32_t v) { for (int i = 0; i < 4; i++) h = (h ^ (v >> 8 * i & 255)) * 16777619u; return h; }

// Is there a way on from here for another second or so, with a key every tenth of a second at most?
static bool way_on(const plane_t *g, int left)
{
    if (left <= 0) return true;
    for (int flap = 0; flap < 2; flap++)
    {
        plane_t t = *g;
        const int middle = t.gate[t.passed - t.first];
        if (flap ^ (plane_height(g) > middle + 6)) plane_key(&t);
        for (int i = 0; i < 24 && t.state == PLANE_FLIES; i++) plane_step(&t);
        if (t.state == PLANE_FLIES && way_on(&t, left - 1)) return true;
    }
    return false;
}
// Somebody who always finds it, if there is one.
static void ace(pocket_t *p)
{
    const plane_t *g = &p->plane;
    if (g->state != PLANE_FLIES || g->since % 24) return;
    const bool low = plane_height(g) > g->gate[g->passed - g->first] + 6;
    for (int k = 0; k < 2; k++)
    {
        plane_t t = *g;
        const bool flap = low ^ k;
        if (flap) plane_key(&t);
        for (int i = 0; i < 24 && t.state == PLANE_FLIES; i++) plane_step(&t);
        if (t.state != PLANE_FLIES || !way_on(&t, 14)) continue;
        if (flap) hit(p, PK_OK);
        return;
    }
}

// Somebody who looks where the next gap is.
static void pilot(pocket_t *p)
{
    plane_gate_t gate[PLANE_SEEN];
    const plane_t *g = &p->plane;
    if (g->state != PLANE_FLIES) return;
    const int n = plane_gates(g, gate);
    int k = 0;
    while (k < n && gate[k].x + 23 < 38) k++;
    if (plane_height(g) > (k < n ? gate[k].y : 66) + 9 && g->v > -5500) hit(p, PK_OK);
}

static void buy(pocket_t *p)
{
    hit(p, PK_OK);
    run(p, 800);
    assert(p->screen == PS_HOME);
    hit(p, PK_OK);
    assert(p->screen == PS_OFFER);
    hit(p, PK_OK);
    assert(p->screen == PS_GET && !p->owned);
    run(p, 800);
    assert(p->owned);
}

static void service(void)
{
    pocket_t p;
    start(&p);
    // The key in the middle by mistake, and out again as fast as a frightened thumb can.
    hit(&p, PK_OK);
    assert(p.screen == PS_LINK);
    run(&p, 200);
    for (int i = 0; i < 6; i++) { hit(&p, PK_END); run(&p, 24); }
    assert(p.screen == PS_IDLE && p.message == PM_ESCAPED && p.fastest);
    assert(p.escape > 300 && p.escape < 360 && pocket_won(p.escape_money) == 33);
    run(&p, 1000);
    assert(!p.message);
    // Not touched: the first page opens. The game costs its price and 750 won of packets.
    const int before = p.money;
    buy(&p);
    printf("service: way out %d.%02d s, %d won; page and game %d won\n", p.escape / 240, p.escape % 240 * 100 / 240, pocket_won(p.escape_money), pocket_won(p.money - before));
    assert(p.money - before == (13 + 8 + 4) * 13 + 2 * (2000 + 750));
    hit(&p, PK_OK);
    assert(p.screen == PS_PLAY && p.pose == 1);
    run(&p, 10);
    assert(p.lying && p.plane.state == PLANE_READY);
    hit(&p, PK_END);
    run(&p, 10);
    assert(p.screen == PS_IDLE && !p.lying);                // it gets up by itself
    // Next time without a call.
    const int paid = p.money;
    hit(&p, PK_MENU);
    hit(&p, PK_OK);
    assert(p.screen == PS_PLAY);
    run(&p, 300);
    assert(p.money == paid);
    // Turned up by hand in the air: it waits.
    hit(&p, PK_OK);
    run(&p, 20);
    pocket_body(&p, true, false);
    const int32_t y = p.plane.y;
    for (int i = 0; i < 500; i++) pocket_step(&p);
    assert(p.paused && p.plane.y == y);
    hit(&p, PK_OK);
    run(&p, 2);
    assert(p.lying && p.paused);
    hit(&p, PK_OK);
    run(&p, 2);
    assert(!p.paused && p.plane.y != y);
    // Shut: everything stops, a call of the service ends.
    pocket_body(&p, false, true);
    pocket_step(&p);
    assert(p.paused);
    pocket_body(&p, true, true);
    hit(&p, PK_END);
    run(&p, 10);
    hit(&p, PK_OK);
    run(&p, 100);
    pocket_body(&p, false, p.lying);
    assert(p.screen == PS_IDLE);
    pocket_body(&p, true, p.lying);
}

static void bills(void)
{
    // Keys at random for a very long time: no month is ever dearer than its cap, and there is one note at most.
    pocket_t p;
    int most = 0, rests = 0, notes = 0, month = 0, was = 0;
    start(&p);
    pocket_song(&p, "비 오는 날", "아무개", true);
    for (int i = 0; i < 400000; i++)
    {
        static const uint8_t often[] = {PK_OK, PK_OK, PK_OK, PK_DOWN, PK_UP, PK_END, PK_1, PK_2, PK_MENU, PK_SOFT};
        hit(&p, any(3) ? often[any(sizeof(often))] : (int)any(PK_KEYS));
        run(&p, (int)any(any(4) ? 60 : 900));
        if (!any(50)) pocket_body(&p, any(4) != 0, any(2));
        if (!any(9)) pocket_body(&p, true, p.lying);
        if (!any(4000)) { month++; pocket_clock(&p, 2026 + month / 12, month % 12 + 1, 1, any(7), any(24), any(60)); notes = 0; }
        if (p.money > most) most = p.money;
        if (p.screen == PS_REST && was != PS_REST) rests++;
        if (p.screen == PS_NOTICE && was != PS_NOTICE) { notes++; assert(notes == 1); }
        was = p.screen;
        assert(p.screen >= 0 && p.screen < PS_SCREENS && strlen(p.number) < 13);
        assert(p.owned || p.screen != PS_PLAY);
    }
    printf("bills: %d months, at most %d won, %d rests\n", month + 1, pocket_won(most), rests);
    assert(pocket_won(most) == POCKET_CAP && rests > 5);
    // Switched off: no call, no bill, the game is there.
    pocket_new(&p);
    pocket_clock(&p, 2026, 1, 1, 4, 0, 0);
    pocket_switch(&p, false);
    const int paid = p.money;
    hit(&p, PK_OK);
    assert(p.screen == PS_MINE);
    hit(&p, PK_OK);
    assert(p.screen == PS_PLAY);
    run(&p, 100);
    assert(p.money == paid);
}

static void flights(void)
{
    pocket_t p;
    int worst = 1 << 30;
    char name[24];
    // Every song has a way through.
    for (int s = 0; s < 300; s++)
    {
        start(&p);
        p.owned = true;
        snprintf(name, sizeof(name), "song %d", s);
        pocket_song(&p, name, "x", true);
        hit(&p, PK_MENU); hit(&p, PK_OK); run(&p, 3); hit(&p, PK_OK);
        for (int i = 0; i < 240 * 120 && p.plane.state == PLANE_FLIES; i++) { ace(&p); run(&p, 1); }
        if (p.plane.passed < worst) worst = p.plane.passed;
        assert(p.plane.state == PLANE_FLIES);
    }
    printf("flights: 300 songs, 120 s each, at least %d roofs\n", worst);
    assert(worst > 70);
    // Somebody who only looks at the next gap gets how far?
    int far = 0, median[300];
    for (int s = 0; s < 300; s++)
    {
        start(&p);
        p.owned = true;
        snprintf(name, sizeof(name), "song %d", s);
        pocket_song(&p, name, "x", true);
        hit(&p, PK_MENU); hit(&p, PK_OK); run(&p, 3); hit(&p, PK_OK);
        for (int i = 0; i < 240 * 120 && p.plane.state == PLANE_FLIES; i++) { pilot(&p); run(&p, 1); }
        int k = s;
        while (k > 0 && median[k - 1] > p.plane.passed) { median[k] = median[k - 1]; k--; }
        median[k] = p.plane.passed;
        far += p.plane.state == PLANE_FLIES;
    }
    printf("flights: a plain pilot falls at roof %d, %d, %d (first tenth, middle, last tenth), %d of 300 not at all\n", median[30], median[150], median[270], far);
    // Nobody at the key: it falls, and the best of each song stays its own.
    start(&p);
    p.owned = true;
    for (int s = 0; s < 60; s++)
    {
        snprintf(name, sizeof(name), "song %d", s);
        pocket_song(&p, name, NULL, true);
        if (p.screen != PS_PLAY) { hit(&p, PK_MENU); hit(&p, PK_OK); run(&p, 3); }
        else { run(&p, 200); hit(&p, PK_OK); }              // another song: another way
        assert(p.plane.state == PLANE_READY && p.flying == p.song);
        hit(&p, PK_OK);
        for (int i = 0; i < 240 * 40 && p.plane.state != PLANE_OVER; i++) { if (p.plane.passed <= s % 7) pilot(&p); run(&p, 1); }
        assert(p.plane.state == PLANE_OVER && pocket_best(&p, p.flying) == p.plane.passed && p.record == (p.plane.passed > 0));
    }
    int kept = 0;
    for (int i = 0; i < POCKET_BESTS; i++) kept += p.best[i].best > 0;
    assert(kept == POCKET_BESTS);
}

static uint32_t same(void)
{
    // Ten minutes of a script. The number is the same on every machine, or the rules are not.
    pocket_t p;
    uint32_t h = 2166136261u;
    dice = 77;
    start(&p);
    p.owned = true;
    pocket_song(&p, "여름 끝의 버스", "오후네시", true);
    hit(&p, PK_MENU);
    hit(&p, PK_OK);
    for (int i = 0; i < 240 * 600; i++)
    {
        if (p.plane.state == PLANE_FLIES) { if (any(40)) pilot(&p); if (!any(900)) hit(&p, PK_OK); }
        else if (!any(120)) hit(&p, PK_OK);
        run(&p, 1);
        if (i % 24 == 0) { h = sum(h, (uint32_t)p.plane.y); h = sum(h, (uint32_t)(p.plane.passed << 8 | p.plane.state)); h = sum(h, (uint32_t)plane_way(&p.plane)); }
    }
    printf("ten minutes: best %d, sum %08X\n", p.top, (unsigned)h);
    return sum(h, (uint32_t)p.top);
}

static void kept(void)
{
    pocket_t p, q;
    uint8_t to[POCKET_SAVE], bad[POCKET_SAVE + 8];
    start(&p);
    buy(&p);
    pocket_song(&p, "a", "b", true);
    hit(&p, PK_OK); run(&p, 3); hit(&p, PK_OK);
    for (int i = 0; i < 240 * 20; i++) { pilot(&p); run(&p, 1); }
    hit(&p, PK_END);
    const int n = pocket_save(&p, to);
    assert(n == POCKET_SAVE && pocket_load(&q, to, n));
    assert(q.owned && q.bought && q.money == p.money && q.month == p.month && q.top == p.top && pocket_best(&q, p.song) == p.top && p.top > 5);
    pocket_clock(&q, 2026, 7, 31, 5, 23, 59);
    assert(q.money == p.money);
    pocket_clock(&q, 2026, 8, 1, 6, 0, 0);
    assert(pocket_won(q.money) == POCKET_BASE + POCKET_NOTES * POCKET_NOTE && q.owned && !q.bought);
    // Whatever a card gives back.
    for (int k = 0; k < 20000; k++)
    {
        const int size = (int)any(sizeof(bad) + 1);
        memcpy(bad, to, sizeof(to));
        for (int i = 0; i < 8; i++) if (k & 1 || i) bad[any(sizeof(bad))] = (uint8_t)any(256);
        pocket_load(&q, bad, size);
        pocket_clock(&q, 2026, 7, 16, 4, 1, 1);
        for (int i = 0; i < 6; i++) { hit(&q, (int)any(PK_KEYS)); run(&q, 30); }
        assert(q.money <= POCKET_CAP * 2 && q.money >= 0);
    }
    assert(!pocket_load(&q, NULL, 0) && !pocket_load(&q, to, 31));
}

#ifndef NO_LOOK
static FILE *out;
static int strokes;
static void o_fill(int x, int y, int w, int h, uint32_t c) { strokes++; if (out && w > 0 && h > 0) fprintf(out, "F %d %d %d %d %06X\n", x, y, w, h, (unsigned)c); }
static void o_art(int id, int x, int y, int top, int bottom) { strokes++; assert(id >= 0 && id < ART_ALL); if (out) fprintf(out, "A %d %d %d %d %d\n", id, x, y, top, bottom); }
static void o_text(int x, int y, const char *t, uint32_t c, int align, int room) { strokes++; if (out) fprintf(out, "T %d %d %06X %d %d %s\n", x, y, (unsigned)c, align, room, t); }
static int o_wide(const char *t) { int n = 0; for (; *t; t++) if ((*t & 0xC0) != 0x80) n += (*t & 0x80) ? 12 : 6; return n; }
static const ink_t ink = {o_fill, o_art, o_text, o_wide};
static const char *dir;
static void shot(const pocket_t *p, const char *name, int beat)
{
    for (int k = 0; k < 2; k++)
    {
        char path[300];
        snprintf(path, sizeof(path), "%s/%s-%s.txt", dir, name, k ? "en" : "ko");
        out = fopen(path, "w");
        if (!out) { perror(path); exit(1); }
        fprintf(out, "S %d %d\n", p->lying ? SMALL_LYING : SMALL_UP, SMALL_TALL);
        small_draw(p, &ink, k, p->lying, beat, true);
        fclose(out);
        out = NULL;
    }
}
static void look(void)
{
    pocket_t p;
    start(&p);
    pocket_song(&p, "여름 끝의 버스", "오후네시", true);
    shot(&p, "01-idle", 0);
    pocket_body(&p, true, true); shot(&p, "02-idle-lying", 0); pocket_body(&p, true, false);
    hit(&p, PK_OK); run(&p, 200); shot(&p, "03-link", 0);
    hit(&p, PK_END); run(&p, 30); shot(&p, "04-cut", 0);
    for (int i = 0; i < 6; i++) hit(&p, PK_END);
    run(&p, 20); shot(&p, "05-away", 0);
    hit(&p, PK_OK); run(&p, 800); shot(&p, "06-home", 0);
    pocket_body(&p, true, true); shot(&p, "07-home-lying", 0); pocket_body(&p, true, false);
    hit(&p, PK_OK); shot(&p, "08-offer", 0);
    hit(&p, PK_OK); run(&p, 450); shot(&p, "09-get", 0);
    run(&p, 500); shot(&p, "10-got", 0);
    hit(&p, PK_END); hit(&p, PK_OK); run(&p, 800); hit(&p, PK_2); shot(&p, "11-bill", 0);
    p.money = 40010; hit(&p, PK_END); run(&p, 400); shot(&p, "12-note", 0);
    p.money = 60000; hit(&p, PK_END); hit(&p, PK_OK); shot(&p, "13-rest", 0);
    hit(&p, PK_END); hit(&p, PK_0); hit(&p, PK_1); hit(&p, PK_0); shot(&p, "14-dial", 0);
    hit(&p, PK_CALL); run(&p, 200); shot(&p, "15-call", 0); hit(&p, PK_END);
    hit(&p, PK_MENU); shot(&p, "16-mine", 0);
    hit(&p, PK_OK); shot(&p, "17-lay", 0); run(&p, 60); shot(&p, "18-ready", 0);
    hit(&p, PK_OK);
    for (int i = 0; i < 240 * 14; i++) { pilot(&p); run(&p, 1); if (i == 240 * 9) shot(&p, "19-fly", 0); }
    shot(&p, "20-fly", 200);
    pocket_body(&p, true, false); pocket_body(&p, true, true); shot(&p, "21-paused", 0);
    hit(&p, PK_OK); run(&p, 700); shot(&p, "22-over", 0);
    hit(&p, PK_END); run(&p, 5);
    pocket_new(&p); pocket_clock(&p, 2026, 12, 5, 6, 12, 0); hit(&p, PK_MENU); shot(&p, "23-none", 0);
}
static void drawn(void)
{
    // Every screen in both ways and languages, over a long random life; the skin must not care.
    pocket_t p;
    start(&p);
    pocket_song(&p, "A very long title of a song that has to go round and round on a small screen", "x", true);
    for (int i = 0; i < 30000; i++)
    {
        hit(&p, (int)any(PK_KEYS));
        run(&p, (int)any(200));
        if (!any(20)) p.money = 28000;
        small_draw(&p, &ink, i & 1, p.lying, (int)any(256), !any(3));
    }
    assert(strokes > 100000);
}
#endif

int main(int argc, char **argv)
{
#ifndef NO_LOOK
    if (argc > 2 && !strcmp(argv[1], "look")) { dir = argv[2]; look(); return 0; }
#else
    (void)argc; (void)argv;
#endif
    service();
    bills();
    flights();
    kept();
#ifndef NO_LOOK
    drawn();
#endif
    const uint32_t h = same();
    if (h != SAME) { printf("the sum is %08Xu, not %08Xu\n", (unsigned)h, (unsigned)SAME); return 1; }
    puts("Pocket telephone PASS");
    return 0;
}
