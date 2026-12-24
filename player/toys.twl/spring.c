// The rainbow spring: poured from side to side, pulled and let go, hung from
// one hand, tipped from hand to hand, or sent down a step chest. How it
// moves: phys_spring.c, thirteen stiff rings. Drawn here: 24 flat coils
// between them, each the near side of its outer face, the far side of its
// inner face and the edge that is seen.
#include "toy.h"
#include "phys_spring.h"
#include "gen/spring.h"

enum { COILS = 2 * LINKS, SEG = 16, W = 64, NONE = -1, PUSH = 8 };
enum { DESK, STAIRS, PALMS, PLACES };
enum { HOLDS_END = 1, HOLDS_VIEW };
#define ROOM 5.3f                       // how far from the middle of the desk it goes by itself

static spring_t s;
static int what_hand;                   // what the stylus holds
static float grab_x, grab_y, reach_x, reach_y;          // from the finger to the ring; where the keys hold it
static float yaw, pitch, yaw_v, pitch_v, eye, at_x, at_y;       // the view; at: the place in its middle
static float tip, wanted_tip;           // two hands: -1 the right one up, 1 the left one
static float phase, sway;
static int pen_x, pen_y, wait, walked, base, pushes, push_way, quiet, clicked, clock_, ends;
static bool key_hand, palm_hand[2], moved_view, has_cover;
static uint32_t song;
static uint16_t palette[16], band[W * 16] __attribute__((aligned(32)));
static uint8_t band_new;
static struct { uint8_t place, cover; int8_t x, zero; uint32_t best; } keep;

static float f(fx v) { return v / 65536.f; }

// ---- Its colours, once round
static int hue(uint16_t c)              // 0..95
{
    const int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, hi = r > g ? r > b ? r : b : g > b ? g : b, lo = r < g ? r < b ? r : b : g < b ? g : b, d = hi - lo;
    if (d < 2) return 0;
    const int h = hi == r ? (g - b) * 16 / d : hi == g ? 32 + (b - r) * 16 / d : 64 + (r - g) * 16 / d;
    return h < 0 ? h + 96 : h;
}

static bool from_cover(void)
{
    static uint16_t px[256] __attribute__((aligned(32)));
    if (!tune_cover(px, 16)) return false;
    uint16_t c[16];
    for (int i = 0; i < 16; i++)
    {
        // A field of 4 x 4 dots; what is colourful counts more than what is grey.
        int r = 0, g = 0, b = 0, n = 0;
        for (int k = 0; k < 16; k++)
        {
            const uint16_t v = px[(i / 4 * 4 + k / 4) * 16 + i % 4 * 4 + k % 4];
            const int x = v & 31, y = v >> 5 & 31, z = v >> 10 & 31, hi = x > y ? x > z ? x : z : y > z ? y : z, lo = x < y ? x < z ? x : z : y < z ? y : z, w = 1 + hi - lo;
            r += x * w; g += y * w; b += z * w; n += w;
        }
        r /= n; g /= n; b /= n;
        // Plastic is brighter than a photograph.
        const int hi = r > g ? r > b ? r : b : g > b ? g : b, up = hi < 27 ? 27 * 64 / (hi < 6 ? 6 : hi) : 64, mean = (r + g + b) / 3;
        int o[3] = {r, g, b};
        for (int k = 0; k < 3; k++) { o[k] = (o[k] + (o[k] - mean) / 3) * up / 64; o[k] = o[k] < 1 ? 1 : o[k] > 31 ? 31 : o[k]; }
        c[i] = (uint16_t)(o[0] | o[1] << 5 | o[2] << 10);
    }
    for (int i = 1; i < 16; i++) for (int k = i; k > 0 && hue(c[k]) < hue(c[k - 1]); k--) { const uint16_t t = c[k]; c[k] = c[k - 1]; c[k - 1] = t; }
    // There and back, so that it closes without a seam.
    for (int i = 0; i < 16; i++) palette[i] = c[i < 8 ? i * 2 : 31 - i * 2];
    return true;
}

static void paint(void)
{
    has_cover = keep.cover && from_cover();
    if (!has_cover) memcpy(palette, spring_rainbow, sizeof(palette));
    static const uint8_t shade[16] = {34, 54, 63, 74, 66, 60, 50, 32,  58, 66, 74, 68, 62, 58, 52, 42};         // across the outer face; across the edge
    for (int x = 0; x < W; x++)
    {
        const uint16_t a = palette[x >> 2], b = palette[((x >> 2) + 1) & 15];
        const int q = x & 3;
        for (int y = 0; y < 16; y++)
        {
            uint16_t o = 0x8000;
            for (int k = 0; k < 15; k += 5)
            {
                const int v = ((a >> k & 31) * (4 - q) + (b >> k & 31) * q) * shade[y] >> 8;
                o |= (v > 31 ? 31 : v) << k;
            }
            band[y * W + x] = o;
        }
    }
    band_new = 3;
}
static void vblank(void) { if (band_new && gx_live(SPRING_BAND_AT, band, sizeof(band))) band_new--; }

// ---- Where it is
static void set_up(void)
{
    what_hand = 0;
    key_hand = palm_hand[0] = palm_hand[1] = false;
    walked = base = pushes = quiet = clicked = 0;
    tip = wanted_tip = 0;
    if (keep.place == PALMS) spring_palms(&s, FX(-2.7), FX(4.2), FX(2.7), FX(1.2));
    else
    {
        s.stairs = keep.place == STAIRS;
        s.left = FX(-SPRING_DEEP / 2); s.deep = FX(SPRING_DEEP); s.high = FX(SPRING_HIGH);
        spring_reset(&s, s.stairs ? 0 : (fx)(keep.x * 4096));
    }
    ends = s.landed;
    at_x = 0;
    at_y = keep.place == STAIRS ? .9f : 2.5f;
    eye = 26;
}

static void enter(void)
{
    if (keep.place >= PLACES) keep.place = DESK;
    keep.cover = keep.cover == 1;
    keep.x = (int8_t)clampf(keep.x, -40, 40);
    if (keep.best > 9999999) keep.best = 0;
    if (!keep.x) keep.x = -37;                          // 2.3 cm to the left: the first pour goes to the right
    memset(&s, 0, sizeof(s));
    yaw = -.30f; pitch = .36f;
    yaw_v = pitch_v = phase = sway = 0;
    clock_ = 0;
    song = tune()->id;
    set_up();
    paint();
}

static void leave(void)
{
    if (keep.place == DESK) { keep.x = (int8_t)clampf(f(s.b[0].x) * 16, -40, 40); if (!keep.x) keep.x = 1; }
    toy_changed();
}

static void go_to(int place)
{
    keep.place = (uint8_t)place;
    keep.x = -37;
    yaw = place == PALMS ? -.12f : -.30f;
    pitch = .36f;
    yaw_v = 0;
    set_up();
    snd(S_GRAB, .7f, 1, 0);
    snd_in(16, place == PALMS ? S_PALM : place == STAIRS ? S_STEP : S_LAND, .4f, 1, 0);
    toy_changed();
    toy_top();
}

// The chest stands in front of what is behind it: it is seen from its front.
static void look(float turn, float lean)
{
    yaw = clampf(yaw + turn, keep.place == STAIRS ? -.85f : -1.05f, keep.place == STAIRS ? .22f : 1.05f);
    pitch = clampf(pitch + lean, keep.place == STAIRS ? .16f : .10f, .95f);
}

static mt scene(void)
{
    const rot_t a = rot_axis(0, pitch * 57.29578f), c = rot_axis(1, yaw * 57.29578f), r = rot_mul(&a, &c);
    return mt_rot(&r, 0, -.2f, 0);
}

// ---- Hands
static bool under(int px, int py, float *x, float *y)
{
    const mt m = scene();
    if (!gx_pick(&m, px, py, .7f, x, y)) return false;
    *x += at_x;
    *y += at_y;
    return true;
}

static void pen(int what, int px, int py)
{
    float x, y;
    if (what == PEN_ON)
    {
        pen_x = px; pen_y = py;
        moved_view = false;
        what_hand = HOLDS_VIEW;
        if (!under(px, py, &x, &y)) return;
        if (keep.place == PALMS)
        {
            // The nearer hand, with whatever lies on it.
            for (int k = 0; k < 2; k++)
            {
                const float dx = x - f(s.hand[k].x), dy = y - f(s.hand[k].y);
                if (fabsf(dx) > 2.6f || dy < -1.6f || dy > 3.2f) continue;
                palm_hand[k] = true;
                grab_x = -dx; grab_y = -dy;
                what_hand = HOLDS_END;
                snd(S_PALM, .35f, 1, k ? .3f : -.3f);
                return;
            }
            return;
        }
        const int i = spring_near(&s, (fx)(x * 65536), (fx)(y * 65536), FX(1.1));
        if (i < 0) return;
        what_hand = HOLDS_END;
        key_hand = false;
        pushes = 0;
        spring_take(&s, 0, i);
        grab_x = f(s.b[i].x) - x;
        grab_y = f(s.b[i].y) - y;
        snd(S_GRAB, .6f, 1, clampf(x * .08f, -.5f, .5f));
    }
    else if (what == PEN_GO)
    {
        if (what_hand == HOLDS_END && under(px, py, &x, &y))
        {
            x += grab_x; y += grab_y;
            const float far = keep.place == DESK ? 7 : 8;
            x = clampf(x, at_x - far, at_x + far);
            if (keep.place != PALMS) { spring_aim(&s, 0, (fx)(x * 65536), (fx)(clampf(y, at_y - 8, at_y + 13) * 65536)); return; }
            const int k = palm_hand[1];
            // The hands do not cross, and the spring is not torn.
            x = k ? clampf(x, f(s.hand[0].x) + 2, f(s.hand[0].x) + 9) : clampf(x, f(s.hand[1].x) - 9, f(s.hand[1].x) - 2);
            spring_aim(&s, k, (fx)(x * 65536), (fx)(clampf(y, -1.5f, 8) * 65536));
        }
        else if (what_hand == HOLDS_VIEW)
        {
            if (!moved_view && abs(px - pen_x) + abs(py - pen_y) < 4) return;
            moved_view = true;
            const float a = (px - pen_x) * .0105f, c = (py - pen_y) * .0085f;
            look(a, c);
            yaw_v += (a / DT - yaw_v) * .2f;
            pitch_v = 0;
            pen_x = px; pen_y = py;
        }
    }
    else
    {
        if (what_hand == HOLDS_END && keep.place != PALMS) { spring_let(&s, 0); s.loose = 0; snd(S_TICK, .4f, .9f, 0); }
        palm_hand[0] = palm_hand[1] = false;
        what_hand = 0;
    }
}

static void pour(int way)
{
    pushes = keep.place == STAIRS ? pushes + PUSH : 1;
    if (pushes > 99) pushes = 99;
    push_way = way;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    if (down & KEY_X) { go_to((keep.place + 1) % PLACES); return; }
    if (keep.place == PALMS)
    {
        wanted_tip = (held & KEY_Y ? 1 : 0) - (held & KEY_A ? 1 : 0);
        if (held & KEY_UP) wanted_tip = 1;
        if (held & KEY_DOWN) wanted_tip = -1;
        if (down & (KEY_A | KEY_Y | KEY_UP | KEY_DOWN)) snd(S_PALM, .4f, 1, down & (KEY_Y | KEY_UP) ? -.3f : .3f);
    }
    else
    {
        if (down & KEY_A) pour(1);
        if (down & KEY_Y)
        {
            if (keep.place == STAIRS) { pushes = 0; s.steps = 0; }      // this step is the last one
            else pour(-1);
        }
        if (down & KEY_UP && what_hand != HOLDS_END)
        {
            // A hand takes the end on top (or the one behind) and lifts it; it bounces until it is let go.
            const int e = spring_rear(&s, 1);
            pushes = 0;
            key_hand = true;
            spring_take(&s, 0, e);
            reach_x = f(s.b[e].x);
            reach_y = f(s.b[e].y);
            snd(S_GRAB, .6f, 1, 0);
        }
        if (key_hand && up & KEY_UP) { key_hand = false; spring_let(&s, 0); s.loose = 0; snd(S_TICK, .4f, .9f, 0); }
    }
    if (held & KEY_LEFT) { if (key_hand) reach_x -= .16f; else yaw_v = clampf(yaw_v - .14f, -2, 2); }
    if (held & KEY_RIGHT) { if (key_hand) reach_x += .16f; else yaw_v = clampf(yaw_v + .14f, -2, 2); }
    if (key_hand)
    {
        reach_x = clampf(reach_x, at_x - 6, at_x + 6);
        reach_y += (at_y + (keep.place == STAIRS ? 8 : 9.5f) - reach_y) * .05f;
        spring_aim(&s, 0, (fx)(reach_x * 65536), (fx)(reach_y * 65536));
    }
}

// ---- 240 times a second
static void heard(const spring_hit_t *h)
{
    const float hard = f(h->hard);
    if (h->link == LINKS)
    {
        if (quiet) return;
        quiet = 26;
        snd(keep.place == STAIRS ? S_STEP : S_LAND, clampf(.16f + hard * .0055f, 0, .95f), 1, clampf((f(s.b[LINKS / 2].x) - at_x) * .07f, -.5f, .5f));
        return;
    }
    // Coils that meet close together in time make one sound, higher and denser the shorter the open part is.
    if (hard < 2.5f || clicked) return;
    clicked = 2;
    const float pan = clampf((f(s.b[h->link].x) - at_x) * .07f, -.5f, .5f), high = .90f + (s.pour < 0 || s.b[0].y > s.b[LINKS].y ? LINKS - h->link : h->link) * .018f;
    if (hard > 11) snd(S_CLACK, clampf(.10f + hard * .0085f, 0, .8f), high, pan);
    else snd(S_TICK, clampf(.05f + hard * .03f, 0, .5f), high, pan);
}

static void step(void)
{
    clock_++;
    if (quiet) quiet--;
    if (clicked) clicked--;
    if (keep.place == PALMS)
    {
        if (!palm_hand[0] && !palm_hand[1] && !(clock_ & 3))
        {
            const float go = wanted_tip - tip;
            tip += clampf(go * .04f, -.022f, .022f);
            if (wanted_tip != 0 || fabsf(go) > .02f)
            {
                spring_aim(&s, 0, FX(-2.7), (fx)((2.7f + 2.6f * tip) * 65536));
                spring_aim(&s, 1, FX(2.7), (fx)((2.7f - 2.6f * tip) * 65536));
            }
        }
    }
    else if (pushes && !s.lift && !s.hand[0].on)
    {
        // On the desk only as far as there is room.
        const float x = f(s.b[spring_rear(&s, push_way) ? 0 : LINKS].x);
        float far = SPRING_DEEP;
        if (keep.place == DESK) far = clampf(ROOM - x * push_way, 0, 4.7f);
        if (far < 3.6f) { pushes = 0; snd(S_TICK, .3f, .8f, push_way * .4f); }
        else if (spring_go(&s, push_way, (fx)(far * 65536), pushes)) { if (!s.pour || pushes == 1) snd(S_GRAB, .5f, 1.05f, -push_way * .2f); pushes = 0; }
        else if (!s.loose) pushes = 0;
    }
    // When it is turned about quickly it lags behind a little.
    static float last;
    const float jerk = clampf((yaw_v - last) * 240 * 1.2f, -900, 900);
    last = yaw_v;
    spring_step(&s, (fx)(fabsf(jerk) > 60 ? jerk : 0) * 65536, FX(-490));
    for (int i = 0; i < s.hits; i++) heard(&s.hit[i]);
    if ((int)s.landed != ends)
    {
        ends = s.landed;
        if (!quiet) { quiet = 26; snd(keep.place == STAIRS ? S_STEP : S_LAND, .5f, 1, 0); }
        if (keep.place == STAIRS)
        {
            // Endless: when it has come down one, everything moves up by one.
            const fx x = s.b[s.b[0].y < s.b[LINKS].y ? 0 : LINKS].x;
            int k = 0;
            while (x - k * s.deep >= s.left + s.deep && k < 4) k++;
            while (x - k * s.deep < s.left && k > -4) k--;
            if (k)
            {
                spring_shift(&s, -k * s.deep, k * s.high);
                at_x -= k * SPRING_DEEP;
                at_y += k * SPRING_HIGH;
                base += k;
                if (k > 0) { walked += k; if ((uint32_t)walked > keep.best) keep.best = walked; }
            }
        }
    }
}

static void frame(void)
{
    const float was = yaw;
    look(what_hand == HOLDS_VIEW ? 0 : yaw_v / 60, 0);
    yaw_v *= what_hand == HOLDS_VIEW ? .8f : yaw == was ? 0 : .93f;
    const tune_t *t = tune();
    // The picture of a new song arrives a little later than the song.
    if (keep.cover && (t->id != song || (!has_cover && !(++wait & 31))))
    {
        const bool had = has_cover;
        paint();
        if (had != has_cover) toy_top();
    }
    song = t->id;
    // Standing still it rocks a little with the song.
    const bool stands = s.still > 100 && keep.place != PALMS;
    sway += ((stands && t->playing ? clampf(t->level * .42f + t->beat * .10f, 0, .5f) : 0) - sway) * (stands ? .04f : .25f);
    phase += .105f + .05f * t->beat;
    if (phase > 6.28319f) phase -= 6.28319f;
    // The eye steps back when it is pulled up, and goes along down the stairs.
    float top = -99, low = 99, x = 0;
    for (int i = 0; i < BARS; i++) { const float y = f(s.b[i].y); if (y > top) top = y; if (y < low) low = y; x += f(s.b[i].x) / BARS; }
    float ex, ey, far;
    if (keep.place == STAIRS && (s.lift || s.pour || pushes)) { ex = x + .7f; ey = low + 2.6f; far = 32; }
    else if (keep.place == STAIRS) { ex = x + .7f; ey = low * .5f + clampf(top, low + 3, 99) * .5f - .9f; far = clampf((top - low + 6.5f) * 2.3f, 28, 44); }
    else if (keep.place == PALMS) { ex = 0; ey = clampf(top * .5f + .3f, 2.6f, 5); far = clampf((top + 4) * 2.5f, 28, 42); }
    else { ex = clampf(x * .25f, -1, 1); ey = clampf(top * .5f - .3f, 2.3f, 7); far = clampf((top + 3) * 2.4f, 26, 42); }
    const float k = what_hand == HOLDS_END ? .03f : .07f;
    at_x += (ex - at_x) * (keep.place == STAIRS ? .09f : .05f);
    at_y += (ey - at_y) * (keep.place == STAIRS ? .09f : k);
    eye += (far - eye) * k;
}

// ---- Drawing
static inline void dot(int u, int v)            // a place in the band, 1/16 of its dots
{
#ifndef MUSIC_UI_TEST
    GFX_TEX_COORD = (uint32_t)u | (uint32_t)v << 16;
#else
    (void)u; (void)v;
#endif
}

__attribute__((noinline)) static void draw_coils(const mt *m)        // (no frame over 1 KB)
{
    enum { THICK = 128, OUT = (int)(COIL_R * 2048), IN = (int)((COIL_R - .36) * 2048) };
    static int16_t cosine[SEG + 1], sine_[SEG + 1];             // 4096 = 1
    if (!cosine[0]) for (int q = 0; q <= SEG; q++) { cosine[q] = (int16_t)cosLerp(q * 32768 / SEG & 32767); sine_[q] = (int16_t)sinLerp(q * 32768 / SEG & 32767); }
    int px[COILS + 1], py[COILS + 1], pc[COILS + 1], ps[COILS + 1];
    const int ox = (int)(at_x * 2048), oy = (int)(at_y * 2048), rock = (int)(sway * sinf(phase) * 2048);
    for (int i = 0; i < BARS; i++)
    {
        const bar_t *b = &s.b[i];
        px[i * 2] = (b->x >> 5) - ox; py[i * 2] = (b->y >> 5) - oy;
        pc[i * 2] = s.c[i] >> 4; ps[i * 2] = s.s[i] >> 4;
    }
    for (int i = 1; i < COILS; i += 2)
    {
        // Half way: on a curve through four rings.
        const int a = i > 1 ? i - 3 : 0, z = i < COILS - 1 ? i + 3 : COILS;
        px[i] = (9 * (px[i - 1] + px[i + 1]) - px[a] - px[z]) >> 4;
        py[i] = (9 * (py[i - 1] + py[i + 1]) - py[a] - py[z]) >> 4;
        const fx mid = (s.b[i >> 1].a + s.b[(i >> 1) + 1].a) / 2;
        ps[i] = sine(mid) >> 4;
        pc[i] = sine(mid + FX(1.5707963)) >> 4;
    }
    if (rock)
    {
        const bool first = s.b[0].y < s.b[LINKS].y;
        for (int i = 0; i <= COILS; i++) { const int k = first ? i : COILS - i; px[i] += rock * k * k / (COILS * COILS); }
    }
    // The eye, seen from the spring.
    const int ex = (int)(m->m[2][0] * eye) >> 1, ey = (int)(m->m[2][1] * eye) >> 1, ez = (int)(m->m[2][2] * eye) >> 1;
    gx_image(m, BOTH, 0x7FFF, 0, SPRING_BAND_TEX, SPRING_BAND_TPAL);
    for (int i = 0; i < COILS; i++)
    {
        const int dx = px[i + 1] - px[i], dy = py[i + 1] - py[i], dc = pc[i + 1] - pc[i], ds = ps[i + 1] - ps[i];
        const int c0 = pc[i], s0 = ps[i], hx = (c0 + dc / 2) * THICK >> 12, hy = (s0 + ds / 2) * THICK >> 12;
        const int vx = ex - px[i], vy = ey - py[i], across = (int)(((int64_t)vy * c0 - (int64_t)vx * s0) >> 12), along = (int)(((int64_t)vx * c0 + (int64_t)vy * s0) >> 12);
        int ax[SEG + 1], ay[SEG + 1], bx[SEG + 1], by[SEG + 1], nx[SEG + 1], ny[SEG + 1];
        for (int q = 0; q <= SEG; q++)
        {
            // Across the axis in its plane: (-s, c); the other direction is z.
            const int c = c0 + (dc * q >> 4), n = s0 + (ds * q >> 4), wx = -n * cosine[q] >> 12, wy = c * cosine[q] >> 12, x = px[i] + (dx * q >> 4), y = py[i] + (dy * q >> 4);
            nx[q] = wx >> 3; ny[q] = wy >> 3;
            ax[q] = x + (wx * OUT >> 12); ay[q] = y + (wy * OUT >> 12);
            bx[q] = x + (wx * IN >> 12); by[q] = y + (wy * IN >> 12);
        }
        // The band itself: outside where that is turned to the eye, inside elsewhere.
        int now = -1;
        for (int q = 0; q < SEG; q++)
        {
            const int g = (int)(((int64_t)across * (cosine[q] + cosine[q + 1]) + (int64_t)ez * (sine_[q] + sine_[q + 1])) >> 13), out = g > OUT;
            if (out != now)
            {
                if (now >= 0) gx_done();
                gx_strip(QUAD_STRIP);
                now = out;
                const int z = (out ? OUT : IN) * sine_[q] >> 12, *x = out ? ax : bx, *y = out ? ay : by, sg = out ? 1 : -1;
                nrmi(nx[q] * sg, ny[q] * sg, (sine_[q] >> 3) * sg);
                dot(q * 64, 6); vtxi(x[q] - hx, y[q] - hy, z);
                dot(q * 64, 122); vtxi(x[q] + hx, y[q] + hy, z);
            }
            const int e = q + 1, z = (out ? OUT : IN) * sine_[e] >> 12, *x = out ? ax : bx, *y = out ? ay : by, sg = out ? 1 : -1;
            nrmi(nx[e] * sg, ny[e] * sg, (sine_[e] >> 3) * sg);
            dot(e * 64, 6); vtxi(x[e] - hx, y[e] - hy, z);
            dot(e * 64, 122); vtxi(x[e] + hx, y[e] + hy, z);
        }
        gx_done();
        // Its edge, when nothing lies on it.
        const int side = along > 0 ? 1 : -1, other = i + side;
        if (other >= 0 && other < COILS && s.met[i >> 1] && s.met[other >> 1]) continue;
        gx_strip(QUAD_STRIP);
        nrmi((c0 + dc / 2) * side >> 3, (s0 + ds / 2) * side >> 3, 0);
        for (int q = 0; q <= SEG; q++)
        {
            dot(q * 64, 134); vtxi(ax[q] + hx * side, ay[q] + hy * side, OUT * sine_[q] >> 12);
            dot(q * 64, 250); vtxi(bx[q] + hx * side, by[q] + hy * side, IN * sine_[q] >> 12);
        }
        gx_done();
    }
}

static void shade_at(const mt *m, int id, float x, float y, float wide, float deep, int alpha)
{
    if (alpha < 2) return;
    const mt a = mt_move(x - at_x, y - at_y, 0), q = mt_mul(m, &a);
    gx_image(&q, GLASSY(alpha > 31 ? 31 : alpha, 50 + id), 0, 0, SPRING_SHADE_TEX, SPRING_SHADE_TPAL);
    gx_strip(QUAD_STRIP);
    nrmi(0, 511, 0);
    for (int i = 0; i < 4; i++)
    {
        texel(i & 1 ? 64 : 0, i & 2 ? 64 : 0);
        vtx(i & 1 ? wide : -wide, 0, i & 2 ? deep : -deep);
    }
    gx_done();
}

static void draw(void)
{
    gx_begin(eye, 0, 0);
    const mt m = scene();
    if (keep.place == STAIRS)
    {
        const int k0 = (int)floorf((at_x - 9.5f + SPRING_DEEP / 2) / SPRING_DEEP);
        for (int k = k0; k < k0 + 6; k++)
        {
            const mt a = mt_move(-SPRING_DEEP / 2 + k * SPRING_DEEP - at_x, -k * SPRING_HIGH - at_y, 0), q = mt_mul(&m, &a);
            gx_part(&q, &spring_part[SPRING_STEP0 + ((k + base) & 3)]);
        }
    }
    if (keep.place == PALMS)
    {
        for (int k = 0; k < 2; k++)
        {
            const mt a = mt_move(f(s.hand[k].x) - at_x, f(s.hand[k].y) - .62f - at_y, 0), turn = mt_turn(1, k ? 0 : 180);
            mt q = mt_mul(&m, &a);
            q = mt_mul(&q, &turn);
            gx_part(&q, &spring_part[SPRING_MITTEN]);
        }
        shade_at(&m, 0, 0, -5.2f, 5.6f, 2.6f, 15);
    }
    else
    {
        // Softer and smaller the higher it is.
        const float x0 = f(s.b[0].x), x1 = f(s.b[LINKS].x);
        for (int k = 0; k < 2; k++)
        {
            const bar_t *b = &s.b[k ? LINKS : 0];
            const float g = f(spring_ground(&s, b->x)), y = f(b->y) - g, r = 2.75f + y * .08f;
            if (fabsf(x1 - x0) < 1.5f && s.b[k ? 0 : LINKS].y < b->y) continue;     // it stands on the other one
            shade_at(&m, k, f(b->x) + .25f, g + .02f, r, r, (int)(30 - y * 3));
        }
        if (keep.place == DESK && fabsf(x1 - x0) > 2.4f) shade_at(&m, 2, (x0 + x1) / 2 + .3f, .015f, fabsf(x1 - x0) * .7f, 2.2f, 11);
    }
    draw_coils(&m);
}

// ---- The upper sheet
static void top(bool all)
{
    char t[64];
    // Its 24 coils one beside the other, as far apart as they are.
    fx way = 0;
    int x[COILS], n = 0, close = 0;
    uint32_t key = 5;
    for (int i = 0; i < LINKS; i++)
    {
        const float dx = f(s.b[i + 1].x - s.b[i].x), dy = f(s.b[i + 1].y - s.b[i].y);
        const fx d = (fx)(sqrtf(dx * dx + dy * dy) * 65536);
        if (s.shut[i] && d < FX(CLOSED * 1.35)) close += 2;
        for (int k = 0; k < 2; k++) { x[n] = (way + d * k / 2) * 14 >> 16; if (x[n] > 214) x[n] = 214; key = key * 31 + x[n]; n++; }
        way += d;
    }
    if (area(0, 16, 119, 224, 20, key, all))
    {
        line2(16, 137, 239, 137, blend(T->panel, T->text, 90));
        for (int i = 0; i < COILS; i++) line2(19 + x[i], 121, 19 + x[i], 135, i == 0 || i == COILS - 1 ? T->accent : blend(T->panel, T->accent, 190));
    }
    const char *is = s.palms ? s.pour > 0 ? TX("왼손에서 오른손으로", "from the left hand to the right") : s.pour < 0 ? TX("오른손에서 왼손으로", "from the right hand to the left") : TX("두 손 사이에 있어요", "between two hands") :
        s.hand[0].on ? s.down[0] || s.down[LINKS] ? TX("한쪽 끝을 잡고 있어요", "held by one end") : TX("매달려 있어요", "it hangs") :
        s.lift || s.pour ? keep.place == STAIRS ? TX("계단을 내려가요", "walking down") : s.way > 0 ? TX("오른쪽으로 넘어가요", "over to the right") : TX("왼쪽으로 넘어가요", "over to the left") :
        spring_stacked(&s) ? TX("가지런히 서 있어요", "it stands closed") : s.still > 100 ? TX("활 모양으로 서 있어요", "it stands as a bow") : TX("출렁이고 있어요", "it is still moving");
    row(1, 16, 142, 224, is, T->text, LEFT);
    const int cm = (int)(f(spring_length(&s)) * 10);
    snprintf(t, sizeof(t), TX("길이 %d.%d cm", "%d.%d cm long"), cm / 10, cm % 10);
    row(2, 16, 157, 108, t, T->sub, LEFT);
    snprintf(t, sizeof(t), TX("맞닿은 고리 %d / 24", "%d of 24 coils touch"), close);
    row(3, 128, 157, 112, t, T->sub, LEFT);
    if (keep.place == STAIRS) snprintf(t, sizeof(t), TX("계단 %d칸 · 가장 멀리 %u칸", "%d steps, the most was %u"), walked, (unsigned)keep.best);
    else snprintf(t, sizeof(t), "%s", keep.cover ? has_cover ? TX("색은 노래 표지에서", "colours from the cover") : TX("표지가 없는 노래라서 무지개 색", "rainbow: this song has no cover") : TX("무지개 색", "rainbow colours"));
    row(4, 16, 171, 224, t, T->sub, LEFT);
}

static char line[2][44];
static int menu(const char *items[3])
{
    static const char *const ko[PLACES] = {"책상", "계단", "두 손"}, *const en[PLACES] = {"desk", "stairs", "two hands"};
    snprintf(line[0], sizeof(line[0]), TX("자리: %s", "Place: %s"), language_en ? en[keep.place] : ko[keep.place]);
    snprintf(line[1], sizeof(line[1]), "%s", keep.cover ? TX("색: 노래 표지", "Colours: the song's cover") : TX("색: 무지개", "Colours: rainbow"));
    for (int i = 0; i < 2; i++) items[i] = line[i];
    return 2;
}
static void chosen(int i)
{
    if (i == 0) { go_to((keep.place + 1) % PLACES); return; }
    keep.cover ^= 1;
    paint();
    toy_changed();
    toy_top();
}
static void taste(void) { for (int i = 0; i < 14; i++) snd_in(i * 5 - i * i / 8, S_CLACK, .5f, .9f + i * .02f, 0); snd_in(60, S_LAND, .6f, 1, 0); }
static void forget(void)
{
    memset(&keep, 0, sizeof(keep));
    toy_changed();
    enter();
}

const toy_t toy_spring = {
    .id = "spring", .make = SPRING_MAKE, .ko = "무지개 스프링", .en = "Rainbow spring",
    .tip_ko = {"끝|잡아서 건너편에 놓기", "Y·A|왼쪽 · 오른쪽으로 붓기", "X·위|자리 바꾸기 · 들기"},
    .tip_en = {"An end|take it over to the side", "Y A|pour it left, right", "X, up|another place, lift it"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .save = &keep, .save_size = sizeof(keep)};
