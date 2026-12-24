// The sticker photo page. This file holds the sheet and the table where it is
// decorated: stamps, words, pens, falling stars, frames and films.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "photo_page.h"
#include "camera.h"
#include "snap.h"
#include "stamp.h"
#include "icons.h"

enum { VX = 6, VY = 25, VW = 160, VH = 120, PX = 170, PW = 84, CELL = 28, RING = 160 * 1024 };
enum { T_STAMP, T_TEXT, T_PEN, T_STARS, T_FRAME, T_FILM, TOOLS };
enum { B_TOOL = 1, B_MAP = 10, B_UNDO, B_REDO, B_SIZE, B_MENU, B_PREV, B_NEXT, B_FOUR, B_ONE, B_WRITE, B_DATE, B_SONG,
       B_FILM = 30, B_CUT = 40, B_WINDOW = 50, B_CELL = 100 };
enum { KEEP_ORIGINAL = 0x80, SINGLE = 0x40, FRAME_BITS = 0x0f };    // sp.frame

booth_t *b;

// What is being decorated with
static struct {
    int tool, pen, stars, size[TOOLS], view, cut;   // cut -1 = all
    stamp_box_t box;
    bool more, stamps;
    uint16_t *hand;                                 // what a tap puts down
    int hand_w, hand_h;
    uint32_t hand_key;
    char words[64];
    bool holding, writing, carry, pressed;          // carry: with the keys
    int x, y, seen_x, seen_y;                       // the thing in hand, on the sheet
    uint32_t upper_at, drafted, touched_at, saved_at;
    int ux0, uy0, ux1, uy1;                         // of the upper picture, still to be drawn
} d = {.size = {0, 0, 1, 1}, .cut = -1, .box = {.x = PX, .y = VY, .cols = 3, .rows = 4, .cell = CELL}};

static const booth_mode_t booth_deco;
static const booth_mode_t *const modes[BOOTH_MODES] = {&booth_shoot, &booth_pick, &booth_deco};

// ---------------------------------------------------------------------------
// The sheet

const char *film_name(int film)
{
    static const char *const ko[] = {"보통", "흑백", "세피아", "푸른빛", "바랜 색"}, *const en[] = {"Plain", "B & W", "Sepia", "Blue", "Faded"};
    return language_en ? en[film % PHOTO_FILMS] : ko[film % PHOTO_FILMS];
}

void booth_prefs(void)
{
    const uint8_t v = b->frame | (b->four ? 0 : SINGLE) | (b->keep ? KEEP_ORIGINAL : 0);
    if (sp.frame == v) return;
    sp.frame = v;
    prefs_changed();
}

bool booth_cut(void)
{
    if (b->cuts >= 4) return false;
    if (!b->cut[b->cuts]) b->cut[b->cuts] = big_alloc(PHOTO_BYTES);
    return b->cut[b->cuts] != NULL;
}

void booth_drop(void) { if (b->cuts) b->shot &= (1 << --b->cuts) - 1; }

static bool whole;                                  // no empty places, although it is not being decorated

void booth_compose(void)
{
    b->sheets++;
    if (b->fixed) return;
    uint16_t *px = b->cv.layer[0];
    slot_t at[4];
    const int n = photo_slots(b->frame, b->four, at);
    photo_frame(px, b->frame, b->four);
    pump();
    for (int i = 0; i < n && b->cuts; i++)
    {
        // Fewer pictures than places: while decorating they come again.
        if (i >= b->cuts && b->mode != BOOTH_DECO && !whole) break;
        const int c = i % b->cuts;
        film_make(&b->curve, b->film[c]);
        photo_put(px, &at[i], b->cut[c], &b->curve, b->work);
        pump();
    }
    photo_deco(px, b->frame, b->four);
    canvas_flatten(&b->cv, 0, 0, PHOTO_W, PHOTO_H);
}

// The upper screen shows it at three quarters. Each 4 x 4 pixels become 3 x 3,
// weighted, so that thin lines stay.
void booth_print(int x0, int y0, int x1, int y1)
{
    static const uint8_t part[3][2] = {{0, 3}, {1, 2}, {3, 1}};     // first pixel of two, its weight of four
    x0 &= ~3; y0 &= ~3;
    x1 = (x1 + 3) & ~3; y1 = (y1 + 3) & ~3;
    if (x1 > PHOTO_W) x1 = PHOTO_W;
    if (y1 > PHOTO_H) y1 = PHOTO_H;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 <= x0 || y1 <= y0) return;
    const uint16_t *in = b->cv.flat;
    for (int y = y0 / 4 * 3; y < y1 / 4 * 3; y++)
    {
        const int py = part[y % 3][0], wy = part[y % 3][1];
        const uint16_t *p = in + (y / 3 * 4 + (py == 3 ? 2 : py)) * PHOTO_W + x0, *q = p + PHOTO_W;
        const int ky = py == 3 ? 1 : wy;
        uint16_t *o = b->small + y * SMALL_W + x0 / 4 * 3;
        for (int x = x0; x < x1; x += 4, p += 4, q += 4)
        {
            uint32_t rb[4], g[4];
            for (int i = 0; i < 4; i++)
            {
                rb[i] = (p[i] & 0x7c1f) * ky + (q[i] & 0x7c1f) * (4 - ky);
                g[i] = (p[i] & 0x03e0) * ky + (q[i] & 0x03e0) * (4 - ky);
            }
            #define PAIR(a, c, k) (0x8000 | (((rb[a] * k + rb[c] * (4 - k) + 0x2008) >> 4) & 0x7c1f) | (((g[a] * k + g[c] * (4 - k) + 0x100) >> 4) & 0x03e0))
            *o++ = PAIR(0, 1, 3);
            *o++ = PAIR(1, 2, 2);
            *o++ = PAIR(2, 3, 1);
            #undef PAIR
        }
    }
    const int X = x0 / 4 * 3, Y = y0 / 4 * 3;
    pixels_draw(TOP, b->small + Y * SMALL_W + X, SMALL_W, (x1 - x0) / 4 * 3, (y1 - y0) / 4 * 3, 32 + X, 41 + Y);
}

void booth_table(void)
{
    fill(TOP, 0, 38, 256, 154, T->bg);
    rect(TOP, 34, 43, SMALL_W + 1, SMALL_H - 1, blend(T->bg, RGB(0, 0, 0), 60));
    rect(TOP, 31, 40, SMALL_W + 2, SMALL_H + 2, blend(T->line, T->text, 60));
}

// ---------------------------------------------------------------------------
// The page

bool booth_go(int mode)
{
    const int from = b->mode;
    if (from != mode && from >= 0) modes[from]->close();
    b->mode = mode;
    set_focus(-1);
    if (modes[mode]->open()) { booth_compose(); redraw_all(); return true; }
    const char *why = mode == BOOTH_SHOOT && camera_state() == CAMERA_FAILED ? snap_failed() : TX("메모리가 모자라요", "Not enough memory");
    modes[mode]->close();
    // The camera does not open: pictures of the card then.
    if (mode == BOOTH_SHOOT)
    {
        if (!booth_go(BOOTH_PICK)) return false;
        toast(why);
        return true;
    }
    b->mode = from;
    toast(TX("메모리가 모자라요", "Not enough memory"));
    if (from >= 0) modes[from]->open();
    redraw_all();
    return false;
}

static void page_close(void)
{
    if (!b) return;
    if (b->mode >= 0) modes[b->mode]->close();
#ifdef MUSIC_UI_TEST
    extern int ui_test_camera_powered;
    if (ui_test_camera_powered) abort();
#endif
    for (int i = 0; i < 4; i++) free(b->cut[i]);
    free(b->room); free(b->ring); free(b->work); free(b->small);
    free(b);
    b = NULL;
}

typedef struct { note_t note; } draft_head_t;

static bool take_sheet(const drawing_t *p)
{
    if (p->w != PHOTO_W || p->h != PHOTO_H || p->layers != 2) return false;
    memcpy(b->cv.layer[0], p->px, PHOTO_W * PHOTO_H * 2);
    memcpy(b->cv.layer[1], p->px + PHOTO_W * PHOTO_H, PHOTO_W * PHOTO_H * 2);
    for (int i = 0; i < PHOTO_W * PHOTO_H; i++) b->cv.layer[0][i] |= 0x8000;
    canvas_flatten(&b->cv, 0, 0, PHOTO_W, PHOTO_H);
    b->fixed = true;
    return true;
}

static bool page_open(const char *arg)
{
    page_close();
    b = calloc(1, sizeof(*b));
    if (!b) return false;
    b->mode = -1;
    b->room = big_alloc(canvas_bytes(PHOTO_W, PHOTO_H, 2));
    b->ring = big_alloc(RING);
    b->work = malloc(PHOTO_WORK);
    b->small = malloc(SMALL_W * SMALL_H * 2);
    if (!b->room || !b->ring || !b->work || !b->small || !canvas_init(&b->cv, b->room, PHOTO_W, PHOTO_H, 2, b->ring, RING))
    {
        page_close();
        return false;
    }
    canvas_wipe(&b->cv, PAPER_CLEAR);
    b->cv.active = 1;
    b->frame = (sp.frame & FRAME_BITS) % PHOTO_FRAMES;
    b->four = !(sp.frame & SINGLE);
    b->keep = sp.frame & KEEP_ORIGINAL;
    note_begin(&b->note, NOTE_PHOTO);
    if (!arg) return booth_go(camera_known() ? BOOTH_SHOOT : BOOTH_PICK);
    drawing_t p = {0};
    bool ok = false;
    if (!strcmp(arg, "@draft"))
    {
        size_t n;
        uint8_t *f = draft_get(b->file, &n);
        if (f && n > sizeof(draft_head_t) && drawing_unpack(f + sizeof(draft_head_t), n - sizeof(draft_head_t), &p, true))
        {
            b->note = ((const draft_head_t *)f)->note;
            b->note.song[sizeof(b->note.song) - 1] = b->note.title[sizeof(b->note.title) - 1] = b->note.artist[sizeof(b->note.artist) - 1] = 0;
            ok = b->dirty = take_sheet(&p);
        }
        drawing_free(&p);
    }
    else
    {
        const char *below = drawer_file(arg), *dot = strrchr(arg, '.');
        ok = dot && !strcasecmp(dot, ".png") && drawing_read(arg, &p, true) && take_sheet(&p);
        drawing_free(&p);
        if (ok && below && notes_info(below, &b->note)) clip_text(b->file, sizeof(b->file), below);
        // Any other picture is one for a new sheet.
        if (!ok && booth_cut() && photo_load(arg, b->cut[0], false)) { ok = true; b->cuts = 1; b->four = false; }
        if (!ok) toast(TX("열 수 없는 사진이에요", "Cannot open this picture"));
    }
    if (ok && booth_go(BOOTH_DECO)) return true;
    page_close();
    return false;
}

static png_page_t as_page(void)
{
    return (png_page_t){.w = PHOTO_W, .h = PHOTO_H, .px = b->cv.flat, .layer = {b->cv.layer[0], b->cv.layer[1]}, .count = 2,
                        .active = 1, .paper = PAPER_CLEAR};
}

static void let_go(void);
static void draft(void);
static bool sheet_write(void)
{
    static note_t n;
    static char path[NOTE_PATH + 16];
    n = b->note;
    n.kind = NOTE_PHOTO;
    // Later than the originals of its pictures, so it comes before them.
    if (!*b->file) n.date = clock_minutes();
    if (*b->file) strcpy(n.file, b->file);
    else if (!notes_name_new(n.date, "png", n.file)) return save_failed_notice();
    full_path(n.file, path, sizeof(path));
    png_page_t p = as_page();
    if (!drawing_write(path, &p) || !notes_put(&n)) return save_failed_notice();
    strcpy(b->file, n.file);
    b->note = n;
    b->dirty = false;
    b->shot = 0;
    draft_clear();
    return true;
}

static bool save(void)
{
    if (b->mode == BOOTH_DECO)
    {
        if (!b->dirty) return true;
        let_go();
        return sheet_write();
    }
    if (!b->shot) return true;
    // Left in the middle: a sheet of the pictures there are.
    whole = true;
    booth_compose();
    whole = false;
    if (!sheet_write()) { booth_compose(); return false; }
    toast(TX("찍은 데까지 서랍에 넣었어요", "What you shot is in the drawer"));
    return true;
}

static void page_draw(bool all) { modes[b->mode]->draw(all); }
static void page_event(int id) { modes[b->mode]->event(id); }
static bool page_input(const pad_t *p) { return modes[b->mode]->input(p); }
static bool page_tick(void) { return modes[b->mode]->tick(); }

const page_t page_photo = {.ko = "스티커 사진", .en = "Sticker photo", .open = page_open, .leave = save, .close = page_close,
                           .draw = page_draw, .event = page_event, .input = page_input, .tick = page_tick, .draft = draft};

// ---------------------------------------------------------------------------
// Decorating

static void touched(void) { b->dirty = true; d.touched_at = ms(); }

// A stamp or a line of text at the chosen size. False: there is none.
static bool hand_make(void)
{
    const int by = d.size[d.tool] + 1;
    const uint32_t key = d.tool == T_TEXT ? hs(hi(by, d.pen), d.words) : hi(hi(by, 99), d.box.chosen);
    if (d.hand && d.hand_key == key) return true;
    free(d.hand);
    d.hand = NULL;
    uint16_t *text = NULL;
    stamp_t p = {0, 0, NULL};
    if (d.tool == T_TEXT) { if (*d.words) p.px = text = deco_text(d.words, d.pen % PENS, &p.w, &p.h); }
    else if (d.stamps && !stamps_get(d.box.chosen, &p, true)) p.px = NULL;
    if (p.px) d.hand = deco_big(p.px, p.w, p.h, by);
    free(text);
    d.hand_w = p.w * by; d.hand_h = p.h * by;
    d.hand_key = key;
    return d.hand != NULL;
}

static bool deco_open(void)
{
    if (!b->fixed && !b->cuts) return false;
    if (!*b->file) b->dirty = true;
    d.stamps = stamps_open();
    if (d.stamps && d.box.chosen >= stamps_count()) d.box.chosen = stamps_at(0);
    if (b->fixed && d.tool >= T_FRAME) d.tool = T_STAMP;
    d.view = 0;
    d.cut = -1;
    d.holding = d.writing = d.carry = d.pressed = false;
    d.ux1 = d.ux0 = 0;
    d.drafted = d.touched_at = ms();
    d.saved_at = 0;
    pen_start();
    return true;
}

static void deco_close(void)
{
    let_go();
    pen_stop();
    if (d.stamps) stamps_free();
    d.stamps = false;
    free(d.hand);
    d.hand = NULL;
}

static int left(void) { return d.view & 1 ? PHOTO_W - VW : 0; }
static int top(void) { return d.view & 2 ? PHOTO_H - VH : 0; }

// The thing in hand laid down where the pen is. False: nothing in hand.
static bool lay(int x, int y)
{
    if (!hand_make() || (!b->cv.open && !canvas_begin(&b->cv))) return false;
    canvas_revert(&b->cv);
    canvas_paste(&b->cv, d.hand, d.hand_w, d.hand_h, x - d.hand_w / 2, y - d.hand_h / 2, 1);
    d.x = x; d.y = y;
    return true;
}

static void let_go(void)
{
    if (d.writing)
    {
        if (d.tool == T_STARS) deco_sparkle_up(); else deco_pen_up();
        d.writing = false;
    }
    if (d.holding || (d.carry && b->cv.open))
    {
        if (d.carry) canvas_revert(&b->cv);
        canvas_end(&b->cv);
    }
    d.holding = d.carry = false;
}

static void pick_tool(int t)
{
    if (t == d.tool) return;
    let_go();
    d.tool = t;
    if (t == T_TEXT && d.pen == PEN_ERASER) d.pen = 0;
    redraw_all();
}

// The same frame around every choice, as in the stamp box.
static bool cell(int id, int i, bool on, uint32_t key)
{
    const int x = PX + i % 3 * CELL, y = VY + i / 3 * CELL;
    const bool at = focus() == id || pressed(id);
    zone(id, x, y, CELL - 1, CELL - 1);
    if (!part(18 + i, hi(hi(key, d.tool + 40), on | at << 1))) return false;
    const uint16_t line = on || at ? T->accent : blend(T->line, T->text, 50);
    rect(BOT, x, y, CELL - 1, CELL - 1, line);
    rect(BOT, x + 1 + on, y + 1 + on, CELL - 3 - 2 * on, CELL - 3 - 2 * on, T->panel);
    return true;
}

static void draw_right(void)
{
    char t[32];
    switch (d.tool)
    {
    case T_STAMP:
        if (!d.stamps) break;
        d.more = stamp_box_draw(&d.box, B_CELL);
        btn(B_PREV, PX, 148, 26, 18, false, "◀");
        btn(B_NEXT, PX + PW - 27, 148, 26, 18, false, "▶");
        snprintf(t, sizeof(t), "%d/%d", d.box.page + 1, stamp_box_pages(&d.box));
        if (part(9, hs(3, t))) { fill(BOT, PX + 27, 148, PW - 55, 18, T->bg); label(BOT, PX + 27, 151, PW - 55, t, T->sub, CENTER); }
        break;
    case T_TEXT:
        btn(B_WRITE, PX, VY, PW - 1, 18, false, TX("글자 쓰기", "Type"));
        btn(B_DATE, PX, VY + 21, PW - 1, 18, false, TX("오늘 날짜", "The date"));
        btn(B_SONG, PX, VY + 42, PW - 1, 18, false, TX("듣는 노래", "This song"));
        for (int i = 0; i < 6; i++) if (cell(B_CELL + i, i + 9, d.pen == i, i)) deco_pen_cell(i, PX + i % 3 * CELL, VY + (i / 3 + 3) * CELL);
        break;
    case T_PEN:
        for (int i = 0; i <= PENS; i++) if (cell(B_CELL + i, i, d.pen == i, i)) deco_pen_cell(i, PX + i % 3 * CELL, VY + i / 3 * CELL);
        break;
    case T_STARS:
        for (int i = 0; i < SPARKLES; i++) if (cell(B_CELL + i, i, d.stars == i, i)) deco_sparkle_cell(i, PX + i % 3 * CELL, VY + i / 3 * CELL);
        break;
    case T_FRAME:
        for (int i = 0; i < PHOTO_FRAMES; i++)
            if (cell(B_CELL + i, i, b->frame == i, i))
            {
                photo_swatch(b->small, 27, i);
                pixels_draw(BOT, b->small + 27 + 2, 27, 23, 23, PX + i % 3 * CELL + 2, VY + i / 3 * CELL + 2);
            }
        btn(B_FOUR, PX, 148, 41, 18, b->four, TX("네 컷", "Four"));
        btn(B_ONE, PX + 43, 148, 40, 18, !b->four, TX("한 장", "One"));
        break;
    case T_FILM:
    {
        const int now = b->film[d.cut < 0 ? 0 : d.cut];
        for (int i = 0; i < PHOTO_FILMS; i++) btn(B_FILM + i, PX, VY + i * 22, PW - 1, 19, now == i, film_name(i));
        // Which of the pictures.
        const int n = b->four ? b->cuts : 1;
        if (n > 1)
        {
            btn(B_CUT, PX, 148, 31, 18, d.cut < 0, TX("전체", "All"));
            for (int i = 0; i < n; i++) { snprintf(t, sizeof(t), "%d", i + 1); btn(B_CUT + 1 + i, PX + 32 + i * 13, 148, 12, 18, d.cut == i, t); }
        }
        break;
    }
    }
}

// Which part of the sheet the window shows, small.
static void draw_map(void)
{
    zone(B_MAP, VX, 148, 36, 18);
    const bool at = focus() == B_MAP;
    if (!part(4, hi(d.view, at))) return;
    rect(BOT, VX, 148, 36, 18, at ? T->accent : blend(T->line, T->text, 60));
    rect(BOT, VX + 1, 149, 34, 16, T->panel);
    const int x = VX + 2 + left() * 32 / PHOTO_W, y = 150 + top() * 14 / PHOTO_H;
    rect(BOT, x, y, 20, 9, T->accent);
    rect(BOT, x + 1, y + 1, 18, 7, T->accent_light);
}

static void draw_size(void)
{
    if (d.tool >= T_FRAME) return;
    zone(B_SIZE, 103, 148, 36, 18);
    // Three dots; the one in use is dark.
    const bool face = focus() == B_SIZE || pressed(B_SIZE);
    if (!part(5, hi(hi(d.size[d.tool], face), d.tool))) return;
    fill(BOT, 103, 148, 36, 18, T->bg);
    kit_button(BOT, 103, 148, 36, 18, face, NULL);
    static const uint8_t wide[3] = {3, 5, 8}, at[3] = {109, 116, 125};
    const uint16_t ink = face ? T->btn_on_text : T->btn_text;
    for (int i = 0; i < 3; i++)
    {
        const int w = wide[i], y = 157 - w / 2;
        const uint16_t c = i == d.size[d.tool] ? ink : blend(T->button, ink, 90);
        for (int r = 0; r < w; r++)
        {
            const int in = w == 3 ? r != 1 : w == 5 ? r == 0 || r == 4 : r == 0 || r == 7 ? 2 : r == 1 || r == 6;
            rect(BOT, at[i] + in, y + r, w - 2 * in, 1, c);
        }
    }
}

static void window_part(int x0, int y0, int x1, int y1)
{
    const int X = left(), Y = top();
    if (x0 < X) x0 = X;
    if (y0 < Y) y0 = Y;
    if (x1 > X + VW) x1 = X + VW;
    if (y1 > Y + VH) y1 = Y + VH;
    if (x0 < x1 && y0 < y1) pixels_draw(BOT, b->cv.flat + y0 * PHOTO_W + x0, PHOTO_W, x1 - x0, y1 - y0, VX + x0 - X, VY + y0 - Y);
}

static bool by_line(void) { return d.tool == T_PEN || d.tool == T_STARS; }

static void deco_draw(bool all)
{
    char n[48];
    if (b->fixed) n[0] = 0;
    else snprintf(n, sizeof(n), TX("프레임 %d / %d", "Frame %d / %d"), b->frame + 1, PHOTO_FRAMES);
    heading(TX("스티커 사진", "Sticker photo"), n);
    title(TX("꾸미기", "Decorate"));
    action(TX("저장", "Save"));
    if (all)
    {
        booth_table();
        const uint16_t line = blend(T->line, T->text, 60);
        rect(BOT, VX - 1, VY - 1, VW + 2, 1, line); rect(BOT, VX - 1, VY + VH, VW + 2, 1, line);
        rect(BOT, VX - 1, VY, 1, VH, line); rect(BOT, VX + VW, VY, 1, VH, line);
    }
    int x, y, w, h;
    const bool some = canvas_take_dirty(&b->cv, &x, &y, &w, &h);
    if (part(6, hi(d.view, b->sheets)) || all) { x = y = 0; w = PHOTO_W; h = PHOTO_H; window_part(0, 0, PHOTO_W, PHOTO_H); }
    else if (some) window_part(x, y, x + w, y + h);
    else w = 0;
    // The hand of the keys: a small cross for pens.
    if (d.carry && by_line())
    {
        window_part(d.seen_x - 5, d.seen_y - 5, d.seen_x + 6, d.seen_y + 6);
        const int cx = VX + d.x - left(), cy = VY + d.y - top();
        utext_clip(VX, VY, VX + VW, VY + VH);
        for (int i = 0; i < 2; i++)
        {
            const uint16_t c = i ? RGB(255, 255, 255) : RGB(40, 32, 44);
            rect(BOT, cx - 5 + i, cy - 1 + i, 11 - 2 * i, 3 - 2 * i, c);
            rect(BOT, cx - 1 + i, cy - 5 + i, 3 - 2 * i, 11 - 2 * i, c);
        }
        gfx_noclip();
        d.seen_x = d.x; d.seen_y = d.y;
    }
    // Above only now and then during a stroke.
    if (w)
    {
        if (d.ux1 <= d.ux0) { d.ux0 = x; d.uy0 = y; d.ux1 = x + w; d.uy1 = y + h; }
        else
        {
            if (x < d.ux0) d.ux0 = x;
            if (y < d.uy0) d.uy0 = y;
            if (x + w > d.ux1) d.ux1 = x + w;
            if (y + h > d.uy1) d.uy1 = y + h;
        }
    }
    if (d.ux1 > d.ux0 && (all || !(d.writing || d.holding) || ms() - d.upper_at > 120))
    {
        d.upper_at = ms();
        booth_print(d.ux0, d.uy0, d.ux1, d.uy1);
        d.ux1 = d.ux0 = 0;
    }
    zone(B_WINDOW, VX, VY, VW, VH);
    if (part(3, focus() == B_WINDOW || d.carry) || all)
    {
        const uint16_t line = focus() == B_WINDOW || d.carry ? T->accent : T->bg;
        rect(BOT, VX - 2, VY - 2, VW + 4, 1, line); rect(BOT, VX - 2, VY + VH + 1, VW + 4, 1, line);
        rect(BOT, VX - 2, VY - 1, 1, VH + 2, line); rect(BOT, VX + VW + 1, VY - 1, 1, VH + 2, line);
    }
    draw_map();
    btn_icon(B_UNDO, 45, 148, 26, 18, false, NULL, IC_T_UNDO);
    btn_icon(B_REDO, 74, 148, 26, 18, false, NULL, IC_T_REDO);
    draw_size();
    btn_icon(B_MENU, 142, 148, 24, 18, false, NULL, IC_MENU);
    draw_right();
    static const char *const ko[TOOLS] = {"스티커", "글씨", "펜", "반짝이", "프레임", "필름"}, *const en[TOOLS] = {"Stamp", "Text", "Pen", "Glitter", "Frame", "Film"};
    static const uint8_t wide[TOOLS] = {47, 36, 28, 47, 47, 36};
    for (int i = 0, at = 4; i < TOOLS; at += wide[i++] + 1)
        if (!b->fixed || i < T_FRAME) btn(B_TOOL + i, at, 168, wide[i], 23, d.tool == i, language_en ? en[i] : ko[i]);
}

static void set_words(const char *t)
{
    if (!t) return;
    clip_text(d.words, sizeof(d.words), t);
    if (*d.words) toast(TX("사진을 누르면 붙어요", "Tap the photo to put it there"));
}

static void restart(int mode)
{
    let_go();
    b->cuts = b->shot = 0;
    b->fixed = b->dirty = false;
    b->file[0] = 0;
    draft_clear();
    canvas_wipe(&b->cv, PAPER_CLEAR);
    b->cv.active = 1;
    b->frame = (sp.frame & FRAME_BITS) % PHOTO_FRAMES;
    b->four = !(sp.frame & SINGLE);
    note_begin(&b->note, NOTE_PHOTO);
    booth_go(mode);
}

static void menu_done(int i)
{
    if (i == 0)
    {
        canvas_begin(&b->cv);
        canvas_erase(&b->cv);
        canvas_end(&b->cv);
        touched();
    }
    else if (i == 1) { if (save()) { toast(TX("서랍에 넣었어요", "Put into the drawer")); restart(camera_known() ? BOOTH_SHOOT : BOOTH_PICK); } }
    else if (i == 2) restart(camera_known() ? BOOTH_SHOOT : BOOTH_PICK);
}

static void deco_event(int id)
{
    if (id != B_WINDOW) let_go();
    if (id >= B_TOOL && id < B_TOOL + TOOLS) { pick_tool(id - B_TOOL); return; }
    if (id >= B_CELL && id < B_CELL + 12)
    {
        const int k = id - B_CELL;
        if (d.tool == T_STAMP) stamp_box_event(&d.box, k);
        else if (d.tool == T_PEN || d.tool == T_TEXT) d.pen = k;
        else if (d.tool == T_STARS) d.stars = k;
        else if (d.tool == T_FRAME && b->frame != k) { b->frame = k; booth_prefs(); booth_compose(); touched(); }
        return;
    }
    if (id >= B_FILM && id < B_FILM + PHOTO_FILMS)
    {
        for (int i = 0; i < 4; i++) if (d.cut < 0 || d.cut == i) b->film[i] = id - B_FILM;
        booth_compose();
        touched();
        return;
    }
    if (id >= B_CUT && id <= B_CUT + 4) { d.cut = id - B_CUT - 1; return; }
    switch (id)
    {
    case B_MAP: d.view = (d.view + 1) & 3; break;
    case B_UNDO: if (canvas_undo(&b->cv)) touched(); break;
    case B_REDO: if (canvas_redo(&b->cv)) touched(); break;
    case B_SIZE: d.size[d.tool] = (d.size[d.tool] + 1) % 3; break;
    case B_PREV: case B_NEXT:
    {
        const int n = stamp_box_pages(&d.box);
        d.box.page = (d.box.page + (id == B_NEXT ? 1 : n - 1)) % n;
        break;
    }
    case B_FOUR: case B_ONE:
        if (b->four == (id == B_FOUR)) break;
        b->four = id == B_FOUR;
        booth_prefs();
        booth_compose();
        touched();
        break;
    case B_WRITE: ask_text(TX("사진에 글자 쓰기", "Words on the photo"), d.words, 40, TX("한 줄", "One line"), set_words); break;
    case B_DATE:
    {
        int y, m, day, h, min, s;
        char t[24];
        clock_now(&y, &m, &day, &h, &min, &s);
        snprintf(t, sizeof(t), "%d. %d. %d", y, m, day);
        set_words(t);
        break;
    }
    case B_SONG:
        if (!*b->note.title) toast(TX("듣는 노래가 없어요", "No song is playing"));
        else { char t[64]; snprintf(t, sizeof(t), "♪ %.56s", b->note.title); set_words(t); }
        break;
    case B_WINDOW:
        // With the keys: the thing in hand follows the D-pad.
        if (d.tool >= T_FRAME) break;
        d.x = left() + VW / 2; d.y = top() + VH / 2;
        d.seen_x = d.x; d.seen_y = d.y;
        if (!by_line() && !lay(d.x, d.y)) { if (d.tool == T_TEXT) deco_event(B_WRITE); break; }
        d.carry = true;
        toast(by_line() ? TX("A를 누르고 움직이면 그려져요", "Hold A and move to draw") : TX("방향키로 옮기고 A로 붙여요", "Move it with the D-pad, A puts it"));
        break;
    case B_MENU: case EV_MENU:
    {
        static const char *items[3];
        items[0] = TX("꾸민 것 모두 지우기", "Clear the decorations");
        items[1] = TX("저장하고 새로 찍기", "Save, then a new one");
        items[2] = TX("저장 없이 새로 찍기", "New without saving");
        ask(TX("스티커 사진", "Sticker photo"), items, 3, menu_done);
        break;
    }
    case EV_ACTION: back(); break;
    }
}

static void follow(void)
{
    if (d.x < 0) d.x = 0;
    if (d.y < 0) d.y = 0;
    if (d.x > PHOTO_W - 1) d.x = PHOTO_W - 1;
    if (d.y > PHOTO_H - 1) d.y = PHOTO_H - 1;
    if (d.x < left() + 8) d.view &= ~1;
    if (d.x >= left() + VW - 8) d.view |= 1;
    if (d.y < top() + 8) d.view &= ~2;
    if (d.y >= top() + VH - 8) d.view |= 2;
}

static bool carry_input(const pad_t *p)
{
    static int speed;
    if (p->tap || (p->down & (KEY_B | KEY_START))) { let_go(); b->sheets++; return !p->tap; }
    const int dx = (p->held & KEY_RIGHT ? 1 : 0) - (p->held & KEY_LEFT ? 1 : 0), dy = (p->held & KEY_DOWN ? 1 : 0) - (p->held & KEY_UP ? 1 : 0);
    if (dx || dy) { if (speed < 24) speed++; } else speed = 0;
    const int v = by_line() && (p->held & KEY_A) ? 1 : 1 + speed / 8;
    d.x += dx * v; d.y += dy * v;
    follow();
    if (by_line())
    {
        const int x = d.x * 16 + 8, y = d.y * 16 + 8;
        if (p->down & KEY_A)
        {
            d.writing = true;
            if (d.tool == T_STARS) deco_sparkle_down(d.stars, d.size[d.tool], x, y); else deco_pen_down(d.pen, d.size[d.tool], x, y);
            touched();
        }
        else if (d.writing && (dx || dy)) { if (d.tool == T_STARS) deco_sparkle_move(x, y); else deco_pen_move(x, y); }
        if (d.writing && !(p->held & KEY_A)) { if (d.tool == T_STARS) deco_sparkle_up(); else deco_pen_up(); d.writing = false; }
        return true;
    }
    if (p->down & KEY_A)
    {
        // Stays there; the next one is in hand.
        lay(d.x, d.y);
        canvas_end(&b->cv);
        touched();
        d.x += 10; d.y += 6;
        follow();
        lay(d.x, d.y);
    }
    else if (p->down & KEY_X) { d.size[d.tool] = (d.size[d.tool] + 1) % 3; lay(d.x, d.y); }
    else if (dx || dy) lay(d.x, d.y);
    return true;
}

static bool deco_input(const pad_t *p)
{
    pen_frame(p);
    pen_sample_t s;
    if (d.carry)
    {
        while (pen_next(&s)) {}
        return carry_input(p);
    }
    int last_x = 0, last_y = 0;
    bool move = false;
    while (pen_next(&s))
    {
        const int x = s.x - (VX - left()) * 16, y = s.y - (VY - top()) * 16;
        const bool in = s.x >= VX * 16 && s.y >= VY * 16 && s.x < (VX + VW) * 16 && s.y < (VY + VH) * 16;
        if (s.start && in && d.tool == T_FILM && b->four && b->cuts > 1)
        {
            // A tap on a picture chooses it.
            slot_t at[4];
            const int n = photo_slots(b->frame, true, at);
            for (int i = 0; i < n; i++)
                if (x >> 4 >= at[i].x && y >> 4 >= at[i].y && x >> 4 < at[i].x + at[i].w && y >> 4 < at[i].y + at[i].h) d.cut = i % b->cuts;
        }
        else if (s.start && in && by_line())
        {
            d.writing = true;
            if (d.tool == T_STARS) deco_sparkle_down(d.stars, d.size[d.tool], x, y); else deco_pen_down(d.pen, d.size[d.tool], x, y);
            touched();
        }
        else if (s.start && in && d.tool < T_FRAME)
        {
            d.holding = lay(x >> 4, y >> 4);
            if (d.holding) touched();
            else if (d.tool == T_TEXT) toast(TX("글자를 먼저 써 주세요", "Write something first"));
        }
        else if (d.writing && s.down) { if (d.tool == T_STARS) deco_sparkle_move(x, y); else deco_pen_move(x, y); }
        else if (d.holding && s.down) { move = true; last_x = x >> 4; last_y = y >> 4; }
        if (!s.down)
        {
            if (move) { lay(last_x, last_y); move = false; }
            let_go();
        }
    }
    if (move) lay(last_x, last_y);
    if (p->tap && p->x >= VX && p->x < VX + 36 && p->y >= 148 && p->y < 166)
    {
        d.view = (p->x >= VX + 18) | (p->y >= 157) << 1;
        set_focus(-1);
        return true;
    }
    if (p->touch && p->x >= VX && p->x < VX + VW && p->y >= VY && p->y < VY + VH) return true;
    if (d.writing || d.holding) return true;
    const uint32_t less = sp.left ? KEY_Y : KEY_LEFT, more = sp.left ? KEY_A : KEY_RIGHT;
    if (focus() < 0 && (p->rep & less)) { deco_event(B_UNDO); return true; }
    if (focus() < 0 && (p->rep & more)) { deco_event(B_REDO); return true; }
    return false;
}

static void draft(void)
{
    png_page_t p = as_page();
    size_t n;
    uint8_t *f = drawing_pack(&p, sizeof(draft_head_t), &n);
    if (!f) return;
    ((draft_head_t *)f)->note = b->note;
    draft_put(STUDIO_PHOTO, b->file, f, n);
    free(f);
}

static bool deco_tick(void)
{
    const bool busy = d.writing || d.holding || d.carry;
    if (b->dirty && !busy && ms() - d.touched_at > 1500 && ms() - d.drafted > 20000 && d.saved_at != d.touched_at && player_ready())
    {
        d.drafted = ms();
        d.saved_at = d.touched_at;
        draft();
    }
    return (d.tool == T_STAMP && d.more) || (d.ux1 > d.ux0 && !busy);
}

static const booth_mode_t booth_deco = {deco_open, deco_close, deco_draw, deco_event, deco_input, deco_tick};
