// The making of a drawing: the pens go over the sheet again, at a pace of
// their own or together with the song. Also as an animation for other
// devices.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "icons.h"
#include "cards.h"
#include "paint.h"
#include "replay.h"
#include "../storage.h"
#include "../../../studio.twl/trail.h"

enum { B_FIRST = 1, B_PLAY, B_SONG, B_PACE = 10, B_BAND = 20 };
enum { SLOW, NORMAL, FAST, WITH_SONG, PACES };
enum { RING = 64 * 1024, BX = 10, BY = 31, BW = 236, BH = 42, PRINT_W = 192, PRINT_H = 144, PRINT_Y = 24, BORDER = 6 };

replay_from_t replay_from;

static struct {
    drawing_t own;              // from a file; else the paint page's
    replay_from_t from;
    const uint16_t *layer[2];   // the finished picture
    int paper;
    note_t note;
    canvas_t cv;
    void *room, *ring;
    replay_t r;
    uint64_t want;              // cost to reach, 48.16
    uint32_t last, goal;
    bool playing, drag, fresh, saving, shown;
    int x, y, w, h;             // on the upper screen
    int ix, iy, iw, ih;         // the pen there
    uint16_t band[BW];
    uint8_t thick[BW];
} *d;
static int pace = NORMAL;       // kept while the power is on

static void page_close(void)
{
    if (!d) return;
    drawing_free(&d->own);
    free(d->room);
    free(d->ring);
    free(d);
    d = NULL;
    floor_free();
}

static bool at_end(void) { return d->r.at >= d->r.size; }

static void again(void)
{
    replay_rewind(&d->r);
    d->goal = 0;
    canvas_show(&d->cv, 3);
    canvas_wipe(&d->cv, d->from.trail[4] & 15);
    d->fresh = true;
}

// What the trail does not know: a paper chosen last, or strokes for which it
// had no room.
static void finished(void)
{
    const size_t n = (size_t)d->cv.w * d->cv.h * 2;
    for (int l = 0; l < 2; l++) memcpy(d->cv.layer[l], d->layer[l], n);
    canvas_show(&d->cv, 3);
    canvas_paper(&d->cv, d->paper);
    canvas_flatten(&d->cv, 0, 0, d->cv.w, d->cv.h);
    d->fresh = true;
}

// True if something moved. ms: about how long this may take.
static bool run(uint32_t want, int limit)
{
    if (want > d->r.total) want = d->r.total;
    // One event may lead past the goal; only a new, earlier one goes back.
    const bool earlier = want < d->goal && want < d->r.cost;
    if (earlier) again();
    d->goal = want;
    if (want <= d->r.cost) return earlier;
    const uint32_t start = cpuGetTiming();
    while (d->r.cost < want)
    {
        const uint32_t left = want - d->r.cost;
        if (!replay_run(&d->r, &d->cv, left < 32 ? left : 32, pump)) { finished(); break; }
        if (cpuGetTiming() - start > (uint32_t)limit * (BUS_CLOCK / 1000)) break;
    }
    return true;
}

static bool page_open(const char *arg)
{
    page_close();
    if (!(d = calloc(1, sizeof(*d)))) return false;
    if (arg)
    {
        if (!drawing_read(arg, &d->own, true) || !d->own.trail || d->own.layers != 2)
        {
            toast(TX("그린 과정이 남아 있지 않아요", "The making was not kept"));
            page_close();
            return false;
        }
        const size_t n = (size_t)d->own.w * d->own.h;
        d->from.trail = d->own.trail;
        d->from.bytes = d->own.trail_bytes;
        d->layer[0] = d->own.px;
        d->layer[1] = d->own.px + n;
        d->cv.w = d->own.w; d->cv.h = d->own.h;
        d->paper = d->own.paper % PAPER_COUNT;
        const char *below = drawer_file(arg);
        if (below) notes_info(below, &d->note);
    }
    else
    {
        d->from = replay_from;
        replay_from.cv = NULL;
        if (!d->from.cv) { page_close(); return false; }
        d->layer[0] = d->from.cv->layer[0];
        d->layer[1] = d->from.cv->layer[1];
        d->cv.w = d->from.cv->w; d->cv.h = d->from.cv->h;
        d->paper = d->from.cv->paper;
        d->note = *d->from.note;
    }
    const int w = d->cv.w, h = d->cv.h;
    d->room = big_alloc(canvas_bytes(w, h, 2));
    d->ring = big_alloc(RING);
    if (!d->room || !d->ring || !canvas_init(&d->cv, d->room, w, h, 2, d->ring, RING)) { page_close(); return false; }
    if (!replay_open(&d->r, d->from.trail, d->from.bytes) || !d->r.total)
    {
        toast(TX("그린 과정이 남아 있지 않아요", "The making was not kept"));
        page_close();
        return false;
    }
    // As a print with a wide lower border.
    d->w = PRINT_W; d->h = h * PRINT_W / w;
    if (d->h > PRINT_H) { d->h = PRINT_H; d->w = w * PRINT_H / h; }
    for (int k = 6; k > 0; k--) if (w * k <= PRINT_W && h * k <= PRINT_H) { d->w = w * k; d->h = h * k; break; }
    d->x = 128 - d->w / 2;
    d->y = PRINT_Y + (PRINT_H - d->h) / 2;
    // The band: which colour was in use when, and how thick. Strokes are
    // beads on a string while there is room for the gaps.
    static const uint8_t high[] = {10, 13, 16, 18, 20, 22, 24, 25, 27, 28, 29, 30, 31, 32, 33, 34, 36};
    const bool beads = d->r.steps <= BW / 5;
    for (int i = 0, was = 1; i < BW; i++)
    {
        const uint32_t to = ((uint64_t)d->r.total * i + BW / 2) / BW;
        replay_run(&d->r, NULL, to > d->r.cost ? to - d->r.cost : 0, NULL);
        const pen_t *p = &d->r.pen;
        d->band[i] = p->ink == INK_ERASER || !d->r.step ? 0 : p->ink == INK_RAINBOW ? canvas_hue(i * 5 % 192) : p->color | 0x8000;
        d->thick[i] = p->ink == INK_COUNT ? BH - 4 : high[p->size > 32 ? 16 : p->size / 2];
        if (d->r.step > was && beads) d->band[i] = 0;
        was = d->r.step;
    }
    again();
    d->playing = true;
    d->last = ms();
    set_focus(B_PLAY);
    return true;
}

// ---------------------------------------------------------------------------
// Pace

// Short pictures as fast as they were drawn, long ones in well under a minute.
static uint32_t whole_ms(int which)
{
    uint32_t t = (uint64_t)d->r.total * 1000 / 60;
    if (t > 10000) t = 10000 + (t - 10000) / 6;
    t = t < 3000 ? 3000 : t > 45000 ? 45000 : t;
    return which == SLOW ? t * 5 / 2 : which == FAST ? t * 2 / 5 : t;
}

static bool its_song(void)
{
    const char *s = strchr(now()->np.path, ':');
    return now()->np.valid && *d->note.song && s && s[1] == '/' && !strcmp(s + 2, d->note.song);
}

static bool tick(void)
{
    const uint32_t t = ms(), dt = t - d->last > 100 ? 100 : t - d->last;
    d->last = t;
    if (d->saving) return false;
    if (d->drag) return run(d->want >> 16, 30);
    if (!d->playing) return run(d->want >> 16, 30);
    if (pace == WITH_SONG)
    {
        const now_playing_t *np = &now()->np;
        if (!np->valid || !np->len_ms) return false;
        // Finished a little before the last note.
        const uint32_t len = np->len_ms > 20000 ? np->len_ms - 4000 : np->len_ms, pos = np->pos_ms > len ? len : np->pos_ms;
        d->want = ((uint64_t)d->r.total * pos / len) << 16;
        return run(d->want >> 16, 12);
    }
    d->want += ((uint64_t)d->r.total << 16) * dt / whole_ms(pace);
    const uint64_t all = (uint64_t)d->r.total << 16;
    if (d->want > all) d->want = all;
    const bool moved = run(d->want >> 16, 12);
    // Slow strokes hold the clock instead of piling up.
    if ((d->want >> 16) > d->r.cost + d->r.total / 20) d->want = (uint64_t)d->r.cost << 16;
    if (at_end()) { d->playing = false; return true; }
    return moved;
}

// ---------------------------------------------------------------------------
// Drawing

static void print_part(int x0, int y0, int x1, int y1)      // of the canvas
{
    canvas_small(TOP, &d->cv, d->x, d->y, d->w, d->h, x0, y0, x1, y1);
}

static void print_draw(bool all)
{
    if (all)
    {
        const int x = d->x - BORDER, y = d->y - BORDER, w = d->w + 2 * BORDER, h = d->h + BORDER + 20;
        rect(TOP, x - 1, y - 1, w + 2, h + 2, blend(T->line, T->text, 90));
        rect(TOP, x, y, w, h, RGB(255, 255, 255));
        char date[48] = "";
        if (d->note.date) date_text(d->note.date, true, date, sizeof(date));
        label(TOP, x + 2, d->y + d->h + 4, w - 4, date, RGB(96, 92, 90), CENTER);
        d->fresh = true;
        d->iw = 0;
    }
    int x, y, w, h;
    const bool some = canvas_take_dirty(&d->cv, &x, &y, &w, &h);
    if (d->fresh) print_part(0, 0, d->cv.w, d->cv.h);
    else
    {
        if (d->iw)
        {
            const int cw = d->cv.w, ch = d->cv.h, ax = d->ix - d->x, ay = d->iy - d->y;
            print_part(ax * cw / d->w - 2, ay * ch / d->h - 2, (ax + d->iw) * cw / d->w + 2, (ay + d->ih) * ch / d->h + 2);
        }
        if (some) print_part(x, y, x + w, y + h);
    }
    d->fresh = false;
    d->iw = 0;
    if (at_end() || !d->r.step) return;
    // The pen, its point where it draws.
    const int icon = d->r.pen.ink == INK_COUNT ? IC_T_FILL : paint_ink_icon(d->r.pen.ink);
    icon_size(icon, &d->iw, &d->ih);
    d->ix = d->x + (d->r.x >> 4) * d->w / d->cv.w;
    d->iy = d->y + (d->r.y >> 4) * d->h / d->cv.h - d->ih + 1;
    gfx_clip(d->x, d->y, d->w, d->h);
    icon_draw(TOP, icon, d->ix, d->iy, RGB(24, 24, 32));
    gfx_noclip();
}

static void band_draw(bool all)
{
    const int at = at_end() ? BW : (int)((uint64_t)d->r.cost * BW / d->r.total);
    const bool on = focus() == B_BAND;
    if (!part(1, hi(hi(3, at), on || d->drag)) && !all) return;
    if (all) rrect(BOT, BX - 2, BY - 2, BW + 4, BH + 4, blend(T->line, T->text, 60));
    rect(BOT, BX, BY, BW, BH, T->panel);
    const int m = BY + BH / 2;
    rect(BOT, BX, m, BW, 1, blend(T->panel, T->text, 40));
    for (int x = 0; x < BW; x++)
    {
        const uint16_t c = d->band[x];
        if (!c) continue;
        const int h = d->thick[x] / 2;
        // White paint must stand out from a white panel.
        const uint16_t body = x < at ? c : blend(T->panel, c, 84), edge = blend(body, T->text, x < at ? 90 : 40);
        rect(BOT, BX + x, m - h, 1, 2 * h + 1, body);
        rect(BOT, BX + x, m - h, 1, 1, edge);
        rect(BOT, BX + x, m + h, 1, 1, edge);
    }
    const int x = BX + (at < BW ? at : BW - 1);
    rect(BOT, x, BY, 1, BH, T->text);
    rect(BOT, x - (x > BX), BY, 2 + (x > BX), 3, on || d->drag ? T->accent : T->text);
    rect(BOT, x - (x > BX), BY + BH - 3, 2 + (x > BX), 3, on || d->drag ? T->accent : T->text);
}

static void times(bool all)
{
    char a[24], b[24], mid[64];
    const now_playing_t *np = &now()->np;
    const bool song = pace == WITH_SONG && np->valid;
    const uint32_t len = song ? np->len_ms : whole_ms(pace == WITH_SONG ? NORMAL : pace);
    fmt_time(a, sizeof(a), song ? np->pos_ms : (uint64_t)len * d->r.cost / d->r.total);
    fmt_time(b, sizeof(b), len);
    const char *words = saying();
    if (d->saving) snprintf(mid, sizeof(mid), "%s", TX("GIF로 만드는 중", "Making the GIF"));
    else if (words) clip_text(mid, sizeof(mid), words);
    else if (!d->r.step || at_end()) snprintf(mid, sizeof(mid), TX("모두 %d획", "%d strokes"), d->r.steps);
    else snprintf(mid, sizeof(mid), TX("%d획 / %d획", "Stroke %d / %d"), d->r.step, d->r.steps);
    if (!part(2, hs(hs(hs(5, a), b), mid)) && !all) return;
    fill(BOT, 6, BY + BH + 4, 244, 14, T->bg);
    label(BOT, BX - 1, BY + BH + 5, 40, a, T->sub, LEFT);
    label(BOT, BX + BW - 39, BY + BH + 5, 40, b, T->sub, RIGHT);
    label(BOT, 50, BY + BH + 5, 156, mid, T->text, CENTER);
}

static void draw(bool all)
{
    static const char *const ko[PACES] = {"천천히", "보통", "빠르게", "노래에 맞춰"};
    static const char *const en[PACES] = {"Slow", "Normal", "Fast", "With the song"};
    action(d->saving ? "" : TX("GIF 저장", "Save GIF"));
    if (all) floor_draw();
    print_draw(all);
    band_draw(all);
    zone(B_BAND, BX, BY, BW, BH);
    times(all);
    btn(B_FIRST, 8, 96, 118, 32, false, TX("처음부터", "From the start"));
    btn(B_PLAY, 130, 96, 118, 32, d->playing, d->playing ? TX("멈춤", "Pause") : at_end() ? TX("다시 보기", "Again") : TX("보기", "Play"));
    static const uint8_t left[PACES + 1] = {8, 60, 112, 164, 252};
    for (int i = 0; i < PACES; i++) btn(B_PACE + i, left[i], 135, left[i + 1] - left[i] - 4, 20, pace == i, language_en ? en[i] : ko[i]);
    // The song of that day.
    char song[176];
    if (*d->note.song) snprintf(song, sizeof(song), "%s%s%s", d->note.title, *d->note.artist ? " · " : "", d->note.artist);
    else snprintf(song, sizeof(song), "%s", TX("노래 없이 그린 그림", "Drawn without a song"));
    const int x = *d->note.song ? 104 : 10;
    if (*d->note.song) btn(B_SONG, 8, 165, 90, 20, its_song(), TX("그때 듣던 노래", "Its song"));
    if (part(3, hs(7, song)) || all) label(BOT, x, 169, 246 - x, song, T->sub, LEFT);
}

// ---------------------------------------------------------------------------
// GIF

typedef struct {
    gif_t gif;
    uint32_t table[GIF_SLOTS];
    uint8_t map[32768], known[4096], rgb[768], index[CV_MAX_W * CV_MAX_H];
    int colors;
} film_t;

static bool known(const film_t *f, uint16_t c) { return f->known[(c & 0x7fff) >> 3] >> (c & 7) & 1; }
static void learn(film_t *f, uint16_t c, int i) { f->map[c & 0x7fff] = i; f->known[(c & 0x7fff) >> 3] |= 1 << (c & 7); }

static void color_add(film_t *f, uint16_t c)
{
    if (known(f, c) || f->colors == 256) return;
    uint8_t *p = f->rgb + f->colors * 3;
    for (int i = 0; i < 3; i++) { const int v = c >> (5 * i) & 31; p[i] = v << 3 | v >> 2; }
    learn(f, c, f->colors++);
}

static int color_of(film_t *f, uint16_t c)
{
    if (!(c & 0x8000)) c = 0xffff;
    if (known(f, c)) return f->map[c & 0x7fff];
    // The nearest there is.
    int best = 0, far = INT32_MAX;
    const int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    for (int i = 0; i < f->colors; i++)
    {
        const uint8_t *p = f->rgb + i * 3;
        const int x = (p[0] >> 3) - r, y = (p[1] >> 3) - g, z = (p[2] >> 3) - b, q = 3 * x * x + 6 * y * y + 2 * z * z;
        if (q < far) { far = q; best = i; }
    }
    learn(f, c, best);
    return best;
}

// The colours of the finished picture, most used first, then the pens'.
static bool colors_pick(film_t *f)
{
    uint16_t *count = calloc(32768, 2);
    if (!count) return false;
    const canvas_t *c = &d->cv;
    for (int i = 0; i < c->w * c->h; i++)
    {
        uint16_t *n = &count[(c->flat[i] & 0x8000 ? c->flat[i] : 0xffff) & 0x7fff];
        if (*n < 65535) ++*n;
    }
    for (int least = 4096; least && f->colors < 224; least /= 2)
        for (int i = 0; i < 32768 && f->colors < 224; i++) if (count[i] >= least) color_add(f, i | 0x8000);
    free(count);
    for (int i = 0; i < BW; i++) if (d->band[i]) color_add(f, d->band[i]);
    for (int i = 0; i < 16; i++) color_add(f, palette16[i]);
    return true;
}

static bool to_card(void *ctx, const void *data, size_t n) { return store_append(ctx, data, n); }

static bool frame(film_t *f, int hundredths)
{
    int x = 0, y = 0, w = d->cv.w, h = d->cv.h;
    const bool some = canvas_take_dirty(&d->cv, &x, &y, &w, &h);
    if (!d->fresh && !some) { x = y = 0; w = h = 1; }           // only time passes
    if (d->fresh) { x = y = 0; w = d->cv.w; h = d->cv.h; }
    d->fresh = false;
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) f->index[j * d->cv.w + i] = color_of(f, d->cv.flat[j * d->cv.w + i]);
    pump();
    return gif_frame_wide(&f->gif, f->index, d->cv.w, x, y, w, h, hundredths, f->table);
}

static bool film(store_stream_t *s, const void *context)
{
    film_t *f = *(film_t *const *)context;
    f->colors = 0;
    memset(f->known, 0, sizeof(f->known));
    if (!colors_pick(f) || !gif_begin_wide(&f->gif, d->cv.w, d->cv.h, NULL, f->rgb, to_card, s)) return false;
    // Ten pictures a second, at most twelve seconds, and a rest at the end.
    uint32_t frames = whole_ms(NORMAL) / 100;
    if (frames > 120) frames = 120;
    again();
    bool ok = frame(f, 50);
    for (uint32_t i = 1; i <= frames && ok; i++)
    {
        const uint32_t to = (uint64_t)d->r.total * i / frames;
        if (to > d->r.cost && !replay_run(&d->r, &d->cv, to - d->r.cost, pump)) finished();
        ok = frame(f, i == frames ? 300 : 10);
    }
    return ok && gif_end(&f->gif);
}

static char gif_path[NOTE_PATH + 24];

static void look(int i)
{
    if (i == 0 && app_show(gif_path + strlen(card()), 0)) leave_drawer();
}

static void gif_save(void)
{
    // The name of the picture, or the time.
    char name[40];
    int y, mo, day, h, mi, s;
    clock_now(&y, &mo, &day, &h, &mi, &s);
    snprintf(name, sizeof(name), "%04d%02d%02d-%02d%02d%02d", y, mo, day, h, mi, s);
    full_path("", gif_path, sizeof(gif_path));
    gif_path[strlen(gif_path) - 1] = 0;
    mkdir(gif_path, 0777);
    full_path("GIF", gif_path, sizeof(gif_path));
    mkdir(gif_path, 0777);
    full_path("GIF/", gif_path, sizeof(gif_path));
    strncat(gif_path, name, sizeof(gif_path) - strlen(gif_path) - 1);
    strncat(gif_path, ".gif", sizeof(gif_path) - strlen(gif_path) - 1);
    finished();         // its colours
    film_t *f = big_alloc(sizeof(*f));
    const bool ok = f && store_replace_generated(gif_path, film, &f);
    free(f);
    d->playing = false;
    finished();
    d->r.at = d->r.size;
    d->r.cost = d->goal = d->r.total;
    d->want = (uint64_t)d->r.total << 16;
    if (!ok) { save_failed_notice(); return; }
    static const char *items[2];
    items[0] = TX("지금 보기", "Look at it");
    items[1] = TX("여기 있기", "Stay here");
    ask(TX("Drawer/GIF에 저장했어요", "Saved in Drawer/GIF"), items, 2, look);
}

// ---------------------------------------------------------------------------

static void event(int id)
{
    if (id == B_FIRST) { d->want = 0; d->playing = true; again(); }
    else if (id == B_PLAY)
    {
        if (!d->playing && at_end()) { d->want = 0; again(); }
        d->playing = !d->playing;
        if (d->playing) d->want = (uint64_t)d->r.cost << 16;
    }
    else if (id >= B_PACE && id < B_PACE + PACES)
    {
        if (id == B_PACE + WITH_SONG && !now()->np.valid && (!*d->note.song || !play_song(&d->note)))
        {
            if (!saying()) toast(TX("노래를 틀면 맞춰 그려요", "Play a song first"));
            return;
        }
        pace = id - B_PACE;
        d->want = (uint64_t)d->r.cost << 16;
        if (!at_end() || pace == WITH_SONG) d->playing = true;
    }
    else if (id == B_SONG) { if (!its_song()) play_song(&d->note); }
    else if (id == EV_ACTION && !d->saving) d->saving = true;
    else if (id == EV_MENU) event(B_PLAY);
}

static bool input(const pad_t *p)
{
    static bool was;
    if (d->saving)
    {
        // The words are on the screen by now.
        if (d->shown) { d->saving = d->shown = false; gif_save(); redraw_all(); }
        else d->shown = true;
        return true;
    }
    if (p->tap && p->x >= BX - 2 && p->x < BX + BW + 2 && p->y >= BY && p->y < BY + BH) { d->drag = true; was = d->playing; }
    if (d->drag)
    {
        if (p->touch)
        {
            const int x = p->x < BX ? 0 : p->x >= BX + BW ? BW - 1 : p->x - BX;
            d->want = ((uint64_t)d->r.total * x / (BW - 1)) << 16;
        }
        else { d->drag = false; d->playing = was && d->want >> 16 < d->r.total; }
        return true;
    }
    if (focus() == B_BAND && p->rep & (KEY_LEFT | KEY_RIGHT))
    {
        const int64_t step = (int64_t)(d->r.total / 24 + 1) << 16, to = d->want + (p->rep & KEY_LEFT ? -step : step);
        d->want = to < 0 ? 0 : to > (int64_t)d->r.total << 16 ? (uint64_t)d->r.total << 16 : (uint64_t)to;
        d->playing = false;
        return true;
    }
    if (p->down & KEY_X && *d->note.song) { event(B_SONG); return true; }
    if (p->down & KEY_Y) { event(EV_ACTION); return true; }
    return false;
}

const page_t page_replay = {.ko = "그린 과정", .en = "Replay", .open = page_open, .close = page_close, .draw = draw,
                            .event = event, .input = input, .tick = tick};
