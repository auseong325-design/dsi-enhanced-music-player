// The stylus against a panel that behaves like the one of a DSi: its chip
// gathers readings for some milliseconds, a reading takes them all, and with
// little pressure they run aside.   (pen_filter.h, pen_curve.h)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pen_curve.h"
#include "pen_filter.h"

static int failed;
#define CHECK(c, ...) do { if (!(c) && ++failed <= 20) { printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { double from, to; double x0, y0, x1, y1; int bend; } touch_t;     // ms, pixels
static double fill, ready, last_down;
static bool strict, rough;      // strict: asking too early starts the wait again; rough: aside at both ends
static unsigned seed = 1;
static int rnd(int n) { seed = seed * 1103515245u + 12345u; return n ? (int)(seed >> 16 & 0x7FFF) % (2 * n + 1) - n : 0; }

static void place(const touch_t *t, double now, double *x, double *y)
{
    double k = (now - t->from) / (t->to - t->from);
    if (k > 1) k = 1;
    *x = t->x0 + (t->x1 - t->x0) * k;
    *y = t->y0 + (t->y1 - t->y0) * k + (t->bend ? sin(k * 6.2832 * t->bend) * 30 : 0);
}

// One reading at a time. False: the chip has nothing.
static bool chip(const touch_t *t, int n, double now, uint16_t vx[5], uint16_t vy[5])
{
    const touch_t *at = NULL;
    for (int i = 0; i < n; i++) if (now >= t[i].from && now < t[i].to + (rough ? 6 : 0)) at = t + i;
    if (!at) { last_down = -1; return false; }
    if (last_down != at->from) { last_down = at->from; ready = at->from + fill; }
    if (now < ready) { if (strict) ready = now + fill; return false; }
    ready = now + fill;
    double x, y;
    place(at, now, &x, &y);
    int run = 0, wide = 6;
    if (rough && now < at->from + 3) { run = 90; wide = 70; }
    if (rough && now >= at->to) { run = 60 + (int)((now - at->to) * 90); wide = 20 + (int)((now - at->to) * 16); }
    int ax = rnd(run), ay = rnd(run);
    for (int i = 0; i < 5; i++) { vx[i] = 200 + x * 15 + ax + rnd(wide); vy[i] = 200 + y * 19 + ay + rnd(wide); }
    return true;
}

static struct { int starts, ups, points; double off; double x, y, mean; int far; } line;
static const touch_t *truth;
static int truths;
static void out(int x, int y, bool down, bool start)
{
    line.starts += start;
    line.ups += !down;
    if (!down) return;
    line.points++;
    line.x = x / 16.; line.y = y / 16.;
    double best = 1e9;
    for (int i = 0; i < truths; i++)
        for (double t = truth[i].from; t <= truth[i].to; t += (truth[i].to - truth[i].from) / 200) { double px, py; place(truth + i, t, &px, &py); double d = hypot(px - line.x, py - line.y); if (d < best) best = d; }
    if (best > line.off) line.off = best;
    line.mean += best;
}

typedef struct { int came, left, per; double first, reach, last_x; } run_t;

static run_t run(const touch_t *t, int n, double until, int per)
{
    static const int ds[5] = {30, 96, 162, 192, 228}, dsi[2] = {60, 192};
    pen_filter_t f;
    pen_pace_t pace = {0};
    pen_curve_t c = {.per = per};
    run_t r = {.first = -1};
    pen_filter_start(&f, per);
    memset(&line, 0, sizeof(line));
    truth = t; truths = n; last_down = -1;
    for (int frame = 0; frame * 16.715 < until; frame++)
        for (int i = 0; i < (per == 5 ? 5 : 2); i++)
        {
            const int l = per == 5 ? ds[i] : dsi[i];
            if (per != 5 && l == 60 && (f.per == 1 || !pen_half_way(&pace, f.down))) continue;
            if (l == 192 && pace.rest) pace.rest--;
            const double now = (frame + l / 263.) * 16.715;
            uint16_t vx[5], vy[5];
            int noise = 0, x = 0, y = 0;
            const bool full = chip(t, n, now, vx, vy);
            if (full) { x = pen_middle(vx, &noise); y = pen_middle(vy, &noise); }
            pen_found_t q = pen_filter(&f, full, x, y, noise);
            if (f.per == 2 && pen_too_quick(&pace, full, &q)) f.per = 1;
            c.per = f.per;
            if (q.came) { r.came++; if (r.first < 0) r.first = now; }
            r.left += q.left;
            for (int k = 0; k < q.n; k++) pen_curve_add(&c, (q.x[k] - 200) * 16 / 15, (q.y[k] - 200) * 16 / 19, q.faint, out);
            if (q.left) pen_curve_lift(&c, out);
        }
    r.per = f.per;
    return r;
}

int main(void)
{
    static const double fills[] = {.4, 2, 3, 4.15, 5, 7, 8, 10, 12, 14};
    double worst = 0, late = 0;
    int trials = 0;
    for (int kind = 0; kind < 3; kind++)                // DSi, DSi asked too early, DS
        for (unsigned q = 0; q < sizeof(fills) / sizeof(*fills); q++)
            for (int rub = 0; rub < 2; rub++)
            {
                if (kind == 2 && q) continue;
                fill = kind == 2 ? .1 : fills[q]; strict = kind == 1; rough = rub;
                const int per = kind == 2 ? 5 : 2;
                const bool slows = strict && fill > 8.35;     // it has to find out first
                int extra = 0, missed = 0, slowed = 0, split = 0, wild = 0;
                double tap = 0, way = 0, mean = 0;
                for (int s = 0; s < 60; s++)
                {
                    seed = s * 7919 + q * 131 + kind + 1;
                    // Eleven taps of 60 to 110 ms with 110 ms and more between them.
                    touch_t t[11];
                    double at = 40 + (s % 17);
                    for (int i = 0; i < 11; i++)
                    {
                        const double hold = 60 + (rnd(25) + 25);
                        t[i] = (touch_t){at, at + hold, 40 + 15 * i, 60 + 9 * i, 40 + 15 * i, 60 + 9 * i, 0};
                        at += hold + 110 + (rnd(30) + 30);
                    }
                    run_t r = run(t, 11, at + 100, per);
                    slowed += r.per == 1;
                    if (r.came > 11) extra += r.came - 11;
                    if (r.came < 11) missed += 11 - r.came;
                    CHECK(r.came == r.left && line.starts == line.ups, "unfinished touch");
                    CHECK(line.off < (!rough ? 2 : per == 5 ? 24 : slows ? 40 : 12), "tap off by %.1f (kind %d fill %.1f rough %d)", line.off, kind, fill, rough);
                    if (line.off > tap) tap = line.off;
                    if (r.first >= 0 && r.first - t[0].from > late) late = r.first - t[0].from;

                    // Three lines: slow, usual, quick; one of them winding.
                    static const double length[3] = {1500, 450, 130};
                    for (int i = 0; i < 3; i++)
                    {
                        touch_t l = {30 + s % 17, 30 + s % 17 + length[i], 20, 90, 230, 100 + s % 40, i == 1 ? 2 : 0};
                        r = run(&l, 1, l.to + 100, per);
                        trials++;
                        CHECK(line.starts <= (slows ? 4 : 1) && line.starts, "line in %d pieces (kind %d fill %.1f rough %d length %.0f)", line.starts, kind, fill, rough, length[i]);
                        CHECK(rough || line.off < 2, "line off by %.1f (kind %d fill %.1f rough %d length %.0f)", line.off, kind, fill, rough, length[i]);
                        // A quick hand goes 27 pixels between two readings of a slow chip.
                        CHECK(line.x > (rough || slows ? (i == 2 ? 165 : 200) : i == 2 && fill > 8.3 ? 200 : 214), "line ends at %.0f (kind %d fill %.1f length %.0f)", line.x, kind, fill, length[i]);
                        if (line.off > worst) worst = line.off;
                        if (line.off > way) way = line.off;
                        wild += line.off > 8;
                        mean += line.mean / line.points / 180;
                        split += line.starts - 1;
                    }
                }
                if (getenv("PEN_TABLE")) printf("kind %d fill %5.2f rough %d: missed %d extra %d split %d slowed %d tap %.1f line %.1f mean %.2f wild %d\n", kind, fill, rough, missed, extra, split, slowed, tap, way, mean, wild);
                CHECK(!missed, "%d taps missed (kind %d fill %.1f rough %d)", missed, kind, fill, rough);
                CHECK(extra <= (slows ? 60 * 3 : 0), "%d taps too many (kind %d fill %.1f rough %d)", extra, kind, fill, rough);
                CHECK(wild <= 18, "%d of 180 lines ran aside at the lift (kind %d fill %.1f)", wild, kind, fill);
                CHECK(mean < .5, "mean distance %.2f (kind %d fill %.1f rough %d)", mean, kind, fill, rough);
                if (fill < 8 && kind < 2) CHECK(!slowed, "%d of 60 slowed down (kind %d fill %.1f rough %d)", slowed, kind, fill, rough);
            }

    // One reading that has nothing, or one far away, in a resting hand.
    pen_filter_t f;
    pen_filter_start(&f, 2);
    int came = 0, left = 0, far = 0;
    for (int i = 0; i < 400; i++)
    {
        pen_found_t r = pen_filter(&f, i % 7 != 3 && i % 7 != 4, i % 11 == 5 ? 3000 : 1500, 1500, 5);
        came += r.came; left += r.left;
        for (int k = 0; k < r.n; k++) far += r.x[k] > 1600;
    }
    CHECK(came == 1 && !left && !far, "resting hand: came %d left %d far %d", came, left, far);
    printf("stylus: %d lines, largest distance from the hand %.1f px, first contact after at most %.1f ms\n", trials, worst, late);
    if (failed) printf("%d failures\n", failed);
    return failed != 0;
}
