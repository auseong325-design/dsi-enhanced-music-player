// The walking spring: it stands, hangs, pours over, walks down stairs and never flies apart.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "phys_spring.c"

static spring_t s;
static float f(fx v) { return v / 65536.f; }
static void go(int n) { while (n--) spring_step(&s, 0, FX(-490)); }

static void show(const char *what)
{
    printf("%s:", what);
    for (int i = 0; i < BARS; i++) printf(" %.1f,%.1f<%.0f", f(s.b[i].x), f(s.b[i].y), f(s.b[i].a) * 57.3f);
    puts("");
}

static float tension(void)      // the widest link, in closed pairs
{
    float m = 0;
    for (int i = 0; i < LINKS; i++) m = fmaxf(m, hypotf(f(s.b[i + 1].x - s.b[i].x), f(s.b[i + 1].y - s.b[i].y)));
    return m / (float)CLOSED;
}

static void sane(void)
{
    for (int i = 0; i < BARS; i++)
    {
        const bool in = fabsf(f(s.b[i].x)) < 60 && f(s.b[i].y) > -60 && f(s.b[i].y) < 60;
        if (!in) { show("lost"); printf("lift %d pour %d way %d steps %d, stairs %d, hand %d on %d\n", s.lift, s.pour, s.way, s.steps, s.stairs, s.hand[0].on, s.hand[0].bar); }
        assert(in);
        assert(s.stairs || s.palms || f(s.b[i].y) > -.2f);
        assert(fabsf(f(s.b[i].a)) < 14);
    }
    if (tension() > 40) { show("torn"); printf("lift %d %d pour %d way %d steps %d, stairs %d, hand %d on %d at %.1f %.1f, feet %d %d\n", s.lift, s.lift_t, s.pour, s.way, s.steps, s.stairs, s.hand[0].on, s.hand[0].bar, f(s.hand[0].x), f(s.hand[0].y), s.foot[0].on, s.foot[1].on); }
    assert(tension() < 40);
}

// A hand's way: smooth start and end, in an arch. through: steps in which two rings that are not neighbours cross; fold: in which one is bent back on the next.
static float hx, hy;
static float rnd(float a, float b) { return a + (b - a) * (rand() % 10001) / 10000; }
static void to(float x, float y, float t, float arch, int *through, int *fold)
{
    const float x0 = hx, y0 = hy;
    const int n = (int)(t * 240);
    for (int i = 1; i <= n; i++)
    {
        const float q = (float)i / n, e = q * q * (3 - 2 * q);
        hx = x0 + (x - x0) * e; hy = y0 + (y - y0) * e + 4 * e * (1 - e) * arch;
        spring_aim(&s, 0, (fx)(hx * 65536), (fx)(hy * 65536));
        go(1); sane();
        bool cut = false, bent = false;
        for (int a = 0; a < BARS; a++)
        {
            if (a < LINKS) bent |= fabsf(f(s.b[a + 1].a - s.b[a].a)) > 1.4f;
            for (int b = a + 2; b < BARS && !cut; b++)
            {
                const float R = (float)COIL_R - .12f, ux = -sinf(f(s.b[a].a)) * R, uy = cosf(f(s.b[a].a)) * R, vx = -sinf(f(s.b[b].a)) * R, vy = cosf(f(s.b[b].a)) * R;
                const float dx = f(s.b[b].x - s.b[a].x), dy = f(s.b[b].y - s.b[a].y), det = ux * vy - uy * vx;
                cut = fabsf(det) > .02f && fabsf((dx * vy - dy * vx) / det) < 1 && fabsf((dx * uy - dy * ux) / det) < 1;
            }
        }
        *through += cut; *fold += bent;
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const bool talk = argc > 1;
    // It stands closed and sleeps.
    spring_reset(&s, 0);
    go(480);
    show("stands");
    assert(s.still > 100 && fabsf(f(s.b[LINKS].y) - .13f - 12 * .26f) < .12f && fabsf(f(s.b[LINKS].x)) < .05f);
    // Hanging from a hand: about one and a half of its length longer; let go, it falls and closes.
    spring_take(&s, 0, LINKS);
    for (int i = 0; i < 240; i++) { spring_aim(&s, 0, 0, FX(3.2) + i * FX(12.0 / 240)); go(1); }
    float lo = 99, hi = 0;
    int swings = 0; float last = 0;
    for (int i = 0; i < 240 * 6; i++)
    {
        go(1);
        const float y = f(s.b[0].y);
        lo = fminf(lo, y); hi = fmaxf(hi, y);
        if (i > 1 && last < 0 && f(s.b[0].vy) >= 0) swings++;
        last = f(s.b[0].vy);
    }
    show("hangs");
    printf("hangs %.1f cm long, its foot between %.1f and %.1f, %d swings in 6 s\n", f(spring_length(&s)), lo, hi, swings);
    assert(f(spring_length(&s)) > 9 && f(spring_length(&s)) < 16);
    spring_let(&s, 0);
    int clacks = 0, first = 0, end = 0;
    for (int i = 0; i < 480; i++) { go(1); for (int k = 0; k < s.hits; k++) if (s.hit[k].link < LINKS) { if (!clacks) first = i; end = i; clacks++; } }
    printf("let go: %d coils meet within %d ms\n", clacks, (end - first) * 1000 / 240);
    show("fallen");
    assert(clacks >= 8 && spring_stacked(&s));
    // Over to the right and to the left on the desk: up, over, and the rest after it.
    for (int way = -1; way <= 1; way += 2)
    {
        spring_reset(&s, way * FX(-2.4));
        assert(spring_go(&s, way, FX(4.8), 1));
        clacks = end = 0;
        for (int i = 0; i < 800; i++)
        {
            go(1); sane();
            for (int k = 0; k < s.hits; k++) clacks += s.hit[k].link < LINKS;
            if (s.lift || s.pour) end = i;
            if (talk && i % 24 == 0 && s.still < 90) show("  ");
        }
        show("over");
        printf("%.2f s, %d coils met\n", end / 240.f, clacks);
        assert(spring_stacked(&s) && fabsf(f(s.b[0].x) - way * 2.4f) < 1.3f);
    }
    // Down the stairs, forty of them.
    s.stairs = true; s.left = FX(-2.2); s.deep = FX(4.4); s.high = FX(2.2);
    spring_reset(&s, 0);
    assert(spring_go(&s, 1, 0, 40));
    int met = 0, time = 0;
    s.landed = 0;
    for (; s.landed < 40 && time < 240 * 60; time++)
    {
        const unsigned was = s.landed;
        go(1); sane();
        for (int k = 0; k < s.hits; k++) met += s.hit[k].link < LINKS;
        if (talk && was < 3 && time % 24 == 0) show("  ");
        if (s.landed != was)
        {
            const float x = f(s.b[s.pour > 0 ? LINKS : 0].x);
            if (was == 5) show("walking");
            if (fabsf(x - 4.4f) > .5f) { show("lost"); printf("on stair %d\n", s.landed); }
            assert(fabsf(x - 4.4f) < .5f);
            spring_shift(&s, -s.deep, s.high);
        }
    }
    printf("40 stairs, %.2f s and %.1f meeting coils each\n", time / 240.f / 40, met / 40.f);
    go(700);
    show("stands again");
    assert(s.landed == 40 && spring_stacked(&s));
    // From hand to hand.
    spring_palms(&s, FX(-2.5), 0, FX(2.5), 0);
    s.stairs = false;
    for (int n = 0; n < 8; n++)
    {
        for (int i = 0; i < 240; i++)
        {
            const float a = (n & 1 ? 1 : -1) * 2.6f * fminf(1, i / 80.f);
            spring_aim(&s, 0, FX(-2.5), FX(a)); spring_aim(&s, 1, FX(2.5), FX(-a));
            go(1); sane();
            if (talk && n < 2 && i % 40 == 0) show("  ");
        }
        int right = 0;
        for (int i = 0; i < BARS; i++) right += s.b[i].x > 0;
        printf("%d of 13 on the right hand\n", right);
        if (talk) show("  ");
        assert(n & 1 ? right >= 8 : right <= 5);
    }
    // A hand that brings the upper end down: beside the stack, back again, through its front, into it. Nothing gets stuck.
    s.stairs = false;
    enum { OVER, BACK, FRONT, PUSH, QUICK, WAYS };
    static const char *const name[WAYS] = {"over", "over and back", "through the front", "pushed down", "let go too early"};
    for (int k = 0; k < WAYS; k++)
    {
        int through = 0, fold = 0, open = 0, late = 0, other = 0;
        for (int seed = 0; seed < 200; seed++)
        {
            srand(seed);
            spring_reset(&s, FX(-2.4)); s.stairs = false; go(20);
            const int e = s.b[LINKS].y > s.b[0].y ? LINKS : 0;
            spring_take(&s, 0, e);
            hx = -2.4f; hy = 3.2f;
            if (k == PUSH) to(hx + rnd(-1, 1), rnd(0, 1.5f), rnd(.2f, .8f), 0, &through, &fold);
            else if (k == FRONT) { to(hx + rnd(2, 4), rnd(0, 1), rnd(.2f, .8f), rnd(0, 1.5f), &through, &fold); to(hx - rnd(4, 8), rnd(0, 2), rnd(.3f, .8f), 0, &through, &fold); }
            else to(hx + rnd(4, 5.4f), .13f, k == QUICK ? rnd(.25f, .4f) : rnd(.5f, 1.3f), rnd(3, 6), &through, &fold);
            if (k == BACK) { go(rand() % 200); to(hx - rnd(4, 5.4f), 3.4f, rnd(.4f, 1), rnd(2, 5), &through, &fold); }
            spring_let(&s, 0);
            int n = 0;
            while (n < 240 * 6 && s.still <= 100) { go(1); n++; }
            late += s.still <= 100;
            open += !spring_stacked(&s) && !(s.leg[0].n && s.leg[1].n);
            other += f(s.b[0].x) > 0;
        }
        printf("%s: %d ms through each other, %d ms folded, %d of 200 stay open, %d do not come to rest, %d went over\n", name[k], through * 5 / 240, fold * 5 / 240, open, late, other);
        assert(!open && !late && through * 5 / 240 < 40 && fold * 5 / 240 < 40);
        if (k == OVER || k == QUICK) assert(other >= 190);
    }
    // Laid down and held there for a moment it stays a bow, and that comes to rest too.
    for (float far = 4.4f; far < 5.7f; far += .4f)
    {
        int no = 0;
        spring_reset(&s, FX(-2.4)); go(20); spring_take(&s, 0, LINKS);
        hx = -2.4f; hy = 3.2f; to(hx + far, .13f, 1, 4.5f, &no, &no);
        go(240); spring_let(&s, 0); go(720);
        float wide = 0;
        for (int i = 0; i < LINKS; i++) wide = fmaxf(wide, hypotf(f(s.b[i + 1].x - s.b[i].x), f(s.b[i + 1].y - s.b[i].y)));
        printf("a bow of %.1f cm: %d rings on one foot, %d on the other, no two more than %.1f cm apart%s\n", far, s.leg[0].n, s.leg[1].n, wide, s.still > 100 ? "" : ", STILL MOVING");
        assert(s.still > 100 && s.leg[0].n && s.leg[1].n && wide < 1.7f);
    }
    // A child with it: anything at all.
    for (int seed = 1; seed <= 4; seed++)
    {
        srand(seed);
        s.stairs = seed & 1;
        spring_reset(&s, 0);
        fx x = 0, y = 0;
        float most = 0;
        for (int i = 0; i < 240 * 300; i++)
        {
            if (rand() % 200 == 0) { if (s.hand[0].on) spring_let(&s, 0); else spring_take(&s, 0, rand() % 3 ? rand() % 2 * LINKS : rand() % BARS); }
            if (rand() % 40 == 0) { x = FX(rand() % 14 - 7); y = FX(rand() % 12); }
            if (s.hand[0].on) spring_aim(&s, 0, x, y);
            if (rand() % 300 == 0) spring_go(&s, rand() & 1 ? 1 : -1, FX(4.6), rand() % 5);
            const fx px = rand() % 2000 < 3 ? FX(3000) : 0;
            spring_step(&s, px, FX(-490));
            sane();
            most = fmaxf(most, tension());
            if (s.stairs && i % 24 == 0) { const int k = stair(&s, s.b[0].x); if (k) spring_shift(&s, -k * s.deep, k * s.high); }
        }
        spring_let(&s, 0);
        go(240 * 8);
        printf("five minutes of anything: widest %.0f, then %s, %s\n", most, s.still > 100 ? "at rest" : "STILL MOVING", spring_stacked(&s) ? "closed" : "open");
        if (s.still <= 100) show("moving");
        assert(s.still > 100);
    }
    puts("spring ok");
    return 0;
}
